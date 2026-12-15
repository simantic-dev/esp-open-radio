/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Fine (0x100-granularity) sweep of the 0x6002E000-0x60039FFF gap, baseline
// state (no Bluetooth/Wi-Fi API called). See docs/measured-behaviour.md,
// "Experiment: fine sweep of the 0x6002E000-0x60039FFF gap".

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "regprobe.h"

void app_main(void)
{
    printf("survey-fine boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));

    int pass = 0;
    while (1) {
        printf("=== survey-fine pass %d ===\n", pass);
        fflush(stdout);
        regprobe_run();
        printf("=== survey-fine pass %d complete ===\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
