/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Coarse peripheral-space survey, baseline state: no Bluetooth/Wi-Fi API
// called at all, not even esp_wifi_bt_power_domain_on() or esp_phy_enable().
// Runs components/regprobe (reused as-is from the sim lane's own tooling,
// components/regprobe/ in the openble-sim-b2 worktree) over the generated
// page list in probe_list.c. See docs/measured-behaviour.md, "Experiment:
// coarse peripheral-space survey".

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "regprobe.h"

void app_main(void)
{
    printf("survey-baseline boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));

    // The first call may span several reboots if a probe faults (regprobe's
    // RTC-noinit resume logic handles that). Once it returns cleanly, keep
    // re-running the same, now fault-free, list so a capture script that
    // attaches late still gets a full, clean pass to read.
    int pass = 0;
    while (1) {
        printf("=== survey-baseline pass %d ===\n", pass);
        fflush(stdout);
        regprobe_run();
        printf("=== survey-baseline pass %d complete ===\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
