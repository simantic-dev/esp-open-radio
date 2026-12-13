/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* TrouBLE peripheral on the open controller: blecore under a Rust host (embassy-rs/trouble) through the
 * bt-hci adapter in components/blecore_bthci. The app itself is ../src/lib.rs. */
#include <stdio.h>
#include "esp_mac.h"

void trouble_main(const uint8_t addr[6]);  /* ../src/lib.rs; returns only on a host error */

void app_main(void)
{
    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    printf("=== open-ble trouble-peripheral: %02x:%02x:%02x:%02x:%02x:%02x ===\n", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    trouble_main(addr);
    printf("trouble host stopped\n");
}
