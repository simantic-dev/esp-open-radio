/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// The address list to probe. Edit this file to change what regprobe_run()
// reads — nothing elsewhere needs to change.
//
// The three entries below are placeholders from the public ESP32-C3 TRM
// (GPIO/UART peripheral bases), present only to exercise the harness end to
// end. Replace them with whatever addresses the current experiment needs.
//
// The commented-out entry demonstrates fault recovery: an unmapped address
// takes a LoadAccessFault, the panic handler reboots
// (CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT), and regprobe_run() resumes on the
// next entry rather than repeating the fault forever (see regprobe.c). This
// has been verified to fault correctly under `sim` (IRQ trace shows
// "LoadAccessFault enter"), but sim does not complete the panic/reboot path
// that follows — it hangs there rather than rebooting. That path is only
// confirmed on real hardware. Left disabled by default so the sim smoke
// test (tools/sim_smoke_test.sh) finishes.

#include "regprobe.h"
#include <stddef.h>

const regprobe_entry_t regprobe_list[] = {
    {"gpio_out", 0x60004004, REGPROBE_WIDTH_32},
    {"gpio_enable", 0x60004020, REGPROBE_WIDTH_32},
    {"uart0_status", 0x6000001C, REGPROBE_WIDTH_32},
    // {"unmapped_example", 0x90000000, REGPROBE_WIDTH_32},
};

const size_t regprobe_list_len = sizeof(regprobe_list) / sizeof(regprobe_list[0]);
