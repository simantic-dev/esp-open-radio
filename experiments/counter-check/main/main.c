/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Follow-up on the fine sweep: 0x60035000, 0x60035400, 0x60035800, 0x60035c00
// all read non-zero, increasing values in the coarse/fine surveys. Is this a
// free-running counter? Are the four addresses aliases of the same physical
// register, or four distinct live registers? See docs/measured-behaviour.md,
// "Experiment: is 0x60035000 a free-running counter?".

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"

#define RD(a) (*(volatile uint32_t *)(a))

void app_main(void)
{
    printf("counter-check boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));

    int pass = 0;
    while (1) {
        printf("=== counter-check pass %d ===\n", pass);
        fflush(stdout);

        // 1. Back-to-back reads of the same address, timestamped, to see if
        //    it's advancing with elapsed time (a counter) and at what rate.
        for (int i = 0; i < 8; i++) {
            int64_t t = esp_timer_get_time();
            uint32_t v = RD(0x60035000);
            printf("same-addr t=%" PRId64 "us 0x60035000 -> 0x%08" PRIx32 "\n", t, v);
            fflush(stdout);
        }

        // 2. Back-to-back reads of the four "alias" addresses seen in the
        //    fine sweep, timestamped, to see whether they track together
        //    (one physical counter, partially decoded/aliased) or differ
        //    structurally (four distinct live registers).
        uint32_t addrs[4] = {0x60035000u, 0x60035400u, 0x60035800u, 0x60035c00u};
        for (int i = 0; i < 4; i++) {
            int64_t t = esp_timer_get_time();
            uint32_t v = RD(addrs[i]);
            printf("alias t=%" PRId64 "us 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", t, addrs[i], v);
            fflush(stdout);
        }

        // 3. Full word-granularity sweep right around 0x60035000 and
        //    0x60035400 to see the real (not 0x100-strided) local shape.
        for (uint32_t a = 0x60034fe0u; a <= 0x60035040u; a += 4) {
            uint32_t v = RD(a);
            printf("word 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", a, v);
            fflush(stdout);
        }
        for (uint32_t a = 0x600353e0u; a <= 0x60035440u; a += 4) {
            uint32_t v = RD(a);
            printf("word 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", a, v);
            fflush(stdout);
        }

        printf("=== counter-check pass %d complete ===\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
