/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Sanity check: read a known, public, non-zero register (SYSTEM_DATE_REG,
// DR_REG_SYSTEM_BASE + 0xFFC = 0x600c0ffc, from the public esp-idf
// soc/system_reg.h header) to prove the read/print pipeline itself isn't
// the reason the 0x60031000 window came back all zero. See
// docs/measured-behaviour.md, "Sanity check: is the read/print pipeline
// itself trustworthy?".

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SYSTEM_DATE_REG 0x600c0ffcu
#define BLE_BASE 0x60031000u

void app_main(void)
{
    printf("sanity boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(500));

    int pass = 0;
    while (1) {
        uint32_t date = *(volatile uint32_t *)SYSTEM_DATE_REG;
        uint32_t ble0 = *(volatile uint32_t *)BLE_BASE;
        printf("pass %d SYSTEM_DATE_REG(0x%08x) -> 0x%08" PRIx32
               "   BLE_BASE(0x%08x) -> 0x%08" PRIx32 "\n",
               pass, SYSTEM_DATE_REG, date, BLE_BASE, ble0);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
}
