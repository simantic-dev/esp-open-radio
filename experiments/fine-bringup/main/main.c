/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Closing the loop: fine word-sweep of the newly-discovered 0x60034000 page
// (found dead at baseline, alive after esp_wifi_bt_power_domain_on() in the
// coarse survey diff) before and after full bring-up, plus an explicit
// recheck that the original 0x60031000-0x6003107c window is STILL all-zero
// even after esp_wifi_bt_power_domain_on() + esp_phy_enable(PHY_MODEM_BT).
// See docs/measured-behaviour.md, "Experiment: fine sweep of 0x60034000
// under full bring-up".

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_phy_init.h"

#define RD(a) (*(volatile uint32_t *)(a))

static void sweep_range(const char *label, uint32_t start, uint32_t end)
{
    for (uint32_t a = start; a <= end; a += 4) {
        printf("%s 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", label, a, RD(a));
        fflush(stdout);
    }
}

void app_main(void)
{
    printf("fine-bringup boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));

    printf("--- before bring-up ---\n");
    fflush(stdout);
    sweep_range("pre-0x60034000page", 0x60034000u, 0x600340ffu);
    sweep_range("pre-0x60031000window", 0x60031000u, 0x6003107cu);

    printf("calling esp_wifi_bt_power_domain_on() + esp_phy_enable(PHY_MODEM_BT)\n");
    fflush(stdout);
    esp_wifi_bt_power_domain_on();
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_phy_enable(PHY_MODEM_BT);
    vTaskDelay(pdMS_TO_TICKS(50));

    int pass = 0;
    while (1) {
        printf("=== fine-bringup pass %d ===\n", pass);
        fflush(stdout);
        sweep_range("post-0x60034000page", 0x60034000u, 0x600340ffu);
        sweep_range("post-0x60031000window", 0x60031000u, 0x6003107cu);
        printf("=== fine-bringup pass %d complete ===\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
