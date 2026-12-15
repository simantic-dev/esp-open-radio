/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Open PHY, step 0 (issue #52): bracket the vendor PHY bring-up so a simulator access log can be cut at it.
 * phytrace_mark is written 1 before esp_phy_enable(PHY_MODEM_BT), 2 after it returns and 3 two seconds later; run under
 * `sim --trace-memory phytrace_mark --trace-memory 0x60000000:0xd0000` and decode with tools/trace/phytrace_decode.py.
 * Stored calibration is off (sdkconfig.defaults), so each boot is a full calibration. No vendor controller is linked.
 * On silicon it prints the resting state before the call and 2 s after it as SNAP lines (M address before after; A block register
 * before after). */
#include <inttypes.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_phy_init.h"
#include "esp_private/regi2c_ctrl.h"
#include "soc/soc.h"
#include "blecore.h"
#include "phy_addrs.h"
#ifdef PHYTRACE_SILICON
/* Silicon access capture with the trigger tracer of experiments/e57 (E68, E79), two boots of one image: boot 1 keeps a per-address table
 * of every load and store in 0x60000000..0x6003ffff across the call, then restarts; boot 2 logs every store to the analog-I2C
 * command register 0x6000e004. Build with PHYTRACE_SILICON=1 in the environment. Not for the simulator. */
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "tracer.h"
static RTC_NOINIT_ATTR uint32_t s_boot2;
#define BOOT2 0x50485932u
#endif

volatile uint32_t phytrace_mark;

/* Resting state either side of the call, for silicon: the MMIO words of phy_addrs.h and registers 0..63 of the five analog-I2C
 * blocks the simulator log names (host 1, as E75 measured for block 0x62). Read back, not traced: the same answer whatever
 * firmware had programmed the radio. */
#define N_ADDR (sizeof phy_addrs / sizeof phy_addrs[0])
static const uint8_t ana_blocks[] = { 0x62, 0x63, 0x64, 0x67, 0x6b };
static uint32_t s_mmio[2][N_ADDR];
static uint8_t s_ana[2][sizeof ana_blocks][64];

static void snap(int k)
{
    for (size_t b = 0; b < sizeof ana_blocks; b++) { for (int r = 0; r < 64; r++) { s_ana[k][b][r] = regi2c_ctrl_read_reg(ana_blocks[b], 1, r); } }
    for (size_t i = 0; i < N_ADDR; i++) { s_mmio[k][i] = REG_READ(phy_addrs[i]); }
}

void app_main(void)
{
    printf("phytrace boot\n");
    if (blecore_bringup() != ESP_OK) { printf("phytrace: bringup failed\n"); return; }
    snap(0);
#ifdef PHYTRACE_SILICON
    bool boot2 = s_boot2 == BOOT2; s_boot2 = 0;
    fflush(stdout); vTaskDelay(pdMS_TO_TICKS(200));
    esp_log_level_set("*", ESP_LOG_NONE);   /* the PHY's log lines would go through the watched console (E79) */
    trace_install();
    if (boot2) { trace_arm_n(0, 0x6000e004u, 4u); } else { trace_table_mode = 1u; trace_arm_rw(0, 0x60000000u, 0x40000u); }
#endif
    phytrace_mark = 1;
    int64_t t0 = esp_timer_get_time();
    esp_phy_enable(PHY_MODEM_BT);
    int64_t t1 = esp_timer_get_time();
#ifdef PHYTRACE_SILICON
    trace_disarm();
#endif
    phytrace_mark = 2;
    printf("phytrace: libphy %s, esp_phy_enable %" PRId64 " us\n", get_phy_version_str(), t1 - t0);
    vTaskDelay(pdMS_TO_TICKS(2000));
    phytrace_mark = 3;
    snap(1);
#ifdef PHYTRACE_SILICON
    if (!boot2) {
        const trace_tab_t *tb = trace_table();
        printf("TAB BEGIN %lu addresses, overflow %lu (addr loads stores changes v_first v_last)\n", (unsigned long)trace_table_count(), (unsigned long)trace_table_overflow());
        for (uint32_t k = 0; k < trace_table_count(); k++) {
            printf("TAB %08" PRIx32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %08" PRIx32 " %08" PRIx32 "\n", tb[k].addr, tb[k].loads, tb[k].stores, tb[k].changes, tb[k].v_first, tb[k].v_last);
        }
        printf("TAB END\n"); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(500));
        s_boot2 = BOOT2; esp_restart();
    }
    const trace_rec_t *tr = trace_ring();
    printf("I2C BEGIN %lu stores, dropped %lu\n", (unsigned long)trace_count(), (unsigned long)trace_dropped());
    for (uint32_t i = 0; i < trace_count() && i < trace_cap(); i++) { printf("I2C %08" PRIx32 "\n", tr[i].val); }
    printf("I2C END\n");
#endif
    for (;;) {   /* repeated: a USB console loses the first second after a reset */
        for (size_t i = 0; i < N_ADDR; i++) { printf("SNAP M %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n", phy_addrs[i], s_mmio[0][i], s_mmio[1][i]); }
        for (size_t b = 0; b < sizeof ana_blocks; b++) {
            for (int r = 0; r < 64; r++) { printf("SNAP A %02x %2d %02x %02x\n", ana_blocks[b], r, s_ana[0][b][r], s_ana[1][b][r]); }
        }
        printf("PHYTRACE_DONE\n");
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
