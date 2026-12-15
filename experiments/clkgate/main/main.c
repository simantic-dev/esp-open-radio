/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Sweep 0x60031000..0x6003107c read-only, once with the BT peripheral clock
// left at its reset default, then again after calling periph_module_enable()
// on PERIPH_BT_MODULE / PERIPH_WIFI_BT_COMMON_MODULE / PERIPH_BT_BASEBAND_MODULE
// / PERIPH_BT_LC_MODULE (all public esp-idf soc/periph_defs.h entries, used
// through the public esp_private/periph_ctrl.h API) to see whether
// clock-gating explains the all-zero readback. See
// docs/measured-behaviour.md, "Experiment: does enabling the public BT
// peripheral clocks change the readback?".

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_private/periph_ctrl.h"
#include "soc/periph_defs.h"

#define BASE 0x60031000u
#define NWORDS 32 // 0x60031000 .. 0x6003107c

static void sweep(const char *label, int pass)
{
    for (int i = 0; i < NWORDS; i++) {
        uint32_t addr = BASE + i * 4;
        uint32_t v = *(volatile uint32_t *)addr;
        printf("%s pass %d 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", label, pass, addr, v);
        fflush(stdout);
    }
}

void app_main(void)
{
    printf("clkgate boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(500));

    printf("--- before periph_module_enable ---\n");
    fflush(stdout);
    sweep("pre", 0);

    printf("enabling PERIPH_BT_MODULE, PERIPH_WIFI_BT_COMMON_MODULE, PERIPH_BT_BASEBAND_MODULE, PERIPH_BT_LC_MODULE\n");
    fflush(stdout);
    periph_module_enable(PERIPH_BT_MODULE);
    periph_module_enable(PERIPH_WIFI_BT_COMMON_MODULE);
    periph_module_enable(PERIPH_BT_BASEBAND_MODULE);
    periph_module_enable(PERIPH_BT_LC_MODULE);
    vTaskDelay(pdMS_TO_TICKS(50));

    printf("--- after periph_module_enable ---\n");
    fflush(stdout);

    int pass = 0;
    while (1) {
        sweep("post", pass);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
