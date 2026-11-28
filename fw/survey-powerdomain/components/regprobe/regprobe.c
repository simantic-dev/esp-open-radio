/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
#include "regprobe.h"

#include <inttypes.h>
#include <stdio.h>

#include "esp_attr.h"
#include "esp_system.h"

// Distinguishes "we were mid-probe when this reset happened" from an
// unrelated reset (power-on, a panic somewhere else, a watchdog). RTC
// no-init memory survives the software reset a panic causes, but is cleared
// on power-on, so a stale value from a previous flash session can't be
// mistaken for a live probe run.
#define REGPROBE_MAGIC 0x50524231u // "PRB1"

typedef struct {
    uint32_t magic;
    uint32_t index;       // entry that was being read when this was last written
    uint32_t fault_count; // faults seen so far this run
} regprobe_state_t;

static RTC_NOINIT_ATTR regprobe_state_t s_state;

static uint32_t regprobe_read(const regprobe_entry_t *e)
{
    switch (e->width) {
    case REGPROBE_WIDTH_8:
        return *(volatile uint8_t *)(uintptr_t)e->address;
    case REGPROBE_WIDTH_16:
        return *(volatile uint16_t *)(uintptr_t)e->address;
    case REGPROBE_WIDTH_32:
    default:
        return *(volatile uint32_t *)(uintptr_t)e->address;
    }
}

void regprobe_run(void)
{
    size_t start;
    uint32_t fault_count;

    if (esp_reset_reason() == ESP_RST_PANIC && s_state.magic == REGPROBE_MAGIC) {
        // The previous boot faulted while reading regprobe_list[s_state.index].
        // Report that entry as faulted, then resume with the next one instead
        // of repeating it forever.
        if (s_state.index < regprobe_list_len) {
            const regprobe_entry_t *e = &regprobe_list[s_state.index];
            printf("PROBE\t%s\t0x%08" PRIx32 "\t%u\tFAULT\t-\n",
                   e->name, e->address, (unsigned)e->width);
        }
        start = s_state.index + 1;
        fault_count = s_state.fault_count + 1;
    } else {
        start = 0;
        fault_count = 0;
    }

    for (size_t i = start; i < regprobe_list_len; i++) {
        const regprobe_entry_t *e = &regprobe_list[i];

        // Record which entry is about to be read *before* reading it, so a
        // fault on this exact read is attributed correctly after reboot.
        s_state.magic = REGPROBE_MAGIC;
        s_state.index = i;
        s_state.fault_count = fault_count;

        uint32_t value = regprobe_read(e);

        printf("PROBE\t%s\t0x%08" PRIx32 "\t%u\tOK\t0x%08" PRIx32 "\n",
               e->name, e->address, (unsigned)e->width, value);
    }

    printf("PROBE_DONE\t%u\t%u\n", (unsigned)regprobe_list_len, (unsigned)fault_count);

    // Done cleanly: clear state so an unrelated later panic isn't
    // misattributed to a probe read.
    s_state.magic = 0;
}
