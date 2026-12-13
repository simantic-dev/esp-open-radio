// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 The esp-open-radio contributors
// Prints the C3 BT power/clock words before esp_bt_controller_init, after init and after esp_bt_controller_enable (BLE mode).
#include <stdio.h>
#include <stdint.h>
#include "esp_bt.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static void dump(const char *tag)
{
    printf("%s 60008088 %08lx 6000808c %08lx 600c0020 %08lx 600c0024 %08lx\n", tag,
           (unsigned long)*(volatile uint32_t *)0x60008088, (unsigned long)*(volatile uint32_t *)0x6000808c,
           (unsigned long)*(volatile uint32_t *)0x600c0020, (unsigned long)*(volatile uint32_t *)0x600c0024);
    fflush(stdout);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    nvs_flash_init();
    dump("BEFORE_INIT");
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    printf("init=%d\n", esp_bt_controller_init(&cfg)); dump("AFTER_INIT");
    printf("enable=%d\n", esp_bt_controller_enable(ESP_BT_MODE_BLE)); dump("AFTER_ENABLE");
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
}
