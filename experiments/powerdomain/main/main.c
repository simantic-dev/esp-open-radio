/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Power domain experiment: periph_module_enable() only handles clock enable
// and reset de-assert. On this part the WiFi/BT digital logic also sits
// behind a power-domain switch in RTC_CNTL (RTC_CNTL_DIG_PWC_REG, public
// soc/rtc_cntl_reg.h: RTC_CNTL_WIFI_FORCE_PU/PD, RTC_CNTL_BT_FORCE_PU/PD),
// which periph_module_enable() does not touch. esp_wifi_bt_power_domain_on()
// (public, declared in esp_phy/include/esp_phy_init.h) is the sanctioned
// public API for that switch. Read the window and the raw RTC_CNTL_DIG_PWC_REG
// value before and after calling it.

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_phy_init.h"
#include "soc/rtc_cntl_reg.h"

#define BASE 0x60031000u
#define NWORDS 32 // 0x60031000 .. 0x6003107c

static void sweep(const char *label, int pass)
{
    for (int i = 0; i < NWORDS; i++) {
        uint32_t addr = BASE + i * 4;
        uint32_t v = *(volatile uint32_t *)addr;
        printf("%s pass %d 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", label, pass, addr, v);
        fflush(stdout);
    }
}

static void print_pwc(const char *label)
{
    uint32_t pwc = *(volatile uint32_t *)RTC_CNTL_DIG_PWC_REG;
    printf("%s RTC_CNTL_DIG_PWC_REG(0x%08x) -> 0x%08" PRIx32
           "  WIFI_FORCE_PU=%d WIFI_FORCE_PD=%d BT_FORCE_PU=%d BT_FORCE_PD=%d\n",
           label, RTC_CNTL_DIG_PWC_REG, pwc,
           (pwc & RTC_CNTL_WIFI_FORCE_PU) != 0,
           (pwc & RTC_CNTL_WIFI_FORCE_PD) != 0,
           (pwc & RTC_CNTL_BT_FORCE_PU) != 0,
           (pwc & RTC_CNTL_BT_FORCE_PD) != 0);
    fflush(stdout);
}

void app_main(void)
{
    printf("powerdomain boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(500));

    printf("--- before esp_wifi_bt_power_domain_on() ---\n");
    fflush(stdout);
    print_pwc("pre");
    sweep("pre", 0);

    printf("calling esp_wifi_bt_power_domain_on()\n");
    fflush(stdout);
    esp_wifi_bt_power_domain_on();
    vTaskDelay(pdMS_TO_TICKS(50));

    printf("--- after esp_wifi_bt_power_domain_on() ---\n");
    fflush(stdout);
    print_pwc("post");

    int pass = 0;
    while (1) {
        print_pwc("post");
        sweep("post", pass);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
