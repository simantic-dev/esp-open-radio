/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Baseline app: boots, prints, does nothing else. No Bluetooth is enabled.
// This is the known-good recovery image we can always reflash back to.

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void app_main(void)
{
    int count = 0;
    while (1) {
        printf("baseline alive: %d\n", count++);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
