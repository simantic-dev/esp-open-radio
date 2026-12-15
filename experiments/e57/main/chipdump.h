/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E58: whole-chip register snapshot, printed as "addr value" lines.
 * Two passes ~10 ms apart; a word that differs between passes is volatile
 * and printed with a '~' so the diff can ignore it. Ranges are E26's
 * (0x60000000..0x6004ffff, 0x600c0000..0x600cffff), skipping the USB
 * Serial/JTAG block that is our own console. Same file in experiments/e58v and experiments/e58o. */
#include <stdio.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static void chip_dump(const char *tag)
{
    static const struct { uint32_t a, b; } RANGE[] = {
        { 0x60000000u, 0x60050000u }, { 0x600c0000u, 0x600d0000u },
    };
    static uint32_t s1[256], s2[256];
    printf("=== DUMP BEGIN %s ===\n", tag);
    unsigned nz = 0, vol = 0;
    for (unsigned r = 0; r < 2u; r++) {
        for (uint32_t base = RANGE[r].a; base < RANGE[r].b; base += 0x400u) {
            if (base == 0x60043000u) { continue; }
            for (unsigned k = 0; k < 256u; k++) { s1[k] = *(volatile uint32_t *)(base + k * 4u); }
            vTaskDelay(pdMS_TO_TICKS(10));
            for (unsigned k = 0; k < 256u; k++) { s2[k] = *(volatile uint32_t *)(base + k * 4u); }
            for (unsigned k = 0; k < 256u; k++) {
                if (s1[k] == 0u && s2[k] == 0u) { continue; }
                if (s1[k] != s2[k]) { printf("%08lx ~%08lx\n", (unsigned long)(base + k * 4u), (unsigned long)s2[k]); vol++; }
                else { printf("%08lx %08lx\n", (unsigned long)(base + k * 4u), (unsigned long)s1[k]); nz++; }
            }
        }
    }
    printf("=== DUMP END %s: %u stable nonzero, %u volatile ===\n", tag, nz, vol);
}
