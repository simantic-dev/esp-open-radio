/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* advDelay (Vol 6 Part B 4.4.2.2.1): 0-10 ms per advertising event, and it varies with the random word. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include "blecore_adv.h"

int main(void)
{
    unsigned seen[33] = { 0 }; uint32_t r = 12345u;
    for (unsigned i = 0; i < 10000u; i++) {
        r = r * 1664525u + 1013904223u;
        uint32_t d = blecore_adv_delay_hs(r);
        assert(d * 3125u <= 100000u);   /* half-slots of 312.5 us: at most 10 ms */
        seen[d]++;
    }
    for (unsigned d = 0; d < 33u; d++) { assert(seen[d]); }   /* every value 0..32 occurs: the delay varies over the whole range */
    assert(blecore_adv_delay_hs(0xffffffffu) <= 32u);
    printf("adv host tests passed\n");
    return 0;
}
