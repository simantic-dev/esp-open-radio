/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E53: the null arm E53 was missing.
 *
 * WHY. E52 reported "+0x2cc enters a burst state in BOTH variants" and, in
 * the masked variant, the watched slot's status going 0x1a -> 0x12. That was
 * read as the core consuming our entry. But E53 compared masked vs unmasked;
 * it never compared START vs NO START. If the sequencer enters that itinerary
 * in the masked configuration regardless of the +0x100 write, the positive is
 * an artefact of holding the CPU mask across the vendor's scheduler.
 *
 *   E53_ARM 0 - the null: identical to E52 variant 2 (trigger on the vendor's
 *       0x0a, take the CPU mask) but the START write is OMITTED.
 *   E53_ARM 1 - E52 variant 2 reproduced in the same session, as the control.
 *
 * Outcomes: arm 0 no burst / arm 1 burst -> the burst is ours. Arm 0 bursts
 * too -> E53's positive is withdrawn.
 *
 * SELF-CERTIFICATION (the E51 lesson, made structural):
 *   - E53_ARM has NO default. A build that did not receive the flag fails to
 *     compile instead of silently running one arm (E51 ran variant 1 five
 *     times because `idf.py -D EXTRA_CFLAGS=...` never reaches the compiler;
 *     it must be the ENVIRONMENT variable: `EXTRA_CFLAGS=-DE53_ARM=0 idf.py`).
 *   - res.arm records the compiled arm, and res.started is written 1 by the
 *     code path that actually issues the START -- so the recovered block
 *     says both what was built and what ran, and a mismatch is visible.
 *
 * Readout is E53's: every field goes into __NOINIT_ATTR RAM as it is taken
 * and is printed on the next (RTS-reset, no reflash) boot.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument, like
 * experiments/e18/fw/e37/experiments/e48..e53). Nothing here may be reused in components/blecore.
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

static const char *TAG = "e53";

#define CORE       0x60031000u
#define O_INTRAW   0x014u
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

#ifndef E53_ARM
#error "E53_ARM not set: build with  EXTRA_CFLAGS=-DE53_ARM=<0|1> idf.py build  (environment variable, not -D)"
#endif

#define RES_MAGIC 0x45353302u   /* differs from E52 so a stale E52 block is never claimed */

/* No-init RAM: not zeroed on a soft/watchdog reset, so a block written right
 * up to the moment the vendor's fault handler claims the UART survives to
 * the next boot. Guarded by res.magic so a cold boot (power-on, where SRAM
 * content is undefined) is not misread as a stale result. */
__NOINIT_ATTR static struct {
    uint32_t magic;      /* 0x45353202 when valid */
    uint32_t arm;        /* compiled E53_ARM */
    uint32_t started;    /* 1 iff the START write was actually executed this run */
    uint32_t slot, prev_slot, t, due;
    uint32_t err_after_start, err_20us, err_end;
    uint32_t cc_after_start, intraw_after_start;
    uint32_t burst_seen, status_before, status_after;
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
        printf("=== E53: no valid prior result in no-init RAM (magic %08" PRIx32 ") ===\n", res.magic);
        return;
    }
    printf("=== E53: recovered result from previous boot ===\n");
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
    0x08, 0x09, 'E','5','2','R','U','N',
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
    ESP_LOGI(TAG, "=== E53: null arm for E52 (arm %d; 0 = no START, 1 = START) ===", E53_ARM);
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
    res.arm = E53_ARM;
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
    ESP_LOGI(TAG, "    advertising as \"E53RUN\"");
    vTaskDelay(pdMS_TO_TICKS(1500));   /* let the scheduler cycle a few times before we poll it */

    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }

    unsigned cur = rd(O_EVTPROG) & 0x0fu;
    unsigned watch_slot = (cur + 1u) & 0x0fu;
    volatile uint8_t *st = et + watch_slot * ET_STRIDE;
    /* Skip a slot that is already pending/running from a previous look
     * (E37's own skip loop). */
    while (st[0] == 0x0au || st[0] == 0x12u) {
        vTaskDelay(pdMS_TO_TICKS(30));
        cur = rd(O_EVTPROG) & 0x0fu;
        watch_slot = (cur + 1u) & 0x0fu;
        st = et + watch_slot * ET_STRIDE;
    }
    res.slot = watch_slot;
    res.prev_slot = cur;
    res.status_before = st[0];
    ESP_LOGI(TAG, "  watching slot %u (status %02x) for the vendor's 0x0a", watch_slot, st[0]);

    /* --- the trigger poll -- no register reads, no printf, nothing between
     * detection and the write (E41/E51's lesson). 500 ms ceiling: > the
     * 100 ms advertising interval. --- */
    unsigned int lvl = 0;
    bool hit = false;
    int64_t tstart = esp_timer_get_time();
    while (esp_timer_get_time() - tstart < 500000) {
        if (st[0] == 0x0au) { hit = true; break; }
    }

    if (!hit) {
        ESP_LOGE(TAG, "  vendor never programmed slot %u within 500 ms; E53 void", watch_slot);
        res.magic = 0;   /* no run happened; leave no result for next boot to claim */
        ESP_LOGI(TAG, "=== done ===");
        return;
    }

    /* --- the write itself: IMMEDIATE on detection. --- */
    lvl = portSET_INTERRUPT_MASK_FROM_ISR();
#if E53_ARM == 1
    wr(O_EVTPROG, watch_slot | 0x80000000u);
    res.started = 1;
#endif

    /* --- everything from here on is diagnostics, written straight into
     * res as each is taken (E49/E51's fix: never into a local copied
     * later). --- */
    res.t   = (uint32_t)esp_timer_get_time();
    res.due = rd(O_EVTNEXT) & HS_MASK;
    res.err_after_start    = rd(0x060u);
    res.cc_after_start     = rd(O_2CC);
    res.intraw_after_start = rd(O_INTRAW);
    /* E45 lesson: err[0] can outrun the hardware. Read it again ~20 us later. */
    {
        int64_t t0 = esp_timer_get_time();
        while (esp_timer_get_time() - t0 < 20) { }
    }
    res.err_20us = rd(0x060u);

    reg_record_res(10000u);    /* ~5 ms, registers only */

    res.err_end = rd(0x060u);
    res.status_after = st[0];

    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);

    /* magic was already armed in step 2, before the run -- reaching here
     * just means this boot did NOT crash (the vendor accepted the START
     * and we ran the whole watch out to its budget or 64-row cap). */
    vTaskDelay(pdMS_TO_TICKS(300));   /* console drops output right after any masked window */

    printf("  E53: arm %d  watch_slot %u  reached end of watch without a vendor fault\n",
           E53_ARM, watch_slot);
    printf("  ERRORTYPESTAT: after START %08" PRIx32 "  +20us %08" PRIx32 "  end %08" PRIx32 "\n",
           res.err_after_start, res.err_20us, res.err_end);
    ESP_LOGI(TAG, "  (this boot did not crash -- result already in res, will also print on next boot)");
    ESP_LOGI(TAG, "=== done ===");
}
