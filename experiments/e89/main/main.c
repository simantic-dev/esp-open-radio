/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E89: a read-only snapshot of the vendor controller while it is the
 * peripheral in a connection, in the E86 format so it diffs against the
 * advertising and scanning snapshots. It advertises ADV_IND "S3PEER"
 * (as experiments/e81); a central (the Mac) connects while the nRF sniffer follows.
 * INSTRUMENT: links the vendor controller on purpose; no writes to the core. */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_bt.h"

static volatile int conn_seen; static uint8_t conn_evt[32]; static uint8_t conn_len;
static void hci_notify(void) {}
static int hci_rx(uint8_t *d, uint16_t n)
{
    if (n >= 4 && d[0] == 0x04 && d[1] == 0x3e && (d[3] == 0x01 || d[3] == 0x0a) && !conn_seen) { conn_len = n > 32 ? 32 : n; memcpy(conn_evt, d, conn_len); conn_seen = 1; }
    if (n >= 3 && d[0] == 0x04 && d[1] == 0x05) { conn_seen = 2; }
    return 0;
}
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };
static void hci_send(const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) { vTaskDelay(pdMS_TO_TICKS(10)); if (s > 100) { return; } }
    esp_vhci_host_send_packet((uint8_t *)c, n); vTaskDelay(pdMS_TO_TICKS(150));
}
static const uint8_t CMD_RESET[]  = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_PARAMS[] = { 0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x00, 0x00, 0x00, 0,0,0,0,0,0, 0x07, 0x00 };
static const uint8_t CMD_DATA[]   = { 0x01, 0x08, 0x20, 0x20, 0x0b, 0x02, 0x01, 0x06, 0x07, 0x09, 'S','3','P','E','E','R', 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const uint8_t CMD_ADV_ON[] = { 0x01, 0x0a, 0x20, 0x01, 0x01 };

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

static void snap(const char *tag)
{
    printf("SNAP %s core:", tag); for (unsigned o = 0; o < 0x3a0u; o += 4) { if (o % 32 == 0) printf("\nSNAP c%03x:", o); printf(" %08lx", (unsigned long)CORE(o)); } printf("\n");
    printf("SNAP %s em:", tag);
    for (unsigned o = 0; o < 0x1100u; o += 2) {
        if ((o >= 0x140 && o < 0x400) || (o >= 0x840 && o < 0x1000)) continue;
        if (o % 32 == 0) { printf("\nSNAP e%03x:", o); } printf(" %04x", em16(o));
    }
    printf("\n");
}

void app_main(void)
{
    printf("=== E89: vendor controller as connection peripheral, snapshot (INSTRUMENT) ===\n");
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK || esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { printf("init failed\n"); return; }
    esp_vhci_host_register_callback(&vhci_cb);
    hci_send(CMD_RESET, sizeof CMD_RESET); hci_send(CMD_PARAMS, sizeof CMD_PARAMS); hci_send(CMD_DATA, sizeof CMD_DATA); hci_send(CMD_ADV_ON, sizeof CMD_ADV_ON);
    printf("E89 ADVERTISING\n");
    vTaskDelay(pdMS_TO_TICKS(2000)); snap("adv");
    while (!conn_seen) { vTaskDelay(pdMS_TO_TICKS(5)); }
    printf("E89 CONN EVT:"); for (unsigned i = 0; i < conn_len; i++) printf(" %02x", conn_evt[i]); printf("\n");
    vTaskDelay(pdMS_TO_TICKS(1000)); snap("conn1");
    vTaskDelay(pdMS_TO_TICKS(1000)); snap("conn2");
    vTaskDelay(pdMS_TO_TICKS(5000)); snap("conn3");
    while (conn_seen != 2) { vTaskDelay(pdMS_TO_TICKS(20)); }
    printf("E89 DISCONNECTED\n"); vTaskDelay(pdMS_TO_TICKS(500)); snap("after");
    for (;;) { vTaskDelay(pdMS_TO_TICKS(10000)); }
}
