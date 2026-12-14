/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E55/E56: the vendor blob's enable-time and per-parameter footprint,
 * recorded under emulation (the simulator, PYRITE_BLE_ACCESS + PYRITE_ET_WATCH over
 * the whole exchange memory + PYRITE_UART_TS).
 *
 * This firmware does nothing but drive the vendor controller through HCI
 * with ONE parameter varied per build, and print a phase marker before each
 * step so the access log can be cut at HCI-command boundaries:
 *
 *   E55_VARIANT 0  baseline: public address, "E55RUN", 100 ms, ch 37/38/39, ADV_IND
 *   E55_VARIANT 1  + LE Set Random Address c0:11:22:33:44:55, own addr type random
 *   E55_VARIANT 2  adv data "E55XYZ" (same length, different bytes)
 *   E55_VARIANT 3  adv data 3 bytes shorter
 *   E55_VARIANT 4  interval 200 ms
 *   E55_VARIANT 5  channel map 37 only
 *   E55_VARIANT 6  ADV_NONCONN_IND
 *
 * A diff of variant n's ordered log against variant 0's names the EM bytes
 * / registers that carry that parameter. Nothing here interprets anything.
 *
 * SELF-CERTIFICATION: E55_VARIANT has no default; the boot banner prints the
 * compiled variant and every HCI command's bytes.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument).
 * Nothing here may be reused in components/blecore.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"

#define E55_VARIANT 0
#ifndef E61_ARM
#error "E61_ARM not set: build with  EXTRA_CFLAGS=-DE61_ARM=<0..11> idf.py build  (environment variable, not -D)"
#endif
/* E61: knock-out on the VENDOR's machine. Count advertising events (+0x2cc
 * bursts) for 600 ms, apply one perturbation, count again.
 *   E61_ARM 0  none (the null)
 *   E61_ARM 1  re-run the model's 66-write +0x0f8 walk (ends 0x331) over the vendor's (ends 0x1221)
 *   E61_ARM 2  +0x048 <- 0x1f0 (what our replay leaves there; vendor has 0x3fff7)
 *   E61_ARM 3  both
 * Outcome: bursts continue -> that state is not load-bearing for a launch;
 * bursts stop -> it is. THIS BINARY LINKS THE VENDOR CONTROLLER ON PURPOSE. */
#include "esp_timer.h"
#include "f8_writes.h"
#define CORE 0x60031000u
static inline uint32_t rd(uint32_t o) { return *(volatile uint32_t *)(CORE + o); }
static inline void wr(uint32_t o, uint32_t v) { *(volatile uint32_t *)(CORE + o) = v; }
#define BURST(v) ((((v) >> 24) & 0xffu) != 0u)
/* E62: a generated +0x0f8 walk with A outer x B inner entries, in the blob's
 * per-entry shape (select, pulse bit 0, deselect, deselect). Plain readback
 * measured (E60), so only the written sequence matters. */
static void f8_walk(unsigned A, unsigned B)
{
    uint32_t cur = 0;
    wr(0x0f8u, cur);
    for (unsigned a = 0; a < A; a++) {
        cur = (cur & ~0x1f00u) | (a << 8); wr(0x0f8u, cur);
        for (unsigned b = 0; b < B; b++) {
            cur = (cur & ~0xf0u) | (b << 4); wr(0x0f8u, cur);
            wr(0x0f8u, cur | 1u); wr(0x0f8u, cur); wr(0x0f8u, cur);
        }
    }
}
static unsigned count_bursts(unsigned ms)
{
    unsigned n = 0; bool in = false; int64_t t0 = esp_timer_get_time();
    while (esp_timer_get_time() - t0 < (int64_t)ms * 1000) {
        bool b = BURST(rd(0x2ccu));
        if (b && !in) { n++; }
        in = b;
    }
    return n;
}

static const char *TAG = "e55";

static void hci_notify(void) {}
static int  hci_rx(uint8_t *d, uint16_t n)
{
    printf("  HCI evt:");
    for (unsigned i = 0; i < n && i < 12; i++) { printf(" %02x", d[i]); }
    printf("\n");
    return 0;
}
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };

static void hci_send(const char *phase, const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (s > 100) { ESP_LOGE(TAG, "VHCI unavailable"); return; }
    }
    printf("E55 PHASE %s:", phase);
    for (unsigned i = 0; i < n; i++) { printf(" %02x", c[i]); }
    printf("\n");
    fflush(stdout);
    esp_vhci_host_send_packet((uint8_t *)c, n);
    vTaskDelay(pdMS_TO_TICKS(150));
}

static const uint8_t CMD_RESET[] = { 0x01, 0x03, 0x0c, 0x00 };
__attribute__((unused)) static const uint8_t CMD_RANDADDR[] = { 0x01, 0x05, 0x20, 0x06, 0x55, 0x44, 0x33, 0x22, 0x11, 0xc0 };
static const uint8_t CMD_ADV_ON[] = { 0x01, 0x0a, 0x20, 0x01, 0x01 };

void app_main(void)
{
    printf("E55 PHASE BOOT variant=%d\n", E55_VARIANT);
    fflush(stdout);

    /* LE Set Advertising Parameters: min, max, type, own addr type, peer type,
     * peer addr[6], channel map, filter policy */
    uint8_t params[] = { 0x01, 0x06, 0x20, 0x0f,
        0xa0, 0x00, 0xa0, 0x00,   /* 0x00a0 * 0.625 ms = 100 ms */
        0x00,                     /* ADV_IND */
        0x00,                     /* own address type public */
        0x00, 0,0,0,0,0,0,
        0x07,                     /* channels 37/38/39 */
        0x00 };
    /* LE Set Advertising Data: len, then data (flags + complete local name) */
    uint8_t data[] = { 0x01, 0x08, 0x20, 0x20,
        0x0c, 0x02, 0x01, 0x06, 0x08, 0x09, 'E','5','5','R','U','N',
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };

#if E55_VARIANT == 1
    params[9] = 0x01;                              /* own address type random */
#elif E55_VARIANT == 2
    memcpy(&data[10], "E55XYZ", 6);
#elif E55_VARIANT == 3
    data[4] = 0x09; data[8] = 0x05; memcpy(&data[10], "E55", 3); memset(&data[13], 0, 3);
#elif E55_VARIANT == 4
    params[4] = 0x40; params[5] = 0x01; params[6] = 0x40; params[7] = 0x01;   /* 0x0140 = 200 ms */
#elif E55_VARIANT == 5
    params[17] = 0x01;                             /* channel 37 only */
#elif E55_VARIANT == 6
    params[8] = 0x03;                              /* ADV_NONCONN_IND */
#endif

    printf("E55 PHASE CTRL_INIT\n"); fflush(stdout);
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    printf("E55 PHASE CTRL_ENABLE\n"); fflush(stdout);
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    printf("E55 PHASE CTRL_ENABLED\n"); fflush(stdout);
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    hci_send("HCI_RESET", CMD_RESET, sizeof CMD_RESET);
#if E55_VARIANT == 1
    hci_send("SET_RANDOM_ADDR", CMD_RANDADDR, sizeof CMD_RANDADDR);
#endif
    hci_send("SET_ADV_PARAMS", params, sizeof params);
    hci_send("SET_ADV_DATA", data, sizeof data);
    hci_send("ADV_ENABLE", CMD_ADV_ON, sizeof CMD_ADV_ON);
    printf("E55 PHASE ADVERTISING\n"); fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(1500));
    {
        unsigned before = count_bursts(600);
        uint32_t f8b = rd(0x0f8u), r48b = rd(0x048u);
#if E61_ARM == 1 || E61_ARM == 3
        for (unsigned i = 0; i < sizeof F8_SEQ / sizeof F8_SEQ[0]; i++) { wr(0x0f8u, F8_SEQ[i]); }
#endif
#if E61_ARM == 2 || E61_ARM == 3
        wr(0x048u, 0x1f0u);
#endif
#if E61_ARM == 8
        wr(0x0f8u, 0x0221u);   /* E63: clear ONLY bit 12 of the vendor's 0x1221, no pulses */
#elif E61_ARM == 9
        wr(0x0f8u, 0x1221u);   /* E63: same-value rewrite (control for write side effects) */
#endif
#if E61_ARM >= 4 && E61_ARM <= 7 || E61_ARM >= 10
        /* E62: kill with the model's walk, then try to revive with a candidate */
        for (unsigned i = 0; i < sizeof F8_SEQ / sizeof F8_SEQ[0]; i++) { wr(0x0f8u, F8_SEQ[i]); }
        unsigned dead = count_bursts(600);
#if E61_ARM == 4
        f8_walk(19, 3);
#elif E61_ARM == 5
        f8_walk(19, 4);
#elif E61_ARM == 6
        f8_walk(32, 4);
#elif E61_ARM == 7
        f8_walk(4, 4);       /* the model's dimensions again: expected to stay dead (control) */
#elif E61_ARM == 10
        wr(0x0f8u, 0x1221u); /* E63: after the kill, the vendor's own final value back */
#elif E61_ARM == 11
        f8_walk(3, 3); wr(0x0f8u, 0x1221u);
#endif
        printf("E62 arm %d: after kill %u bursts/600ms; candidate walk applied, +0x0f8 now %08lx\n", E61_ARM, dead, (unsigned long)rd(0x0f8u));
#endif
        uint32_t f8a = rd(0x0f8u), r48a = rd(0x048u);
        unsigned after = count_bursts(600);
        unsigned after2 = count_bursts(600);
        printf("E61 RESULT arm %d: bursts/600ms before %u  after %u  after2 %u   +0x0f8 %08lx->%08lx  +0x048 %08lx->%08lx  ERR %08lx\n",
               E61_ARM, before, after, after2, (unsigned long)f8b, (unsigned long)f8a, (unsigned long)r48b, (unsigned long)r48a, (unsigned long)rd(0x060u));
    }
    printf("E55 PHASE DONE\n"); fflush(stdout);
}
