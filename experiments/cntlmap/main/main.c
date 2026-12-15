/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* What is in RWBLECNTL?
 *
 * Step B ended on a wall: RWBLE_EN (bit 8) is necessary to make the core do
 * anything, and nowhere near sufficient to make it read Exchange Memory. The
 * obvious next question is what else that register offers, and we know exactly
 * one of its 32 bits.
 *
 * This is the cheapest possible inventory: set one bit, see what happens, put
 * it back. Three outcomes are worth telling apart, and a single-bit probe
 * distinguishes all three:
 *
 *   sticky      reads back as written -> a mode or enable we can hold
 *   self-clear  reads back 0 -> a command strobe, fires once
 *   unimplemented  never reads back -> not a bit on this core
 *
 * and separately, whether setting it disturbed anything: VERSION going quiet is
 * a core reset, and INTRAWSTAT moving means the bit started something.
 *
 * Risk, and why this is still the careful option:
 *
 *   - The RW-BLE IP conventionally puts soft resets in the TOP bits of this
 *     register. We do not skip them -- knowing where they are is worth having
 *     -- but every bit is restored immediately, VERSION is checked after each
 *     one, and a core that goes quiet is brought back up before the next bit.
 *     A recoverable reset is not a crash.
 *   - The PHY is off, so a bit that would key the radio up cannot.
 *   - INTCNTL is masked first. Step B measured it at 0x0060003f out of reset,
 *     with sources enabled before anyone asked; the aggregated line is not
 *     routed to a handler, but we do not want to be relying on that while
 *     poking 32 unknown control bits.
 *   - Dwell is one read. We are not leaving anything switched on.
 */
#include <inttypes.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "blecore.h"

static const char *TAG = "cntl";

#define CORE_BASE     0x60031000u
#define O_RWBLECNTL   0x000u
#define O_VERSION     0x004u
#define O_INTCNTL     0x00Cu
#define O_INTRAWSTAT  0x014u
#define O_INTACK      0x018u

#define RWBLE_EN      (1u << 8)

static inline uint32_t rd(uint32_t off)
{
    return *(volatile uint32_t *)(CORE_BASE + off);
}

static inline void wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(CORE_BASE + off) = val;
}

typedef enum { KIND_NONE, KIND_STICKY, KIND_SELFCLEAR } kind_t;
static const char *kind_name[] = { "unimplemented", "sticky", "self-clearing" };

static kind_t kinds[32];
static bool   reset_bit[32];
static bool   raised[32];

static void probe_bit(unsigned b, uint32_t base)
{
    uint32_t want = base | (1u << b);

    wr(O_INTACK, 0xffffffffu);
    uint32_t raw_before = rd(O_INTRAWSTAT);

    wr(O_RWBLECNTL, want);
    uint32_t got = rd(O_RWBLECNTL);
    uint32_t ver = rd(O_VERSION);
    uint32_t raw_after = rd(O_INTRAWSTAT);

    wr(O_RWBLECNTL, base);                       /* put it back immediately */

    if (got & (1u << b)) {
        kinds[b] = KIND_STICKY;
    } else if (got != base) {
        kinds[b] = KIND_SELFCLEAR;               /* moved, but not our bit */
    } else {
        kinds[b] = KIND_NONE;
    }
    /* A bit that reads back 0 but changed nothing else is a strobe if the core
     * reacted to it, and simply absent if it did not. */
    if (kinds[b] == KIND_NONE && raw_after != raw_before) {
        kinds[b] = KIND_SELFCLEAR;
    }

    reset_bit[b] = (ver != BLECORE_VERSION_EXPECTED);
    raised[b]    = (raw_after != raw_before);

    printf("  bit %2u (mask %08x): wrote %08" PRIx32 " read %08" PRIx32
           "  VERSION %08" PRIx32 "%s  INTRAWSTAT %08" PRIx32 " -> %08" PRIx32
           "  %s\n",
           b, (unsigned)(1u << b), want, got, ver,
           reset_bit[b] ? " <-- CORE RESET" : "",
           raw_before, raw_after, kind_name[kinds[b]]);

    if (reset_bit[b]) {
        ESP_LOGW(TAG, "  bit %u reset the core; bringing it back up", b);
        blecore_bringup();
        wr(O_INTCNTL, 0);
        wr(O_RWBLECNTL, base);
    }
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== RWBLECNTL bit inventory ===");

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }

    uint32_t intcntl_reset = rd(O_INTCNTL);
    wr(O_INTCNTL, 0);
    ESP_LOGI(TAG, "INTCNTL %08" PRIx32 " -> %08" PRIx32 " (masked)",
             intcntl_reset, rd(O_INTCNTL));

    uint32_t base = rd(O_RWBLECNTL);
    ESP_LOGI(TAG, "RWBLECNTL out of reset: %08" PRIx32, base);

    for (unsigned b = 0; b < 32; b++) {
        probe_bit(b, base);
        vTaskDelay(pdMS_TO_TICKS(20));           /* let the console keep up */
    }

    /* Summary, so the answer does not have to be reassembled from 32 lines. */
    uint32_t sticky = 0, strobe = 0, resets = 0, started = 0;
    for (unsigned b = 0; b < 32; b++) {
        if (kinds[b] == KIND_STICKY)    sticky  |= 1u << b;
        if (kinds[b] == KIND_SELFCLEAR) strobe  |= 1u << b;
        if (reset_bit[b])               resets  |= 1u << b;
        if (raised[b])                  started |= 1u << b;
    }

    ESP_LOGI(TAG, "--- summary ---");
    ESP_LOGI(TAG, "sticky (modes/enables)   : %08" PRIx32, sticky);
    ESP_LOGI(TAG, "self-clearing (strobes)  : %08" PRIx32, strobe);
    ESP_LOGI(TAG, "reset the core           : %08" PRIx32, resets);
    ESP_LOGI(TAG, "raised an interrupt      : %08" PRIx32, started);
    ESP_LOGI(TAG, "RWBLE_EN (bit 8) is %s",
             (sticky & RWBLE_EN) ? "sticky, as expected" : "NOT sticky -- surprise");
    ESP_LOGI(TAG, "RWBLECNTL now %08" PRIx32 " VERSION %08" PRIx32,
             rd(O_RWBLECNTL), rd(O_VERSION));

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
