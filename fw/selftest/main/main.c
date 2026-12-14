/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* The open controller, running. One binary, every layer we have, pass or fail.
 *
 * This is not another probe. It is the thing itself: it brings the ESP32-C3's
 * RW-BLE core up from cold, arms the radio, builds Exchange Memory, runs the
 * timebase, and reports each layer's state -- with no Espressif Bluetooth
 * controller linked anywhere in the image. tools/verify_no_bt_link.sh is part of
 * the build for exactly that reason.
 *
 * The layering is docs/architecture.md's:
 *
 *   L0  power domains, clocks, the core answers on VERSION
 *   L1  Exchange Memory allocated and the mapping table programmed
 *   L3  timebase: the half-slot clock, checked against an independent clock
 *   L5  the vendor PHY, armed under our own bring-up
 *
 * L2, the interrupt path, is validated by experiments/irq and is not duplicated here --
 * nothing in this program provokes an interrupt, so a green line for it would
 * be measuring nothing.
 *
 * L4, the scheduler, is deliberately absent. It does not work, we know exactly
 * where it stops, and printing a green line for it would be a lie. What this
 * program does instead is establish that everything it depends on is sound, so
 * that when L4 is solved there is no ambiguity about which layer was at fault.
 *
 * ON THE RADIO. esp_phy_enable() arms libphy.a, the vendor RADIO blob. That is
 * intentional and permanent: the part this project replaces is the
 * CONTROLLER (libbtdm_app.a), not the analog front end. An open link layer on a
 * vendor PHY is the goal.
 */
#include <inttypes.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_phy_init.h"
#include "nvs_flash.h"
#include "blecore.h"

static const char *TAG = "openble";

static unsigned passed, failed;

static void verdict(const char *layer, const char *what, bool ok)
{
    if (ok) { passed++; } else { failed++; }
    ESP_LOGI(TAG, "[%s] %-44s %s", layer, what, ok ? "PASS" : "FAIL");
}

/* ---- L0 ---- */
static bool l0_core(void)
{
    uint32_t cold = blecore_version();
    esp_err_t err = blecore_bringup();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "  bring-up failed: %s", esp_err_to_name(err));
        return false;
    }
    uint32_t raw = blecore_version();
    blecore_version_t v = blecore_version_decode(raw);
    ESP_LOGI(TAG, "  VERSION %08" PRIx32 " before, %08" PRIx32 " after"
                  "  (RW-BLE v%u.%u, upg %u, build %u)",
             cold, raw, v.typ, v.rel, v.upg, v.build);
    return raw == BLECORE_VERSION_EXPECTED;
}

/* ---- L1 ---- */
static bool l1_em(void)
{
    if (blecore_em_init() != ESP_OK) {
        return false;
    }
    return blecore_em_selftest();
}

/* ---- L3 ----
 *
 * The half-slot clock is checked against esp_timer, which is an independent
 * clock domain -- otherwise we would only be proving the counter is
 * self-consistent. One second of wall time should be 3200 half-slots of
 * 312.5 us. A 2% band is loose enough not to be flaky and tight enough that a
 * wrong unit (625 us, or 1 us) misses it by a factor of two or more.
 */
static bool l3_timebase(void)
{
    blecore_time_t a, b;
    if (!blecore_time_now(&a)) {
        ESP_LOGE(TAG, "  capture handshake never completed");
        return false;
    }

    int64_t w0 = esp_timer_get_time();
    vTaskDelay(pdMS_TO_TICKS(1000));
    int64_t w1 = esp_timer_get_time();

    if (!blecore_time_now(&b)) {
        return false;
    }

    uint32_t ticks = (b.halfslot - a.halfslot) & 0x07ffffffu;
    int64_t  wall  = w1 - w0;
    double   us_per_tick = (double)wall / (double)ticks;
    double   err = (us_per_tick - 312.5) / 312.5 * 100.0;

    ESP_LOGI(TAG, "  %" PRIu32 " half-slots in %" PRId64 " us  ->  %.4f us/tick"
                  "  (%.2f%% from 312.5)", ticks, wall, us_per_tick, err);
    ESP_LOGI(TAG, "  fine counter sample: %u then %u (counts DOWN from 624)",
             a.fine, b.fine);

    return err > -2.0 && err < 2.0 && a.fine <= 624u && b.fine <= 624u;
}

/* ---- L5 ---- */
#ifndef OPENBLE_SKIP_PHY
static bool l5_phy(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "  nvs_flash_init: %s -- the PHY loads calibration from NVS",
                 esp_err_to_name(err));
        return false;
    }

    /* Before today this never returned: our L0 left the WiFi/modem power domain
     * forced down and isolated, and the PHY lives there. If this line is reached
     * at all, the domain is right. */
    int64_t t0 = esp_timer_get_time();
    esp_phy_enable(PHY_MODEM_BT);
    int64_t t1 = esp_timer_get_time();

    ESP_LOGI(TAG, "  esp_phy_enable(PHY_MODEM_BT) returned in %" PRId64 " us", t1 - t0);
    return true;
}
#endif

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "================================================");
    ESP_LOGI(TAG, " esp-open-radio -- open controller self-test");
    ESP_LOGI(TAG, " no Espressif BT controller is linked in this image");
    ESP_LOGI(TAG, "================================================");

    verdict("L0", "core out of reset, VERSION as expected", l0_core());
    verdict("L1", "Exchange Memory allocated and mapped",   l1_em());
    verdict("L3", "half-slot timebase within 2% of 312.5us", l3_timebase());
#ifdef OPENBLE_SKIP_PHY
    /* The PHY blob spins on analog radio registers that no simulator models, so
     * arming it under sim wedges the run rather than failing it. This is the one
     * layer that is bench-only, and skipping it is a statement about the
     * simulator, not about the firmware. */
    ESP_LOGW(TAG, "[L5] SKIPPED -- the vendor PHY is bench-only (no analog model)");
#else
    verdict("L5", "vendor PHY armed under our own bring-up", l5_phy());
#endif

    ESP_LOGI(TAG, "================================================");
    ESP_LOGI(TAG, " %u passed, %u failed", passed, failed);
    ESP_LOGW(TAG, " L4 (scheduler) is NOT tested here: it does not work.");
    ESP_LOGW(TAG, " Ringing +0x100 with bit 31 is ACKNOWLEDGED -- INTRAW bits 0");
    ESP_LOGW(TAG, " and 8, and +0x2cc bit 5 toggles and holds -- but +0x104 never");
    ESP_LOGW(TAG, " loads, so the entry is never fetched. Everything it depends");
    ESP_LOGW(TAG, " on is above and passing.");
    ESP_LOGI(TAG, "================================================");

    /* Leave the core up and the clock running, so the board is a live target
     * for whatever comes next rather than a spent one. */
    while (1) {
        blecore_time_t t;
        if (blecore_time_now(&t)) {
            ESP_LOGI(TAG, "alive -- half-slot %" PRIu32 ", fine %u", t.halfslot, t.fine);
        }
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
