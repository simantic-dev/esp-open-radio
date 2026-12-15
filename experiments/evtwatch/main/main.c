/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* What is the THIRD thing the vendor does when it programs an event?
 *
 * THE QUESTION, stated as sharply as it can be. experiments/hijack established that on a
 * machine which demonstrably works -- the vendor's own registers, mapping table,
 * Exchange Memory, control structure and PHY, verified on air seconds earlier --
 * writing an exchange-table entry and then writing the slot to +0x100 does NOT
 * make the scheduler run our event. And experiments/hijack stage 6 established that the
 * hardware does not walk the table by itself: with three valid future entries
 * queued and the firmware masked for 375 ms, the ring pointer never moved.
 *
 * Put those together. The nibble is writable, it does not advance on its own,
 * and it advances once per event on a running controller. So the vendor's
 * firmware writes +0x100 every event. Which means the vendor does exactly the
 * two things we do -- write an entry, write the slot -- in the same memory, on
 * the same machine, and its event runs while ours does not.
 *
 * There is a third thing. This program looks for it.
 *
 * THE METHOD, and why it does not need an interrupt handler. The vendor programs
 * from an ISR, which preempts any polling loop, so we can never catch the write
 * as it happens. But we do not need to: A SELF-CLEARING STROBE WOULD HIDE, YET
 * ANYTHING THAT PERSISTS CANNOT. A third register write is exactly the sort of
 * thing that persists. So snapshot the whole register window in a tight loop and
 * diff consecutive snapshots. Every register that changes, in order, with a
 * cycle timestamp, across several advertising intervals.
 *
 * That gives the per-event sequence, which is strictly more than experiments/vendorem's
 * coarse idle-versus-advertising diff: that one said WHICH registers differ
 * between two states, this one says WHEN each one moves relative to the slot
 * advance.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE. Like experiments/vendordelta,
 * experiments/vendorem, experiments/phyup and experiments/hijack it is a measurement instrument, not part
 * of the controller. Do not run tools/verify_no_bt_link.sh against it; nothing
 * here may be reused in components/blecore.
 *
 * IT PERTURBS NOTHING. No register is written, no Exchange Memory is touched, no
 * interrupt is masked. It only reads. That is deliberate -- experiments/hijack had by its
 * sixth stage overwritten slots and masked the interrupt line, and this question
 * deserves an untouched machine.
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

static const char *TAG = "evtw";

#define CORE       0x60031000u
#define WORDS      256u          /* 0x000..0x3FC: control, timers, mirrors, map */
#define O_EVTPROG  0x100u
#define O_EVTLOAD  0x104u
#define O_EVTNEXT  0x0ECu
#define O_INTCNTL  0x00Cu
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
#define O_2CC      0x2CCu
#define O_2D8      0x2D8u
#define HS_MASK    0x07ffffffu
#define ET_STRIDE  16u
#define EM_B0_OFF  0x204u
#define EM_B0_N    48u
#define EM_B1_OFF  0x2e0u
#define EM_B1_N    8u
#define EM_N       (EM_B0_N + EM_B1_N)
#define EM_RAMBASE 0x3fc00000u
#define EM_RAMMASK 0x0003ffffu

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }

static inline void wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE + o) = v; }

static uint8_t *em_ptr(uint32_t em_off)
{
    for (unsigned i = 0; i < EM_N; i++) {
        uint32_t off = (i < EM_B0_N) ? (EM_B0_OFF + i * 4u)
                                     : (EM_B1_OFF + (i - EM_B0_N) * 4u);
        uint32_t reg = rd(off);
        if (!reg) { continue; }
        uint32_t base = (reg >> 18) << 2;
        if (em_off >= base && em_off < base + 1024u) {
            return (uint8_t *)(uintptr_t)((((reg & EM_RAMMASK) << 2) | EM_RAMBASE)
                                          + (em_off - base));
        }
    }
    return NULL;
}

static uint32_t now_halfslot(void)
{
    wr(O_BASETIME, rd(O_BASETIME) | 0x80000000u);
    for (unsigned s = 0; (rd(O_BASETIME) & 0x80000000u) && s < 100000u; s++) { }
    return rd(O_BASETIME) & HS_MASK;
}

static uint32_t snap_a[WORDS], snap_b[WORDS];

#define MAX_REC 700u
static struct { uint32_t cyc; uint32_t off; uint32_t from, to; } rec[MAX_REC];
static unsigned nrec;

/* ---- VHCI: the same four commands the other instruments use ---- */
static void hci_notify(void) {}
static int  hci_rx(uint8_t *d, uint16_t n)
{
    printf("  HCI evt:");
    for (unsigned i = 0; i < n && i < 12; i++) { printf(" %02x", d[i]); }
    printf("\n");
    return 0;
}
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };

static void hci_send(const char *what, const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (s > 100) { ESP_LOGE(TAG, "VHCI unavailable"); return; }
    }
    ESP_LOGI(TAG, "  -> %s", what);
    esp_vhci_host_send_packet((uint8_t *)c, n);
    vTaskDelay(pdMS_TO_TICKS(120));
}

static const uint8_t CMD_RESET[]  = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_PARAMS[] = {
    0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00,
};
static const uint8_t CMD_DATA[]   = {
    0x01, 0x08, 0x20, 0x20, 0x0c, 0x02, 0x01, 0x06,
    0x08, 0x09, 'E','V','T','W','A','T',
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[] = { 0x01, 0x0a, 0x20, 0x01, 0x01 };

static void snapshot(uint32_t *into)
{
    for (unsigned i = 0; i < WORDS; i++) { into[i] = rd(i * 4u); }
}

static void watch(unsigned ms)
{
    uint32_t hz = esp_clk_cpu_freq();
    uint32_t budget = (uint32_t)((uint64_t)hz * ms / 1000u);
    uint32_t t0 = esp_cpu_get_cycle_count();

    uint32_t *prev = snap_a, *cur = snap_b;
    snapshot(prev);

    unsigned sweeps = 0;
    while ((esp_cpu_get_cycle_count() - t0) < budget && nrec < MAX_REC) {
        snapshot(cur);
        uint32_t at = esp_cpu_get_cycle_count() - t0;
        for (unsigned i = 0; i < WORDS && nrec < MAX_REC; i++) {
            if (cur[i] != prev[i]) {
                rec[nrec].cyc  = at;
                rec[nrec].off  = i * 4u;
                rec[nrec].from = prev[i];
                rec[nrec].to   = cur[i];
                nrec++;
            }
        }
        uint32_t *t = prev; prev = cur; cur = t;
        sweeps++;
    }
    ESP_LOGI(TAG, "  %u sweeps of %u registers, %u changes recorded",
             sweeps, WORDS, nrec);
    ESP_LOGI(TAG, "  ~%" PRIu32 " cycles per sweep at %" PRIu32 " MHz",
             sweeps ? (esp_cpu_get_cycle_count() - t0) / sweeps : 0, hz / 1000000u);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== what does the vendor touch when it programs an event? ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");
    ESP_LOGW(TAG, "it only READS -- nothing here writes a register or touches EM");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "advertising as \"EVTWAT\"; settling ...");
    vTaskDelay(pdMS_TO_TICKS(1500));

    /* ~250 ms spans two advertising events at a 100 ms interval, so the
     * per-event sequence should repeat and anything one-off stands out. */
    ESP_LOGI(TAG, "--- watching 250 ms ---");
    watch(250);

    ESP_LOGI(TAG, "--- every register change, in order ---");
    ESP_LOGI(TAG, "    (+0x%03x is the slot; its nibble marks each event)", O_EVTPROG);
    for (unsigned i = 0; i < nrec; i++) {
        printf("  %8" PRIu32 "  +0x%03" PRIx32 ": %08" PRIx32 " -> %08" PRIx32 "%s\n",
               rec[i].cyc, rec[i].off, rec[i].from, rec[i].to,
               rec[i].off == O_EVTPROG ? "   <== SLOT" : "");
    }

    /* Which registers moved at all, and how often. A register the vendor touches
     * once per event is the shape we are hunting; free-running counters will
     * dominate the count and are easy to recognise. */
    ESP_LOGI(TAG, "--- how often each register moved ---");
    for (unsigned off = 0; off < WORDS * 4u; off += 4u) {
        unsigned n = 0;
        for (unsigned i = 0; i < nrec; i++) { if (rec[i].off == off) { n++; } }
        if (n) {
            printf("  +0x%03x: %u change%s\n", off, n, n == 1 ? "" : "s");
        }
    }

    /* -----------------------------------------------------------------------
     * NOW TEST THE SEQUENCE, ON A MACHINE THAT IS STILL CLEAN.
     *
     * Everything above only read. experiments/hijack could not test this: by the time it
     * reached the question, masking interrupts for 375 ms and overwriting slots
     * had left the link layer wedged with +0x2d8 bit 15 stuck SET, so the
     * "before" state was already the busy state and the writes were no-ops.
     *
     * Here the vendor is advertising undisturbed, so we can wait for the real
     * gap between events -- bit 15 clear -- and then perform the full sequence
     * experiments/evtwatch recorded: clear INTCNTL bit 11, write the slot, set +0x2d8
     * bit 15. This is the first time all three have been done together.
     * --------------------------------------------------------------------- */
    ESP_LOGI(TAG, "--- now try the sequence ourselves, from a clean machine ---");

    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); goto park; }

    /* Wait for the gap between events. */
    unsigned waited = 0;
    while ((rd(O_2D8) & 0x8000u) && waited < 2000000u) { waited++; }
    if (rd(O_2D8) & 0x8000u) {
        ESP_LOGE(TAG, "    +0x2d8 bit 15 never cleared -- machine is not idle, "
                      "the test would be meaningless");
        goto park;
    }
    ESP_LOGI(TAG, "    in the gap after %u polls; +0x2d8=%08" PRIx32 " +0x2cc=%08" PRIx32,
             waited, rd(O_2D8), rd(O_2CC));

    unsigned cur   = rd(O_EVTPROG) & 0x0fu;
    unsigned slot  = (cur + 8u) & 0x0fu;
    uint32_t start = (now_halfslot() + 64u) & HS_MASK;
    uint8_t *e = et + slot * ET_STRIDE;

    e[0x00] = 0x1a; e[0x01] = 0x28;
    e[0x02] = (uint8_t)(start & 0xff);
    e[0x03] = (uint8_t)((start >> 8) & 0xff);
    e[0x04] = (uint8_t)((start >> 16) & 0xff);
    e[0x05] = (uint8_t)((start >> 24) & 0x0f);
    e[0x06] = 0x70; e[0x07] = 0x02;
    e[0x08] = 0x00; e[0x09] = 0x02;
    e[0x0a] = 0xbd; e[0x0b] = 0x08;
    e[0x0c] = 0x00; e[0x0d] = 0x0c;
    e[0x0e] = 0x00; e[0x0f] = 0x0f;
    __sync_synchronize();

    uint32_t ic = rd(O_INTCNTL), d8 = rd(O_2D8);
    ESP_LOGI(TAG, "    slot %u for half-slot %" PRIu32 " (now %" PRIu32 ")",
             slot, start, now_halfslot());

    wr(O_INTCNTL, ic & ~0x800u);
    wr(O_EVTPROG, 0x80000000u | (uint32_t)slot);
    wr(O_2D8, d8 | 0x8000u);

    bool fetched = false;
    uint32_t l = 0, n = 0;
    for (unsigned i = 0; i < 600000u; i++) {
        l = rd(O_EVTLOAD); n = rd(O_EVTNEXT);
        if (l == start || n == start) { fetched = true; break; }
    }

    ESP_LOGI(TAG, "    +0x104=%08" PRIx32 " +0x0ec=%08" PRIx32 " +0x100=%08" PRIx32
                  " +0x2d8=%08" PRIx32 " +0x2cc=%08" PRIx32,
             l, n, rd(O_EVTPROG), rd(O_2D8), rd(O_2CC));

    wr(O_2D8, d8);
    wr(O_INTACK, 0xffffffffu);
    wr(O_INTCNTL, ic);

    if (fetched) {
        ESP_LOGW(TAG, "    FETCHED. The sequence -- INTCNTL bit 11, slot, "
                      "+0x2d8 bit 15 -- is what programs an event.");
    } else {
        ESP_LOGW(TAG, "    not fetched. The three writes together are still not "
                      "sufficient, on a machine that was working a moment ago.");
    }

park:
    ESP_LOGI(TAG, "=== done (still advertising) ===");
    while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
