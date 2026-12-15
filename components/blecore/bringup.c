/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
#include "blecore.h"
#include "blecore_regs.h"

#include "esp_log.h"
#include "esp_private/periph_ctrl.h"
#include "soc/periph_defs.h"
#include "soc/rtc.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/system_reg.h"
#include "esp_rom_sys.h"
#include "hal/misc.h"

static const char *TAG = "blecore";

uint32_t blecore_version(void)
{
    return blecore_rd(BLECORE_O_VERSION);
}

blecore_version_t blecore_version_decode(uint32_t raw)
{
    return (blecore_version_t){
        .typ   = (raw >> 24) & 0xff,
        .rel   = (raw >> 16) & 0xff,
        .upg   = (raw >> 8) & 0xff,
        .build = raw & 0xff,
    };
}

/* TRM 6.2.4.3: "Wi-Fi and Bluetooth LE can only work when CPU_CLK uses PLL_CLK
 * as its clock source." A build configured for XTAL or RC_FAST fails in a way
 * that looks like dead hardware, so check rather than assume. */
static bool cpu_on_pll(void)
{
    rtc_cpu_freq_config_t cfg;
    rtc_clk_cpu_freq_get_config(&cfg);
    return cfg.source == SOC_CPU_CLK_SRC_PLL;
}

esp_err_t blecore_bringup(void)
{
    if (!cpu_on_pll()) {
        ESP_LOGE(TAG, "CPU is not sourced from PLL; the radio cannot work (TRM 6.2.4.3)");
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "bring-up: cpu on PLL");   /* E106 marker: the read below precedes powering the BT domain */
    ESP_LOGI(TAG, "VERSION before bring-up: 0x%08" PRIx32, blecore_version());
    ESP_LOGI(TAG, "bring-up: version read done");   /* E106 marker */

    /* 1. Power the BT and WiFi domains and take both out of isolation.
     *
     * CORRECTION. This used to clear only the BT pair, on the stated grounds
     * that WIFI_FORCE_PD/WIFI_FORCE_ISO were "already clear" at reset from a
     * measured DIG_PWC=0x00000800, DIG_ISO=0x00400080. That reading was wrong.
     * experiments/phyup photographs both registers cold on this board and gets
     * DIG_PWC=0x00020800 (bit 17, WIFI_FORCE_PD, SET) and DIG_ISO=0x10400080
     * (bit 28, WIFI_FORCE_ISO, SET), and esp_bt_controller_init() clears exactly
     * those two along with the BT pair.
     *
     * It matters because the PHY lives in the WiFi/modem domain, not the BT one.
     * With that domain powered down and isolated, esp_phy_enable() spins forever
     * inside the blob waiting on analog registers that cannot answer -- which is
     * the hang recorded against L5. Clearing all four is what makes the vendor
     * PHY come up under our own firmware. */
    CLEAR_PERI_REG_MASK(RTC_CNTL_DIG_PWC_REG,
                        RTC_CNTL_BT_FORCE_PD | RTC_CNTL_WIFI_FORCE_PD);
    CLEAR_PERI_REG_MASK(RTC_CNTL_DIG_ISO_REG,
                        RTC_CNTL_BT_FORCE_ISO | RTC_CNTL_WIFI_FORCE_ISO);

    /* 2. Peripheral clocks. */
    periph_module_enable(PERIPH_WIFI_BT_COMMON_MODULE);
    periph_module_enable(PERIPH_BT_MODULE);
    periph_module_enable(PERIPH_BT_BASEBAND_MODULE);
    periph_module_enable(PERIPH_BT_LC_MODULE);

    /* 3. The BT low-power clock: 40 MHz XTAL / 40 = 1 MHz.
     *
     * The RW-BLE IP documents this ordering as mandatory -- the core's clock
     * must be selected before the core is enabled (see docs/rw-ble-registers.md,
     * "Documented procedures"). The C3's version of that control is this pair. */
#if CONFIG_IDF_TARGET_ESP32C3   /* the S3's soc headers define no BT_LPCK registers (E169) */
    REG_WRITE(SYSTEM_BT_LPCK_DIV_INT_REG, 40);
    CLEAR_PERI_REG_MASK(SYSTEM_BT_LPCK_DIV_FRAC_REG,
                        SYSTEM_LPCLK_SEL_8M | SYSTEM_LPCLK_SEL_RTC_SLOW |
                        SYSTEM_LPCLK_SEL_XTAL32K);
    SET_PERI_REG_MASK(SYSTEM_BT_LPCK_DIV_FRAC_REG, SYSTEM_LPCLK_SEL_XTAL);
#endif

    /* No esp_phy_enable() here. Measured: the digital core clocks up and answers
     * without the analog front end -- VERSION read identically either side of
     * the call (docs/measured-behaviour.md). So the PHY belongs at L5, where we
     * actually key the radio up, and L0-L4 link no vendor blob at all.
     *
     * This is not only tidiness. The PHY blob spins on radio registers nothing
     * has characterised yet, which hangs a simulator outright -- so keeping it
     * out of L0 is also what lets the same binary run on the bench and under
     * sim, which is the only way the two can be compared. */
    uint32_t raw = blecore_version();
    ESP_LOGI(TAG, "VERSION after clocks: 0x%08" PRIx32, raw);

    if (raw == 0) {
        ESP_LOGE(TAG, "core did not respond");
        return ESP_ERR_NOT_FOUND;
    }
    if (raw != BLECORE_VERSION_EXPECTED) {
        ESP_LOGW(TAG, "unexpected VERSION (expected 0x%08x)", BLECORE_VERSION_EXPECTED);
        return ESP_ERR_INVALID_RESPONSE;
    }

    blecore_version_t v = blecore_version_decode(raw);
    ESP_LOGI(TAG, "RW-BLE core up: TYP=0x%02x REL=0x%02x UPG=0x%02x BUILD=0x%02x",
             v.typ, v.rel, v.upg, v.build);
    return ESP_OK;
}
