/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Central role, stage 1 (issue "Central role"): does the core send a CONNECT_IND when we program the initiating image of E124?
 * Phase A: active scan for a connectable advertiser named TARGET (default "S3-PERIPH"); phase B: the E124 initiating CS0 image against
 * that address, window after window, with the sniffer on air. No vendor controller is linked. Prints what the core does, not a verdict:
 * whether a CONNECT_IND went out is read from the sniffer. */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_cpu.h"
#include "nvs_flash.h"
#include "esp_phy_init.h"
#include "blecore.h"
#include "blecore_scan.h"
#include "blecore_master.h"

#ifndef EINIT_EVENTS
#define EINIT_EVENTS 700   /* 700 x 30 ms = 21 s */
#endif
#ifndef TARGET
#define TARGET "S3-PERIPH"
#endif
#define CS0 0x400u
#define TXD 0x1400u
#define LLDATA 0x7400u   /* printed only */

#ifndef EINIT_CHM
#define EINIT_CHM 0xff, 0xff, 0xff, 0xff, 0x1f   /* LLData channel map, 5 octets, bit n = data channel n; build with -DEINIT_CHM=... to exclude channels (E170) */
#endif
static const uint8_t LL[22] = { 0xc9, 0xc5, 0xc0, 0x2b,  0x11, 0x22, 0x33,  0x02,  0x00, 0x00,  0x18, 0x00,  0x00, 0x00,  0x48, 0x00,
                                EINIT_CHM,  0x10 };   /* AA, CRCInit, WinSize 2, WinOffset 0 (the core writes the on-air value, E165), Interval 0x18, Latency 0, Timeout 0x48, ChM, Hop 16 | SCA 0 */
static uint8_t s_peer[6]; static bool s_found, s_peer_rnd; static uint32_t s_adv_hs; static uint16_t s_adv_fine, s_adv_hdr; static bool s_go, s_ci;
static unsigned s_rx_any, s_rx_peer, s_rx_peer_conn;   /* phase B: receptions, from the target, connectable ones from the target */
static void on_report(const blecore_scan_report_t *r, void *arg)
{
    (void)arg;
    if (s_found) { s_rx_any++; if (!memcmp(r->addr, s_peer, 6)) { s_rx_peer++; if (r->pdu_type == 0) { s_rx_peer_conn++; } } }
    if (r->pdu_type == 0 && s_found && !memcmp(r->addr, s_peer, 6)) { s_adv_hs = blecore_scan_rx_hs; s_adv_fine = blecore_scan_rx_fine; s_adv_hdr = blecore_scan_rx_hdr; }
    if (r->pdu_type != 0) { return; }   /* ADV_IND, connectable */
    char name[32] = "";
    for (unsigned i = 0; i + 1 < r->len;) { uint8_t l = r->data[i]; if (!l || i + 1 + l > r->len) { break; }
        if (r->data[i + 1] == 0x09 || r->data[i + 1] == 0x08) { unsigned n = l - 1 < 31 ? l - 1 : 31; memcpy(name, r->data + i + 2, n); name[n] = 0; }
        i += 1 + l; }
    if (!s_found && strncmp(name, TARGET, strlen(TARGET)) == 0) { memcpy(s_peer, r->addr, 6); s_peer_rnd = r->txadd; s_found = true; }
}


#ifdef EINIT_SAMPLE
/* The same time-resolved sampler as experiments/escan (ESCAN_SAMPLE, E164), run from our own phase-B spin loops: logs every change of the core
 * register block and of CS0, the exchange table, the RX ring and the CONNECT_IND descriptor, with the cycle count. Reads only. */
#define SMP_N 9000u
typedef struct { uint32_t cyc, val; uint16_t id, pad; } smp_t;
static smp_t smp_buf[SMP_N]; static unsigned smp_n, smp_lost; static uint32_t smp_t0; static bool smp_on;
static const struct { uint16_t em, bytes; } smp_ranges[] = { {0x0000,0x100}, {0x0400,0x5c}, {0x1000,0xc8}, {0x1400,0x10}, {0x7400,0x16} };
typedef struct { volatile uint16_t *p; uint16_t id, last; } smp_w_t;
static smp_w_t smp_w[(0x100 + 0x5c + 0xc8 + 0x10 + 0x16) / 2]; static unsigned smp_nw;
static uint32_t smp_rlast[256], smp_snap[256]; static bool smp_snapped;
static void smp_mark(uint16_t id, uint32_t v)
{
    if (smp_n >= SMP_N) { smp_lost++; return; }
    smp_buf[smp_n].cyc = esp_cpu_get_cycle_count() - smp_t0; smp_buf[smp_n].val = v; smp_buf[smp_n].id = id; smp_n++;
}
static void smp_start(void)
{
    uint8_t *em = blecore_em_ptr(0);
    for (unsigned r = 0; r < sizeof smp_ranges / sizeof smp_ranges[0]; r++) {
        for (unsigned o = 0; o < smp_ranges[r].bytes; o += 2) {
            uint32_t e = smp_ranges[r].em + o;
            smp_w[smp_nw].p = (volatile uint16_t *)(em + e); smp_w[smp_nw].id = (uint16_t)(0x400u + e / 2u); smp_w[smp_nw].last = *smp_w[smp_nw].p; smp_nw++;
        }
    }
    for (unsigned i = 0; i < 256u; i++) { smp_rlast[i] = *(volatile uint32_t *)(0x60031000u + i * 4u); }
    smp_t0 = esp_cpu_get_cycle_count(); smp_on = true;
}
static void smp_poll(void)
{
    if (!smp_on) { return; }
    for (unsigned i = 0; i < 256u; i++) { uint32_t v = *(volatile uint32_t *)(0x60031000u + i * 4u); if (v != smp_rlast[i]) { smp_rlast[i] = v; smp_mark((uint16_t)i, v); if (i == 0x104u / 4u && !smp_snapped) { smp_snapped = true; for (unsigned j = 0; j < 256u; j++) { smp_snap[j] = *(volatile uint32_t *)(0x60031000u + j * 4u); } } } }
    for (unsigned k = 0; k < smp_nw; k++) { uint16_t v = *smp_w[k].p; if (v != smp_w[k].last) { smp_w[k].last = v; smp_mark(smp_w[k].id, v); } }
}
static void smp_dump(void)
{
    printf("SMP DONE n %u lost %u\n", smp_n, smp_lost);
    for (unsigned i = 0; i < smp_n; i++) { printf("S %u %x %x\n", (unsigned)smp_buf[i].cyc, smp_buf[i].id, (unsigned)smp_buf[i].val); }
    for (unsigned j = 0; j < 256u; j++) { printf("R %x %x\n", j * 4u, (unsigned)smp_snap[j]); }
    printf("SMP END\n");
}
#define SMP_POLL() smp_poll()
#else
#define SMP_POLL() ((void)0)
#endif

static uint32_t now_hs_(void) { blecore_time_t t; return blecore_time_now(&t) ? t.halfslot : 0; }
static void windows(uint32_t secs, bool report)
{
    uint32_t fire = blecore_scan_arm(8); int64_t t0 = esp_timer_get_time(); unsigned n = 0;
    while (esp_timer_get_time() - t0 < (int64_t)secs * 1000000) {
        SMP_POLL();
        if (!blecore_scan_wait_fire(200000)) { printf("timer never fired\n"); break; }
        blecore_scan_fire(fire); n++;
        int64_t tw = esp_timer_get_time();
        for (;;) {
            SMP_POLL();
            uint32_t p = blecore_scan_pending();
            if (p & 0x004u) { blecore_scan_rx(on_report, NULL); }
            if (p & 0x020u) { if (s_go && (blecore_em_r16(TXD) & 0x8000)) { blecore_scan_rx(on_report, NULL); s_ci = true; } break; }
            if (esp_timer_get_time() - tw > 40000) { break; }
        }
        if (s_ci) { return; }   /* E165: the window ended with the CONNECT_IND sent; the caller starts the master at once */
        fire = blecore_scan_end(fire);
        if (n % 100 == 0) { printf("  window %u  txd %04x %04x %04x  cs+00 %04x +04 %04x\n", n, blecore_em_r16(TXD), blecore_em_r16(TXD + 2), blecore_em_r16(TXD + 4), blecore_em_r16(CS0), blecore_em_r16(CS0 + 4)); }
    }
    printf("windows %u  rx any %u from target %u (ADV_IND %u)\n", n, s_rx_any, s_rx_peer, s_rx_peer_conn);
}

void app_main(void)
{
    nvs_flash_init();
    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    printf("=== open-radio einit (central stage 1), own %02x:%02x:%02x:%02x:%02x:%02x ===\n", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    if (blecore_bringup() != ESP_OK || blecore_em_init() != ESP_OK) { printf("init failed\n"); return; }
    blecore_em_map(true);
    esp_phy_enable(PHY_MODEM_BT);
    blecore_core_init();
    blecore_scan_cfg_t cfg = { .window_us = 11250, .interval_hs = 32, .active = true };
    memcpy(cfg.addr, addr, 6);
    blecore_scan_program(&cfg);
    printf("phase A: active scan for \"%s\"\n", TARGET);
    for (int tries = 0; tries < 6 && !s_found; tries++) { windows(3, true); }
    if (!s_found) { printf("target not found\n"); for (;;) { vTaskDelay(pdMS_TO_TICKS(10000)); } }
    printf("target %02x:%02x:%02x:%02x:%02x:%02x %s\n", s_peer[0], s_peer[1], s_peer[2], s_peer[3], s_peer[4], s_peer[5], s_peer_rnd ? "random" : "public");

    /* phase B: the initiating image of E124, now a mode of the scanner */
    cfg.initiate = true; memcpy(cfg.peer, s_peer, 6);
    memcpy(cfg.lldata, LL, sizeof LL);
    blecore_scan_program(&cfg);
    {   /* E86: core values the vendor holds while scanning and initiating that core.c does not write (also in the vendor's initiating register block, E163). +0x2c4/+0x2c8 are NOT applied: they are the vendor's mapping-valid masks for ITS entry order; on our identity mapping 0x07fe007f marks EM pages 7-16 and 27-31 invalid, so the page holding LLData (0x7400) is invalid and the core ends the window with ERRORTYPESTAT bit 21 (E68, E164) */
        static const uint32_t W[][2] = { {0x084,0x00640064}, {0x088,0x00640064}, {0x08c,0x00000064}, {0x090,0x00200408}, {0x094,0x00020407},
                                         {0x098,0x0f020407}, {0x09c,0x0a020008}, {0x0e0,0x0190012c}, {0x134,0x00000c00}, {0x138,0x000c0c00},
                                         {0x13c,0x00000c00}, {0x170,0x000a0c60}, {0x174,0x00000c60},
                                         {0x078,0x0cc10100}, {0x2cc,0x04040404}, {0x2d4,0x000000ff}, {0x2d8,0x0000801e} };
        for (unsigned i = 0; i < sizeof W / sizeof W[0]; i++) { *(volatile uint32_t *)(0x60031000u + W[i][0]) = W[i][1]; }
    }
    printf("phase B: initiating, CONNECT_IND descriptor at 0x%x, LLData at 0x%x\n", TXD, LLDATA);
#ifdef EINIT_SAMPLE
    smp_start(); smp_mark(0xffff, 0); windows(2, false); smp_on = false; smp_dump();
#else
    s_go = true; windows(20, false);
    if (!s_ci) { printf("EINIT no CONNECT_IND sent in 20 s\n"); for (;;) { vTaskDelay(pdMS_TO_TICKS(10000)); } }
    static blecore_master_t M; uint16_t woff = blecore_em_r16(CS0 + 0x44);
    bool ok = blecore_master_start(&M, LL, s_adv_hs, s_adv_fine, (uint8_t)(s_adv_hdr >> 8));
    printf("CI sent; WinOffset on air (CS0+0x44) %u; adv rx hs %u fine %u hdr %04x; first anchor hs %u; start %s\n", woff, (unsigned)s_adv_hs, (unsigned)s_adv_fine, s_adv_hdr, (unsigned)M.T, ok ? "ok" : "FAILED (window past)");
    if (ok) {
        blecore_master_run(&M, EINIT_EVENTS, 0x13);
        printf("MASTER events %u with rx %u (pdus %u, first hdr %04x chan %u), longest miss run %u, terminate sent %d, lost %d\n", M.events, M.rx_events, M.rx_pdus, M.first_hdr, M.first_chan, M.miss_max, M.terminated_sent, M.lost);
    }
#endif
    printf("core block (same layout as the vendor dump in experiments/escan):\n");
    for (unsigned o = 0; o < 0x3a0u; o += 16) {
        bool nz = false; uint32_t w[4];
        for (unsigned k = 0; k < 4; k++) { w[k] = *(volatile uint32_t *)(0x60031000u + o + 4u * k); if (w[k]) { nz = true; } }
        if (nz) { printf("  +0x%03x: %08x %08x %08x %08x\n", o, (unsigned)w[0], (unsigned)w[1], (unsigned)w[2], (unsigned)w[3]); }
    }
    printf("EINIT DONE txd %04x %04x %04x cs+00 %04x\n", blecore_em_r16(TXD), blecore_em_r16(TXD + 2), blecore_em_r16(TXD + 4), blecore_em_r16(CS0));
    for (;;) { vTaskDelay(pdMS_TO_TICKS(10000)); }
}
