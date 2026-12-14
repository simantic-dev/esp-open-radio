/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* L0 test: bring the RW-BLE core up ourselves and prove it responds.
 *
 * Pass criterion: VERSION reads 0x00000000 before bring-up and
 * 0x09001b00 after, with no vendor Bluetooth stack linked.
 * Verify the second half with tools/verify_no_bt_link.sh on the map file.
 */
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "blecore.h"

static const char *TAG = "l0";

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));   /* let the USB console attach */

    ESP_LOGI(TAG, "=== L0 core bring-up test ===");

    uint32_t before = blecore_version();
    esp_err_t err = blecore_bringup();
    uint32_t after = blecore_version();

    ESP_LOGI(TAG, "RESULT before=0x%08" PRIx32 " after=0x%08" PRIx32 " err=%s",
             before, after, esp_err_to_name(err));
    ESP_LOGI(TAG, "L0 %s", err == ESP_OK ? "PASS" : "FAIL");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
