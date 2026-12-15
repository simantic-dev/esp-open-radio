/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E81: a known advertiser for the scanning work (M3). The ESP32-S3 runs the
 * VENDOR controller over raw VHCI and advertises ADV_IND "S3PEER" every
 * 100 ms forever, on its own public address. INSTRUMENT: links the vendor
 * controller on purpose; nothing here is reused in components/blecore. */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_bt.h"
#include "esp_mac.h"

static volatile uint32_t n_events;
static void hci_notify(void) {}
static int hci_rx(uint8_t *d, uint16_t n)
{
    n_events++;
    if (n >= 7 && d[0] == 0x04 && d[1] == 0x0e) { printf("  E81 < cmd complete %02x%02x status %02x\n", d[5], d[4], d[6]); }
    return 0;
}
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };
static void hci_send(const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) { vTaskDelay(pdMS_TO_TICKS(10)); if (s > 100) { return; } }
    esp_vhci_host_send_packet((uint8_t *)c, n);
    vTaskDelay(pdMS_TO_TICKS(150));
}
static const uint8_t CMD_RESET[]  = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_PARAMS[] = { 0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x00, 0x00, 0x00, 0,0,0,0,0,0, 0x07, 0x00 };   /* ADV_IND, 100 ms, public, all channels */
static const uint8_t CMD_DATA[]   = { 0x01, 0x08, 0x20, 0x20, 0x0b, 0x02, 0x01, 0x06, 0x07, 0x09, 'S','3','P','E','E','R', 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const uint8_t CMD_ADV_ON[] = { 0x01, 0x0a, 0x20, 0x01, 0x01 };

void app_main(void)
{
    uint8_t mac[6]; esp_read_mac(mac, ESP_MAC_BT);
    printf("=== E81: vendor advertiser on the S3 (INSTRUMENT), ADV_IND \"S3PEER\" every 100 ms, address %02x:%02x:%02x:%02x:%02x:%02x ===\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { printf("  init failed\n"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { printf("  enable failed\n"); return; }
    esp_vhci_host_register_callback(&vhci_cb);
    hci_send(CMD_RESET, sizeof CMD_RESET);
    hci_send(CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send(CMD_DATA, sizeof CMD_DATA);
    hci_send(CMD_ADV_ON, sizeof CMD_ADV_ON);
    printf("  E81 ADVERTISING\n");
    for (unsigned s = 1;; s++) { vTaskDelay(pdMS_TO_TICKS(10000)); printf("  E81 t=%us alive, hci events %lu\n", s * 10, (unsigned long)n_events); }
}
