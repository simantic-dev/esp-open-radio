/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Step A: is the core's timebase running, how do we read it, and at what rate?
 *
 * This is the cheapest test that the engine we brought up in L0 is actually
 * ALIVE rather than merely answering identity reads, and it needs no Exchange
 * Memory, no radio and no PHY. If the clock does not tick, nothing built on top
 * of it could have worked, and we have learned that in the cheapest place.
 *
 * Three questions, and our two sources disagree about two of them:
 *
 *   Q1  Does the counter run at all with RWBLECNTL still 0? The public
 *       datasheet is explicit that RWBLE_EN (bit 8) enables the Exchange Table
 *       PRE-FETCH, not the core -- so there may be no master enable to set, and
 *       the timing generator may already be running on L0's clocks. Looking
 *       costs nothing, so look before writing anything.
 *
 *   Q2  How is a coherent sample taken?
 *         (a) it free-runs and a plain read is enough
 *         (b) public datasheet: pulse SAMPLECLK.SAMP, bit 0 at 0x0FC
 *         (c) inherited C3 map: BASETIMECNT bit 31 -- OR it in, write it back,
 *             spin until it clears
 *       0x0FC is above the ~0x0B0 line where we suspect a constant 0x10 shift
 *       on the C3, so (b) may not even be at that address here. (c) is
 *       C3-specific and was measured. Try all three and let the board choose.
 *
 *   Q3  What are the units? BASETIMECNT is documented as a 625us slot counter
 *       [26:0]. FINETIMECNT is documented as a 1us counter [9:0], but the
 *       inherited note says the C3 reads it as a complement (elapsed = 624-reg).
 *       esp_timer is an independent oracle and settles both.
 *
 * Ordered by risk: pure reads first, then a write to a documented-read-only
 * counter, then a write to a provisional address, and only if all of that shows
 * a dead clock do we set RWBLE_EN and repeat.
 */
#include <inttypes.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "blecore.h"

static const char *TAG = "stepA";

#define CORE_BASE     0x60031000u
#define O_RWBLECNTL   0x000u
#define O_BASETIMECNT 0x01Cu
#define O_FINETIMECNT 0x020u
#define O_SAMPLECLK   0x0FCu          /* public datasheet; provisional on C3 */

#define BASETIME_MASK 0x07ffffffu     /* [26:0] per the datasheet */
#define BASETIME_SAMP 0x80000000u     /* inherited C3 handshake bit */
#define RWBLE_EN      (1u << 8)

static inline volatile uint32_t *reg(uint32_t off)
{
    return (volatile uint32_t *)(CORE_BASE + off);
}

/* The three candidate sampling methods from Q2. */
typedef enum { SAMP_NONE, SAMP_BIT31, SAMP_SAMPLECLK } samp_t;
static const char *samp_name[] = { "plain read", "BASETIMECNT bit31", "SAMPLECLK 0x0FC" };

/* Returns false if a handshake was requested and never completed. */
static bool sample(samp_t how, uint32_t *base, uint32_t *fine)
{
    if (how == SAMP_BIT31) {
        *reg(O_BASETIMECNT) = *reg(O_BASETIMECNT) | BASETIME_SAMP;
        unsigned spins = 0;
        while (*reg(O_BASETIMECNT) & BASETIME_SAMP) {
            if (++spins > 100000u) {
                return false;
            }
        }
    } else if (how == SAMP_SAMPLECLK) {
        *reg(O_SAMPLECLK) = 1u;
    }
    *base = *reg(O_BASETIMECNT) & BASETIME_MASK;
    *fine = *reg(O_FINETIMECNT);
    return true;
}

/* Does this method produce a counter that moves? Sample it across a delay long
 * enough that a 625us tick must advance (200 ms is 320 slots). */
static bool method_moves(samp_t how)
{
    uint32_t b0, f0, b1, f1;

    if (!sample(how, &b0, &f0)) {
        ESP_LOGW(TAG, "  %-18s handshake never completed", samp_name[how]);
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(200));
    if (!sample(how, &b1, &f1)) {
        ESP_LOGW(TAG, "  %-18s handshake never completed", samp_name[how]);
        return false;
    }

    ESP_LOGI(TAG, "  %-18s base %8" PRIu32 " -> %8" PRIu32 " (d=%" PRId32
                  ")   fine %4" PRIu32 " -> %4" PRIu32,
             samp_name[how], b0, b1, (int32_t)(b1 - b0), f0, f1);
    return b1 != b0;
}

/* With a working method, measure the tick against esp_timer. */
static void measure_rate(samp_t how)
{
    uint32_t b0, f0, b1, f1;

    int64_t t0 = esp_timer_get_time();
    sample(how, &b0, &f0);
    vTaskDelay(pdMS_TO_TICKS(1000));
    sample(how, &b1, &f1);
    int64_t t1 = esp_timer_get_time();

    uint32_t ticks = (b1 - b0) & BASETIME_MASK;
    int64_t  us    = t1 - t0;

    ESP_LOGI(TAG, "rate: %" PRIu32 " ticks in %" PRId64 " us  ->  %.3f us/tick",
             ticks, us, ticks ? (double)us / (double)ticks : 0.0);
    ESP_LOGI(TAG, "      625.0 us/tick would predict %" PRId64 " ticks",
             us / 625);
}

/* Does FINETIMECNT count up (datasheet: 1us counter) or down (inherited:
 * stored as a complement, elapsed = 624 - reg)? Sample it in a tight burst so
 * consecutive reads land inside one 625us slot. */
static void probe_fine_direction(samp_t how)
{
    uint32_t b[12], f[12];
    for (unsigned i = 0; i < 12; i++) {
        sample(how, &b[i], &f[i]);
    }

    unsigned up = 0, down = 0;
    for (unsigned i = 1; i < 12; i++) {
        if (b[i] != b[i - 1]) {
            continue;                 /* slot rolled over; ignore this pair */
        }
        if (f[i] > f[i - 1]) up++;
        else if (f[i] < f[i - 1]) down++;
    }

    printf("  fine burst:");
    for (unsigned i = 0; i < 12; i++) {
        printf(" %" PRIu32 "/%" PRIu32, b[i] & 0xffffu, f[i]);
    }
    printf("\n");

    uint32_t maxf = 0;
    for (unsigned i = 0; i < 12; i++) {
        if (f[i] > maxf) maxf = f[i];
    }
    ESP_LOGI(TAG, "fine: %u increasing, %u decreasing, max seen %" PRIu32
                  "  -> counts %s", up, down, maxf,
             (down > up) ? "DOWN (complement, as inherited)"
                         : (up > down) ? "UP (as datasheet)" : "INDETERMINATE");
}

/* The rate and the fine-counter range have to agree, or we do not understand
 * the timebase. If BASETIMECNT ticks every 312.5us and FINETIMECNT is a 0.5us
 * down-counter, then fine must span exactly 625 values, 624..0, and wrap once
 * per base tick. Sample hard enough to see the extremes and count the wraps. */
static void pin_down_units(samp_t how)
{
    uint32_t b, f, prev_b = 0, prev_f = 0;
    uint32_t minf = 0xffffffffu, maxf = 0;
    uint32_t wraps = 0, base_ticks = 0;
    bool first = true;

    int64_t t0 = esp_timer_get_time();
    while (esp_timer_get_time() - t0 < 200000) {   /* 200 ms, ~640 base ticks */
        sample(how, &b, &f);
        if (f < minf) minf = f;
        if (f > maxf) maxf = f;
        if (!first) {
            if (f > prev_f) wraps++;               /* down-counter reloaded */
            if (b != prev_b) base_ticks++;
        }
        first = false;
        prev_b = b;
        prev_f = f;
    }
    int64_t us = esp_timer_get_time() - t0;

    ESP_LOGI(TAG, "fine range over %" PRId64 " us: min=%" PRIu32 " max=%" PRIu32
                  " span=%" PRIu32 " values", us, minf, maxf, maxf - minf + 1);
    ESP_LOGI(TAG, "  reloads=%" PRIu32 " base ticks=%" PRIu32
                  "  (equal means fine wraps exactly once per base tick)",
             wraps, base_ticks);
    ESP_LOGI(TAG, "  if fine is 0.5us and spans %" PRIu32 ", one base tick is "
                  "%.1f us", maxf + 1, (double)(maxf + 1) * 0.5);
}

/* A longer rate run: 0.02%% over one second is already convincing, but the
 * scheduler will be programmed in these units, so measure over 5 s where the
 * counting error is amortised and any drift would show. */
static void measure_rate_long(samp_t how)
{
    uint32_t b0, f0, b1, f1;

    int64_t t0 = esp_timer_get_time();
    sample(how, &b0, &f0);
    vTaskDelay(pdMS_TO_TICKS(5000));
    sample(how, &b1, &f1);
    int64_t t1 = esp_timer_get_time();

    uint32_t ticks = (b1 - b0) & BASETIME_MASK;
    double   per   = (double)(t1 - t0) / (double)ticks;

    ESP_LOGI(TAG, "long rate: %" PRIu32 " ticks in %" PRId64 " us -> %.4f us/tick",
             ticks, t1 - t0, per);
    ESP_LOGI(TAG, "  vs 312.5 (half-slot): %+.3f %%   vs 625.0 (slot): %+.3f %%",
             (per - 312.5) / 312.5 * 100.0, (per - 625.0) / 625.0 * 100.0);
}

static samp_t find_working_method(void)
{
    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 "  (untouched since bring-up)",
             *reg(O_RWBLECNTL));

    for (samp_t how = SAMP_NONE; how <= SAMP_SAMPLECLK; how++) {
        if (method_moves(how)) {
            ESP_LOGI(TAG, "-> '%s' gives a moving counter", samp_name[how]);
            return how;
        }
    }
    return -1;
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== Step A: is the timebase running? ===");

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }

    ESP_LOGI(TAG, "--- phase 1: with RWBLECNTL untouched ---");
    samp_t how = find_working_method();

    if ((int)how < 0) {
        ESP_LOGW(TAG, "clock is dead by every method; setting RWBLE_EN (bit 8)");
        *reg(O_RWBLECNTL) = *reg(O_RWBLECNTL) | RWBLE_EN;
        ESP_LOGI(TAG, "--- phase 2: RWBLECNTL=%08" PRIx32 " ---",
                 *reg(O_RWBLECNTL));
        how = find_working_method();
    }

    if ((int)how < 0) {
        ESP_LOGE(TAG, "STEP A FAIL: no method produces a moving counter");
    } else {
        measure_rate(how);
        probe_fine_direction(how);
        pin_down_units(how);
        measure_rate_long(how);
        ESP_LOGI(TAG, "STEP A PASS: timebase readable via '%s'", samp_name[how]);

        /* Now the same measurement through the driver API, so what ships is
         * what was measured rather than a re-derivation of it. */
        blecore_time_t a, b;
        int64_t t0 = esp_timer_get_time();
        blecore_time_now(&a);
        vTaskDelay(pdMS_TO_TICKS(3000));
        blecore_time_now(&b);
        int64_t t1 = esp_timer_get_time();

        uint32_t drv = blecore_time_elapsed_us(&a, &b);
        ESP_LOGI(TAG, "driver: %" PRIu32 " us   esp_timer: %" PRId64 " us   "
                      "error %+.4f %%", drv, t1 - t0,
                 ((double)drv - (double)(t1 - t0)) / (double)(t1 - t0) * 100.0);
    }

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
