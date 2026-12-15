/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E50: same recipe as E49 (a clean START in the vendor's order, at a slot the
 * vendor does not want), but the tail between START and the register-only
 * watch is now bisected instead of run as one block.
 *
 * WHY. E49 showed ERRORTYPESTAT reads 0x00000000 right after START but has
 * already become 0x00400010 by the end of the vendor's own tail --
 * `(void)now_halfslot(); (void)rd(0x020u);` then `INTCNTL &= ~INT_B11;` then
 * `wr(0x38cu, 0x800u);` then `rd(O_2D8);` -- all still inside the masked
 * window. E49 varied slot, entry status, and whether an entry was written;
 * none of that mattered. It never varied the tail itself.
 *
 * WHAT CHANGES from E49: everything up to and including the START is byte
 * for byte identical (same slot choice prev_slot+8/+7/+9, same T = +0x0ec+3,
 * same entry write, same statics-then-print discipline, same restore-before-
 * unmask tail from experiments/e18 stage 3). `E50_VARIANT` selects what runs between
 * START and the watch:
 *
 *   1 - nothing.        START, straight into reg_record. No capture read, no
 *                        INTCNTL write, no +0x38c, no +0x2d8 read.
 *   2 - capture only.    START, then (void)now_halfslot(); (void)rd(0x020u);
 *   3 - INTCNTL only.    START, then wr(O_INTCNTL, saved_int & ~INT_B11);
 *   4 - +0x38c only.     START, then wr(0x38cu, 0x800u);
 *   5 - +0x2d8 only.     START, then (void)rd(O_2D8);
 *   11 - variant 1b.     Same as 1, but reg_record samples ONLY +0x2cc and
 *                        +0x060 (drops +0x014 and +0x2d8), to test whether
 *                        the watcher's own reads are what raise the error.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument, like
 * experiments/e18/experiments/e48/experiments/e49). Nothing here may be reused in components/blecore.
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

static const char *TAG = "e50";

#define CORE       0x60031000u
#define O_INTCNTL  0x00Cu
#define O_INTRAW   0x014u
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
#define O_EVTNEXT  0x0ECu
#define O_EVTPROG  0x100u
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

#ifndef T_LEAD
#define T_LEAD 3u
#endif

#ifndef ENTRY_STATUS
#define ENTRY_STATUS 0x0au
#endif
#ifndef WRITE_ENTRY
#define WRITE_ENTRY 1
#endif

#ifndef E50_VARIANT
#define E50_VARIANT 1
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
    0x08, 0x09, 'E','5','0','R','U','N',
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

/* Variant 11 (1b): reg_record that samples ONLY +0x2cc and +0x060, dropping
 * +0x014 (INTRAW) and +0x2d8, to test whether the watcher's own reads of
 * those two registers are what raise the error in variant 1. */
struct rrow_min { uint32_t idx, cc, err; };
static struct rrow_min rrow_min[ENROW];
static unsigned nrrow_min;
static double   r_us_min;
static void reg_record_minimal(uint32_t budget)
{
    struct rrow_min c = { 0, rd(0x2CCu), rd(0x060u) };
    nrrow_min = 0; rrow_min[nrrow_min++] = c;
    int64_t t0 = esp_timer_get_time();
    for (uint32_t s = 1; s < budget && nrrow_min < ENROW; s++) {
        struct rrow_min n = { s, rd(0x2CCu), rd(0x060u) };
        if (n.cc != c.cc || n.err != c.err) { rrow_min[nrrow_min++] = n; c = n; }
    }
    r_us_min = (double)(esp_timer_get_time() - t0) / (double)budget;
}
static void reg_dump_minimal(void)
{
    ESP_LOGI(TAG, "  register-only (minimal) trajectory: %u rows (period %.3f us/sample)", nrrow_min, r_us_min);
    printf("       t_us      d_us  +0x2cc    ERRTYPE\n");
    for (unsigned i = 0; i < nrrow_min; i++) {
        uint32_t gap = i ? (rrow_min[i].idx - rrow_min[i-1].idx) : 0;
        printf("  %9.1f %9.1f  %08" PRIx32 "  %08" PRIx32 "\n",
               rrow_min[i].idx * r_us_min, gap * r_us_min, rrow_min[i].cc, rrow_min[i].err);
    }
    if (nrrow_min >= ENROW) { ESP_LOGW(TAG, "  ring FULL"); }
}

/* Readings we must survive a crash to print: captured into statics, not
 * stack locals, as each is taken (E49's fix 2). */
static unsigned s_prev_slot, s_slot;
static uint32_t s_T, s_due, s_nx;
static uint8_t  s_before[ET_STRIDE], s_after[ET_STRIDE];
static uint32_t s_err_start, s_err_step, s_err_end;
static bool     s_ran, s_status_changed;

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E50: bisecting the tail after START (variant %d) ===", E50_VARIANT);
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");
    ESP_LOGI(TAG, "  T_LEAD=%u ENTRY_STATUS=0x%02x WRITE_ENTRY=%d", T_LEAD, ENTRY_STATUS, WRITE_ENTRY);

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    ESP_LOGI(TAG, "--- 1: let the vendor build a working machine ---");
    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"E50RUN\"");
    vTaskDelay(pdMS_TO_TICKS(1500));   /* let the scheduler cycle a few times before we poll it */

    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }

    /* 2: wait for +0x0ec to be due in a usable window. */
    uint32_t nx = 0, due = 0;
    for (unsigned tries = 0; tries < 300u; tries++) {
        nx  = rd(O_EVTNEXT) & HS_MASK;
        due = (nx - now_halfslot()) & HS_MASK;
        if (due > 120u && due < 400u) { break; }
        vTaskDelay(pdMS_TO_TICKS(7));
    }
    if (!(due > 120u && due < 400u)) { ESP_LOGE(TAG, "  never found +0x0ec in a usable window; VOID"); return; }

    unsigned prev_slot = rd(O_EVTPROG) & 0x0fu;

    /* half a ring away from the slot the vendor wants next (E49 fix 1),
     * verified by status scan. Try +8, then +7, +9, else VOID. */
    static const int offs[3] = { 8, 7, 9 };
    unsigned slot = 0;
    volatile uint8_t *e = NULL;
    bool found = false;
    for (unsigned i = 0; i < 3; i++) {
        unsigned cand = (prev_slot + (unsigned)offs[i]) & 0x0fu;
        volatile uint8_t *ce = et + cand * ET_STRIDE;
        if (ce[0] != 0x0au && ce[0] != 0x12u) { slot = cand; e = ce; found = true; break; }
    }
    if (!found) {
        printf("VOID\n");
        ESP_LOGE(TAG, "  all candidate slots (+8/+7/+9) busy (0x0a/0x12); VOID");
        return;
    }

    uint32_t T = (nx + T_LEAD) & HS_MASK;
    const uint8_t *src = et + prev_slot * ET_STRIDE;

    s_prev_slot = prev_slot; s_slot = slot; s_T = T; s_due = due; s_nx = nx;

    ESP_LOGI(TAG, "  +0x0ec %" PRIu32 " due in %" PRIu32 " half-slots; prev_slot %u -> slot %u, T = %" PRIu32,
             nx, due, prev_slot, slot, T);
    print_entry("template (prev)", src);
    uint8_t before[ET_STRIDE]; memcpy(before, (const void *)e, ET_STRIDE);
    memcpy(s_before, before, ET_STRIDE);
    print_entry("slot before", before);

    /* 3: save INTCNTL, take the CPU mask. Do NOT write INTCNTL yet. */
    uint32_t saved_int = rd(O_INTCNTL);
    unsigned int lvl = portSET_INTERRUPT_MASK_FROM_ISR();

    /* 4: spin on the timer fire. */
    uint32_t spins = 0;
    for (;;) {
        if (rd(O_INTRAW) & INT_B11) { break; }
        spins++;
        if (spins > 200000000u) { break; }
    }

    /* 5: ack. */
    wr(O_INTACK, INT_B11);

    /* 6: write the entry -- copy prev_slot's 16 bytes, set bytes 2..5 to T
     * (byte5 keeps its high nibble), set byte0 = ENTRY_STATUS, then write
     * word0 last. */
#if WRITE_ENTRY
    for (unsigned k = 0; k < ET_STRIDE; k++) { e[k] = src[k]; }
    e[2] = (uint8_t)(T & 0xffu);
    e[3] = (uint8_t)((T >> 8) & 0xffu);
    e[4] = (uint8_t)((T >> 16) & 0xffu);
    e[5] = (uint8_t)((src[5] & 0xf0u) | ((T >> 24) & 0x0fu));
    e[0] = ENTRY_STATUS;
    *(volatile uint32_t *)e = ENTRY_STATUS | ((uint32_t)src[1] << 8) | ((T & 0xffu) << 16) | (((T >> 8) & 0xffu) << 24);
    __sync_synchronize();
#endif

    /* 7: START, then ONLY the E50_VARIANT step (if any), then the watch. */
    wr(O_EVTPROG, slot | 0x80000000u);
    s_err_start = rd(0x060u);

#if E50_VARIANT == 1 || E50_VARIANT == 11
    /* nothing -- straight into the watch. */
    s_err_step = s_err_start;
#elif E50_VARIANT == 2
    (void)now_halfslot(); (void)rd(0x020u);
    s_err_step = rd(0x060u);
#elif E50_VARIANT == 3
    wr(O_INTCNTL, saved_int & ~INT_B11);
    s_err_step = rd(0x060u);
#elif E50_VARIANT == 4
    wr(0x38cu, 0x800u);
    s_err_step = rd(0x060u);
#elif E50_VARIANT == 5
    (void)rd(O_2D8);
    s_err_step = rd(0x060u);
#else
#error "unknown E50_VARIANT"
#endif

    /* 8: watch registers only -- no other bus traffic. */
#if E50_VARIANT == 11
    reg_record_minimal(40000u);
    s_ran = false;
    for (unsigned i = 0; i < nrrow_min; i++) { if (BURST(rrow_min[i].cc)) { s_ran = true; } }
#else
    reg_record(40000u);
    s_ran = false;
    for (unsigned i = 0; i < nrrow; i++) { if (BURST(rrow[i].cc)) { s_ran = true; } }
#endif
    s_err_end = rd(0x060u);

    /* 9 (E49 fix 2): snapshot, restore original bytes if nothing ran, restore
     * INTCNTL, ack everything, THEN unmask -- experiments/e18 stage 3's exact tail. */
    uint8_t after[ET_STRIDE]; memcpy(after, (const void *)e, ET_STRIDE);
    if (!s_ran) { memcpy((void *)e, before, ET_STRIDE); __sync_synchronize(); }
    wr(O_INTACK, 0xffffffffu);
    wr(O_INTCNTL, saved_int);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);
    vTaskDelay(pdMS_TO_TICKS(300));   /* console drops output right after unmasking */

    memcpy(s_after, after, ET_STRIDE);
    s_status_changed = (after[0] != before[0]);

    /* 10: report -- from the static globals, not the locals above, so a
     * fault between step 9 and here could not have lost them. */
    printf("  E50: variant %d  prev_slot %u -> slot %u  T %" PRIu32 " due %" PRIu32 "\n",
           E50_VARIANT, s_prev_slot, s_slot, s_T, s_due);
    print_entry("entry before", s_before);
    print_entry("entry after",  s_after);
    printf("  ERRORTYPESTAT: after START %08" PRIx32 "  after step %08" PRIx32 "  after watch %08" PRIx32 "\n",
           s_err_start, s_err_step, s_err_end);
#if E50_VARIANT == 11
    reg_dump_minimal();
#else
    reg_dump();
#endif
    ESP_LOGI(TAG, "  verdict: sequencer entered a burst state: %s; status byte changed from 0x%02x: %s",
             s_ran ? "YES" : "no", s_before[0], s_status_changed ? "YES" : "no");
    ESP_LOGI(TAG, "=== done ===");
}
