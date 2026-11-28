/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* L0 diagnostic (INSTRUMENT: links the vendor controller on purpose, exempt from the link check): what does the vendor controller enable that our public
 * bring-up does not?
 *
 * Three states, one run:
 *   A  baseline, straight out of reset
 *   B  after our public sequence (power domain + BT periph clocks + PHY)
 *   C  after esp_bt_controller_init/enable
 *
 * Then diff A->B and B->C over the SYSTEM, SYSCON and RTC_CNTL clock/power
 * windows. Whatever appears only in B->C is what L0 is missing.
 *
 * This observes hardware STATE, not the blob's instruction stream -- the same
 * dump would result from any firmware that brought the core up. See
 * CONTRIBUTING.md, "Observing the vendor stack: where the line is".
 */
#include <inttypes.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_phy_init.h"
#include "esp_bt.h"
#include "esp_private/periph_ctrl.h"
#include "soc/periph_defs.h"

static const char *TAG = "clkdiff";

#define SYSTEM_BASE   0x600c0000u
#define SYSCON_BASE   0x60026000u
#define RTCCNTL_BASE  0x60008000u
#define BLECORE_BASE  0x60031000u

typedef struct { const char *name; uint32_t base; uint32_t len; } window_t;

/* Word counts chosen to cover each block's clock/power configuration. */
static const window_t WINDOWS[] = {
    { "SYSTEM",  SYSTEM_BASE,  0x40 },
    { "SYSCON",  SYSCON_BASE,  0x20 },
    { "RTCCNTL", RTCCNTL_BASE, 0x50 },
    { "BLECORE", BLECORE_BASE, 0x10 },
};
#define NWIN (sizeof(WINDOWS)/sizeof(WINDOWS[0]))
#define MAXW 0x50

static uint32_t snap[3][NWIN][MAXW];

static void capture(int state)
{
    for (unsigned w = 0; w < NWIN; w++)
        for (uint32_t i = 0; i < WINDOWS[w].len; i++)
            snap[state][w][i] = *(volatile uint32_t *)(WINDOWS[w].base + i * 4);
}

static void diff(const char *label, int from, int to)
{
    printf("\n=== DIFF %s ===\n", label);
    int n = 0;
    for (unsigned w = 0; w < NWIN; w++) {
        for (uint32_t i = 0; i < WINDOWS[w].len; i++) {
            uint32_t a = snap[from][w][i], b = snap[to][w][i];
            if (a == b) continue;
            printf("  %-8s +0x%03" PRIx32 " (0x%08" PRIx32 ")  0x%08" PRIx32 " -> 0x%08" PRIx32 "  changed:0x%08" PRIx32 "\n",
                   WINDOWS[w].name, i * 4, WINDOWS[w].base + i * 4, a, b, a ^ b);
            n++;
        }
    }
    if (!n) printf("  (no change)\n");
    printf("=== END %s (%d registers) ===\n", label, n);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== L0 clock/power diff ===");

    capture(0);
    printf("A: baseline               BLECORE VERSION=0x%08" PRIx32 "\n", snap[0][3][1]);

    /* B: our public bring-up */
    esp_wifi_bt_power_domain_on();
    periph_module_enable(PERIPH_WIFI_BT_COMMON_MODULE);
    periph_module_enable(PERIPH_BT_MODULE);
    periph_module_enable(PERIPH_BT_BASEBAND_MODULE);
    periph_module_enable(PERIPH_BT_LC_MODULE);
    esp_phy_enable(PHY_MODEM_BT);
    capture(1);
    printf("B: after our bring-up     BLECORE VERSION=0x%08" PRIx32 "\n", snap[1][3][1]);

    /* C: vendor controller, public API only */
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_bt_controller_init(&cfg);
    printf("esp_bt_controller_init  -> %s\n", esp_err_to_name(err));
    if (err == ESP_OK) {
        err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
        printf("esp_bt_controller_enable-> %s\n", esp_err_to_name(err));
    }
    capture(2);
    printf("C: after vendor enable    BLECORE VERSION=0x%08" PRIx32 "\n", snap[2][3][1]);

    diff("A->B  (our public bring-up)", 0, 1);
    diff("B->C  (what the vendor adds)", 1, 2);

    printf("\nDIFF_DONE\n");
    while (1) vTaskDelay(pdMS_TO_TICKS(1000));
}
