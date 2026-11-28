/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E162: bring up the BLE clocks and power domains the way components/blecore/bringup.c does on the C3, then read the core at the C3 base. Reads only; writes nothing but the power-domain and clock enables. */
#include <stdio.h>
#include <stdint.h>
#include "esp_private/periph_ctrl.h"
#include "soc/periph_defs.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static void dump(const char *tag, uint32_t base)
{
    printf("%s base 0x%08x:", tag, (unsigned)base);
    for (int i = 0; i < 8; i++) { printf(" %08x", (unsigned)*(volatile uint32_t *)(base + 4u * i)); }
    printf("\n"); fflush(stdout);
}
void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(500));
    printf("=== s3 core probe ===\n");
    dump("before C3-offset ", 0x60031000u);
    dump("before BT_BASE   ", 0x60011000u);
    printf("DIG_PWC 0x%08x DIG_ISO 0x%08x (before)\n", (unsigned)REG_READ(RTC_CNTL_DIG_PWC_REG), (unsigned)REG_READ(RTC_CNTL_DIG_ISO_REG));
    CLEAR_PERI_REG_MASK(RTC_CNTL_DIG_PWC_REG, RTC_CNTL_BT_FORCE_PD | RTC_CNTL_WIFI_FORCE_PD);
    CLEAR_PERI_REG_MASK(RTC_CNTL_DIG_ISO_REG, RTC_CNTL_BT_FORCE_ISO | RTC_CNTL_WIFI_FORCE_ISO);
    periph_module_enable(PERIPH_WIFI_BT_COMMON_MODULE);
    periph_module_enable(PERIPH_BT_MODULE);
    periph_module_enable(PERIPH_BT_BASEBAND_MODULE);
    periph_module_enable(PERIPH_BT_LC_MODULE);
    printf("DIG_PWC 0x%08x DIG_ISO 0x%08x (after)\n", (unsigned)REG_READ(RTC_CNTL_DIG_PWC_REG), (unsigned)REG_READ(RTC_CNTL_DIG_ISO_REG));
    vTaskDelay(pdMS_TO_TICKS(50));
    dump("after  C3-offset ", 0x60031000u);
    dump("after  BT_BASE   ", 0x60011000u);
    printf("=== probe done ===\n");
    for (;;) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
