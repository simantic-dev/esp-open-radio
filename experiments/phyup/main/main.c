/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Why does esp_phy_enable() never return, and what does the vendor do first?
 *
 * SCOPE, because it is easy to get this backwards. We INTEND to use the vendor
 * PHY. libphy.a and libbtdm_app.a are different blobs: what we replace is
 * the CONTROLLER, not the radio. Analog calibration and IQ tuning are
 * silicon-and-physics work with no protocol semantics in them, and every open
 * WiFi driver makes the same bargain. An open link layer on a vendor PHY is the
 * goal, not a compromise. This program is about making a PUBLIC API CALL WORK.
 * It is NOT a step towards reimplementing the PHY.
 *
 * WHAT THE FIRST TWO RUNS ESTABLISHED (see docs/measured-behaviour.md):
 *
 *   - esp_phy_enable(PHY_MODEM_BT) called on its own, with nothing else in the
 *     firmware and CONFIG_BT_ENABLED=y, never returns. So it is not experiments/sched's
 *     BT-disabled build configuration.
 *   - esp_phy_enable(PHY_MODEM_WIFI) hangs identically, after printing
 *     phy_version 1232. So it is not BT-specific either: the PHY cannot be
 *     brought up standalone at all, and the missing piece is a prerequisite.
 *   - Nothing else runs while it hangs -- not even a 1 Hz heartbeat on another
 *     task -- so it is spinning with interrupts disabled, which is what a wait
 *     on an analog register that never becomes ready looks like.
 *
 * THIS RUN. Stop guessing at the prerequisite and photograph it, which is the
 * method that produced the L0 bring-up sequence in the first place. Snapshot
 * RTC_CNTL and SYSTEM cold, let esp_bt_controller_init() run, snapshot again,
 * and diff. Then call esp_phy_enable() and see whether it now returns. Two
 * answers from one run: whether controller init is what the PHY is missing,
 * and, if so, exactly which power and clock bits it set to provide it.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE. Like experiments/vendordelta
 * and experiments/vendorem it is a measurement instrument, not part of the controller.
 * Do not run tools/verify_no_bt_link.sh against it; do not reuse it in
 * components/blecore.
 *
 * The watchdog is off (sdkconfig.defaults) so a hang stays readable instead of
 * turning into a boot loop.
 */
#include <inttypes.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_phy_init.h"
#include "esp_bt.h"
#include "nvs_flash.h"

static const char *TAG = "phyup";

#define RTC_BASE    0x60008000u
#define RTC_WORDS   128u                 /* 0x000..0x1FC */
#define SYS_BASE    0x600c0000u
#define SYS_WORDS   64u                  /* 0x000..0x0FC */

static uint32_t rtc_cold[RTC_WORDS], rtc_warm[RTC_WORDS];
static uint32_t sys_cold[SYS_WORDS], sys_warm[SYS_WORDS];

static volatile const char *step = "not started";
static volatile bool finished;

static void photograph(uint32_t base, uint32_t *into, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        into[i] = *(volatile uint32_t *)(uintptr_t)(base + i * 4u);
    }
}

/* RTC_CNTL has free-running counters that would otherwise swamp the diff. */
static bool noisy(uint32_t base, uint32_t off)
{
    if (base != RTC_BASE) {
        return false;
    }
    return off == 0x01c || off == 0x020 || off == 0x024 ||   /* time0/time1/update */
           off == 0x0c0 || off == 0x0c4;                     /* time low/high */
}

static void diff(const char *what, uint32_t base,
                 const uint32_t *cold, const uint32_t *warm, unsigned n)
{
    ESP_LOGI(TAG, "--- %s: what esp_bt_controller_init() changed ---", what);
    unsigned k = 0;
    for (unsigned i = 0; i < n; i++) {
        uint32_t off = i * 4u;
        if (noisy(base, off) || cold[i] == warm[i]) {
            continue;
        }
        printf("  +0x%03x: %08" PRIx32 " -> %08" PRIx32 "\n",
               (unsigned)off, cold[i], warm[i]);
        k++;
    }
    ESP_LOGI(TAG, "%u registers differ", k);
}

static void phy_task(void *arg)
{
    (void)arg;

    step = "nvs_flash_init";
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    ESP_LOGI(TAG, "nvs_flash_init: %s", esp_err_to_name(err));

    photograph(RTC_BASE, rtc_cold, RTC_WORDS);
    photograph(SYS_BASE, sys_cold, SYS_WORDS);

    step = "esp_bt_controller_init";
    ESP_LOGI(TAG, "calling esp_bt_controller_init() -- NOT enable ...");
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    err = esp_bt_controller_init(&cfg);
    ESP_LOGI(TAG, "esp_bt_controller_init: %s", esp_err_to_name(err));

    photograph(RTC_BASE, rtc_warm, RTC_WORDS);
    photograph(SYS_BASE, sys_warm, SYS_WORDS);
    diff("RTC_CNTL", RTC_BASE, rtc_cold, rtc_warm, RTC_WORDS);
    diff("SYSTEM",   SYS_BASE, sys_cold, sys_warm, SYS_WORDS);

    /* The question this run exists to answer. */
    step = "esp_phy_enable(PHY_MODEM_BT) after controller init";
    ESP_LOGI(TAG, "calling esp_phy_enable(PHY_MODEM_BT) ...");
    esp_phy_enable(PHY_MODEM_BT);
    ESP_LOGI(TAG, "esp_phy_enable RETURNED -- controller init WAS the missing "
                  "prerequisite, and the diff above says what it provided");

    step = "done";
    finished = true;
    vTaskDelete(NULL);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== what does the PHY need that we are not giving it? ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");

    xTaskCreate(phy_task, "phy", 4096, NULL, 5, NULL);

    for (unsigned i = 0; i < 15 && !finished; i++) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        ESP_LOGI(TAG, "  t+%us  phy task is at: %s", i + 1, step);
    }

    if (!finished) {
        ESP_LOGW(TAG, "STUCK at '%s' -- and with the watchdog off, so this is a "
                      "genuine spin, not a timeout.", step);
    }

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
