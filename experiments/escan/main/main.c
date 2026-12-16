/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* What does the vendor put IN Exchange Memory when it is actually advertising?
 *
 * experiments/replay settled that configuration is not the missing ingredient: the
 * closed controller's entire register state, applied to a clean core, still
 * produces no EM traffic. What every experiment has left out is the memory. The
 * exchange table lives IN EM, and we have only ever filled EM with uniform
 * filler -- so there was never anything for a pre-fetcher to fetch.
 *
 * The vendor's own mapping table names the RAM address behind each EM page, so
 * once the closed controller is running we can simply read those addresses and
 * see the structures it built. Driving it to actually ADVERTISE first means the
 * exchange table contains a real scheduled event, which is exactly the thing we
 * cannot currently construct.
 *
 * Advertising is started over VHCI with raw HCI commands -- public ESP-IDF API,
 * no host stack linked, four standard Bluetooth commands.
 *
 * ON SCOPE. EM contents are hardware-facing structure, not firmware-private
 * state: the silicon itself reads them, and the CS layout at EM 0x400 is
 * already in the inherited map. This is the same tier of observation as every
 * other measurement here, and no decompiler is involved.
 *
 * THIS BINARY LINKS THE VENDOR BLOB ON PURPOSE. Like experiments/vendordelta it is a
 * measurement instrument, not part of the controller. Do not run
 * tools/verify_no_bt_link.sh against it; do not reuse it in components/blecore.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "esp_cpu.h"
#include "esp_private/esp_clk.h"

static const char *TAG = "vem";

#define CORE_BASE   0x60031000u
#define BLK_WORDS   256u
#define EM_B0_OFF   0x204u
#define EM_B0_N     48u
#define EM_B1_OFF   0x2e0u
#define EM_B1_N     8u
#define EM_N        (EM_B0_N + EM_B1_N)
#define EM_RAMBASE  0x3fc00000u
#define EM_RAMMASK  0x0003ffffu

static uint32_t idle_regs[BLK_WORDS];
static uint32_t adv_regs[BLK_WORDS];

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE_BASE + o); }

static void photograph(uint32_t *into)
{
    for (unsigned i = 0; i < BLK_WORDS; i++) { into[i] = rd(i * 4u); }
}

/* ---- VHCI: four standard HCI commands, no host stack ---- */

static volatile bool hci_ready;

static void hci_notify(void) { hci_ready = true; }

#ifdef ESCAN_SAMPLE
static void smp_mark(uint16_t id, uint32_t v);
#endif
static int hci_rx(uint8_t *data, uint16_t len)
{
#ifdef ESCAN_SAMPLE
    { uint32_t v = 0; for (unsigned i = 0; i < len && i < 4; i++) { v |= (uint32_t)data[i] << (8 * i); }
      smp_mark(0xfffe, v); uint32_t w = 0; for (unsigned i = 4; i < len && i < 8; i++) { w |= (uint32_t)data[i] << (8 * (i - 4)); } smp_mark(0xfffd, w); }
    return 0;
#endif
    printf("  HCI evt:");
    for (unsigned i = 0; i < len && i < 16; i++) { printf(" %02x", data[i]); }
    printf("%s\n", len > 16 ? " ..." : "");
    return 0;
}

static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };

static void hci_send(const char *what, const uint8_t *cmd, uint16_t len)
{
    for (unsigned spins = 0; !esp_vhci_host_check_send_available(); spins++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (spins > 100) { ESP_LOGE(TAG, "VHCI never became available"); return; }
    }
    ESP_LOGI(TAG, "  -> %s", what);
    esp_vhci_host_send_packet((uint8_t *)cmd, len);
    vTaskDelay(pdMS_TO_TICKS(100));
}

#if !defined(ESCAN_ACTIVE) && !defined(ESCAN_INIT)
#error "ESCAN_ACTIVE (0 passive control, 1 active) or ESCAN_INIT (2 initiator, peer that does not exist; 3 initiator, the S3) must be given: a build variant has no default"
#endif
#ifndef ESCAN_ACTIVE
#define ESCAN_ACTIVE ESCAN_INIT
#endif
static const uint8_t CMD_RESET[]      = { 0x01, 0x03, 0x0c, 0x00 };
/* LE Set Scan Parameters: type, interval 0x0030, window 0x0030, own public, no filter */
__attribute__((unused)) static const uint8_t CMD_SCAN_PARAMS[] = { 0x01, 0x0b, 0x20, 7, ESCAN_ACTIVE & 1, 0x30, 0x00, 0x30, 0x00, 0x00, 0x00 };
/* LE Create Connection: interval = window = 0x30, no filter, peer (type, address in HCI order), own public, 30 ms interval, latency 0, 720 ms timeout */
#ifndef ESCAN_PEER_TYPE
#define ESCAN_PEER_TYPE 0   /* 0 public, 1 random: the peer address type of LE Create Connection */
#endif
static const uint8_t CMD_CREATE_CONN[] = { 0x01, 0x0d, 0x20, 25, 0x30, 0x00, 0x30, 0x00, 0x00, ESCAN_PEER_TYPE,
#if ESCAN_ACTIVE == 3
#ifdef ESCAN_PEER
    ESCAN_PEER,   /* the peer's public address in HCI (little-endian) order, from the build line */
#else
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,   /* no peer: build with -DESCAN_PEER=0x..,... (HCI order) */
#endif
#else
    0x55, 0x44, 0x33, 0x22, 0x11, 0x00,
#endif
    0x00, 0x18, 0x00, 0x18, 0x00, 0x00, 0x00, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00 };
__attribute__((unused)) static const uint8_t CMD_SCAN_ON[]    = { 0x01, 0x0c, 0x20, 2, 0x01, 0x00 };

/* ---- EM ---- */

static uint32_t ent_off(unsigned i)
{
    return (i < EM_B0_N) ? (EM_B0_OFF + i * 4u) : (EM_B1_OFF + (i - EM_B0_N) * 4u);
}

/* Dump the RAM behind one EM page, skipping all-zero rows so the interesting
 * structure is not buried in padding. */
static void dump_page(unsigned idx, uint32_t em, uint32_t ram)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)ram;
    unsigned shown = 0;

    printf("  --- entry %u: EM 0x%04x -> RAM 0x%08x ---\n",
           idx, (unsigned)em, (unsigned)ram);
    for (unsigned o = 0; o < 1024u && shown < 80u; o += 16u) {
        bool zero = true;
        for (unsigned k = 0; k < 16u; k++) { if (p[o + k]) { zero = false; break; } }
        if (zero) { continue; }
        printf("    em %04x:", (unsigned)(em + o));
        for (unsigned k = 0; k < 16u; k++) { printf(" %02x", p[o + k]); }
        printf("\n");
        shown++;
    }
    if (!shown) { printf("    (all zero)\n"); }
}

static void dump_em(void)
{
    ESP_LOGI(TAG, "--- Exchange Memory contents, via the vendor's own map ---");
    for (unsigned i = 0; i < EM_N; i++) {
        uint32_t reg = rd(ent_off(i));
        if (reg == 0 || (reg & EM_RAMMASK) == 0) { continue; }
        dump_page(i, (reg >> 18) << 2, ((reg & EM_RAMMASK) << 2) | EM_RAMBASE);
    }
}

/* We have the vendor's registers cold and enabled-idle on record, but never
 * while it is actually advertising -- and a per-event pointer would only be
 * loaded then. Record the whole block, so the hunt for the exchange-table base
 * is against evidence rather than a 15-line summary. */
static void dump_block(const char *what, const uint32_t *b)
{
    ESP_LOGI(TAG, "--- %s ---", what);
    for (unsigned i = 0; i < BLK_WORDS; i += 4) {
        if (b[i] || b[i + 1] || b[i + 2] || b[i + 3]) {
            printf("  +0x%03x: %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                   i * 4u, b[i], b[i + 1], b[i + 2], b[i + 3]);
        }
    }
}

static void diff_regs(void)
{
    ESP_LOGI(TAG, "--- registers that changed when advertising started ---");
    unsigned n = 0;
    for (unsigned i = 0; i < BLK_WORDS; i++) {
        uint32_t off = i * 4u;
        if (off == 0x01c || off == 0x020 || off == 0x010 || off == 0x014) { continue; }
        if (idle_regs[i] == adv_regs[i]) { continue; }
        printf("  +0x%03x: %08" PRIx32 " -> %08" PRIx32 "\n",
               (unsigned)off, idle_regs[i], adv_regs[i]);
        n++;
    }
    ESP_LOGI(TAG, "%u registers differ between idle and advertising", n);
}

/* IS +0x100 A DOORBELL THE FIRMWARE RINGS, OR A STATUS THE HARDWARE REPORTS?
 *
 * Every L4 experiment assumed the first: hand the scheduler an event by writing
 * `slot | 0x80000000`. That comes from the inherited map, not from measurement.
 * What we have actually measured is weaker -- bit 31 latches when RWBLE_EN is on
 * and self-clears -- and is equally consistent with a write-only bit that does
 * nothing. Against that, the one running scheduler we have ever seen read
 * +0x100 = 0x0000000a, which is a slot INDEX, i.e. a status.
 *
 * So watch a working scheduler and see which it is. Two arms:
 *
 *   A  Poll with interrupts ENABLED, across several advertising intervals, and
 *      record every change in (+0x100, +0x104). If the vendor's firmware ever
 *      rings a doorbell, bit 31 has a chance of being caught here.
 *
 *   B  THE DECISIVE ONE. Poll with interrupts DISABLED. The vendor's controller
 *      runs from interrupts, so with them off it cannot program anything. If the
 *      slot index still advances and +0x104 still loads new start times, then
 *      the hardware is walking the exchange table BY ITSELF and there is no
 *      doorbell to ring -- which would mean every L4 experiment has been
 *      pressing a button that is not a button.
 *
 * HONEST LIMIT OF ARM A: a self-clearing strobe can be shorter than one sample,
 * so not catching bit 31 is not proof it never happened. That is exactly why
 * +0x104 is sampled alongside -- it PERSISTS, so a load cannot be missed even if
 * the strobe is. Arm B is the one that carries the conclusion.
 */
#define O_EVTPROG_R  0x100u
#define O_EVTLOAD_R  0x104u
#define SAMPLES      192u

static struct { uint32_t cyc, prog, load; } trace[SAMPLES];

static unsigned poll_watch(unsigned ms, bool irq_off)
{
    uint32_t hz = esp_clk_cpu_freq();
    uint32_t budget = (uint32_t)((uint64_t)hz * ms / 1000u);
    uint32_t t0 = esp_cpu_get_cycle_count();
    uint32_t lp = 0xffffffffu, ll = 0xffffffffu;
    unsigned n = 0;

    if (irq_off) { portDISABLE_INTERRUPTS(); }
    while ((esp_cpu_get_cycle_count() - t0) < budget) {
        uint32_t p = rd(O_EVTPROG_R);
        uint32_t l = rd(O_EVTLOAD_R);
        if ((p != lp || l != ll) && n < SAMPLES) {
            trace[n].cyc  = esp_cpu_get_cycle_count() - t0;
            trace[n].prog = p;
            trace[n].load = l;
            n++;
            lp = p; ll = l;
        }
    }
    if (irq_off) { portENABLE_INTERRUPTS(); }
    return n;
}

static void report(const char *what, unsigned n, unsigned ms)
{
    ESP_LOGI(TAG, "--- %s: %u changes in %u ms ---", what, n, ms);

    bool saw_go = false;
    for (unsigned i = 0; i < n; i++) {
        if (trace[i].prog & 0x80000000u) { saw_go = true; }
        if (i < 24u) {
            printf("    +%8" PRIu32 " cyc  +0x100=%08" PRIx32 "  +0x104=%08" PRIx32 "\n",
                   trace[i].cyc, trace[i].prog, trace[i].load);
        }
    }
    if (n > 24u) { printf("    ... %u more\n", n - 24u); }
    ESP_LOGI(TAG, "  bit 31 (the 'go' strobe) seen: %s", saw_go ? "YES" : "no");
}

/* ARM C: catch the strobe, if there is one.
 *
 * Arm A samples at roughly 0.3 us -- two volatile reads, a compare and a cycle
 * counter per iteration -- so a strobe one or two cycles wide would be missed
 * about 99 times out of 100. Not seeing bit 31 there is therefore no evidence at
 * all, and saying otherwise would be the kind of negative that is really just a
 * blunt instrument.
 *
 * So: wait for a slot advance, which arm A showed is followed ~0.9 ms later by
 * the firmware writing the next start time, then capture +0x100 as fast as the
 * CPU can read it -- nothing in the loop but the read and the store -- across
 * that whole window. One byte per sample: bit 7 is the go bit, low nibble the
 * slot. If firmware ever writes bit 31, it is inside this window.
 *
 * INTERRUPTS STAY ON HERE, and that is deliberate: arm B proved the programming
 * is firmware-driven, so masking interrupts would stop the very write we are
 * trying to see. Which exposes this arm's real limit -- if the write happens
 * inside an ISR, that ISR PREEMPTS this loop, and a polling CPU cannot sample
 * itself while it is not running. So a negative here is NOT evidence that no
 * strobe exists; only a positive means anything. Recorded rather than glossed,
 * because a blunt instrument reporting "no" is how the +0x100 bit-31 mistake
 * was made the first time.
 */
#define BURST 24000u
static uint8_t burst[BURST];

static void catch_strobe(void)
{
    ESP_LOGI(TAG, "--- C: burst-capture the window where firmware programs ---");

    uint32_t seed = rd(O_EVTPROG_R) & 0x0fu;
    uint32_t t0 = esp_cpu_get_cycle_count();
    uint32_t hz = esp_clk_cpu_freq();

    /* Wait for the slot to advance, but do not wait forever. */
    while ((rd(O_EVTPROG_R) & 0x0fu) == seed) {
        if ((esp_cpu_get_cycle_count() - t0) > hz / 2u) {
            ESP_LOGW(TAG, "  no slot advance within 500 ms; skipping");
            return;
        }
    }

    for (unsigned i = 0; i < BURST; i++) {
        uint32_t v = rd(O_EVTPROG_R);
        burst[i] = (uint8_t)(((v >> 31) << 7) | (v & 0x0fu));
    }

    unsigned go = 0, transitions = 0;
    uint8_t last = burst[0];
    for (unsigned i = 0; i < BURST; i++) {
        if (burst[i] & 0x80u) { go++; }
        if (burst[i] != last) { transitions++; last = burst[i]; }
    }
    uint32_t span = esp_cpu_get_cycle_count() - t0;
    ESP_LOGI(TAG, "  %u samples, %u transitions, %u with bit 31 set", BURST, transitions, go);
    ESP_LOGI(TAG, "  window ~%" PRIu32 " us at %" PRIu32 " MHz",
             span / (hz / 1000000u), hz / 1000000u);
    if (go) {
        ESP_LOGW(TAG, "  THE STROBE IS REAL: firmware writes bit 31 of +0x100.");
    } else {
        ESP_LOGW(TAG, "  no bit 31 at full CPU sample rate -- but see the note "
                      "above: if the write is in an ISR it preempts this loop, "
                      "so this negative proves nothing.");
    }
}

static void doorbell_or_status(void)
{
    ESP_LOGI(TAG, "=== is +0x100 rung by firmware, or reported by hardware? ===");

    unsigned n = poll_watch(400, false);
    report("A: interrupts ENABLED, 400 ms", n, 400);
    catch_strobe();

    n = poll_watch(250, true);
    report("B: interrupts DISABLED, 250 ms -- firmware CANNOT program anything", n, 250);

    if (n > 1) {
        ESP_LOGW(TAG, "  the scheduler moved with the firmware unable to run. "
                      "The hardware walks the exchange table BY ITSELF, and "
                      "+0x100 is a status. There is no doorbell to ring.");
    } else {
        ESP_LOGW(TAG, "  nothing moved while interrupts were off, so the "
                      "schedule is firmware-driven after all and the handover "
                      "is real -- keep hunting for how it is written.");
    }
}


#ifdef ESCAN_SAMPLE
/* Time-resolved sampler (E164): while the vendor controller initiates, poll the core register block, the CS0 words, the
 * exchange table, the RX descriptor ring and the CONNECT_IND descriptor as fast as the CPU can read them, and log every change
 * (cycle count, id, new value) into RAM. Dumped after the run, never during. ESCAN_SKIP is a list of ids a first run showed to be
 * free-running counters. Reads only; nothing is written to the core or to EM. */
#include "esp_task_wdt.h"
#define SMP_N 9000u
typedef struct { uint32_t cyc; uint32_t val; uint16_t id; uint16_t pad; } smp_t;
static smp_t smp_buf[SMP_N]; static volatile unsigned smp_n, smp_lost; static uint32_t smp_t0;
static void smp_mark(uint16_t id, uint32_t v)
{
    unsigned n = smp_n; if (n >= SMP_N) { smp_lost++; return; }
    smp_buf[n].cyc = esp_cpu_get_cycle_count() - smp_t0; smp_buf[n].val = v; smp_buf[n].id = id; smp_n = n + 1;
}
#ifndef ESCAN_MS
#define ESCAN_MS 500u
#endif
#ifndef ESCAN_SKIP
#define ESCAN_SKIP
#endif
static const uint16_t smp_skip[] = { ESCAN_SKIP 0xffff };
static uint8_t smp_mask[0x4000];
static bool smp_skipped(uint16_t id) { return smp_mask[id]; }
static const struct { uint16_t em, bytes; } smp_ranges[] = { {0x0000,0x100}, {0x0400,0x5c}, {0x1000,0xc8}, {0x1400,0x10}, {0x7400,0x16} };
typedef struct { volatile uint16_t *p; uint16_t id, last; } smp_w_t;
static smp_w_t smp_w[(0x100 + 0x5c + 0xc8 + 0x10 + 0x16) / 2];
static uint32_t smp_rlast[BLK_WORDS], smp_snap[BLK_WORDS]; static bool smp_snapped; static uint32_t smp_cnt[0x4000];
static void smp_run(void)
{
    uint8_t *ram[64] = {0};
    for (unsigned i = 0; smp_skip[i] != 0xffff; i++) { smp_mask[smp_skip[i]] = 1; }
    for (unsigned i = 0; i < EM_N; i++) {
        uint32_t reg = rd(ent_off(i)); if (reg == 0 || (reg & EM_RAMMASK) == 0) { continue; }
        uint32_t em = (reg >> 18) << 2; if ((em >> 10) < 64u) { ram[em >> 10] = (uint8_t *)(uintptr_t)(((reg & EM_RAMMASK) << 2) | EM_RAMBASE); }
    }
    unsigned nw = 0;
    for (unsigned r = 0; r < sizeof smp_ranges / sizeof smp_ranges[0]; r++) {
        for (unsigned o = 0; o < smp_ranges[r].bytes; o += 2) {
            uint32_t em = smp_ranges[r].em + o; if (!ram[em >> 10]) { continue; }
            uint16_t id = (uint16_t)(0x400u + em / 2u); if (smp_skipped(id)) { continue; }
            smp_w[nw].p = (volatile uint16_t *)(ram[em >> 10] + (em & 0x3ffu)); smp_w[nw].id = id; smp_w[nw].last = *smp_w[nw].p; nw++;
        }
    }
    for (unsigned i = 0; i < BLK_WORDS; i++) { smp_rlast[i] = rd(i * 4u); }
    esp_task_wdt_deinit();
    smp_t0 = esp_cpu_get_cycle_count(); bool sent = false; uint32_t hz = esp_clk_cpu_freq();
    while ((esp_cpu_get_cycle_count() - smp_t0) < hz / 1000u * ESCAN_MS) {
        if (!sent && (esp_cpu_get_cycle_count() - smp_t0) > hz / 20u && esp_vhci_host_check_send_available()) {
            smp_mark(0xffff, 0); esp_vhci_host_send_packet((uint8_t *)CMD_CREATE_CONN, sizeof CMD_CREATE_CONN); sent = true;
        }
        for (unsigned i = 0; i < BLK_WORDS; i++) {
            if (smp_skipped(i)) { continue; }
            uint32_t v = rd(i * 4u); if (v != smp_rlast[i]) { smp_rlast[i] = v; smp_cnt[i]++; smp_mark(i, v); if (i == 0x104u / 4u && !smp_snapped) { smp_snapped = true; for (unsigned j = 0; j < BLK_WORDS; j++) { smp_snap[j] = rd(j * 4u); } } }
        }
        for (unsigned k = 0; k < nw; k++) { uint16_t v = *smp_w[k].p; if (v != smp_w[k].last) { smp_w[k].last = v; smp_cnt[smp_w[k].id]++; smp_mark(smp_w[k].id, v); } }
    }
    printf("SMP DONE n %u lost %u hz %u words %u\n", (unsigned)smp_n, (unsigned)smp_lost, (unsigned)hz, nw);
    for (unsigned i = 0; i < smp_n; i++) { printf("S %u %x %x\n", (unsigned)smp_buf[i].cyc, smp_buf[i].id, (unsigned)smp_buf[i].val); }
    for (unsigned i = 0; i < 0x4000; i++) { if (smp_cnt[i] > 40) { printf("C %x %u\n", i, (unsigned)smp_cnt[i]); } }
    for (unsigned j = 0; j < BLK_WORDS; j++) { printf("R %x %x\n", j * 4u, (unsigned)smp_snap[j]); }
    printf("SMP END\n");
}
#endif

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== vendor EM contents while scanning ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BLOB on purpose (instrument)");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) {
        ESP_LOGE(TAG, "enable failed"); return;
    }
    ESP_LOGI(TAG, "controller enabled");
    vTaskDelay(pdMS_TO_TICKS(500));

    photograph(idle_regs);

    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) {
        ESP_LOGE(TAG, "VHCI callback registration failed"); return;
    }
    ESP_LOGI(TAG, "--- vendor scanning over raw HCI, ESCAN_ACTIVE=%d ---", ESCAN_ACTIVE);
    hci_send("HCI Reset",                   CMD_RESET,       sizeof CMD_RESET);
#ifdef ESCAN_SAMPLE
    smp_run(); while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
#endif
#if ESCAN_ACTIVE >= 2
    hci_send("LE Create Connection",        CMD_CREATE_CONN, sizeof CMD_CREATE_CONN);
#else
    hci_send("LE Set Scan Parameters",      CMD_SCAN_PARAMS, sizeof CMD_SCAN_PARAMS);
    hci_send("LE Set Scan Enable",          CMD_SCAN_ON,     sizeof CMD_SCAN_ON);
#endif

    vTaskDelay(pdMS_TO_TICKS(1000));
    photograph(adv_regs);
    dump_block("the vendor's whole register block WHILE ADVERTISING", adv_regs);
    diff_regs();
    for (int k = 0; k < 3; k++) { printf("SNAP %d\n", k); dump_em(); vTaskDelay(pdMS_TO_TICKS(53)); }


    ESP_LOGI(TAG, "=== done (still advertising; sniff it now if you like) ===");
    while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
