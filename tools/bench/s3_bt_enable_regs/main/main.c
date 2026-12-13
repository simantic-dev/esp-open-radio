/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Bench probe: which S3 clock/reset/power words change when the stock BT controller is initialised and enabled.
 * Prints each register (address, IDF header name, value) before esp_bt_controller_init, after it, and after enable.
 * Public ESP-IDF API only; the registers come from the S3 headers in soc/esp32s3/register/soc. */
#include <stdio.h>
#include <stdint.h>
#include "esp_bt.h"
#include "soc/system_reg.h"
#include "soc/syscon_reg.h"
#include "soc/rtc_cntl_reg.h"

#define R(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define DUMP(name) printf("%08x %-36s %08" PRIx32 "\n", (unsigned)(name), #name, R(name))

static void dump(const char *phase)
{
    printf("PHASE %s\n", phase);
    DUMP(SYSTEM_CPU_PERI_CLK_EN_REG);
    DUMP(SYSTEM_CPU_PERI_RST_EN_REG);
    DUMP(SYSTEM_PERIP_CLK_EN0_REG);
    DUMP(SYSTEM_PERIP_CLK_EN1_REG);
    DUMP(SYSTEM_PERIP_RST_EN0_REG);
    DUMP(SYSTEM_PERIP_RST_EN1_REG);
    DUMP(SYSTEM_BT_LPCK_DIV_INT_REG);
    DUMP(SYSTEM_BT_LPCK_DIV_FRAC_REG);
    DUMP(SYSTEM_CLOCK_GATE_REG);
    DUMP(SYSTEM_SYSCLK_CONF_REG);
    DUMP(SYSCON_WIFI_BB_CFG_REG);
    DUMP(SYSCON_WIFI_CLK_EN_REG);
    DUMP(SYSCON_WIFI_RST_EN_REG);
    DUMP(SYSCON_CLKGATE_FORCE_ON_REG);
    DUMP(RTC_CNTL_DIG_PWC_REG);
    DUMP(RTC_CNTL_DIG_ISO_REG);
    printf("END %s\n", phase);
    fflush(stdout);
}

void app_main(void)
{
    dump("before_init");
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_err_t e = esp_bt_controller_init(&cfg);
    printf("init returned %d\n", (int)e);
    dump("after_init");
    e = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    printf("enable returned %d\n", (int)e);
    dump("after_enable");
}
