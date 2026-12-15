/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E51: bisecting from the only positive (E37) toward the negative (E50).
 *
 * WHY. Exactly one configuration has ever had a START accepted with an event
 * running: E37 -- interrupts NOT masked, polling the vendor's own next ring
 * slot's status byte at ~0.5 us, writing +0x100 <- slot|0x80000000 the
 * instant it reads 0x0a (the vendor's own entry, just armed, before the
 * vendor's own START). E50 -- CPU masked at the timer fire, our own entry
 * written, START in the vendor's order -- is the negative: ERRORTYPESTAT
 * reaches 0x00400010 microseconds later, every variant, no event.
 *
 * Four things differ between E37 and E50: CPU mask state, whose entry is
 * started, the trigger point (status byte vs. timer fire), and timing
 * (immediate vs. after the vendor's own tail). E51_VARIANT walks the
 * positive toward the negative one change at a time:
 *
 *   1 - E37 reproduction (the control). No CPU mask. Poll the vendor's next
 *       slot's status byte; on 0x0a, START that same slot immediately.
 *   2 - mask right before the START. Identical to 1, but take the CPU
 *       interrupt mask the instant 0x0a is seen, before the START.
 *   3 - our entry, vendor's moment. Identical to 1 (unmasked), but instead
 *       of starting the vendor's slot, write our OWN entry into a spare slot
 *       (cur+8)&0xf and START that slot instead, at the same instant.
 *   4 - late START. Identical to 1, but busy-wait ~200 us after detecting
 *       0x0a before the START.
 *   5 - earlier trigger. Identical to 1, but trigger on ANY byte of the
 *       vendor's entry changing, rather than the status byte specifically.
 *
 * CRITICAL INSTRUMENT NOTE (E41 learned this the hard way): even three
 * register reads between detecting the trigger and the START made the E37
 * positive fail. The START is written IMMEDIATELY on detection in every
 * variant; every diagnostic reading happens AFTER the write, into `static`
 * globals, printed later.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument, like
 * experiments/e18/fw/e37/experiments/e48/experiments/e49/experiments/e50). Nothing here may be reused in
 * components/blecore.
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

static const char *TAG = "e51";

#define CORE       0x60031000u
#define O_INTCNTL  0x00Cu
#define O_INTRAW   0x014u
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
#define O_EVTNEXT  0x0ECu
#define O_EVTPROG  0x100u
#define O_2CC      0x2CCu
#define O_2D8      0x2D8u

#define SAMP       0x80000000u
#define HS_MASK    0x07ffffffu
#define INT_B11    0x00000800u   /* INTCNTL bit 11: the scheduler's own enable */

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

#ifndef E51_VARIANT
#define E51_VARIANT 1
#endif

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
    0x08, 0x09, 'E','5','1','R','U','N',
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

static uint32_t now_halfslot(void)
{
    wr(O_BASETIME, rd(O_BASETIME) | SAMP);
    for (unsigned s = 0; (rd(O_BASETIME) & SAMP) && s < 100000u; s++) { }
    return rd(O_BASETIME) & HS_MASK;
}

static void print_entry(const char *what, const uint8_t *e)
{
    printf("  %-18s", what);
    for (unsigned k = 0; k < ET_STRIDE; k++) { printf(" %02x", e[k]); }
    printf("\n");
}

/* E32: watch registers only -- no SRAM data traffic while the scheduler fetches. */
#define ENROW 512
struct rrow { uint32_t idx, cc, err, raw, d8; };
static struct rrow rrow[ENROW];
static unsigned  nrrow;
static double    r_us;
static void reg_record(uint32_t budget)
{
    struct rrow c = { 0, rd(0x2CCu), rd(0x060u), rd(O_INTRAW), rd(O_2D8) };
    nrrow = 0; rrow[nrrow++] = c;
    int64_t t0 = esp_timer_get_time();
    for (uint32_t s = 1; s < budget && nrrow < ENROW; s++) {
        struct rrow n = { s, rd(0x2CCu), rd(0x060u), rd(O_INTRAW), rd(O_2D8) };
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

/* Readings we must survive a crash to print: captured into statics, not
 * stack locals, as each is taken (E49's fix 2). */
static unsigned s_slot, s_our_slot;
static uint8_t  s_before[ET_STRIDE], s_after[ET_STRIDE];
static uint32_t s_err0, s_err20, s_cc0, s_raw0;
static bool     s_ran, s_status_changed, s_reproduced, s_no_signal, s_void;

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E51: bisecting E37 toward E50 (variant %d) ===", E51_VARIANT);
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
    ESP_LOGI(TAG, "    advertising as \"E51RUN\"");
    vTaskDelay(pdMS_TO_TICKS(1500));   /* let the scheduler cycle a few times before we poll it */

    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }

    /* cur = the vendor's own last-programmed index; watch_slot = the next one
     * it will program (E37/experiments/e18). our_slot (variant 3 only) is a spare
     * half a ring away (E49's fix 1), computed here so the trigger path
     * touches nothing extra. */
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
    s_slot = watch_slot;
    ESP_LOGI(TAG, "  watching slot %u (status %02x) for the vendor's 0x0a", watch_slot, st[0]);

    unsigned our_slot = 0;
    volatile uint8_t *oe = NULL;
    const uint8_t *osrc = NULL;
    uint32_t oT = 0;
#if E51_VARIANT == 3
    {
        static const int offs[3] = { 8, 7, 9 };
        bool found = false;
        for (unsigned i = 0; i < 3; i++) {
            unsigned cand = (cur + (unsigned)offs[i]) & 0x0fu;
            volatile uint8_t *ce = et + cand * ET_STRIDE;
            if (ce[0] != 0x0au && ce[0] != 0x12u) { our_slot = cand; oe = ce; found = true; break; }
        }
        if (!found) {
            printf("VOID\n");
            ESP_LOGE(TAG, "  variant 3: no spare slot (+8/+7/+9 all busy); VOID");
            return;
        }
        s_our_slot = our_slot;
        osrc = (const uint8_t *)(et + cur * ET_STRIDE);   /* completed entry to copy */
        uint32_t nx = rd(O_EVTNEXT) & HS_MASK;
        oT = (nx + 3u) & HS_MASK;
        ESP_LOGI(TAG, "  variant 3: spare slot %u ready, template from slot %u, T=%" PRIu32, our_slot, cur, oT);
    }
#endif

    /* variant 5: snapshot the target slot's 16 bytes to trigger on ANY byte
     * changing, not just the status byte. */
    uint8_t snap5[ET_STRIDE];
#if E51_VARIANT == 5
    memcpy(snap5, (const void *)st, ET_STRIDE);
#endif
    memcpy(s_before, (const void *)st, ET_STRIDE);

    /* --- the trigger poll -- no register reads, no printf, nothing between
     * detection and the write (E41's lesson). 500 ms ceiling: > the 100 ms
     * advertising interval. --- */
    unsigned int lvl = 0;
    bool hit = false;
    int64_t tstart = esp_timer_get_time();
#if E51_VARIANT == 5
    while (esp_timer_get_time() - tstart < 500000) {
        bool changed = false;
        for (unsigned k = 0; k < ET_STRIDE; k++) { if (st[k] != snap5[k]) { changed = true; break; } }
        if (changed) { hit = true; break; }
    }
#else
    while (esp_timer_get_time() - tstart < 500000) {
        if (st[0] == 0x0au) { hit = true; break; }
    }
#endif

    if (!hit) {
#if E51_VARIANT == 5
        s_no_signal = true;
        ESP_LOGW(TAG, "  variant 5: no byte of slot %u changed within 500 ms -- no signal (not a fault)", watch_slot);
#else
        s_void = true;
        ESP_LOGE(TAG, "  vendor never programmed slot %u within 500 ms; E51 void", watch_slot);
#endif
        ESP_LOGI(TAG, "=== done ===");
        return;
    }

    /* --- the write itself: IMMEDIATE on detection. --- */
#if E51_VARIANT == 2
    lvl = portSET_INTERRUPT_MASK_FROM_ISR();
    wr(O_EVTPROG, watch_slot | 0x80000000u);
#elif E51_VARIANT == 3
    for (unsigned k = 0; k < ET_STRIDE; k++) { oe[k] = osrc[k]; }
    oe[2] = (uint8_t)(oT & 0xffu);
    oe[3] = (uint8_t)((oT >> 8) & 0xffu);
    oe[4] = (uint8_t)((oT >> 16) & 0xffu);
    oe[5] = (uint8_t)((osrc[5] & 0xf0u) | ((oT >> 24) & 0x0fu));
    oe[0] = 0x0au;
    *(volatile uint32_t *)oe = 0x0au | ((uint32_t)osrc[1] << 8) | ((oT & 0xffu) << 16) | (((oT >> 8) & 0xffu) << 24);
    wr(O_EVTPROG, our_slot | 0x80000000u);
#elif E51_VARIANT == 4
    {
        int64_t t0 = esp_timer_get_time();
        while (esp_timer_get_time() - t0 < 200) { }
        wr(O_EVTPROG, watch_slot | 0x80000000u);
    }
#else /* 1, 5 */
    wr(O_EVTPROG, watch_slot | 0x80000000u);
#endif

    /* --- everything from here on is diagnostics: statics first, print later. --- */
    s_err0 = rd(0x060u);
    s_cc0  = rd(O_2CC);
    s_raw0 = rd(O_INTRAW);
    /* E45 lesson: err[0] can outrun the hardware. Read it again ~20 us later. */
    {
        int64_t t0 = esp_timer_get_time();
        while (esp_timer_get_time() - t0 < 20) { }
    }
    s_err20 = rd(0x060u);

    reg_record(10000u);    /* ~5 ms, registers only */
    s_ran = false;
    for (unsigned i = 0; i < nrrow; i++) { if (BURST(rrow[i].cc)) { s_ran = true; } }

#if E51_VARIANT == 2
    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);
#endif
    vTaskDelay(pdMS_TO_TICKS(300));   /* console drops output right after any masked window */

    memcpy(s_after, (const void *)st, ET_STRIDE);
    s_status_changed = (s_after[0] != s_before[0]);
    s_reproduced = (s_err0 == 0u);   /* E37 signature: ACCEPTED (+0x060 stayed 0 right after START) */

    /* --- report -- from statics, so a fault after this point could not have
     * lost them. --- */
    printf("  E51: variant %d  watch_slot %u", E51_VARIANT, s_slot);
#if E51_VARIANT == 3
    printf("  our_slot %u", s_our_slot);
#endif
    printf("\n");
    print_entry("entry before", s_before);
    print_entry("entry after",  s_after);
    printf("  ERRORTYPESTAT: right after START %08" PRIx32 "  +20us %08" PRIx32 "\n", s_err0, s_err20);
    printf("  +0x2cc right after START %08" PRIx32 "  INTRAW right after START %08" PRIx32 "\n", s_cc0, s_raw0);
    reg_dump();
    ESP_LOGI(TAG, "  verdict: ACCEPTED (err==0 right after START): %s; burst state entered: %s; status byte changed: %s",
             s_reproduced ? "YES" : "no", s_ran ? "YES" : "no", s_status_changed ? "YES" : "no");
#if E51_VARIANT == 1
    if (!s_reproduced || !s_ran) {
        ESP_LOGW(TAG, "  CONTROL DID NOT REPRODUCE E37 -- this boot is VOID for bisection purposes");
    }
#endif
    ESP_LOGI(TAG, "=== done ===");
}
