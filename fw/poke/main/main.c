/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Register poke server (issue #52): the host-side tools/phy_poke.py at chip speed, with the radio able to be on. Builds for any
 * ESP-IDF target; first used on the ESP32-S31 (E193).
 * A measurement instrument: it links the vendor PHY library (esp_phy) on purpose, as fw/phyup does, and no Wi-Fi or Bluetooth stack.
 * One command per line on the console UART, hex arguments, one reply line each:
 *   r ADDR N          N words from ADDR                      -> "R addr w0 w1 ..."
 *   w ADDR VALUE      write a word                           -> "W addr value-read-back"
 *   d ADDR N MS       N words, wait MS (decimal), read again -> "D addr+off before after ..." for each word that changed
 *   t ADDR VALUE BASE N MS   snapshot N words at BASE, write VALUE to ADDR, wait MS, compare, write the old value back
 *                     -> "T addr+off before after ..." for each word of the range that changed (ADDR itself left out)
 *   b                 address of a 4 KB zeroed buffer in RAM -> "B addr"
 *   m [b]             modem clocks on for the Wi-Fi module, or with b the Bluetooth module  -> "M ok"
 *   p [b]             nvs_flash_init + esp_phy_enable(WIFI), or with b (BT)                 -> "P calling" then "P returned"
 *   e                 esp_btbb_enable(): ESP-IDF's public call that initialises the Bluetooth baseband (vendor library; what it
 *                     writes is not recorded), after p b. Receive on the C5 needs it (E217)      -> "E returned"
 *   k BASE            survey of the 1024 words at BASE, all on the chip: writable bits ("K +off writable mask"), then every word
 *                     zeroed and each written all ones alone ("F +off <- ffffffff: +off before->after; ..."), then "K done"
 *   u WADDR VALUE ADDR MASK   write VALUE to WADDR, then count CPU cycles until (word at ADDR & MASK) is non-zero, at most 100 ms
 *                     -> "U cycles value-read cycles-per-us"; cycles 0 means it never was (E215: how long after a command an event comes)
 *   s COUNT ADDR VALUE US [ADDR VALUE US ...]   COUNT times: each write (up to 4), then a wait of US microseconds (hex) after it
 *                     -> "S count writes" (E215: packets back to back, at a rate the console cannot reach)
 *   a COUNT MS        ESP32-C5 only (E219). COUNT scannable advertising events MS apart (plus 0 to 9 ms), each on channels 37, 38
 *                     and 39, all on the chip: the PDU at the buffer of b, a receive after it, and the PDU at buffer + 0x100 as
 *                     the response if and only if what arrived is a SCAN_REQ with a good CRC whose AdvA is ours. The host sets
 *                     up the MAC block first.     -> "A sent S requests Q responses R other O none N late L"
 * Built with -DPOKE_AUTO=1 it runs m and k on the chip's Wi-Fi MAC block at boot, for a run with no console input (a simulator).
 * A read of a clock-gated block faults; the chip reboots and prints the banner "POKE ready <target>" again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "nvs_flash.h"
#include "esp_phy_init.h"
#include "soc/soc_caps.h"
#if SOC_MODEM_CLOCK_IS_INDEPENDENT
#include "esp_private/esp_modem_clock.h"
#define CLOCKS(bt) modem_clock_module_enable((bt) ? PERIPH_BT_MODULE : PERIPH_WIFI_MODULE)
#else   // C3, S3: the clock words live in SYSCON; ESP-IDF's open-source calls for them
#include "esp_private/periph_ctrl.h"
#define CLOCKS(bt) do { esp_wifi_bt_power_domain_on(); wifi_bt_common_module_enable(); if (bt) periph_module_enable(PERIPH_BT_MODULE); else wifi_module_enable(); } while (0)
#endif
#include "soc/periph_defs.h"
#include "esp_phy_cert_test.h"
#include "esp_cpu.h"
#include "esp_rom_sys.h"

#define RD(a) (*(volatile uint32_t *)(uintptr_t)(a))
static uint32_t snap[1024];
static uint32_t buf[1024];

static void xtask(void *arg)
{
    char *l = arg, *end; uint32_t c = strtoul(l + 3, &end, 10), r = strtoul(end, &end, 16), n = strtoul(end, &end, 10), m = strtoul(end, &end, 10);
    esp_phy_test_start_stop(3);
    if (l[2] == 'r') esp_phy_wifi_rx(c, r); else esp_phy_wifi_tx(c, r, 0, n, 1000, m);
    vTaskDelete(NULL);
}

#if CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32S3
#define WIFI_MAC_BASE 0x60033000u
#elif CONFIG_IDF_TARGET_ESP32S31
#define WIFI_MAC_BASE 0x20104000u
#else   // C6, C5
#define WIFI_MAC_BASE 0x600a4000u
#endif

static void survey(uint32_t base)
{
    for (uint32_t i = 0; i < 1024; i++) {
        uint32_t a = base + 4 * i, was = RD(a), hi, lo;
        RD(a) = 0xffffffff; hi = RD(a); RD(a) = 0; lo = RD(a); RD(a) = was;
        if (hi ^ lo) printf("K +0x%03" PRIx32 " writable %08" PRIx32 "\n", 4 * i, hi ^ lo);
    }
    for (uint32_t i = 0; i < 1024; i++) RD(base + 4 * i) = 0;
    for (uint32_t i = 0; i < 1024; i++) {
        int any = 0;
        for (uint32_t j = 0; j < 1024; j++) snap[j] = RD(base + 4 * j);
        RD(base + 4 * i) = 0xffffffff;
        for (uint32_t j = 0; j < 1024; j++) {
            uint32_t v = RD(base + 4 * j);
            if (j == i || v == snap[j]) continue;
            if (!any) printf("F +0x%03" PRIx32 " <- ffffffff:", 4 * i);
            printf("%s +0x%03" PRIx32 " %08" PRIx32 "->%08" PRIx32, any ? ";" : "", 4 * j, snap[j], v); any = 1;
        }
        RD(base + 4 * i) = snap[i];
        if (any) printf("\n");
    }
    printf("K done\n");
}

#if CONFIG_IDF_TARGET_ESP32C5
#include "esp_random.h"
#define BM(o) RD(0x600a1000u + (o))   /* the Bluetooth MAC block; every offset and value below is from E214 to E218 */
static int until(uint32_t off, uint32_t us)
{
    uint32_t t0 = esp_cpu_get_cycle_count(), lim = us * esp_rom_get_cpu_ticks_per_us();
    while (!BM(off)) if (esp_cpu_get_cycle_count() - t0 > lim) return 0;
    return 1;
}

/* The chain word +0x200 does the turnarounds (E218): 0xb sends and then receives, 7 written during the receive arms the response
 * for whatever arrives. The decision is ours: unless the packet is a request to us, the armed response is taken back with
 * +0x010 before it is on air. "late" counts the times a packet started all the same. */
static void advertise(uint32_t count, uint32_t ms)
{
    static const uint8_t freq[3] = { 0, 24, 78 };
    volatile uint8_t *tx = (uint8_t *)buf, *rx = (uint8_t *)buf + 0x400;
    uint32_t sent = 0, req = 0, rsp = 0, other = 0, none = 0, late = 0;
    for (uint32_t i = 0; i < count; i++) {
        for (int ch = 0; ch < 3; ch++) {
            portDISABLE_INTERRUPTS();
            BM(0x508) = freq[ch]; BM(0x554) = 0x40 | (37 + ch); BM(0x830) = (uint32_t)(uintptr_t)buf & 0xfffff;
            BM(0x104) = 0; BM(0x10c) = 0; BM(0x110) = 0; BM(0x130) = 0; buf[0x100] = 0;
            BM(0x200) = 0xb; BM(0x000) = 1;
            if (until(0x10c, 2000) && until(0x110, 200)) {   /* our packet is out and the receive is starting */
                sent++;
                BM(0x104) = 0; BM(0x10c) = 0; BM(0x830) = ((uint32_t)(uintptr_t)buf + 0x100) & 0xfffff; BM(0x200) = 7;
                int end = until(0x10c, 600), match = end && BM(0x130) && (rx[0] & 0xf) == 3;
                for (int k = 0; match && k < 6; k++) match = rx[8 + k] == tx[2 + k];
                if (match) {
                    BM(0x200) = 3; BM(0x10c) = 0; req++; rsp += until(0x10c, 1000);
                } else {
                    BM(0x200) = 1; BM(0x010) = 1; BM(0x104) = 0;
                    if (end) other++; else none++;
                    esp_rom_delay_us(600); late += BM(0x104) != 0;
                }
            }
            BM(0x200) = 1; BM(0x010) = 1;
            portENABLE_INTERRUPTS();
        }
        vTaskDelay(pdMS_TO_TICKS(ms + esp_random() % 10));
    }
    printf("A sent %" PRIu32 " requests %" PRIu32 " responses %" PRIu32 " other %" PRIu32 " none %" PRIu32 " late %" PRIu32 "\n", sent, req, rsp, other, none, late);
}
#endif

static void run(char *line)
{
    char *end; uint32_t a = strtoul(line + 1, &end, 16), b = strtoul(end, &end, 16);
    if (b > 1024 && (line[0] == 'r' || line[0] == 'd')) b = 1024;
    switch (line[0]) {
    case 'r': printf("R %08" PRIx32, a); for (uint32_t i = 0; i < b; i++) printf(" %08" PRIx32, RD(a + 4 * i)); printf("\n"); break;
    case 'w': RD(a) = b; printf("W %08" PRIx32 " %08" PRIx32 "\n", a, RD(a)); break;
    case 'd': {
        uint32_t ms = strtoul(end, NULL, 10);
        for (uint32_t i = 0; i < b; i++) snap[i] = RD(a + 4 * i);
        vTaskDelay(pdMS_TO_TICKS(ms));
        printf("D");
        for (uint32_t i = 0; i < b; i++) { uint32_t v = RD(a + 4 * i); if (v != snap[i]) printf(" %08" PRIx32 " %08" PRIx32 " %08" PRIx32, a + 4 * i, snap[i], v); }
        printf("\n"); break; }
    case 't': {
        uint32_t base = strtoul(end, &end, 16), n = strtoul(end, &end, 16), ms = strtoul(end, NULL, 10), old = RD(a);
        if (n > 1024) n = 1024;
        for (uint32_t i = 0; i < n; i++) snap[i] = RD(base + 4 * i);
        RD(a) = b; if (ms) vTaskDelay(pdMS_TO_TICKS(ms));
        printf("T");
        for (uint32_t i = 0; i < n; i++) { uint32_t v = RD(base + 4 * i); if (v != snap[i] && base + 4 * i != a) printf(" %08" PRIx32 " %08" PRIx32 " %08" PRIx32, base + 4 * i, snap[i], v); }
        RD(a) = old; printf("\n"); break; }
    case 'b': printf("B %08" PRIx32 "\n", (uint32_t)(uintptr_t)buf); break;
    case 'k': survey(a); break;
    case 'm': CLOCKS(strchr(line, 'b')); printf("M ok\n"); break;
    case 'p': {
        esp_err_t e = nvs_flash_init();
        if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); e = nvs_flash_init(); }
        printf("P calling nvs=%d\n", e); fflush(stdout); esp_phy_enable(strchr(line, 'b') ? PHY_MODEM_BT : PHY_MODEM_WIFI); printf("P returned\n"); break; }
#if SOC_BT_SUPPORTED
    case 'e': esp_btbb_enable(); printf("E returned\n"); break;   /* the second call of ESP-IDF's bt.c after esp_phy_enable(PHY_MODEM_BT) */
#endif
    case 'x': {   /* ESP-IDF's public RF test calls (esp_phy_cert_test.h): the vendor PHY on a chosen channel with no Wi-Fi stack.
                   * x i | x r CHAN RATE | x t CHAN RATE LEN NUM | x s | x g.  Nothing the library writes is recorded.
                   * The receive and transmit calls do not return, so each runs in its own task. */
        static char xl[48]; char k = line[2];
        if (k == 'g') { esp_phy_rx_result_t x = {0}; esp_phy_get_rx_result(&x); printf("X correct=%" PRIu32 " total=%" PRIu32 " flag=%" PRIu32 "\n", x.phy_rx_correct_count, x.phy_rx_total_count, x.phy_rx_result_flag); break; }
        if (k == 'i') { esp_wifi_power_domain_on(); esp_phy_rftest_config(1); esp_phy_rftest_init(); }
        else if (k == 's') esp_phy_test_start_stop(0);
        else { strlcpy(xl, line, sizeof xl); xTaskCreate(xtask, "x", 20480, xl, 0, NULL)   /* below the command loop: the call spins */; }
        printf("X ok\n"); break; }
#if CONFIG_IDF_TARGET_ESP32C5
    case 'a': advertise(a, b); break;
#endif
    case 'u': {
        uint32_t addr = strtoul(end, &end, 16), mask = strtoul(end, NULL, 16), per = esp_rom_get_cpu_ticks_per_us(), v = 0;
        uint32_t t0 = esp_cpu_get_cycle_count(), t1 = t0; RD(a) = b;
        while (!((v = RD(addr)) & mask) && (t1 = esp_cpu_get_cycle_count()) - t0 < 100000 * per) ;
        printf("U %" PRIu32 " %08" PRIx32 " %" PRIu32 "\n", (v & mask) ? esp_cpu_get_cycle_count() - t0 : 0, v, per); break; }
    case 's': {
        uint32_t ad[4] = { b }, va[4], us[4]; int n = 0;
        while (n < 4 && ad[n]) { va[n] = strtoul(end, &end, 16); us[n] = strtoul(end, &end, 16); if (++n < 4) ad[n] = strtoul(end, &end, 16); }
        for (uint32_t i = 0; i < a; i++) for (int j = 0; j < n; j++) { RD(ad[j]) = va[j]; esp_rom_delay_us(us[j]); }
        printf("S %" PRIu32 " %d\n", a, n); break; }
    default: printf("? %s\n", line);
    }
    fflush(stdout);
}

void app_main(void)
{
    static char line[96]; size_t n = 0;
    printf("POKE ready %s\n", CONFIG_IDF_TARGET); fflush(stdout);
#ifdef POKE_AUTO
    CLOCKS(0); printf("M ok\n"); survey(WIFI_MAC_BASE); fflush(stdout);
#endif
    for (;;) {   /* stdin, so the same source serves a UART console and a USB serial/JTAG console */
        int c = fgetc(stdin);
        if (c == EOF) { vTaskDelay(1); continue; }
        if (c == '\n' || c == '\r') { if (n) { line[n] = 0; run(line); n = 0; } }
        else if (n < sizeof line - 1) line[n++] = (char)c;
    }
}
