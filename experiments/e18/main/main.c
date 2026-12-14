/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E18: what status byte does the vendor hand the hardware for a PENDING entry?
 *
 * WHY. E16/E17 (experiments/e14, ALSO_INDEX 0/1) programmed a correctly formatted entry
 * into the next ring slot with status 0x0a and the core did not run it, while
 * running the vendor's own event beside it in the same window. Every value we
 * have written as "pending" traces to ONE sample experiments/clone took at a slot
 * advance, at an instant we did not control. The table only ever shows
 *   0x18 never used   0x12 current   0x1a complete
 * because the vendor's lead is 1-3 half-slots and every scan catches the entry
 * already loaded. We have never observed the value written for a pending entry.
 *
 * WHAT. Find the current event's slot, take the next slot in ring order, and
 * poll that slot's 16 bytes, +0x104 and the sequencer (+0x2cc) in one tight
 * loop across two advertising intervals. Record every change of any of them
 * with its sample index. The record shows, in order and at 0.16-0.5 us:
 *   - every byte the vendor writes into the entry, and in which order,
 *   - what the status byte is BEFORE the core starts the event,
 *   - how the core rewrites it (0x12 at start? 0x1a at end?), and
 *   - where +0x104 moves relative to those writes.
 *
 * Nothing is written to the core. Read-only instrument; nothing can crash.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument, like
 * experiments/e14). Nothing here may be reused in components/blecore.
 */
#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "esp_timer.h"

static const char *TAG = "e18";

#define CORE       0x60031000u
#define O_INTCNTL  0x00Cu
#define O_INTRAW   0x014u
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
#define O_EVTNEXT  0x0ECu
#define O_EVTPROG  0x100u
#define O_EVTLOAD  0x104u
#define O_2CC      0x2CCu
#define O_2D8      0x2D8u
#define O_02C      0x02Cu   /* public CURRENTRXDESCPTR; bits 31:16 ETPTR (E38) */

#define SAMP       0x80000000u
#define HS_MASK    0x07ffffffu
#define BUSY15     0x00008000u
#define INT_B11    0x00000800u   /* INTCNTL bit 11: the scheduler's own enable */

#define EM_B0_OFF  0x204u
#define EM_B0_N    48u
#define EM_B1_OFF  0x2e0u
#define EM_B1_N    8u
#define EM_N       (EM_B0_N + EM_B1_N)
#define EM_RAMBASE 0x3fc00000u
#define EM_RAMMASK 0x0003ffffu
#define ET_STRIDE  16u

/* E35: which property of the entry makes the fetch fail. 0 = off (plain E19/E33
 * replication, unchanged). 1=a (START on vendor's previous slot, write nothing),
 * 2=b (START on an untouched 0x18 slot, write nothing), 3=c (our entry, T in the
 * past), 4=d (START before the entry write), 5=e (copy prev entry's word0 verbatim,
 * patch only T). One boot per value. */
#ifndef E35_VARIANT
#define E35_VARIANT 0
#endif

/* MEASURED (experiments/e13): idle states are 0x00xx; every state inside an event burst
 * has a non-zero high byte (0x01xx setup, 0x05xx setup, 0x09xx channel).
 *
 * Classify on the HIGH half. The two halves are separately latched and disagree
 * for ~0.2 us across a transition, so a skewed read like 0x05000040 has a burst
 * state in one half and an idle state in the other; classifying on the low half
 * called that one "idle". */
#define BURST(v)   ((((v) >> 24) & 0xffu) != 0u)
#define SETUP(v)   ((((v) >> 24) & 0xffu) == 0x01u)

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }
static inline void     wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE + o) = v; }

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
    0x08, 0x09, 'E','1','8','R','U','N',
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[]  = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
__attribute__((unused))
static const uint8_t CMD_ADV_OFF[] = { 0x01, 0x0a, 0x20, 0x01, 0x00 };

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

static uint32_t now_halfslot(void)
{
    wr(O_BASETIME, rd(O_BASETIME) | SAMP);
    for (unsigned s = 0; (rd(O_BASETIME) & SAMP) && s < 100000u; s++) { }
    return rd(O_BASETIME) & HS_MASK;
}

/* E35 helper: write our entry into slot `e`, templated from `src` (the vendor's
 * previous entry), with our own T. copy_word0 selects variant (e): word0's
 * status/byte1 come from src verbatim instead of our usual status 0x0a. */
static void e35_write_entry(volatile uint8_t *e, const uint8_t *src, uint32_t T, bool copy_word0)
{
    for (unsigned k = 6; k < ET_STRIDE; k++) { e[k] = src[k]; }
    e[4] = (uint8_t)((T >> 16) & 0xff);
    e[5] = (uint8_t)((src[5] & 0xf0u) | ((T >> 24) & 0x0fu));
    uint32_t b0 = copy_word0 ? src[0] : 0x0au;
    *(volatile uint32_t *)e = b0 | ((uint32_t)src[1] << 8) | ((T & 0xffu) << 16) | (((T >> 8) & 0xffu) << 24);
    __sync_synchronize();
}

static void print_entry(const char *what, const uint8_t *e)
{
    printf("  %-18s", what);
    for (unsigned k = 0; k < ET_STRIDE; k++) { printf(" %02x", e[k]); }
    printf("\n");
}

/* ------------------------------------------------------------------ *
 * The oracle. Sample +0x2cc alone and report every state it passed through.
 * ------------------------------------------------------------------ */
static double    us_per;

static void calibrate(void)
{
    int64_t t0 = esp_timer_get_time();
    volatile uint32_t sink = 0;
    for (uint32_t s = 0; s < 1000000u; s++) { sink ^= rd(O_2CC); }
    int64_t t1 = esp_timer_get_time();
    (void)sink;
    us_per = (double)(t1 - t0) / 1000000.0;
    /* Calibrated on a tighter loop body than the one it times, so absolute
     * figures are a systematic under-estimate (~14% against the known
     * advertising interval). Relative structure is unaffected. */
    ESP_LOGI(TAG, "  sample period %.4f us", us_per);
}

/* ------------------------------------------------------------------ *
 * E18 recorder: the slot's four words, +0x104, +0x2cc, all in one loop.
 * ------------------------------------------------------------------ */
#define ENROW 512
struct erow { uint32_t idx, w0, w1, w2, w3, ld, cc, pg, nx, ir, err; };
static struct erow erow[ENROW];
static unsigned  nerow;
static double    e18_us;   /* period of THIS loop, timed around the run itself */

static void e18_record(volatile uint32_t *w, uint32_t budget)
{
    struct erow c = { 0, w[0], w[1], w[2], w[3], rd(O_EVTLOAD), rd(O_2CC), rd(O_EVTPROG), rd(O_EVTNEXT), rd(O_INTRAW), rd(0x060u) };
    nerow = 0;
    erow[nerow++] = c;
    int64_t t0 = esp_timer_get_time();
    for (uint32_t s = 1; s < budget && nerow < ENROW; s++) {
        struct erow n = { s, w[0], w[1], w[2], w[3], rd(O_EVTLOAD), rd(O_2CC), rd(O_EVTPROG), rd(O_EVTNEXT), rd(O_INTRAW), rd(0x060u) };
        if (n.w0 != c.w0 || n.w1 != c.w1 || n.w2 != c.w2 || n.w3 != c.w3 ||
            n.ld != c.ld || n.cc != c.cc || n.pg != c.pg || n.nx != c.nx || n.ir != c.ir || n.err != c.err) {
            erow[nerow++] = n;
            c = n;
        }
    }
    e18_us = (double)(esp_timer_get_time() - t0) / (double)budget;
}

/* E32: watch registers only -- no SRAM data traffic while the scheduler fetches. */
struct rrow { uint32_t idx, cc, err, raw, d8; };
static struct rrow rrow[ENROW];
static unsigned  nrrow;
static double    r_us;
static void reg_record(uint32_t budget)
{
    struct rrow c = { 0, rd(O_2CC), rd(0x060u), rd(O_INTRAW), rd(O_2D8) };
    nrrow = 0; rrow[nrrow++] = c;
    int64_t t0 = esp_timer_get_time();
    for (uint32_t s = 1; s < budget && nrrow < ENROW; s++) {
        struct rrow n = { s, rd(O_2CC), rd(0x060u), rd(O_INTRAW), rd(O_2D8) };
        if (n.cc != c.cc || n.err != c.err || n.raw != c.raw || n.d8 != c.d8) { rrow[nrrow++] = n; c = n; }
    }
    r_us = (double)(esp_timer_get_time() - t0) / (double)budget;
}
static void reg_dump(void)
{
    ESP_LOGI(TAG, "  register-only trajectory: %u rows (period %.3f us/sample)", nrrow, r_us);
    printf("       t_us      d_us  +0x2cc    ERRTYPE   INTRAW    +0x2d8\n");
    for (unsigned i = 0; i < nrrow; i++) {
        uint32_t gap = i ? (rrow[i].idx - rrow[i-1].idx) : 0;
        printf("  %9.1f %9.1f  %08" PRIx32 "  %08" PRIx32 "  %08" PRIx32 "  %08" PRIx32 "\n",
               rrow[i].idx * r_us, gap * r_us, rrow[i].cc, rrow[i].err, rrow[i].raw, rrow[i].d8);
    }
    if (nrrow >= ENROW) { ESP_LOGW(TAG, "  ring FULL"); }
}

static void e18_dump(unsigned slot)
{
    ESP_LOGI(TAG, "  slot %u trajectory: %u rows (period %.3f us/sample, timed on this loop)", slot, nerow, e18_us);
    printf("       t_us      d_us  st  entry (16 bytes)                                  +0x104    +0x2cc    +0x100    +0x0ec    INTRAW    ERRTYPE\n");
    for (unsigned i = 0; i < nerow; i++) {
        uint32_t gap = i ? (erow[i].idx - erow[i-1].idx) : 0;
        const uint8_t *b = (const uint8_t *)&erow[i].w0;
        const struct erow *p = i ? &erow[i-1] : NULL;
        bool ent = !p || p->w0 != erow[i].w0 || p->w1 != erow[i].w1 ||
                   p->w2 != erow[i].w2 || p->w3 != erow[i].w3;
        printf("  %9.1f %9.1f  %02x ", erow[i].idx * e18_us, gap * e18_us, b[0]);
        for (unsigned k = 0; k < 16; k++) { printf(" %02x", b[k]); }
        printf("  %08" PRIx32 "  %08" PRIx32 "  %08" PRIx32 "  %08" PRIx32 "  %08" PRIx32 "  %08" PRIx32 "%s%s%s%s%s\n",
               erow[i].ld, erow[i].cc, erow[i].pg, erow[i].nx, erow[i].ir, erow[i].err,
               ent ? "  <- ENTRY" : "",
               (p && p->ld != erow[i].ld) ? "  <- +0x104" : "",
               (p && p->pg != erow[i].pg) ? "  <- +0x100" : "",
               (p && p->nx != erow[i].nx) ? "  <- +0x0ec" : "",
               (p && p->err != erow[i].err) ? "  <- +0x060" : "");
    }
    if (nerow >= ENROW) { ESP_LOGW(TAG, "  ring FULL -- trajectory truncated"); }
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E18: the status byte of a PENDING entry, as the vendor writes it ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    ESP_LOGI(TAG, "--- 1: let the vendor build a working machine ---");
    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"E18RUN\"");
    vTaskDelay(pdMS_TO_TICKS(500));
    /* E38: +0x02c while the vendor is live and advertising, before anything
     * quiets the machine. */
    uint32_t e38_02c_live = rd(O_02C);
    calibrate();

    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }

    for (unsigned rep = 0; rep < 3u; rep++) {
        ESP_LOGI(TAG, "--- 2.%u: find the current slot, poll the NEXT one ---", rep);
        uint32_t now = now_halfslot();
        /* MEASURED (run 1): a single scan for a PENDING entry found none --
         * pending exists for ~1-3 half-slots out of every ~320. So take the
         * entry nearest to now in either direction: pending if there is one,
         * else the most recently completed. The ring slot after it is the one
         * the vendor writes next. */
        unsigned cur = 0xffu; uint32_t curdist = 0; bool pend = false;
        for (unsigned k = 0; k < 16u; k++) {
            const uint8_t *p = et + k * ET_STRIDE;
            if (p[0] == 0x18u) { continue; }               /* never used */
            uint32_t t = p[2] | (p[3]<<8) | (p[4]<<16) | ((p[5] & 0x0fu)<<24);
            uint32_t ahead  = (t - now) & HS_MASK;
            uint32_t behind = (now - t) & HS_MASK;
            uint32_t dist = ahead < behind ? ahead : behind;
            if (cur == 0xffu || dist < curdist) { cur = k; curdist = dist; pend = ahead < behind; }
        }
        if (cur == 0xffu) { ESP_LOGE(TAG, "  table empty; boot void"); return; }
        unsigned slot = (cur + 1u) & 0x0fu;
        ESP_LOGI(TAG, "  now %" PRIu32 "  nearest slot %u (%s by %" PRIu32 " half-slots, status %02x)  polling slot %u",
                 now, cur, pend ? "pending" : "done", curdist, et[cur * ET_STRIDE], slot);
        print_entry("slot before", et + slot * ET_STRIDE);

        /* ~1.5 M samples at ~0.5 us each spans two 100 ms intervals: the vendor
         * programs `slot` after the current event, and the core runs it ~100 ms
         * later. No UART traffic during the loop. */
        e18_record((volatile uint32_t *)(et + slot * ET_STRIDE), 1500000u);
        e18_dump(slot);
        print_entry("slot after", et + slot * ET_STRIDE);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
#ifndef E20
#define E20 0
#endif
#ifndef E22
#define E22 0
#endif
#ifndef E37
#define E37 0
#endif
#if E37
    /* --- E37 (pivot): is START fine on the vendor's own entry?
     *
     * Do NOT mask interrupts. Let the vendor program the next ring slot as it
     * normally does; the instant its status byte becomes 0x0a (just
     * programmed, not yet started), immediately write +0x100 <- slot|START
     * ourselves for that SAME slot -- a second START on an entry the vendor
     * has already armed. Read +0x060/INTRAW/+0x2cc right after, then watch
     * registers only (no SRAM traffic) for ~5 ms to see whether the event
     * still runs or the error appears.
     *
     * Outcomes: no error and the sequencer enters a burst state (0x01xx) ->
     * START is fine on a validly-fetched entry; the fault in our own attempts
     * is in OUR entry or its addressing (E35). Same error 0x00400010 -> a
     * second START on an already-armed scheduler faults by itself; the
     * vendor's own START was the arming step and our failure is upstream of
     * the write (E36).
     */
    ESP_LOGI(TAG, "--- E37 -- START our own write on the vendor's own entry, unmasked ---");
    {
        unsigned slot = (rd(O_EVTPROG) + 1u) & 0x0fu;
        volatile uint8_t *st = et + slot * ET_STRIDE;
        /* Skip a slot that is already pending/running from a previous look. */
        while (st[0] == 0x0au || st[0] == 0x12u) {
            vTaskDelay(pdMS_TO_TICKS(30));
            slot = (rd(O_EVTPROG) + 1u) & 0x0fu;
            st = et + slot * ET_STRIDE;
        }
        ESP_LOGI(TAG, "  watching slot %u (status %02x) for the vendor's 0x0a", slot, st[0]);
        bool hit = false;
        int64_t tstart = esp_timer_get_time();
        while (esp_timer_get_time() - tstart < 500000) {   /* 500 ms ceiling: >100ms adv interval */
            if (st[0] == 0x0au) { hit = true; break; }
        }
        if (!hit) {
            ESP_LOGE(TAG, "  vendor never programmed slot %u; E37 void", slot);
        } else {
            wr(O_EVTPROG, slot | 0x80000000u);
    err_immediate = rd(0x060u);
    (void)now_halfslot(); (void)rd(0x020u);
    err_tail[0] = rd(0x060u);
    wr(O_INTCNTL, base_cntl);
    err_tail[1] = rd(0x060u);
    wr(0x38cu, 0x800u);
    err_tail[2] = rd(0x060u);
    (void)rd(O_2D8);
    err_tail[3] = rd(0x060u);
    for (volatile int d = 0; d < 400; d++) { }
    err_tail[4] = rd(0x060u); cc_tail = rd(O_2CC);
    /* E47: nothing else. Every leftover probe (the +0x2d8 writes of E30,
     * the same-value +0x0ec rewrite of E29, the read-all of E25) ran here and
     * polluted the window: they are what raised 0x00400010 AFTER a START the
     * vendor's order had left clean. */
    reg_record(10000u);        /* ~5 ms, registers only */
            reg_dump();
            bool ran = false;
            for (unsigned i = 0; i < nrrow; i++) { if (BURST(rrow[i].cc)) { ran = true; } }
            ESP_LOGI(TAG, "  outcome: %s", ran ? "sequencer entered a burst state -- EVENT RAN" : "no burst state seen");
        }
    }
    ESP_LOGI(TAG, "=== done ===");
    return;
#endif
#ifndef E41_VARIANT
#define E41_VARIANT 0   /* 0=off, 1=at fire, 2=at bytes 6..15, 3=at 0x0a (control) */
#endif
#if E41_VARIANT
    /* --- E41: time-position of the arming action, unmasked.
     *
     * The vendor's timer fires (+0x0ec, INTRAW b11) ~1-5 us before it writes
     * anything into the next entry, and only writes the status byte 0x0a
     * after the rest of the entry (bytes 6..15) is already in place (E18).
     * E37 showed that racing our own START in against the vendor's freshly-
     * written 0x0a is ACCEPTED. This experiment slides the race earlier:
     * variant 1 fires our START the instant the timer interrupt is seen
     * (before the vendor ISR has touched the entry at all); variant 2 fires
     * it the instant the entry body (bytes 6..15) changes but before the
     * status byte is 0x0a; variant 3 (control) replicates E37 exactly.
     * Whichever of these is first to be ACCEPTED (+0x060 stays 0, sequencer
     * enters 0x01xx) brackets the arming action.
     */
    ESP_LOGI(TAG, "--- E41 variant %d -- START timed against the vendor's own programming ---", E41_VARIANT);
    /* Our own task runs at default priority, well below the BT controller's
     * internal tasks -- a first pass showed the polling loop below getting
     * starved for 100s of ms at a time (caught status already 0x1a, a whole
     * cycle stale, right after a claimed INTRAW edge). Raise our priority so
     * only real ISRs (including the vendor's own) can preempt us. */
    vTaskPrioritySet(NULL, configMAX_PRIORITIES - 1);
    {
        bool ok = false;
        for (unsigned attempt = 0; attempt < 6u && !ok; attempt++) {
            unsigned slot = (rd(O_EVTPROG) + 1u) & 0x0fu;
            volatile uint8_t *st = et + slot * ET_STRIDE;
            uint8_t base[ET_STRIDE];
            for (unsigned k = 0; k < ET_STRIDE; k++) { base[k] = st[k]; }
            /* Skip a slot that is already pending/running from a previous look. */
            while (st[0] == 0x0au || st[0] == 0x12u) {
                vTaskDelay(pdMS_TO_TICKS(30));
                slot = (rd(O_EVTPROG) + 1u) & 0x0fu;
                st = et + slot * ET_STRIDE;
                for (unsigned k = 0; k < ET_STRIDE; k++) { base[k] = st[k]; }
            }
            ESP_LOGI(TAG, "  attempt %u: watching slot %u (status %02x)", attempt, slot, st[0]);
            int64_t t_fire_us;

#if E41_VARIANT == 1
            /* (i) at fire: the earliest software-observable sign that
             * anything is about to happen -- INTRAW bit 11. This is a race
             * against the vendor's own ISR on a single core: a first pass
             * (without recomputing `slot` -- that bug is fixed here) still
             * caught nothing but stale, already-complete entries, so this is
             * reported as a race we may simply always lose; the readings
             * below say so either way, honestly. Fixed 500 ms window. */
            uint32_t prev_raw = rd(O_INTRAW);
            bool fired = false;
            int64_t tfire0 = esp_timer_get_time();
            while (esp_timer_get_time() - tfire0 < 500000) {
                uint32_t cur_raw = rd(O_INTRAW);
                if ((cur_raw & INT_B11) && !(prev_raw & INT_B11)) { fired = true; break; }
                prev_raw = cur_raw;
            }
            if (!fired) {
                ESP_LOGE(TAG, "  attempt %u: +0x0ec fire not seen within 500 ms; retrying", attempt);
                continue;
            }
            t_fire_us = esp_timer_get_time();
            /* Write START with NOTHING in between detection and the write --
             * a first pass here (and in variants 2/3) read three registers
             * before writing and consistently faulted even in the (iii)
             * control, where E37 (write immediately, no pre-read) got
             * ACCEPTED. That extra latency is enough to lose the race. */
            wr(O_EVTPROG, slot | 0x80000000u);
    err_immediate = rd(0x060u);
    (void)now_halfslot(); (void)rd(0x020u);
    err_tail[0] = rd(0x060u);
    wr(O_INTCNTL, base_cntl);
    err_tail[1] = rd(0x060u);
    wr(0x38cu, 0x800u);
    err_tail[2] = rd(0x060u);
    (void)rd(O_2D8);
    err_tail[3] = rd(0x060u);
    for (volatile int d = 0; d < 400; d++) { }
    err_tail[4] = rd(0x060u); cc_tail = rd(O_2CC);
            uint32_t err_post = rd(0x060u), raw_post = rd(O_INTRAW), cc_post = rd(O_2CC);
            uint8_t stat_post = st[0];
            bool body_already = false;
            for (unsigned k = 6; k < ET_STRIDE; k++) { if (st[k] != base[k]) { body_already = true; break; } }
            printf("  variant 1 (at fire): slot %u  fire_us %" PRId64 "  body already changed: %s\n",
                   slot, t_fire_us, body_already ? "yes" : "no");
            printf("    post-write: ERRTYPE %08" PRIx32 "  INTRAW %08" PRIx32 "  +0x2cc %08" PRIx32 "  status %02x\n",
                   err_post, raw_post, cc_post, stat_post);
#elif E41_VARIANT == 2
            /* (ii) at bytes 6..15: pure SRAM polling of the slot itself (no
             * INTRAW race) -- catch the entry body changing from the
             * pre-attempt baseline while byte0 is still not 0x0a. */
            bool body_hit = false;
            int64_t tbody0 = esp_timer_get_time();
            while (esp_timer_get_time() - tbody0 < 500000) {   /* 500 ms: >100 ms adv interval */
                bool changed = false;
                for (unsigned k = 6; k < ET_STRIDE; k++) { if (st[k] != base[k]) { changed = true; break; } }
                if (changed && st[0] != 0x0au) { body_hit = true; break; }
                if (st[0] == 0x0au) { break; }   /* status already written; too late for this attempt */
            }
            if (!body_hit) {
                ESP_LOGE(TAG, "  attempt %u: entry body (bytes 6..15) change not caught before status write; retrying", attempt);
                continue;
            }
            t_fire_us = esp_timer_get_time();
            wr(O_EVTPROG, slot | 0x80000000u);
    err_immediate = rd(0x060u);
    (void)now_halfslot(); (void)rd(0x020u);
    err_tail[0] = rd(0x060u);
    wr(O_INTCNTL, base_cntl);
    err_tail[1] = rd(0x060u);
    wr(0x38cu, 0x800u);
    err_tail[2] = rd(0x060u);
    (void)rd(O_2D8);
    err_tail[3] = rd(0x060u);
    for (volatile int d = 0; d < 400; d++) { }
    err_tail[4] = rd(0x060u); cc_tail = rd(O_2CC);
            uint32_t err_post = rd(0x060u), raw_post = rd(O_INTRAW), cc_post = rd(O_2CC);
            uint8_t stat_post = st[0];
            printf("  variant 2 (at bytes 6..15): slot %u  t_us %" PRId64 "\n", slot, t_fire_us);
            printf("    post-write: ERRTYPE %08" PRIx32 "  INTRAW %08" PRIx32 "  +0x2cc %08" PRIx32 "  status %02x\n",
                   err_post, raw_post, cc_post, stat_post);
#else
            /* (iii) at 0x0a: the E37 positive control, replicated exactly --
             * pure SRAM polling of the fixed slot's status byte, no INTRAW. */
            bool hit = false;
            int64_t t0a0 = esp_timer_get_time();
            while (esp_timer_get_time() - t0a0 < 500000) {   /* 500 ms: >100 ms adv interval */
                if (st[0] == 0x0au) { hit = true; break; }
            }
            if (!hit) {
                ESP_LOGE(TAG, "  attempt %u: status 0x0a not seen within 500 ms; retrying", attempt);
                continue;
            }
            t_fire_us = esp_timer_get_time();
            wr(O_EVTPROG, slot | 0x80000000u);
    err_immediate = rd(0x060u);
    (void)now_halfslot(); (void)rd(0x020u);
    err_tail[0] = rd(0x060u);
    wr(O_INTCNTL, base_cntl);
    err_tail[1] = rd(0x060u);
    wr(0x38cu, 0x800u);
    err_tail[2] = rd(0x060u);
    (void)rd(O_2D8);
    err_tail[3] = rd(0x060u);
    for (volatile int d = 0; d < 400; d++) { }
    err_tail[4] = rd(0x060u); cc_tail = rd(O_2CC);
            uint32_t err_post = rd(0x060u), raw_post = rd(O_INTRAW), cc_post = rd(O_2CC);
            uint8_t stat_post = st[0];
            printf("  variant 3 (at 0x0a, control): slot %u  t_us %" PRId64 "\n", slot, t_fire_us);
            printf("    post-write: ERRTYPE %08" PRIx32 "  INTRAW %08" PRIx32 "  +0x2cc %08" PRIx32 "  status %02x\n",
                   err_post, raw_post, cc_post, stat_post);
#endif
            reg_record(10000u);        /* ~5 ms, registers only */
            reg_dump();
            bool ran = false;
            for (unsigned i = 0; i < nrrow; i++) { if (BURST(rrow[i].cc)) { ran = true; } }
            ESP_LOGI(TAG, "  outcome: %s, %s",
                     err_post == 0 ? "ACCEPTED (+0x060 stayed 0)" : "FAULTED (+0x060 nonzero)",
                     ran ? "sequencer entered a burst state -- EVENT RAN" : "no burst state seen");
            ok = true;
        }
        if (!ok) { ESP_LOGE(TAG, "  all attempts failed; E41 variant %d void", E41_VARIANT); }
    }
    ESP_LOGI(TAG, "=== done ===");
    return;
#endif
#if E22
    /* --- 5: E22. Every register in 0x000..0x3ff has been diffed across the
     * programming instant (E20): only INTCNTL b11, +0x100, and the table
     * change, and none of those moves the sequencer index (E21). What is
     * left that the vendor can write is EXCHANGE MEMORY outside the table.
     * Snapshot all mapped EM windows each iteration; when the next slot's
     * status flips to 0x0a, diff live EM against the last snapshot at once
     * (well inside the ~725 us before the event starts), then again after
     * the event. */
    ESP_LOGI(TAG, "--- 5: E22 -- exchange-memory diff across the programming instant ---");
    {
        struct win { uint32_t em; uint32_t *ram; };
        static struct win win[EM_N]; unsigned nwin = 0;
        for (unsigned i = 0; i < EM_N; i++) {
            uint32_t reg = rd(ent_off(i));
            if (!reg) { continue; }
            win[nwin].em  = (reg >> 18) << 2;
            win[nwin].ram = (uint32_t *)(uintptr_t)(((reg & EM_RAMMASK) << 2) | EM_RAMBASE);
            nwin++;
        }
        ESP_LOGI(TAG, "  %u EM windows of 1 KB", nwin);
        static uint32_t before[EM_N][256];
        struct dif { uint32_t em, was, now; };
        static struct dif dif[512]; unsigned ndif = 0;
        unsigned ps = (rd(O_EVTPROG) + 1u) & 0x0fu;
        volatile uint8_t *st = et + ps * ET_STRIDE;
        while (st[0] == 0x0au || st[0] == 0x12u) { vTaskDelay(pdMS_TO_TICKS(30)); ps = (rd(O_EVTPROG) + 1u) & 0x0fu; st = et + ps * ET_STRIDE; }
        bool hit = false;
        int64_t t0 = esp_timer_get_time();
        while (esp_timer_get_time() - t0 < 2000000) {
            for (unsigned w = 0; w < nwin; w++) { memcpy(before[w], win[w].ram, 1024); }
            if (st[0] == 0x0au) { hit = true; break; }
        }
        if (!hit) { ESP_LOGW(TAG, "  no programming seen"); }
        else {
            int64_t t1 = esp_timer_get_time();
            for (unsigned w = 0; w < nwin && ndif < 512; w++) {
                for (unsigned k = 0; k < 256 && ndif < 512; k++) {
                    uint32_t v = win[w].ram[k];
                    if (v != before[w][k]) { dif[ndif++] = (struct dif){ win[w].em + k * 4u, before[w][k], v }; }
                }
            }
            int64_t t2 = esp_timer_get_time();
            uint32_t cc = rd(O_2CC);
            printf("  slot %u programmed; diff took %lld us (snapshot age <= one pass); +0x2cc %08" PRIx32 "; %u words differ\n",
                   ps, (long long)(t2 - t1), cc, ndif);
            for (unsigned i = 0; i < ndif; i++) {
                printf("    EM 0x%04" PRIx32 "  %08" PRIx32 " -> %08" PRIx32 "\n", dif[i].em, dif[i].was, dif[i].now);
            }
            if (ndif >= 512) { ESP_LOGW(TAG, "  diff list FULL"); }
        }
    }
    ESP_LOGI(TAG, "=== done ===");
    return;
#endif
#if E20
    /* --- 4: E20. WHICH register write moves the sequencer's index?
     *
     * MEASURED (stage 3, E19): +0x100 <- slot does NOT move +0x2cc's idle index
     * to (slot<<2)|3, but in the vendor's sequence the index moved in the same
     * 0.5 us sample as +0x100 and the first entry bytes. So the vendor writes
     * something else in that microsecond. Snapshot a block of 32 registers
     * every iteration; when the next slot's status byte flips to 0x0a, keep the
     * two snapshots before and take snapshots after. Print every register that
     * differs. Eight reps cover 0x000..0x3ff. */
    ESP_LOGI(TAG, "--- 4: E20 -- register diff across the vendor's programming instant ---");
    static const struct { uint32_t a, b; } RANGE[] = {
        { 0x60000000u, 0x60050000u }, { 0x600c0000u, 0x600d0000u },
    };
    for (unsigned r = 0; r < sizeof RANGE / sizeof RANGE[0]; r++)
    for (uint32_t base = RANGE[r].a; base < RANGE[r].b; base += 0x400u) {
        if (base == 0x60043000u) { continue; }       /* USB Serial/JTAG: our own console */
        static uint32_t snap[6][256];
        unsigned ps = (rd(O_EVTPROG) + 1u) & 0x0fu;
        volatile uint8_t *st = et + ps * ET_STRIDE;
        if (st[0] == 0x0au || st[0] == 0x12u) { vTaskDelay(pdMS_TO_TICKS(30)); base -= 0x400u; continue; }
        unsigned cur = 0;
        bool hit = false;
        for (uint32_t it = 0; it < 400000u; it++) {          /* ~2 s ceiling */
            for (unsigned k = 0; k < 256u; k++) { snap[cur][k] = (*(volatile uint32_t *)(base + k * 4u)); }
            if (st[0] == 0x0au) { hit = true; break; }
            cur = (cur + 1u) % 3u;
        }
        if (!hit) { ESP_LOGW(TAG, "  block %04" PRIx32 ": no programming seen", base); continue; }
        for (unsigned k = 0; k < 256u; k++) { snap[3][k] = (*(volatile uint32_t *)(base + k * 4u)); }
        for (volatile int d = 0; d < 400; d++) { }
        for (unsigned k = 0; k < 256u; k++) { snap[4][k] = (*(volatile uint32_t *)(base + k * 4u)); }
        for (volatile int d = 0; d < 40000; d++) { }
        for (unsigned k = 0; k < 256u; k++) { snap[5][k] = (*(volatile uint32_t *)(base + k * 4u)); }
        unsigned b2 = (cur + 1u) % 3u, b1 = (cur + 2u) % 3u;   /* two before, one before */
        if (base == 0x60000000u) { printf("    reg          -2 iter   -1 iter   at 0x0a   +~1us     +~100us   +~ms\n"); }
        for (unsigned k = 0; k < 256u; k++) {
            uint32_t v[6] = { snap[b2][k], snap[b1][k], snap[cur][k], snap[3][k], snap[4][k], snap[5][k] };
            bool diff = false;
            for (unsigned j = 1; j < 6; j++) { if (v[j] != v[0]) { diff = true; } }
            if (!diff) { continue; }
            printf("    %08" PRIx32, base + k * 4u);
            for (unsigned j = 0; j < 6; j++) { printf("  %08" PRIx32, v[j]); }
            printf("\n");
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
#endif
    /* --- 3: E19. Do exactly what the vendor was just seen doing, in its
     * order, with its lead, with its own T, while the vendor is blocked.
     *
     * MEASURED (stages 2.x): at the end of each event the vendor leaves
     * +0x0ec = T_next - 3. When the base time reaches it, within ~1 us the
     * vendor writes +0x100 <- slot (the sequencer's idle index jumps to
     * (slot<<2)|3 in the same sample), then bytes 6..15 of the entry, then
     * word 0 = status 0x0a + T last. The core starts at T, ~2.3 half-slots
     * later, and rewrites the status to 0x12. */
    ESP_LOGI(TAG, "--- 3: E19 -- replicate the vendor's programming sequence ourselves ---");
    uint32_t nx = 0, due = 0;
    for (unsigned tries = 0; tries < 60u; tries++) {
        nx  = rd(O_EVTNEXT) & HS_MASK;
        due = (nx - now_halfslot()) & HS_MASK;
        if (due > 120u && due < 400u) { break; }
        vTaskDelay(pdMS_TO_TICKS(7));
    }
    if (!(due > 120u && due < 400u)) { ESP_LOGE(TAG, "  never found +0x0ec in a usable window; stage 3 void"); return; }
    unsigned prev_slot = rd(O_EVTPROG) & 0x0fu;
    unsigned slot = (prev_slot + 1u) & 0x0fu;
    /* E35 (a)/(b): START targets a different slot than the one we would program.
     * do_write_entry stays false for those two -- nothing else is touched. */
    bool do_write_entry = true;
    unsigned start_slot = slot;
#if E35_VARIANT == 1   /* (a): vendor's previous slot, as-is */
    start_slot = prev_slot;
    do_write_entry = false;
#elif E35_VARIANT == 2 /* (b): an untouched slot, status 0x18 */
    do_write_entry = false;
    {
        bool found = false;
        for (unsigned k = 0; k < 16u; k++) {
            if ((et + k * ET_STRIDE)[0] == 0x18u) { start_slot = k; found = true; break; }
        }
        if (!found) { ESP_LOGE(TAG, "  E35(b): no slot with status 0x18 found; variant void"); return; }
    }
#endif
    volatile uint8_t *e = et + slot * ET_STRIDE;
    const uint8_t *src = et + prev_slot * ET_STRIDE;
    uint32_t T = (nx + 3u) & HS_MASK;
#if E35_VARIANT == 3   /* (c): our entry, T in the past */
    T = (nx - 10u) & HS_MASK;
#endif
    uint8_t before[ET_STRIDE]; memcpy(before, (const void *)e, ET_STRIDE);
    ESP_LOGI(TAG, "  E35_VARIANT=%d  +0x0ec %" PRIu32 " due in %" PRIu32 " half-slots; +0x100 nibble %u -> we take slot %u (START targets %u), T = %" PRIu32,
             E35_VARIANT, nx, due, prev_slot, slot, start_slot, T);
    print_entry("template (prev)", src);
    print_entry("slot before", (const uint8_t *)e);
    print_entry("start_slot before", (const uint8_t *)(et + start_slot * ET_STRIDE));
    if (do_write_entry && (e[0] == 0x0au || e[0] == 0x12u)) { ESP_LOGE(TAG, "  slot already in use; stage 3 void"); return; }

    /* E28: leave INTCNTL exactly as the vendor has it (0x966). The CPU-level
     * mask is what keeps the vendor's ISR out; INTCNTL = 0x800 (E16..E27) put
     * the machine in a state the vendor's never is in at this moment
     * (+0x2d8 read 0x2000003e against the vendor's 0x0000001e). */
    uint32_t saved_int = rd(O_INTCNTL);
    uint32_t d8_pre = rd(O_2D8);
    uint32_t err_pre_mask = rd(0x060u);   /* E33: +0x060 before the CPU mask */
    unsigned int lvl = portSET_INTERRUPT_MASK_FROM_ISR();
    /* wait for the target the vendor set to pass */
    /* Watch the sequencer and INTRAW across the timer expiry, tight. */
    uint32_t t_now = 0, cc_pre = rd(O_2CC), ir = 0; uint32_t spins = 0;
    for (;;) {
        ir = rd(O_INTRAW);
        if (ir & INT_B11) { break; }
        spins++;
        if (spins > 200000000u) { break; }
    }
    uint32_t cc_at_fire = rd(O_2CC);
    uint32_t err_at_fire = rd(0x060u);    /* E33: +0x060 at the timer fire */
    /* E24: no detour. Everything the vendor does, within microseconds of the
     * timer firing, in its order. (Runs 6/7 spent 1 ms here first, so T was
     * already in the past when the entry went in.) */
    uint32_t cc_20us = 0, cc_1ms = 0, d8_1ms = 0;
    /* E27: the vendor's sequence in the ORDER the whole-chip diff (E26) fixed:
     * the sequencer index and +0x2d8.15 move BEFORE INTCNTL b11 clears and
     * before +0x100 is written. The only write-only register in the core is
     * INTACK, and an ISR acks first. So: INTSTAT read, INTACK b11, entry,
     * INTCNTL b11 clear, +0x100 <- slot. */
    volatile uint32_t intstat = rd(0x010u);
    wr(O_INTACK, rd(O_INTRAW));   /* E43: ack everything pending, not just b11 */
    uint32_t cc_after_ack = rd(O_2CC); uint32_t d8_after_ack = rd(O_2D8);
    /* E45: THE ORDER, from the simulator's complete access log of the vendor blob --
     * every read and write of the core window, in order (PYRITE_BLE_ACCESS).
     * The vendor's path, identical for every event:
     *   R 0x208 x7, R 0x214 x11 ; R/W 0x32C x4 ; R 0x208 x9, R 0x204 x21 ;
     *   R 0x01C capture, R 0x020 ; W 0x100 = START|slot  <-- START FIRST ;
     *   R 0x01C capture, R 0x020 ; R/W 0x00C = 0x640166  <-- INTCNTL AFTER ;
     *   W 0x38C = 0x800 ; R 0x2D8.
     * E16..E44 all cleared INTCNTL bit 11 BEFORE the START, because a value
     * diff shows a bit changing and cannot show WHEN. The vendor clears it
     * after. Nothing else in the path differs. */
    uint32_t err_immediate = 0; uint32_t err_tail[5] = {0,0,0,0,0}; uint32_t cc_tail = 0;
    uint32_t base_cntl = saved_int & ~INT_B11;
    uint32_t v32c = rd(0x32cu);
    wr(0x32cu, v32c); wr(0x32cu, v32c); wr(0x32cu, v32c); wr(0x32cu, v32c);
    uint32_t cc_after_38c = 0, d8_after_38c = 0;
    uint32_t raw_after_sw = 0, ctl_after_sw = 0, cc_after_sw = 0, d8_after_sw = 0, ctl0 = 0;
    uint32_t raw_after_swisr = 0, cc_after_swisr = 0, d8_after_swisr = 0;
    uint32_t cc_after_32c = rd(O_2CC), d8_after_32c = rd(O_2D8);
    uint32_t err_after_ack = rd(0x060u);  /* E33: +0x060 after INTACK */
#ifndef E39
#define E39 0
#endif
#if E39
    /* E39: same-value rewrite of all 56 EM mapping entries. If the vendor's
     * ISR does something invisible to a register/EM diff before writing the
     * entry, a same-value rewrite of the mapping table would still perform
     * whatever internal action a real write triggers (e.g. re-latching into
     * a shadow/cache), without changing any readable value. */
    for (unsigned i = 0; i < EM_N; i++) { uint32_t v = rd(ent_off(i)); wr(ent_off(i), v); }
#endif
#ifndef E40
#define E40 0
#endif
#ifndef E40_LO
#define E40_LO 0x000u
#endif
#ifndef E40_HI
#define E40_HI 0x400u
#endif
#if E40
    /* E40: same-value rewrite of every core register in [E40_LO, E40_HI),
     * excluding: INTACK (0x018, write-only), +0x100 (0x100, the START
     * command), +0x2d8 (0x2d8, mixed status/config, never blind-write --
     * E30/E38), BASETIME (0x01c, bit 31 is a sample handshake), INTSTAT
     * (0x010), INTRAW (0x014), ERRORTYPESTAT (0x060), and the 56 EM mapping
     * entries (covered separately by E39). Range is bisected across boots
     * via E40_LO/E40_HI build defines. */
    for (uint32_t o = E40_LO; o < E40_HI; o += 4u) {
        if (o == 0x010u || o == 0x014u || o == 0x018u || o == 0x01cu ||
            o == 0x060u || o == 0x100u || o == 0x2d8u) { continue; }
        bool is_map = false;
        for (unsigned i = 0; i < EM_N; i++) { if (ent_off(i) == o) { is_map = true; break; } }
        if (is_map) { continue; }
        uint32_t v = rd(o); wr(o, v);
    }
#endif
    /* E29: a same-value rewrite is invisible to a diff. Re-arm the timer target
     * with the value it already holds and see whether +0x2d8.29/.5 clear. */
    wr(O_EVTNEXT, nx);
    uint32_t cc_after_nx = rd(O_2CC); uint32_t d8_after_nx = rd(O_2D8);
    uint32_t cc_w1 = 0, d8_w1 = 0, cc_w2 = 0, d8_w2 = 0;
#if E35_VARIANT != 1 && E35_VARIANT != 2 && E35_VARIANT != 4
    /* default / (c) / (e): write the entry before START. */
    if (do_write_entry) { e35_write_entry(e, src, T, E35_VARIANT == 5); }
#endif
    uint32_t cc_after_entry = rd(O_2CC);
    uint32_t err_after_entry = rd(0x060u);  /* E33: +0x060 after the entry write */
#ifndef E36
#define E36 0
#endif
#if E36
    /* E36: is it the CPU state? The only remaining difference between us and
     * the vendor's ISR is that we hold the CPU interrupt mask through the
     * fetch. Kill INTCNTL entirely (vendor cannot program, cannot assert),
     * release the CPU mask, THEN write START. */
    wr(O_INTCNTL, 0u);
    uint32_t cc_after_cntl = rd(O_2CC); uint32_t d8_after_cntl = rd(O_2D8);
    uint32_t err_after_cntl = rd(0x060u);   /* E33/E36: +0x060 after INTCNTL = 0 */
    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);
#else
    uint32_t cc_after_cntl = rd(O_2CC); uint32_t d8_after_cntl = rd(O_2D8);
    uint32_t err_after_cntl = rd(0x060u);   /* E33: +0x060 after the INTCNTL write */
#endif
    /* E31: the start bit. A self-clearing command bit reads back 0 exactly
     * like an unimplemented one; the mask sweep could not tell them apart.
     * E14 candidate 1 is the only write that ever drew a response (FSMERR 3),
     * fired with the wrong T. Fire it with the vendor's T at the vendor's moment. */
    wr(O_EVTPROG, start_slot | 0x80000000u);
#if E35_VARIANT == 4
    /* (d): our entry written immediately AFTER START. */
    if (do_write_entry) { e35_write_entry(e, src, T, false); }
#endif
    uint32_t cc_after_idx = rd(O_2CC); uint32_t d8_after_idx = rd(O_2D8); uint32_t pg_after_idx = rd(O_EVTPROG);
    uint32_t err_after_idx = rd(0x060u), raw_after_idx = rd(O_INTRAW);
    for (volatile int d = 0; d < 400; d++) { }
    uint32_t cc_20 = rd(O_2CC), err_20 = rd(0x060u), raw_20 = rd(O_INTRAW), d8_20 = rd(O_2D8);
    (void)intstat;
    /* E25: a read with a side effect? Read every register of the core once. */
    { volatile uint32_t sink = 0; for (uint32_t o = 0; o < 0x400u; o += 4u) { if (o != O_BASETIME) { sink ^= rd(o); } } (void)sink; }
    uint32_t cc_after_reads = rd(O_2CC);
    t_now = now_halfslot();
    cc_1ms = rd(O_2CC); d8_1ms = rd(O_2D8);
    uint32_t err_1ms = rd(0x060u), raw_1ms = rd(O_INTRAW);   /* E35: ~2ms readout */
    reg_record(40000u);        /* ~20 ms, registers only */
    uint8_t after[ET_STRIDE]; memcpy(after, (const void *)e, ET_STRIDE);
    bool ran = false;
    for (unsigned i = 0; i < nrrow; i++) { if (BURST(rrow[i].cc)) { ran = true; } }
    if (!ran) { memcpy((void *)e, before, ET_STRIDE); __sync_synchronize(); }
    uint32_t err_end = rd(0x060u), raw_end = rd(O_INTRAW), cc_end = rd(O_2CC), d8_end = rd(O_2D8);
    wr(O_INTACK, 0xffffffffu); wr(O_INTCNTL, saved_int);
#if !E36
    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);
#else
    (void)lvl;
#endif
    vTaskDelay(pdMS_TO_TICKS(300));   /* console drops the first lines after a long masked window */

    printf("  E33 +0x060: pre-mask %08" PRIx32 "  at-fire %08" PRIx32 "  after-ack %08" PRIx32
           "  after-entry %08" PRIx32 "  after-cntl %08" PRIx32 "  after-START %08" PRIx32 "\n",
           err_pre_mask, err_at_fire, err_after_ack, err_after_entry, err_after_cntl, err_after_idx);
    printf("  INTRAW b11 fired (INTRAW %08" PRIx32 "); base time then %" PRIu32 " (target %" PRIu32 ")\n", ir, t_now, nx);
    printf("  +0x2cc before wait %08" PRIx32 "  at fire %08" PRIx32 "  +20us %08" PRIx32 "  +1ms %08" PRIx32 " (+0x2d8 %08" PRIx32 ")\n",
           cc_pre, cc_at_fire, cc_20us, cc_1ms, d8_1ms);
    printf("  E45: START before INTCNTL (simulator order). ERR right after START: %08" PRIx32 "\n", err_immediate);
    printf("  E46 tail: after capture+0x020 %08" PRIx32 "  after INTCNTL %08" PRIx32 "  after +0x38c %08" PRIx32 "  after rd 0x2d8 %08" PRIx32 "  +20us %08" PRIx32 " (+0x2cc %08" PRIx32 ")\n",
           err_tail[0], err_tail[1], err_tail[2], err_tail[3], err_tail[4], cc_tail);
    printf("  E44: RWBLECNTL %08" PRIx32 " -> after |bit27 reads %08" PRIx32 "; INTRAW %08" PRIx32 " +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 "\n", ctl0, ctl_after_sw, raw_after_sw, cc_after_sw, d8_after_sw);
    printf("  E44: after swint-ISR replica: INTRAW %08" PRIx32 " +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 "\n", raw_after_swisr, cc_after_swisr, d8_after_swisr);
    printf("  E42: +0x32c read %08" PRIx32 "; after +0x38c<-800: +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 "; after +0x32c x4: +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 "\n", v32c, cc_after_38c, d8_after_38c, cc_after_32c, d8_after_32c);
    printf("  +0x2cc after INTACK b11: %08" PRIx32 "  after entry: %08" PRIx32
           "  after INTCNTL b11 clear: %08" PRIx32 "  after +0x100<-%u: %08" PRIx32 "\n",
           cc_after_ack, cc_after_entry, cc_after_cntl, start_slot, cc_after_idx);
    printf("  +0x2cc after reading all of 0x000..0x3ff: %08" PRIx32 "\n", cc_after_reads);
    printf("  INTCNTL kept %08" PRIx32 "; +0x2d8 before mask %08" PRIx32 "  after ack %08" PRIx32 "  after cntl %08" PRIx32 "\n",
           saved_int, d8_pre, d8_after_ack, d8_after_cntl);
    printf("  after +0x0ec<-%" PRIu32 " (same value): +0x2cc %08" PRIx32 "  +0x2d8 %08" PRIx32 "\n", nx, cc_after_nx, d8_after_nx);
    printf("  after +0x2d8<-20000020: +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 "   after +0x2d8<-00008000: +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 "\n",
           cc_w1, d8_w1, cc_w2, d8_w2);
    printf("  after +0x100<-%u|80000000: +0x2cc %08" PRIx32 "  +0x2d8 %08" PRIx32 "  +0x100 reads %08" PRIx32 "\n", start_slot, cc_after_idx, d8_after_idx, pg_after_idx);
    printf("     ERRORTYPESTAT %08" PRIx32 " INTRAW %08" PRIx32 " | +20us: +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 " ERR %08" PRIx32 " INTRAW %08" PRIx32 "\n",
           err_after_idx, raw_after_idx, cc_20, d8_20, err_20, raw_20);
    printf("  E35 ~2ms: +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 " ERR %08" PRIx32 " INTRAW %08" PRIx32 "\n", cc_1ms, d8_1ms, err_1ms, raw_1ms);
    printf("     end of window: +0x2cc %08" PRIx32 " +0x2d8 %08" PRIx32 " ERR %08" PRIx32 " INTRAW %08" PRIx32 "\n", cc_end, d8_end, err_end, raw_end);
    printf("  E35 TABLE ROW: variant=%d slot=%u status_before=%02x T_rel=%s ERR_after_START=%08" PRIx32
           " INTRAW_after_START=%08" PRIx32 " +0x2cc_after_START=%08" PRIx32 " ran=%s\n",
           E35_VARIANT, start_slot, before[0],
           (E35_VARIANT == 1 || E35_VARIANT == 3) ? "past" : "future/now",
           err_after_idx, raw_after_idx, cc_after_idx, ran ? "yes" : "no");
    print_entry("we wrote", after);
    reg_dump();
    ESP_LOGI(TAG, "  status after window: %02x -- %s", after[0],
             ran ? "THE CORE RAN OUR ENTRY" : "not run (slot restored)");
    vTaskDelay(pdMS_TO_TICKS(300));

    /* --- E38: writable masks of +0x2d8 and +0x02c, and what +0x02c decodes
     * to. The vendor stack is dead after stage 3 (quiet machine) -- safe to
     * hammer both registers with an all-ones/all-zeros sweep and restore. */
    ESP_LOGI(TAG, "--- E38: writability masks of +0x2d8 and +0x02c ---");
    {
        uint32_t save_d8 = rd(O_2D8);
        wr(O_2D8, 0xffffffffu); uint32_t ones_d8 = rd(O_2D8);
        wr(O_2D8, 0x00000000u); uint32_t zeros_d8 = rd(O_2D8);
        wr(O_2D8, save_d8);     uint32_t back_d8  = rd(O_2D8);

        uint32_t save_2c = rd(O_02C);
        wr(O_02C, 0xffffffffu); uint32_t ones_2c = rd(O_02C);
        wr(O_02C, 0x00000000u); uint32_t zeros_2c = rd(O_02C);
        wr(O_02C, save_2c);     uint32_t back_2c  = rd(O_02C);

        printf("  +0x2d8: save %08" PRIx32 " ones %08" PRIx32 " zeros %08" PRIx32
               " back %08" PRIx32 " mask %08" PRIx32 " restored=%s\n",
               save_d8, ones_d8, zeros_d8, back_d8, ones_d8 ^ zeros_d8,
               (back_d8 == save_d8) ? "yes" : "NO");
        printf("  +0x02c: save %08" PRIx32 " ones %08" PRIx32 " zeros %08" PRIx32
               " back %08" PRIx32 " mask %08" PRIx32 " restored=%s\n",
               save_2c, ones_2c, zeros_2c, back_2c, ones_2c ^ zeros_2c,
               (back_2c == save_2c) ? "yes" : "NO");
        printf("  +0x02c while vendor was still advertising (live, before quiet): %08" PRIx32 "\n", e38_02c_live);

        uint32_t etptr_raw   = (save_2c >> 16) & 0xffffu;
        uint32_t rxdescptr   = save_2c & 0x7fffu;
        uint8_t *p_raw  = em_ptr(etptr_raw);
        uint8_t *p_shl2 = em_ptr(etptr_raw << 2);
        uint8_t *table0 = em_ptr(0x0000);
        printf("  +0x02c decode (quiet value %08" PRIx32 "): ETPTR(bits31:16)=0x%04" PRIx32
               " CURRENTRXDESCPTR(bits14:0)=0x%04" PRIx32 "\n", save_2c, etptr_raw, rxdescptr);
        printf("  em_ptr(ETPTR raw)=%p  em_ptr(ETPTR<<2)=%p  em_ptr(0x0000)=%p\n",
               (void *)p_raw, (void *)p_shl2, (void *)table0);
        printf("  ETPTR resolves to the table stage-3 writes: raw=%s  <<2=%s\n",
               (p_raw  && table0 && p_raw  == table0) ? "MATCH" : "no",
               (p_shl2 && table0 && p_shl2 == table0) ? "MATCH" : "no");
    }

    ESP_LOGI(TAG, "=== done ===");
}
