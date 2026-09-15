/* The open controller scanning (M3). No vendor Bluetooth controller is linked.
 * Prints every advertising report it decodes. Null arm: SCAN_NULL=1 blanks the
 * EM mapping so the core cannot reach our descriptors; it must print nothing. */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "esp_phy_init.h"
#include "blecore.h"
#include "blecore_scan.h"

#ifndef SCAN_NULL
#define SCAN_NULL 0
#endif

static unsigned s_reports;
static void on_report(const blecore_scan_report_t *r, void *arg)
{
    (void)arg; s_reports++;
    if (s_reports > 200) { return; }
    char name[32] = ""; 
    for (unsigned i = 0; i + 1 < r->len;) { uint8_t l = r->data[i]; if (!l || i + 1 + l > r->len) break;
        if (r->data[i + 1] == 0x09 || r->data[i + 1] == 0x08) { unsigned n = l - 1 < 31 ? l - 1 : 31; memcpy(name, r->data + i + 2, n); name[n] = 0; }
        i += 1 + l; }
    printf("RPT ch%u type%u %02x:%02x:%02x:%02x:%02x:%02x %s rssi %d len %u %s\n", r->channel, r->pdu_type,
           r->addr[0], r->addr[1], r->addr[2], r->addr[3], r->addr[4], r->addr[5], r->txadd ? "rnd" : "pub", r->rssi, r->len, name);
}

void app_main(void)
{
    nvs_flash_init();
    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    printf("=== open-ble scan (null=%d) ===\n", SCAN_NULL);
    if (blecore_bringup() != ESP_OK || blecore_em_init() != ESP_OK) { printf("init failed\n"); return; }
    blecore_em_map(true);
    esp_phy_enable(PHY_MODEM_BT);
    blecore_core_init();
    blecore_scan_cfg_t cfg = { .window_us = 10000, .interval_hs = 32 };
    memcpy(cfg.addr, addr, 6);
    blecore_scan_program(&cfg);
    if (SCAN_NULL) { blecore_em_map(false); }
    uint32_t fire = blecore_scan_arm(8);
    unsigned windows = 0, rxirq = 0, ends = 0; int64_t t0 = esp_timer_get_time();
    while (esp_timer_get_time() - t0 < 20000000) {
        if (!blecore_scan_wait_fire(200000)) { printf("timer never fired (windows %u)\n", windows); break; }
        blecore_scan_fire(fire); windows++;
        int64_t tw = esp_timer_get_time();
        for (;;) {
            uint32_t p = blecore_scan_pending();
            if (p & 0x004u) { rxirq++; blecore_scan_rx(on_report, NULL); }
            if (p & 0x020u) { ends++; break; }
            if (esp_timer_get_time() - tw > 40000) { break; }
        }
        fire = blecore_scan_end(fire);
        if (windows % 200 == 0 || (rxirq && windows < 60)) {
            #define CORE(o) (unsigned long)*(volatile uint32_t *)(0x60031000u + (o))
            printf("  core err060 %08lx seq2cc %08lx hs2d8 %08lx intcntl %08lx intraw %08lx evtprog %08lx | cs+00 %04x cs+18 %04x cs+1a %04x cs+20 %04x cs+46 %04x\n",
                   CORE(0x060), CORE(0x2cc), CORE(0x2d8), CORE(0x00c), CORE(0x014), CORE(0x100),
                   blecore_em_r16(0x400), blecore_em_r16(0x418), blecore_em_r16(0x41a), blecore_em_r16(0x420), blecore_em_r16(0x446));
            printf("  ring cs+04 %04x:", blecore_em_r16(0x404));
            for (unsigned k = 0; k < 10; k++) { uint32_t d = 0x1000 + k * 0x14; printf(" [%u %04x %04x %04x]", k, blecore_em_r16(d), blecore_em_r16(d + 2), blecore_em_r16(d + 0x12)); }
            printf("\n");
        }
        if (windows % 200 == 0) { printf("windows %u rx-irq %u ends %u reports %u intraw %08lx status %04x\n", windows, rxirq, ends, s_reports,
                                         (unsigned long)*(volatile uint32_t *)0x60031014u, blecore_em_r16(0)); vTaskDelay(1); }
    }
    printf("SCAN DONE windows %u rx-irq %u ends %u reports %u\n", windows, rxirq, ends, s_reports);
    for (;;) { vTaskDelay(pdMS_TO_TICKS(10000)); }
}
