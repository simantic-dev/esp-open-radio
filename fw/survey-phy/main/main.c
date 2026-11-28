/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Same 96-page coarse survey again, after esp_wifi_bt_power_domain_on()
// AND esp_phy_enable(PHY_MODEM_BT) -- our sanctioned PHY/RF boundary call
// (see README.md, "What 'open' means here, precisely"). Diff this survey's
// output against survey-powerdomain's and survey-baseline's to see what,
// if anything, PHY bring-up wakes up.

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_phy_init.h"
#include "regprobe.h"

void app_main(void)
{
    printf("survey-phy boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));

    printf("calling esp_wifi_bt_power_domain_on()\n");
    fflush(stdout);
    esp_wifi_bt_power_domain_on();
    vTaskDelay(pdMS_TO_TICKS(50));

    printf("calling esp_phy_enable(PHY_MODEM_BT)\n");
    fflush(stdout);
    esp_phy_enable(PHY_MODEM_BT);
    vTaskDelay(pdMS_TO_TICKS(50));

    int pass = 0;
    while (1) {
        printf("=== survey-phy pass %d ===\n", pass);
        fflush(stdout);
        regprobe_run();
        printf("=== survey-phy pass %d complete ===\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
