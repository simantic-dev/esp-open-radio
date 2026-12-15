/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Same 96-page coarse survey as experiments/survey-baseline, but after calling the
// public esp_wifi_bt_power_domain_on() API first (clears
// RTC_CNTL_WIFI_FORCE_PD; see docs/measured-behaviour.md, "Experiment:
// power domain, not just clock gates"). Diff this survey's output against
// survey-baseline's to see what, if anything, the power domain switch
// wakes up.

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_phy_init.h"
#include "regprobe.h"

void app_main(void)
{
    printf("survey-powerdomain boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));

    printf("calling esp_wifi_bt_power_domain_on()\n");
    fflush(stdout);
    esp_wifi_bt_power_domain_on();
    vTaskDelay(pdMS_TO_TICKS(50));

    int pass = 0;
    while (1) {
        printf("=== survey-powerdomain pass %d ===\n", pass);
        fflush(stdout);
        regprobe_run();
        printf("=== survey-powerdomain pass %d complete ===\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
