/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Register-probe harness: read a fixed list of addresses at boot and print
// each one in a stable, machine-parseable line (docs/probe-output-format.md).
//
// A load from an unmapped address survives: on fault the panic handler
// reboots (CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT), and regprobe_run() resumes
// on the next probe rather than starting over, using state kept in RTC
// no-init memory (retained across a software reset, cleared on power-on).
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    REGPROBE_WIDTH_8 = 1,
    REGPROBE_WIDTH_16 = 2,
    REGPROBE_WIDTH_32 = 4,
} regprobe_width_t;

typedef struct {
    const char *name;      // short, stable identifier — no spaces/tabs
    uint32_t address;
    regprobe_width_t width;
} regprobe_entry_t;

// Defined in probe_list.c — edit that file to change what gets probed.
extern const regprobe_entry_t regprobe_list[];
extern const size_t regprobe_list_len;

// Runs the probe list from wherever it left off (see file comment above),
// printing one PROBE line per address plus a trailing PROBE_DONE line.
// Returns once the whole list has been read (or has faulted) without a
// pending reboot; never returns if a probe faults, since the fault itself
// triggers a reboot that resumes here.
void regprobe_run(void);

#ifdef __cplusplus
}
#endif
