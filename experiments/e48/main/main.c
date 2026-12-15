/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E48: a clean instrument. Does a START in the vendor's own order run the event?
 *
 * WHY. E45 (experiments/e18, PYRITE_BLE_ACCESS trace of the vendor blob) found the
 * vendor writes +0x100 <- slot|0x80000000 (START) BEFORE clearing INTCNTL
 * bit 11, the opposite order every earlier probe used. In that order,
 * ERRORTYPESTAT reads 0x00000000 right after START -- clean, where every
 * earlier attempt read 0x00400010 (EVT_SCHDL_EMACC_ERROR) within 50 ns.
 * But experiments/e18's stage 3 carries ~12 historical probes around that START
 * (E25's read-all, E29's same-value +0x0ec rewrite, E30's +0x2d8 writes,
 * E42/E44 remnants, the E35 variant switch) that still run in the same
 * window and can themselves raise 0x00400010 later. So "did the event
 * actually run" was unanswered.
 *
 * WHAT. A fresh firmware that does ONLY the vendor's sequence: find the
 * next due slot, mask the CPU, wait for the timer fire, ack it, write one
 * entry, then the vendor's exact tail (START, then INTCNTL clear, then
 * +0x38c, then a +0x2d8 read), then watch registers only. Nothing else
 * touches the core between the timer fire and the watch window.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument, like
 * experiments/e18). Nothing here may be reused in components/blecore.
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

static const char *TAG = "e48";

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

/* (b): twice the vendor's lead. (c): skip the INTACK write. One boot each. */
#ifndef T_LEAD
#define T_LEAD 3u
#endif
#ifndef SKIP_ACK
#define SKIP_ACK 0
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
    0x08, 0x09, 'E','4','8','R','U','N',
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

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E48: a clean instrument -- does the vendor's own START order run the event? ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");
    ESP_LOGI(TAG, "  T_LEAD=%u SKIP_ACK=%d", T_LEAD, SKIP_ACK);

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    ESP_LOGI(TAG, "--- 1: let the vendor build a working machine ---");
    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"E48RUN\"");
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
    unsigned slot = (prev_slot + 1u) & 0x0fu;
    uint32_t T = (nx + T_LEAD) & HS_MASK;
    volatile uint8_t *e = et + slot * ET_STRIDE;
    const uint8_t *src = et + prev_slot * ET_STRIDE;

    if (e[0] == 0x0au || e[0] == 0x12u) {
        printf("VOID\n");
        ESP_LOGE(TAG, "  target slot %u already status %02x; VOID", slot, e[0]);
        return;
    }

    ESP_LOGI(TAG, "  +0x0ec %" PRIu32 " due in %" PRIu32 " half-slots; prev_slot %u -> slot %u, T = %" PRIu32,
             nx, due, prev_slot, slot, T);
    print_entry("template (prev)", src);
    uint8_t before[ET_STRIDE]; memcpy(before, (const void *)e, ET_STRIDE);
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
#if !SKIP_ACK
    wr(O_INTACK, INT_B11);
#endif

    /* 6: write the entry -- copy prev_slot's 16 bytes, set bytes 2..5 to T
     * (byte5 keeps its high nibble), set byte0 = 0x0a, then write word0 last. */
    for (unsigned k = 0; k < ET_STRIDE; k++) { e[k] = src[k]; }
    e[2] = (uint8_t)(T & 0xffu);
    e[3] = (uint8_t)((T >> 8) & 0xffu);
    e[4] = (uint8_t)((T >> 16) & 0xffu);
    e[5] = (uint8_t)((src[5] & 0xf0u) | ((T >> 24) & 0x0fu));
    e[0] = 0x0au;
    *(volatile uint32_t *)e = 0x0au | ((uint32_t)src[1] << 8) | ((T & 0xffu) << 16) | (((T >> 8) & 0xffu) << 24);
    __sync_synchronize();

    /* 7: the vendor's tail, in its own order (E45). */
    uint32_t err[2] = {0, 0};
    wr(O_EVTPROG, slot | 0x80000000u);
    err[0] = rd(0x060u);
    (void)now_halfslot(); (void)rd(0x020u);
    wr(O_INTCNTL, saved_int & ~INT_B11);
    wr(0x38cu, 0x800u);
    (void)rd(O_2D8);
    err[1] = rd(0x060u);

    /* 8: watch registers only -- no other bus traffic. */
    reg_record(40000u);   /* ~20 ms */

    /* 9: snapshot, restore if nothing ran, unmask, delay before printing. */
    uint8_t after[ET_STRIDE]; memcpy(after, (const void *)e, ET_STRIDE);
    bool ran = false;
    for (unsigned i = 0; i < nrrow; i++) { if (BURST(rrow[i].cc)) { ran = true; } }
    if (!ran) { memcpy((void *)e, before, ET_STRIDE); __sync_synchronize(); }
    wr(O_INTCNTL, saved_int);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);
    vTaskDelay(pdMS_TO_TICKS(300));   /* console drops output right after unmasking */

    /* 10: report. */
    printf("  E48: slot %u prev_slot %u T %" PRIu32 " due %" PRIu32 "\n", slot, prev_slot, T, due);
    print_entry("entry before", before);
    print_entry("entry after",  after);
    printf("  ERRORTYPESTAT: right after START %08" PRIx32 "  after tail %08" PRIx32 "\n", err[0], err[1]);
    reg_dump();
    bool status_changed = (after[0] != before[0]);
    ESP_LOGI(TAG, "  verdict: sequencer entered a burst state: %s; status byte changed from 0x0a: %s",
             ran ? "YES" : "no", status_changed ? "YES" : "no");
    ESP_LOGI(TAG, "=== done ===");
}
