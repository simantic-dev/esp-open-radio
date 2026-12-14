/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Open PHY (issue #52): bringing the C3's radio up with our own register writes, as a baseline for understanding. Everything here
 * comes from "write X, read what the silicon does"; the vendor PHY is called only where an arm says so, as the reference state.
 * Build with OWNPHY_ARM=<n> in the environment:
 *   11..14  cold start, in software? The analog-I2C blocks keep their state across a chip reset (E174). Put them in the vendor's
 *      resting state, then pulse ONE published power control for 10 ms and read the blocks back: 11 modem power domain,
 *      12 BB_I2C force power-down, 13 TXRF_I2C and RFRX_PBUS off, 14 PLL_I2C off. One per run on purpose: with all four in one
 *      run the chip stopped answering and no reset over USB brought it back (E176), and which pulse did it is not known.
 *   3  our own first step, no vendor call: from cold (run arm 2 first), set the power bits the vendor's call leaves set, one at a
 *      time, and read the blocks after each: which bit makes which block answer, and does a block come back with old contents?
 *   4  the synthesiser, ourselves (T2): from cold, power bits on, the six fixed registers of block 0x62 as the vendor leaves them
 *      (E174), then for each of the three values register 0 takes (a8, c8, e8) write every code 0..255 to register 1, set bit 7
 *      of register 2 and read registers 2, 12, 5 and 7. What does register 12 say about a code?
 *   2  the same question for deep sleep: vendor state, sleep 2 s, read the blocks first thing after the wake. */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_phy_init.h"
#include "esp_private/regi2c_ctrl.h"
#include "esp_rom_sys.h"
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include "blecore.h"

static const uint8_t BLK[] = { 0x62, 0x63, 0x64, 0x67, 0x6b };   /* the blocks esp_phy_enable talks to (E175), host 1 (E75) */
#define NBLK (sizeof BLK)
#define NSNAP 8
static uint8_t s_ana[NSNAP][NBLK][32];
static uint32_t s_rtc[NSNAP][2];
static const char *s_tag[NSNAP];
static int s_n;

static void snap(const char *tag)
{
    s_tag[s_n] = tag; s_rtc[s_n][0] = REG_READ(RTC_CNTL_OPTIONS0_REG); s_rtc[s_n][1] = REG_READ(RTC_CNTL_ANA_CONF_REG);
    for (size_t b = 0; b < NBLK; b++) { for (int r = 0; r < 32; r++) { s_ana[s_n][b][r] = regi2c_ctrl_read_reg(BLK[b], 1, r); } }
    s_n++;
    printf("ownphy: stage %s read\n", tag); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(50));
}

static void print_all(void)
{
    for (int k = 0; k < s_n; k++) {
        printf("OWNPHY %s OPTIONS0 %08" PRIx32 " ANA_CONF %08" PRIx32 "\n", s_tag[k], s_rtc[k][0], s_rtc[k][1]);
        for (size_t b = 0; b < NBLK; b++) {
            printf("OWNPHY %s %02x:", s_tag[k], BLK[b]);
            for (int r = 0; r < 32; r++) { printf(" %02x", s_ana[k][b][r]); }
            printf("\n");
        }
    }
    printf("OWNPHY_DONE\n");
}

#if OWNPHY_ARM == 4
#define PLL 0x62
static uint8_t s_sweep[3][256][4];
static void wr(uint8_t reg, uint8_t v) { regi2c_ctrl_write_reg(PLL, 1, reg, v); }
static uint8_t rd(uint8_t reg) { return regi2c_ctrl_read_reg(PLL, 1, reg); }
static void sweep(void)
{
    static const uint8_t band[3] = { 0xa8, 0xc8, 0xe8 };
    wr(3, 0x7f); wr(4, 0x3f); wr(8, 0x00); wr(9, 0x02); wr(10, 0xf0); wr(11, 0x68);
    for (int b = 0; b < 3; b++) {
        wr(0, band[b]);
        for (int c = 0; c < 256; c++) {
            wr(1, (uint8_t)c); wr(2, 0x88); esp_rom_delay_us(200);
            s_sweep[b][c][0] = rd(2); s_sweep[b][c][1] = rd(12); s_sweep[b][c][2] = rd(5); s_sweep[b][c][3] = rd(7);
        }
    }
}
#endif

static void pulse(uint32_t reg, uint32_t set, uint32_t clr)   /* 10 ms with `set` set and `clr` cleared, then the word as it was */
{
    uint32_t was = REG_READ(reg);
    REG_WRITE(reg, (was | set) & ~clr); vTaskDelay(pdMS_TO_TICKS(10)); REG_WRITE(reg, was); vTaskDelay(pdMS_TO_TICKS(10));
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(1500));   /* a USB console loses the first second after a reset */
    printf("ownphy arm %d, reset reason %d, wake cause %d\n", OWNPHY_ARM, (int)esp_reset_reason(), (int)esp_sleep_get_wakeup_cause());
    if (blecore_bringup() != ESP_OK) { printf("ownphy: bringup failed\n"); return; }
#if OWNPHY_ARM == 2
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) { snap("after-sleep"); for (;;) { print_all(); vTaskDelay(pdMS_TO_TICKS(3000)); } }
#endif
    snap("boot");
#if OWNPHY_ARM == 3
    REG_SET_BIT(RTC_CNTL_ANA_CONF_REG, RTC_CNTL_PLL_I2C_PU); vTaskDelay(pdMS_TO_TICKS(10)); snap("pll-i2c");
    REG_SET_BIT(RTC_CNTL_ANA_CONF_REG, RTC_CNTL_CKGEN_I2C_PU); vTaskDelay(pdMS_TO_TICKS(10)); snap("ckgen-i2c");
    REG_SET_BIT(RTC_CNTL_ANA_CONF_REG, RTC_CNTL_RFRX_PBUS_PU); vTaskDelay(pdMS_TO_TICKS(10)); snap("rfrx-pbus");
    REG_SET_BIT(RTC_CNTL_ANA_CONF_REG, RTC_CNTL_TXRF_I2C_PU); vTaskDelay(pdMS_TO_TICKS(10)); snap("txrf-i2c");
    REG_SET_BIT(RTC_CNTL_OPTIONS0_REG, RTC_CNTL_BB_I2C_FORCE_PU); vTaskDelay(pdMS_TO_TICKS(10)); snap("bb-i2c");
    for (;;) { print_all(); vTaskDelay(pdMS_TO_TICKS(3000)); }
#elif OWNPHY_ARM == 4
    REG_SET_BIT(RTC_CNTL_ANA_CONF_REG, RTC_CNTL_PLL_I2C_PU | RTC_CNTL_CKGEN_I2C_PU | RTC_CNTL_RFRX_PBUS_PU | RTC_CNTL_TXRF_I2C_PU);
    REG_SET_BIT(RTC_CNTL_OPTIONS0_REG, RTC_CNTL_BB_I2C_FORCE_PU); vTaskDelay(pdMS_TO_TICKS(10)); snap("powered");
    sweep(); snap("swept");
    for (;;) {
        print_all();
        for (int b = 0; b < 3; b++) { for (int c = 0; c < 256; c++) { printf("SWEEP %d %02x  r2 %02x r12 %02x r5 %02x r7 %02x\n", b, c, s_sweep[b][c][0], s_sweep[b][c][1], s_sweep[b][c][2], s_sweep[b][c][3]); } }
        printf("SWEEP_DONE\n"); vTaskDelay(pdMS_TO_TICKS(3000));
    }
#endif
    esp_phy_enable(PHY_MODEM_BT);
    snap("vendor");
#if OWNPHY_ARM == 11
    pulse(RTC_CNTL_DIG_PWC_REG, RTC_CNTL_BT_FORCE_PD | RTC_CNTL_WIFI_FORCE_PD, 0); snap("modem-pd");   /* power only: isolation left alone */
#elif OWNPHY_ARM == 12
    pulse(RTC_CNTL_OPTIONS0_REG, RTC_CNTL_BB_I2C_FORCE_PD, RTC_CNTL_BB_I2C_FORCE_PU); snap("bb-i2c-pd");
#elif OWNPHY_ARM == 13
    pulse(RTC_CNTL_ANA_CONF_REG, 0, RTC_CNTL_TXRF_I2C_PU | RTC_CNTL_RFRX_PBUS_PU); snap("txrf-rfrx-off");
#elif OWNPHY_ARM == 14
    pulse(RTC_CNTL_ANA_CONF_REG, 0, RTC_CNTL_PLL_I2C_PU); snap("pll-i2c-off");
#endif
#if OWNPHY_ARM >= 11 && OWNPHY_ARM <= 14
    for (;;) { print_all(); vTaskDelay(pdMS_TO_TICKS(3000)); }
#elif OWNPHY_ARM == 2
    print_all(); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(300));
    esp_sleep_enable_timer_wakeup(2000000); esp_deep_sleep_start();
#endif
}
