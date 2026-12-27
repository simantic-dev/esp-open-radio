/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* ESP32-C6 legacy advertising (ADV_IND on channels 37, 38, 39) from our own writes to the Bluetooth MAC block (E230).
 * No Bluetooth controller library: only the vendor PHY (esp_phy_enable) and esp_btbb_enable(), as fw/poke does. The register words
 * are the C5's (E216, E219), the block is at the same address on the C6; the reset register is not (0x600a9810, not 0x600a9c10).
 * Default: ADV_IND on 37, 38, 39 every 100 ms. Measurement modes, by -DCMAKE_C_FLAGS=-D...: FAST=1 (back to back on the three channels),
 * FAST=2 (channel 37 only), SWEEP=1 (values of +0x508), SWEEP=2 (values of +0x50c), LEVELS=1 (+0x50c from 0, 600 ms each, printed),
 * SCAN=1 (scannable: a receive after each packet and a SCAN_RSP to a SCAN_REQ addressed to us, the shape of E219 on the C5),
 * RESETLATE=1 (baseband reset after the library), NOBTBB=1 (no esp_btbb_enable), STOCKLIKE=1 (more of bt.c's calls), SIMPROBE=1 (what the command words do, printed: for a simulator). The PDU carries the value in use in its last byte. */
#include <stdio.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_phy_init.h"
#include "esp_private/esp_modem_clock.h"
#include "esp_cpu.h"
#include "esp_rom_sys.h"
#include "private/esp_coexist_internal.h"
#include "esp_coexist.h"

#define RD(a) (*(volatile uint32_t *)(uintptr_t)(a))
#if CONFIG_IDF_TARGET_ESP32S31
/* the block is at the C5's place in the modem window; its command, event and chain words are elsewhere in it, the format words are not (E234) */
#define S31_OFF(o) ((o) < 0x040 ? (o) + 0x400 : (o) == 0x110 ? 0x450 : (o) == 0x13c ? 0x444 : (o) == 0x130 ? 0x470 : (o) >= 0x100 && (o) <= 0x10c ? (o) + 0x330 : \
                    (o) == 0x200 ? 0x4b0 : (o) == 0x844 ? 0x074 : (o))
#define BM(o) RD(0x20101000u + S31_OFF(o))
#define LOW(a) (((a) & 0x3fffff) >> 2)   /* the packet address: ten top bits, the rest in words */
#define TOP(a) ((a) & 0xffc00000)
#define RST   0x20109c10u
#define CHIP  0x31
#define NAME  'S', '3', '1'
#else
#define BM(o) RD(0x600a1000u + (o))
#define LOW(a) ((a) & 0xfffff)
#define TOP(a) ((a) & 0xfff00000)
#define RST   0x600a9810u   /* MODEM_SYSCON_MODEM_RST_CONF: bits 15 and 16 the MAC, 17 and 18 the baseband */
#define CHIP  0xc6
#define NAME  'C', '6', 'A'
#endif

extern const int8_t *bt_bb_get_tx_pwr_table(uint8_t *length);   /* declared as ESP-IDF's ieee802154 driver does */
extern uint32_t bt_bb_get_le_tx_on_delay(void);
static uint8_t pdu[64] __attribute__((aligned(16)));
#ifdef SCAN
static uint8_t rsp[64] __attribute__((aligned(16))), rx[272] __attribute__((aligned(16)));
#endif

static int until(uint32_t off, uint32_t us)
{
    uint32_t t0 = esp_cpu_get_cycle_count(), lim = us * esp_rom_get_cpu_ticks_per_us();
    while (!BM(off)) if (esp_cpu_get_cycle_count() - t0 > lim) return 0;
    return 1;
}

static void reset(uint32_t bits) { uint32_t v = RD(RST); RD(RST) = v | bits; RD(RST) = v; }

void app_main(void)
{
    static const uint8_t adv[] = { 0x40, 20, 0x01, 0xad, CHIP, 0xee, 0xff, 0xc0,   /* ADV_IND, TxAdd random, AdvA c0:ff:ee:c6:ad:01 (31 for c6 on the S31) */
                                   2, 0x01, 0x06, 6, 0x09, NAME, 'D', 'V', 3, 0xff, 0xff, 0 };   /* last byte: +0x508 used */
    static const uint8_t freq[3] = { 0, 24, 78 };
    for (unsigned i = 0; i < sizeof adv; i++) pdu[i] = adv[i];
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); nvs_flash_init(); }
    modem_clock_module_enable(PERIPH_BT_MODULE);
#ifdef STOCKLIKE   /* what ESP-IDF's bt.c does around the same calls; not needed (E230) */
    modem_clock_module_mac_reset(PERIPH_BT_MODULE);
    modem_clock_select_lp_clock_source(PERIPH_BT_MODULE, MODEM_CLOCK_LPCLK_SRC_RC_SLOW, 4);
    esp_phy_modem_init();
#endif
#ifndef RESETLATE
    reset(3 << 17); reset(3 << 15);   /* baseband and MAC back to their defaults, before the library sets the baseband up (E217) */
#endif
    esp_phy_enable(PHY_MODEM_BT);
#ifndef NOBTBB
    esp_btbb_enable();
#endif
#ifdef RESETLATE
    reset(3 << 17); reset(3 << 15);
#endif
#ifdef STOCKLIKE
    coex_init(); coex_enable();
#endif
    uint32_t a = (uint32_t)(uintptr_t)pdu;
    BM(0x844) = TOP(a); BM(0x830) = LOW(a);
    BM(0x51c) = 0x89bed600; BM(0x524) = 0x8e;   /* access address 8e89bed6 */
    BM(0x518) = 0x020300ff;                     /* whitening on */
    BM(0x50c) = 0xf; BM(0x200) = 1;
    uint8_t tl = 0; const int8_t *tp = bt_bb_get_tx_pwr_table(&tl);
    printf("C6ADV tx power table (%u):", tl); for (int i = 0; tp && i < tl; i++) printf(" %d", tp[i]);
    printf("; le tx on delay %u\n", (unsigned)bt_bb_get_le_tx_on_delay());
#ifdef SIMPROBE
    printf("PROBE defaults +0x538 %08x +0x53c %08x +0x514 %08x +0x844 %08x +0x650 %08x\n", (unsigned)BM(0x538), (unsigned)BM(0x53c), (unsigned)BM(0x514), (unsigned)BM(0x844), (unsigned)BM(0x650));
    BM(0x010) = 1; printf("PROBE after +0x010: +0x110 %x\n", (unsigned)BM(0x110));
    BM(0x000) = 1; esp_rom_delay_us(2000); printf("PROBE after +0x000: +0x100 %x +0x104 %x +0x10c %x +0x13c %x +0x110 %x\n", (unsigned)BM(0x100), (unsigned)BM(0x104), (unsigned)BM(0x10c), (unsigned)BM(0x13c), (unsigned)BM(0x110));
    BM(0x004) = 1; esp_rom_delay_us(2000); printf("PROBE after +0x004: +0x100 %x +0x104 %x +0x10c %x +0x13c %x\n", (unsigned)BM(0x100), (unsigned)BM(0x104), (unsigned)BM(0x10c), (unsigned)BM(0x13c));
    BM(0x008) = 1; esp_rom_delay_us(2000); printf("PROBE after +0x008: +0x100 %x +0x104 %x +0x10c %x +0x13c %x\n", (unsigned)BM(0x100), (unsigned)BM(0x104), (unsigned)BM(0x10c), (unsigned)BM(0x13c));
    for (int o = 0x100; o < 0x140; o += 4) if (BM(o)) printf("PROBE +0x%03x %08x\n", o, (unsigned)BM(o));
#endif
    printf("C6ADV ready, PDU at %08" PRIx32 "\n", a);
#ifdef LEVELS   /* +0x50c from 0 up, 600 ms of back-to-back packets on channel 37 each, printed */
    for (uint32_t l = 0;; l = (l + 1) & 0xff) {
        printf("L %02" PRIx32 "\n", l); BM(0x50c) = l; BM(0x508) = 0; BM(0x554) = 0x40 | 37; pdu[21] = l;
        for (uint32_t t0 = esp_cpu_get_cycle_count(); esp_cpu_get_cycle_count() - t0 < 96000000u;) {
            BM(0x104) = 0; BM(0x10c) = 0; BM(0x110) = 0; BM(0x13c) = 0;
            BM(0x010) = 1; BM(0x000) = 1; until(0x10c, 3000); BM(0x010) = 1; esp_rom_delay_us(100);
        }
        vTaskDelay(1);
    }
#endif
#ifdef FAST   /* back to back on the three channels, to be heard at all by a distant scanner */
    for (uint32_t n = 0;; n++) {
        int ch = FAST > 1 ? 0 : n % 3; BM(0x508) = freq[ch]; pdu[21] = freq[ch]; BM(0x554) = 0x40 | (37 + ch);
        BM(0x104) = 0; BM(0x10c) = 0; BM(0x110) = 0; BM(0x13c) = 0;
        BM(0x010) = 1; BM(0x000) = 1; until(0x10c, 3000); BM(0x010) = 1; esp_rom_delay_us(100);
        if (n % 4096 == 0) vTaskDelay(1);
    }
#endif
#ifdef SWEEP   /* SWEEP=1: values of +0x508; SWEEP=2: values of +0x50c on the three advertising frequencies. The value is in the PDU */
    for (;; ) for (uint32_t f = 0; f < 256; f++) {
        if (SWEEP == 1 && f > 127) break;
        BM(0x50c) = SWEEP == 1 ? 0xf : f; pdu[21] = f;
        for (int n = 0; n < 9; n++) {
            BM(0x508) = SWEEP == 1 ? f : freq[n % 3]; BM(0x554) = 0x40 | (37 + n % 3);
            BM(0x104) = 0; BM(0x10c) = 0; BM(0x110) = 0; BM(0x13c) = 0;
            BM(0x010) = 1; BM(0x000) = 1; until(0x10c, 3000); BM(0x010) = 1; vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
#endif
#ifdef SCAN   /* E219's shape: our packet then a receive (+0x200 = 0xb); 7 arms the response, taken back unless a SCAN_REQ to us arrived */
    static const uint8_t sr[] = { 0x44, 14, 0x01, 0xad, CHIP, 0xee, 0xff, 0xc0, 7, 0x09, NAME, 'R', 'S', 'P' };
    for (unsigned i = 0; i < sizeof sr; i++) rsp[i] = sr[i];
    BM(0x530) = 1; BM(0x834) = LOW((uint32_t)(uintptr_t)rx);
    for (uint32_t ev = 1, sent = 0, req = 0, rs = 0, other = 0;; ev++) {
        for (int ch = 0; ch < 3; ch++) {
            portDISABLE_INTERRUPTS();
            BM(0x508) = freq[ch]; pdu[21] = freq[ch]; BM(0x554) = 0x40 | (37 + ch); BM(0x830) = LOW(a);
            BM(0x104) = 0; BM(0x10c) = 0; BM(0x110) = 0; BM(0x130) = 0; rx[0] = 0;
            BM(0x200) = 0xb; BM(0x000) = 1;
            if (until(0x10c, 2000) && until(0x110, 200)) {
                sent++; BM(0x104) = 0; BM(0x10c) = 0;
                BM(0x830) = LOW((uint32_t)(uintptr_t)rsp); BM(0x200) = 7;
                int end = until(0x10c, 600), match = end && BM(0x130) && (rx[0] & 0xf) == 3;
                for (int k = 0; match && k < 6; k++) match = rx[8 + k] == pdu[2 + k];
                if (match) { BM(0x200) = 3; BM(0x10c) = 0; req++; rs += until(0x10c, 1000); }
                else other += end;   /* the stop below takes the armed response back; one stop only: a second one while the first runs loses the next start (E234) */
            }
            BM(0x200) = 1; BM(0x010) = 1;
            portENABLE_INTERRUPTS();
            esp_rom_delay_us(20);   /* the stop takes up to 10 us (E234) */
        }
        if (ev % 10 == 0) printf("C6SCAN events %" PRIu32 " sent %" PRIu32 " requests %" PRIu32 " responses %" PRIu32 " other %" PRIu32 "\n", ev, sent, req, rs, other);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
#endif
    for (uint32_t ev = 1;; ev++) {
        uint32_t sent = 0;
        for (int ch = 0; ch < 3; ch++) {
            BM(0x508) = freq[ch]; pdu[21] = freq[ch]; BM(0x554) = 0x40 | (37 + ch);
            BM(0x104) = 0; BM(0x10c) = 0; BM(0x110) = 0; BM(0x13c) = 0;
            BM(0x010) = 1; BM(0x000) = 1;
            sent += until(0x10c, 3000);
            BM(0x010) = 1;
            esp_rom_delay_us(400);
        }
        if (ev == 1) printf("C6ADV words +0x100 %08x +0x104 %08x +0x108 %08x +0x10c %08x +0x110 %08x +0x13c %08x +0x200 %08x\n", (unsigned)BM(0x100), (unsigned)BM(0x104), (unsigned)BM(0x108), (unsigned)BM(0x10c), (unsigned)BM(0x110), (unsigned)BM(0x13c), (unsigned)BM(0x200));
        if (ev % 20 == 1) printf("C6ADV event %" PRIu32 " sent %" PRIu32 " of 3\n", ev, sent);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
