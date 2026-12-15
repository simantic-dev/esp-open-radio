/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E86: a read-only snapshot of the vendor controller while it scans, in the
 * same format as examples/scan SCAN_SNAP, so the two can be diffed word by
 * word. INSTRUMENT: links the vendor controller on purpose; no tracer, no
 * writes to the core. EM offsets are translated through the mapping table the
 * blob programmed (E56: base (reg >> 18) << 2, RAM ((reg & 0x3ffff) << 2) | 0x3fc00000). */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_bt.h"

static volatile uint32_t n_reports;
static uint32_t ch_hist[3];
static void hci_notify(void) {}
static int hci_rx(uint8_t *d, uint16_t n) { if (n >= 4 && d[0] == 0x04 && d[1] == 0x3e && d[3] == 0x02) { n_reports += d[4]; } return 0; }
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };
static void hci_send(const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) { vTaskDelay(pdMS_TO_TICKS(10)); if (s > 100) { return; } }
    esp_vhci_host_send_packet((uint8_t *)c, n); vTaskDelay(pdMS_TO_TICKS(150));
}
static const uint8_t CMD_RESET[]     = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_SCAN_PARM[] = { 0x01, 0x0b, 0x20, 0x07, 0x00, 0x10, 0x00, 0x10, 0x00, 0x00, 0x00 };
static const uint8_t CMD_SCAN_ON[]   = { 0x01, 0x0c, 0x20, 0x02, 0x01, 0x00 };

#define CORE(o) (*(volatile uint32_t *)(0x60031000u + (o)))
static uint8_t *em_ptr(uint32_t off)
{
    uint32_t best_base = 0, best_reg = 0; int found = 0;
    for (uint32_t r = 0x204u; r <= 0x2fcu; r += 4u) {
        if (r >= 0x2c4u && r < 0x2e0u) { continue; }
        uint32_t reg = CORE(r), base = (reg >> 18) << 2;
        if (!(reg & 0x3ffffu)) { continue; }
        if (base <= off && (!found || base >= best_base)) { best_base = base; best_reg = reg; found = 1; }
    }
    if (!found) { return NULL; }
    return (uint8_t *)((((best_reg & 0x3ffffu) << 2) | 0x3fc00000u) + (off - best_base));
}
static uint16_t em16(uint32_t off) { uint8_t *p = em_ptr(off); return p ? (uint16_t)(p[0] | (p[1] << 8)) : 0xdeadu; }

void app_main(void)
{
    printf("=== E86: vendor controller scanning, register snapshot (INSTRUMENT) ===\n");
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK || esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { printf("init failed\n"); return; }
    esp_vhci_host_register_callback(&vhci_cb);
    hci_send(CMD_RESET, sizeof CMD_RESET); hci_send(CMD_SCAN_PARM, sizeof CMD_SCAN_PARM); hci_send(CMD_SCAN_ON, sizeof CMD_SCAN_ON);
#ifndef E86_SECS
#define E86_SECS 3
#endif
    vTaskDelay(pdMS_TO_TICKS(E86_SECS * 1000));
    /* descriptor channel bytes of whatever sits in the ring right now */
    for (unsigned k = 0; k < 10; k++) { uint8_t ch = (uint8_t)(em16(0x1006u + k * 0x14u) >> 8); if (ch >= 37 && ch <= 39) { ch_hist[ch - 37]++; } }
    printf("SNAP core:"); for (unsigned o = 0; o < 0x3a0u; o += 4) { if (o % 32 == 0) printf("\nSNAP c%03x:", o); printf(" %08lx", (unsigned long)CORE(o)); } printf("\n");
    printf("SNAP bb:"); for (unsigned o = 0; o < 0x100u; o += 4) { if (o % 32 == 0) printf("\nSNAP b%03x:", o); printf(" %08lx", (unsigned long)*(volatile uint32_t *)(0x60011000u + o)); } printf("\n");
    printf("SNAP coex:"); for (unsigned o = 0; o < 0x100u; o += 4) { if (o % 32 == 0) printf("\nSNAP x%03x:", o); printf(" %08lx", (unsigned long)*(volatile uint32_t *)(0x60035000u + o)); } printf("\n");
    printf("SNAP em:"); for (unsigned o = 0; o < 0x480u; o += 2) { if ((o >= 0x40 && o < 0x100) || (o >= 0x130 && o < 0x400)) continue; if (o % 32 == 0) printf("\nSNAP e%03x:", o); printf(" %04x", em16(o)); } printf("\n");
    printf("SNAP ring:"); for (unsigned o = 0x1000u; o < 0x10c8u; o += 2) { if (o % 32 == 0) printf("\nSNAP r%03x:", o); printf(" %04x", em16(o)); } printf("\n");
    printf("E86 reports %lu; ring channel bytes 37:%lu 38:%lu 39:%lu\n", (unsigned long)n_reports, (unsigned long)ch_hist[0], (unsigned long)ch_hist[1], (unsigned long)ch_hist[2]);
    for (;;) { vTaskDelay(pdMS_TO_TICKS(10000)); }
}
