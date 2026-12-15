/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* The open controller advertising through its HCI-shaped API. No vendor
 * Bluetooth controller is linked (tools/verify_no_bt_link.sh); the vendor PHY
 * is (docs/architecture.md). Receive it with experiments/e69 or any BLE scanner:
 * ADV_IND from the chip's public address, name "OPENBLE". */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_mac.h"
#include "nvs_flash.h"
#include "blecore.h"
#include "blecore_hci.h"

static void hci(const uint8_t *cmd, size_t n)
{
    uint8_t evt[32]; size_t m = blecore_hci_command(cmd, n, evt, sizeof evt);
    printf("  > %02x%02x  <", cmd[2], cmd[1]); for (size_t i = 0; i < m; i++) { printf(" %02x", evt[i]); } printf("\n");
}

void app_main(void)
{
    nvs_flash_init();                                   /* the PHY keeps its calibration here */
    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    printf("=== open-ble advertise: %02x:%02x:%02x:%02x:%02x:%02x ===\n", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    if (blecore_hci_init(addr) != ESP_OK) { printf("controller init failed\n"); return; }
    static const uint8_t RESET[]  = { 0x01, 0x03, 0x0c, 0x00 };
    static const uint8_t PARAMS[] = { 0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x00, 0x00, 0x00, 0,0,0,0,0,0, 0x07, 0x00 };
    static const uint8_t DATA[]   = { 0x01, 0x08, 0x20, 0x20, 0x0c, 0x02, 0x01, 0x06, 0x08, 0x09, 'O','P','E','N','B','L','E', 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
    static const uint8_t ENABLE[] = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
    hci(RESET, sizeof RESET); hci(PARAMS, sizeof PARAMS); hci(DATA, sizeof DATA); hci(ENABLE, sizeof ENABLE);
    printf("advertising\n");
    for (;;) { vTaskDelay(pdMS_TO_TICKS(10000)); }
}
