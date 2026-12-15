/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E54: the status byte the FIRMWARE writes is 0x02, not 0x0a.
 *
 * WHY. The simulator's ordered log of the vendor blob (PYRITE_BLE_ACCESS +
 * PYRITE_ET_WATCH, both CPU-side, firmware behaviour) shows the vendor's ISR
 * writing the exchange-table entry as 16-bit stores, word 0 LAST, with value
 * 0x2802: status byte 0x02. On silicon E18 sampled the same entry as 0x0a --
 * but E18 polled at 0.46 us and the vendor's START follows the word-0 store
 * by ~1 us, so E18 saw the value the CORE had already rewritten. Every entry
 * this project has STARTed carried 0x0a (E31/E32, E35 (c)/(d)/(e)), 0x1a
 * (E35 (a)) or nothing (E48/E49): always the core's own post-fetch mark,
 * never the firmware's 0x02. E35's "status does not discriminate" tested
 * only values the core had already written.
 *
 * Configuration is E33's -- the only clean one: CPU mask taken BEFORE the
 * vendor's timer fires, so the vendor never programs and the scheduler is
 * idle after its 0x1a. Then the vendor's own sequence from the simulator log:
 *   R INTSTAT ; INTACK b11 ; INTCNTL b11 clear ; W 0x38C=0x800 ; capture ;
 *   R/W 0x32C x4 ; entry as 16-bit stores (+2,+4,+6,+10,+12,+14,+8, +0 last) ;
 *   capture ; START ; capture ; INTCNTL same-value ; W 0x38C ; R 0x2D8.
 *
 *   E54_ARM 0 - status 0x02, START omitted            (the null)
 *   E54_ARM 1 - status 0x02, START                    (the hypothesis)
 *   E54_ARM 2 - status 0x0a, START                    (E33 reproduction, the control)
 *   E54_ARM 3 - status 0x0a, START, plus the vendor's same-value R/W of
 *               +0x2d8 at the fire -- the one access in the log E40's
 *               same-value sweep excluded
 *
 * Readout is E52/E54's no-init block, plus the 16 entry bytes before and
 * after: if the core rewrites 0x02 -> 0x0a on our START that is a second,
 * independent signal that the fetch happened.
 *
 * SELF-CERTIFICATION: E54_ARM has no default; build with
 *   EXTRA_CFLAGS=-DE54_ARM=<n> idf.py build   (environment variable, not -D)
 * and check compile_commands.json. res.arm = compiled arm, res.started = 1
 * only from the code path that issues the START.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument, like
 * experiments/e18/experiments/e48..e54). Nothing here may be reused in components/blecore.
 */
#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "esp_timer.h"

static const char *TAG = "e54";

#define CORE       0x60031000u
#define O_INTCNTL  0x00Cu
#define O_INTRAW   0x014u
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
#define O_2D8      0x2D8u
#define INT_B11    0x00000800u
#define SAMP       0x80000000u
#define O_EVTNEXT  0x0ECu
#define O_EVTPROG  0x100u
#define O_2CC      0x2CCu

#define HS_MASK    0x07ffffffu

#define EM_B0_OFF  0x204u
#define EM_B0_N    48u
#define EM_B1_OFF  0x2e0u
#define EM_B1_N    8u
#define EM_N       (EM_B0_N + EM_B1_N)
#define EM_RAMBASE 0x3fc00000u
#define EM_RAMMASK 0x0003ffffu
#define ET_STRIDE  16u

/* MEASURED (experiments/e13): idle states are 0x00xx; every state inside an event burst
 * has a non-zero high byte. Classify on the HIGH half. */
#define BURST(v)   ((((v) >> 24) & 0xffu) != 0u)

#ifndef E54_ARM
#error "E54_ARM not set: build with  EXTRA_CFLAGS=-DE54_ARM=<0..3> idf.py build  (environment variable, not -D)"
#endif

#define RES_MAGIC 0x45353402u   /* differs from E52/E54 so a stale block is never claimed */

/* No-init RAM: not zeroed on a soft/watchdog reset, so a block written right
 * up to the moment the vendor's fault handler claims the UART survives to
 * the next boot. Guarded by res.magic so a cold boot (power-on, where SRAM
 * content is undefined) is not misread as a stale result. */
__NOINIT_ATTR static struct {
    uint32_t magic;      /* 0x45353202 when valid */
    uint32_t arm;        /* compiled E54_ARM */
    uint32_t started;    /* 1 iff the START write was actually executed this run */
    uint32_t slot, prev_slot, t, due;
    uint32_t err_after_start, err_20us, err_end;
    uint32_t cc_after_start, intraw_after_start;
    uint32_t burst_seen, status_before, status_after;
    uint32_t status_byte_written;
    uint32_t nx, T;
    uint8_t  entry_before[16], entry_after[16];
    uint32_t nrow;
    uint32_t cc_trace[64];   /* first 64 distinct +0x2cc values in the watch */
    uint32_t idx_trace[64];
} res;

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }
static inline void     wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE + o) = v; }

/* Print the PREVIOUS boot's recovered block, before any BLE bring-up. */
static void print_prev_result(void)
{
    if (res.magic != RES_MAGIC) {
        printf("=== E54: no valid prior result in no-init RAM (magic %08" PRIx32 ") ===\n", res.magic);
        return;
    }
    printf("=== E54: recovered result from previous boot ===\n");
    printf("  arm %" PRIu32 " (built)  started %" PRIu32 " (ran)  slot %" PRIu32 "  prev_slot %" PRIu32 "  t %" PRIu32 "  due %" PRIu32 "\n",
           res.arm, res.started, res.slot, res.prev_slot, res.t, res.due);
    printf("  ERRORTYPESTAT: after START %08" PRIx32 "  +20us %08" PRIx32 "  end of watch %08" PRIx32 "\n",
           res.err_after_start, res.err_20us, res.err_end);
    printf("  +0x2cc after START %08" PRIx32 "  INTRAW after START %08" PRIx32 "\n",
           res.cc_after_start, res.intraw_after_start);
    printf("  status byte: before %02" PRIx32 "  after %02" PRIx32 "  changed: %s\n",
           res.status_before, res.status_after,
           (res.status_before != res.status_after) ? "YES" : "no");
    printf("  burst state entered during watch: %s\n", res.burst_seen ? "YES" : "no");
    printf("  status byte written %02" PRIx32 "  +0x0ec %" PRIu32 "  T %" PRIu32 "\n", res.status_byte_written, res.nx, res.T);
    printf("  entry before:"); for (unsigned k = 0; k < 16u; k++) { printf(" %02x", res.entry_before[k]); } printf("\n");
    printf("  entry after: "); for (unsigned k = 0; k < 16u; k++) { printf(" %02x", res.entry_after[k]); } printf("\n");
    printf("  +0x2cc trace: %" PRIu32 " distinct rows\n", res.nrow);
    for (uint32_t i = 0; i < res.nrow && i < 64u; i++) {
        printf("    [%3" PRIu32 "] idx %6" PRIu32 "  +0x2cc %08" PRIx32 "%s\n",
               i, res.idx_trace[i], res.cc_trace[i], BURST(res.cc_trace[i]) ? "  BURST" : "");
    }
    printf("=== end of recovered result ===\n");
    res.magic = 0;
}

/* ---- VHCI ---- */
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
    0x08, 0x09, 'E','5','4','R','U','N',
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[]  = { 0x01, 0x0a, 0x20, 0x01, 0x01 };

/* ---- EM through the vendor's own content-addressed mapping table ---- */
static uint32_t ent_off(unsigned i)
{
    return (i < EM_B0_N) ? (EM_B0_OFF + i * 4u) : (EM_B1_OFF + (i - EM_B0_N) * 4u);
}

static uint8_t *em_ptr(uint32_t em_off)
{
    for (unsigned i = 0; i < EM_N; i++) {
        uint32_t reg = rd(ent_off(i));
        if (!reg) { continue; }
        uint32_t base = (reg >> 18) << 2;
        if (em_off >= base && em_off < base + 1024u) {
            uint32_t ram = ((reg & EM_RAMMASK) << 2) | EM_RAMBASE;
            return (uint8_t *)(uintptr_t)(ram + (em_off - base));
        }
    }
    return NULL;
}

/* E32/E51: watch registers only -- no SRAM data traffic while the scheduler
 * fetches. Writes straight into res as each distinct +0x2cc value is seen,
 * so a crash mid-watch leaves a valid partial trace (res.nrow says how far
 * it got). */
static uint32_t now_halfslot(void)
{
    wr(O_BASETIME, rd(O_BASETIME) | SAMP);
    for (unsigned s = 0; (rd(O_BASETIME) & SAMP) && s < 100000u; s++) { }
    return rd(O_BASETIME) & HS_MASK;
}

static void reg_record_res(uint32_t budget)
{
    uint32_t c = rd(O_2CC);
    res.idx_trace[0] = 0;
    res.cc_trace[0] = c;
    res.nrow = 1;
    if (BURST(c)) { res.burst_seen = 1; }
    for (uint32_t s = 1; s < budget && res.nrow < 64u; s++) {
        uint32_t n = rd(O_2CC);
        if (n != c) {
            res.idx_trace[res.nrow] = s;
            res.cc_trace[res.nrow] = n;
            res.nrow = res.nrow + 1u;
            if (BURST(n)) { res.burst_seen = 1; }
            c = n;
        }
    }
}

void app_main(void)
{
    /* Step 1: recover and print the PREVIOUS boot's result, before any BLE
     * bring-up at all. */
    print_prev_result();

    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E54: firmware status byte 0x02 vs 0x0a (arm %d) ===", E54_ARM);
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");

    /* Step 2: zero the block and set arm for THIS boot's run.
     *
     * CORRECTION found on hardware (first two boots of variant 1): the
     * vendor's own fault handler does not return -- it wins the CPU
     * permanently, synchronously, within microseconds of START, and this
     * boot never reaches any code after it. Setting magic "last, after the
     * watch" as originally planned means magic is NEVER set on a boot that
     * crashes -- which is every boot that reproduces the fault. So magic is
     * armed HERE, before the run, not at the end: every field below it is
     * still written the moment it is taken (never into a local copied
     * later), so a crash still leaves whatever prefix of fields got written
     * before the vendor's handler took over -- res.nrow says how far the
     * +0x2cc trace got, and a field left at its zeroed default (e.g.
     * err_end, if the crash preempted before that read) is honestly a
     * "not reached this boot", not a measured zero. */
    memset(&res, 0, sizeof res);
    res.arm = E54_ARM;
    res.magic = RES_MAGIC;

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    ESP_LOGI(TAG, "--- 1: let the vendor build a working machine ---");
    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"E54RUN\"");
    vTaskDelay(pdMS_TO_TICKS(1500));   /* let the scheduler cycle a few times before we poll it */

    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }

    /* --- E33's setup: find the vendor's +0x0ec in a usable window --- */
    uint32_t nx = 0, due = 0;
    for (unsigned tries = 0; tries < 60u; tries++) {
        nx  = rd(O_EVTNEXT) & HS_MASK;
        due = (nx - now_halfslot()) & HS_MASK;
        if (due > 120u && due < 400u) { break; }
        vTaskDelay(pdMS_TO_TICKS(7));
    }
    if (!(due > 120u && due < 400u)) {
        ESP_LOGE(TAG, "  never found +0x0ec in a usable window; E54 void");
        res.magic = 0;
        ESP_LOGI(TAG, "=== done ===");
        return;
    }
    unsigned prev_slot = rd(O_EVTPROG) & 0x0fu;
    unsigned slot = (prev_slot + 1u) & 0x0fu;
    volatile uint8_t *e = et + slot * ET_STRIDE;
    const uint8_t *src = et + prev_slot * ET_STRIDE;
    uint32_t T = (nx + 3u) & HS_MASK;
    if (e[0] == 0x0au || e[0] == 0x12u) {
        ESP_LOGE(TAG, "  slot %u already in use; E54 void", slot);
        res.magic = 0;
        ESP_LOGI(TAG, "=== done ===");
        return;
    }
    res.slot = slot; res.prev_slot = prev_slot; res.nx = nx; res.due = due; res.T = T;
    res.status_before = e[0];
    for (unsigned k = 0; k < 16u; k++) { res.entry_before[k] = e[k]; }
    ESP_LOGI(TAG, "  +0x0ec %" PRIu32 " due in %" PRIu32 " half-slots; prev slot %u -> ours %u, T %" PRIu32, nx, due, prev_slot, slot, T);

    /* --- mask BEFORE the fire (E19..E33): the vendor never programs --- */
    uint32_t saved_int = rd(O_INTCNTL);
    unsigned int lvl = portSET_INTERRUPT_MASK_FROM_ISR();
    for (uint32_t spins = 0; !(rd(O_INTRAW) & INT_B11) && spins < 200000000u; spins++) { }

    /* --- the vendor's sequence at the fire, in the simulator log's order --- */
    (void)rd(0x010u);                              /* R INTSTAT */
#if E54_ARM == 3
    { uint32_t d8 = rd(O_2D8); wr(O_2D8, d8); }    /* same-value R/W of +0x2d8 */
#endif
    wr(O_INTACK, INT_B11);
    uint32_t cntl = rd(O_INTCNTL) & ~INT_B11;
    wr(O_INTCNTL, cntl);
    wr(0x38cu, 0x800u);
    (void)now_halfslot(); (void)rd(0x020u);
    { uint32_t v = rd(0x32cu); for (unsigned k = 0; k < 4u; k++) { wr(0x32cu, v); (void)rd(0x32cu); } }
    /* the entry, as the vendor stores it: 16-bit, word 0 last */
    {
        volatile uint16_t *h = (volatile uint16_t *)e;
        const uint16_t *sh = (const uint16_t *)src;
#if E54_ARM == 0 || E54_ARM == 1
        const uint32_t st = 0x02u;
#else
        const uint32_t st = 0x0au;
#endif
        res.status_byte_written = st;
        h[1] = (uint16_t)(T & 0xffffu);
        h[2] = (uint16_t)((sh[2] & 0xf000u) | ((T >> 16) & 0x0fffu));
        h[3] = sh[3];
        h[5] = sh[5];
        h[6] = sh[6];
        h[7] = sh[7];
        h[4] = sh[4];
        h[0] = (uint16_t)(st | ((uint32_t)src[1] << 8));
        __sync_synchronize();
    }
    (void)now_halfslot(); (void)rd(0x020u);
#if E54_ARM != 0
    wr(O_EVTPROG, slot | 0x80000000u);
    res.started = 1;
#endif
    (void)now_halfslot(); (void)rd(0x020u);
    wr(O_INTCNTL, cntl);
    wr(0x38cu, 0x800u);
    (void)rd(O_2D8);

    /* --- diagnostics straight into res --- */
    res.t   = (uint32_t)esp_timer_get_time();
    res.err_after_start    = rd(0x060u);
    res.cc_after_start     = rd(O_2CC);
    res.intraw_after_start = rd(O_INTRAW);
    {
        int64_t t0 = esp_timer_get_time();
        while (esp_timer_get_time() - t0 < 20) { }
    }
    res.err_20us = rd(0x060u);

    reg_record_res(10000u);    /* ~5 ms, registers only */

    res.err_end = rd(0x060u);
    res.status_after = e[0];
    for (unsigned k = 0; k < 16u; k++) { res.entry_after[k] = e[k]; }

    wr(O_INTACK, 0xffffffffu); wr(O_INTCNTL, saved_int);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);

    /* magic was already armed in step 2, before the run -- reaching here
     * just means this boot did NOT crash (the vendor accepted the START
     * and we ran the whole watch out to its budget or 64-row cap). */
    vTaskDelay(pdMS_TO_TICKS(300));   /* console drops output right after any masked window */

    printf("  E54: arm %d  slot %u  reached end of watch without a vendor fault\n",
           E54_ARM, slot);
    printf("  ERRORTYPESTAT: after START %08" PRIx32 "  +20us %08" PRIx32 "  end %08" PRIx32 "\n",
           res.err_after_start, res.err_20us, res.err_end);
    ESP_LOGI(TAG, "  (this boot did not crash -- result already in res, will also print on next boot)");
    ESP_LOGI(TAG, "=== done ===");
}
