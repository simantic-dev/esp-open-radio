/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Sweep 0x60031000..0x6003107c read-only and report each offset's value.
// Repeats forever, a beat apart, flagging anything that changes on its own
// (a free-running counter) vs. anything static. See
// docs/measured-behaviour.md, "Experiment: sweep 0x60031000-0x6003107c,
// read-only, twice".

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BASE 0x60031000u
#define NWORDS 32 // 0x60031000 .. 0x6003107c

void app_main(void)
{
    printf("sweep boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(500));

    uint32_t prev[NWORDS];
    int have_prev = 0;
    int pass = 0;

    while (1) {
        printf("--- pass %d ---\n", pass);
        fflush(stdout);
        for (int i = 0; i < NWORDS; i++) {
            uint32_t addr = BASE + i * 4;
            uint32_t v = *(volatile uint32_t *)addr;
            printf("pass %d 0x%08" PRIx32 " -> 0x%08" PRIx32 "%s\n", pass, addr, v,
                   (have_prev && v != prev[i]) ? " CHANGED" : "");
            fflush(stdout);
            prev[i] = v;
        }
        have_prev = 1;
        pass++;
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
}
