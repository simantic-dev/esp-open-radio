/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// INSTRUMENT: links the vendor controller on purpose (exempt from the link check).
// Q1: does 0x60031004 (public RW-BLE VERSION offset, per
// docs/rw-ble-public-map.md) return a plausible core-identity word once the
// vendor BLE controller is actually clocked up, via its PUBLIC API
// (esp_bt_controller_init/enable)? Every prior sweep of this window
// (docs/measured-behaviour.md) was taken with the controller never brought
// up, and read all zero.
//
// Sequence:
//   1. read 0x60031000..0x6003103C before any BT init -- expect zero
//   2. esp_bt_controller_init() + esp_bt_controller_enable(ESP_BT_MODE_BLE)
//      (public esp_bt.h API, part of the sanctioned public-API surface --
//      see CONTRIBUTING.md / README.md; not a clean-room violation)
//   3. read the same window again
//   4. print both windows, clearly labelled, and decode 0x60031004 as
//      VERSION (TYP[31:24]/REL[23:16]/UPG[15:8]/BUILD[7:0])
//
// A fault on any read reboots and reprints (CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT,
// same mechanism used throughout fw/*); the pre-init sweep is already
// MEASURED safe (docs/measured-behaviour.md), so a fault can only come from
// the post-init sweep, and a reboot there just restarts this sequence rather
// than wedging the run.

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_bt.h"
#include "esp_timer.h"

#define WINDOW_START 0x60031000u
#define WINDOW_END   0x6003103Cu
#define VERSION_ADDR 0x60031004u

// Q2: the full window per docs/rw-ble-public-map.md, up to COEXIFCNTL0/1
// and BLEMPRIO0/1.
#define FULL_WINDOW_START 0x60031000u
#define FULL_WINDOW_END   0x600310FCu

// Q2: candidate offsets for BASETIMECNT (public +0x01C) -- read repeatedly
// with timestamps to see which one, if any, free-runs.
#define BASETIMECNT_PUBLIC_ADDR   0x6003101Cu
#define FINETIMECNT_PUBLIC_ADDR   0x60031020u
#define BASETIMECNT_SHIFTED_ADDR  0x6003100Cu // public -0x10
#define FINETIMECNT_SHIFTED_ADDR  0x60031010u // public -0x10

#define RD(a) (*(volatile uint32_t *)(a))

static void sweep_window(const char *label)
{
    for (uint32_t a = WINDOW_START; a <= WINDOW_END; a += 4) {
        printf("%s 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", label, a, RD(a));
        fflush(stdout);
    }
}

static void sweep_full_window(const char *label)
{
    for (uint32_t a = FULL_WINDOW_START; a <= FULL_WINDOW_END; a += 4) {
        printf("%s 0x%08" PRIx32 " -> 0x%08" PRIx32 "\n", label, a, RD(a));
        fflush(stdout);
    }
}

static void counter_check(const char *label, uint32_t addr, int n)
{
    for (int i = 0; i < n; i++) {
        int64_t t = esp_timer_get_time();
        uint32_t v = RD(addr);
        printf("%s 0x%08" PRIx32 " t=%" PRId64 "us -> 0x%08" PRIx32 "\n",
               label, addr, t, v);
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void decode_version(const char *label)
{
    uint32_t v = RD(VERSION_ADDR);
    printf("%s VERSION 0x60031004 = 0x%08" PRIx32
           "  TYP=0x%02" PRIx32 " REL=0x%02" PRIx32
           " UPG=0x%02" PRIx32 " BUILD=0x%02" PRIx32 "\n",
           label, v,
           (v >> 24) & 0xFFu, (v >> 16) & 0xFFu,
           (v >> 8) & 0xFFu, v & 0xFFu);
    fflush(stdout);
}

void app_main(void)
{
    printf("version-probe boot\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));

    printf("--- before BT controller init ---\n");
    fflush(stdout);
    sweep_window("pre-init");
    decode_version("pre-init");

    printf("calling esp_bt_controller_init() + esp_bt_controller_enable(ESP_BT_MODE_BLE)\n");
    fflush(stdout);

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_bt_controller_init(&cfg);
    printf("esp_bt_controller_init -> %d\n", err);
    fflush(stdout);

    if (err == ESP_OK) {
        err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
        printf("esp_bt_controller_enable -> %d\n", err);
        fflush(stdout);
    }

    vTaskDelay(pdMS_TO_TICKS(100));

    // Q2: full window dump, once.
    printf("--- Q2: full window 0x60031000-0x600310fc, post-init ---\n");
    fflush(stdout);
    sweep_full_window("post-init-full");

    // Q2: which offset actually free-runs -- public BASETIMECNT/FINETIMECNT
    // vs. the "-0x10 shift" hypothesis's candidates.
    printf("--- Q2: counter check, public offsets ---\n");
    fflush(stdout);
    counter_check("basetimecnt-public", BASETIMECNT_PUBLIC_ADDR, 8);
    counter_check("finetimecnt-public", FINETIMECNT_PUBLIC_ADDR, 8);
    printf("--- Q2: counter check, -0x10-shifted offsets ---\n");
    fflush(stdout);
    counter_check("basetimecnt-shifted", BASETIMECNT_SHIFTED_ADDR, 8);
    counter_check("finetimecnt-shifted", FINETIMECNT_SHIFTED_ADDR, 8);

    int pass = 0;
    while (1) {
        printf("=== version-probe pass %d ===\n", pass);
        fflush(stdout);
        sweep_window("post-init");
        decode_version("post-init");
        printf("=== version-probe pass %d complete ===\n", pass);
        fflush(stdout);
        pass++;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
