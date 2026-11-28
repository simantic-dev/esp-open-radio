/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* The core's timebase.
 *
 * Two counters, neither directly readable: a plain read returns 0 forever.
 * Software must pulse a capture handshake, which latches both at once, and only
 * then read them. Measured on our own board -- see docs/measured-behaviour.md,
 * "how is the core's timebase read, and in what units".
 *
 * Units are NOT what the RivieraWaves licensee datasheets document. They
 * describe BASETIMECNT as a 625 us slot counter and FINETIMECNT as a 1 us
 * up-counter. On the C3 both are wrong: BASETIMECNT ticks every 312.5 us (a
 * HALF-slot, measured at 312.5054 us over 5 s) and FINETIMECNT is a 0.5 us
 * DOWN-counter spanning 624..0. The two agree with each other -- 625 * 0.5 us
 * is exactly one base tick, and the fine counter reloads exactly once per base
 * tick -- and jointly disagree with the datasheet.
 */
#include "blecore.h"
#include "blecore_regs.h"

#include "esp_log.h"

static const char *TAG = "blecore";

/* Bounded so a wedged core cannot hang the caller. The handshake completes in
 * far less than this; the bound exists to fail loudly rather than spin. */
#define SAMP_SPIN_LIMIT 100000u

bool blecore_time_now(blecore_time_t *t)
{
    blecore_wr(BLECORE_O_BASETIMECNT,
               blecore_rd(BLECORE_O_BASETIMECNT) | BLECORE_BASETIME_SAMP);

    for (unsigned spins = 0; blecore_rd(BLECORE_O_BASETIMECNT) & BLECORE_BASETIME_SAMP; spins++) {
        if (spins > SAMP_SPIN_LIMIT) {
            ESP_LOGE(TAG, "timebase capture handshake did not complete");
            return false;
        }
    }

    t->halfslot = blecore_rd(BLECORE_O_BASETIMECNT) & BLECORE_BASETIME_MASK;
    t->fine     = blecore_rd(BLECORE_O_FINETIMECNT) & BLECORE_FINETIME_MASK;
    return true;
}

uint32_t blecore_time_elapsed_us(const blecore_time_t *a, const blecore_time_t *b)
{
    /* The two counters wrap on different scales -- halfslot counts up over 27
     * bits, fine counts DOWN within each half-slot -- and their product exceeds
     * 32 bits, so a single combined counter cannot be built in uint32 and left
     * to wrap on its own. Take the half-slot difference modulo 27 bits first,
     * then correct by the fine movement, which is signed and small. */
    uint32_t dslot = (b->halfslot - a->halfslot) & BLECORE_BASETIME_MASK;
    int32_t  dfine = (int32_t)a->fine - (int32_t)b->fine;   /* down-counter */

    int64_t half_us = (int64_t)dslot * BLECORE_FINE_PER_HALFSLOT + dfine;
    return (uint32_t)(half_us / 2);            /* half-us units -> us */
}
