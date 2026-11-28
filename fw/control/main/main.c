/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Control experiment: does an address that the ESP32-C3 TRM's own published
// "Module/Peripheral Address Mapping" table (Table 3.3-3) marks "Reserved" in
// a *different*, much larger gap actually fault when read, on this board?
//
// Per the TRM (public document, fetched from documentation.espressif.com):
//   - 0x6002_E000 - 0x6003_9FFF is "Reserved" -- this is where our BLE-suspect
//     0x60031000 falls.
//   - 0x6004_4000 - 0x600B_FFFF is a second, much larger "Reserved" gap, with
//     no populated peripheral anywhere near the addresses we pick from it.
// If reads in the big gap fault while 0x60031000 does not, that means
// 0x60031000 IS decoded by something (a real block, currently answering
// zero) rather than "nothing here at all". If the big gap also reads zero
// with no fault, "no fault" tells us nothing on this bus, and "reads zero"
// is simply what this SoC's bus does for anything unanswered.
//
// Also re-reads SYSTEM_DATE_REG (known non-zero) as the standing sanity
// check on the read/print pipeline itself.

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SYSTEM_DATE_REG 0x600c0ffcu
#define BLE_SUSPECT 0x60031000u // TRM "Reserved" 0x6002E000-0x60039FFF

// Addresses picked from the TRM's other "Reserved" gap, 0x60044000-0x600BFFFF,
// far from any named peripheral in Table 3.3-3.
static const uint32_t CONTROL_ADDRS[] = {
    0x60050000u,
    0x60080000u,
    0x600b0000u,
    // Further out: addresses with no window at all in TRM Figure 3.2-1
    // (not memory, not peripheral bus, not any documented range).
    0x20000000u,
    0x80000000u,
};
#define NCONTROL (sizeof(CONTROL_ADDRS) / sizeof(CONTROL_ADDRS[0]))

static void read_and_print(const char *label, uint32_t addr)
{
    printf("about to read %s 0x%08" PRIx32 "\n", label, addr);
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300)); // let the line drain before a possible fault
    uint32_t v = *(volatile uint32_t *)addr;
    printf("%s 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", label, addr, v);
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));
}

void app_main(void)
{
    printf("control boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(500));

    int pass = 0;
    while (1) {
        printf("--- pass %d ---\n", pass);
        fflush(stdout);

        read_and_print("sanity(SYSTEM_DATE_REG)", SYSTEM_DATE_REG);
        read_and_print("ble_suspect", BLE_SUSPECT);
        for (unsigned i = 0; i < NCONTROL; i++) {
            read_and_print("control", CONTROL_ADDRS[i]);
        }

        printf("pass %d complete, no fault\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
}
