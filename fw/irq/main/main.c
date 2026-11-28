/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Can we take an interrupt from the core, and get out again?
 *
 * Nothing has ever validated interrupt delivery. Every experiment so far has
 * polled, and INTCNTL was measured at 0x0060003f out of reset -- sources
 * enabled before any firmware asks -- which has been harmless only because the
 * aggregated line is not routed to a CPU handler. The moment an event depends
 * on an interrupt, that stops being harmless, so the time to find out is now,
 * with no radio and nothing scheduled.
 *
 * The RWBLECNTL inventory handed us the tool for this: bit 27 raises
 * INTRAWSTAT 0x1000, the software interrupt. It needs no PHY, no Exchange
 * Memory and no event -- a pure, on-demand interrupt source.
 *
 * The hazard is specific and worth naming. ETS_RWBLE_INTR_SOURCE is a LEVEL
 * interrupt. If acknowledging does not actually deassert the source, the
 * handler re-enters forever and the watchdog takes the board. On top of that,
 * bit 27 is STICKY -- the inventory established that RWBLECNTL has no
 * self-clearing bits -- so the trigger itself may hold the source asserted
 * through any number of acks.
 *
 * So the ack protocol is established BEFORE a handler exists:
 *
 *   1. mask semantics: is INTSTAT just INTRAWSTAT & INTCNTL?
 *   2. ack behaviour, polled: does INTACK clear the source while the sticky
 *      trigger is still set? and after it is cleared? This decides the safe
 *      trigger/ack order, and if nothing clears the source we stop here and
 *      never install a handler at all.
 *   3. only then: route the line, take a real interrupt, confirm it arrives.
 *   4. confirm masking actually suppresses delivery.
 *
 * The handler carries a runaway guard regardless: past a hard count it masks
 * INTCNTL outright and gives up, so even a wrong conclusion in stage 2 costs a
 * log line rather than the board.
 */
#include <inttypes.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_intr_alloc.h"
#include "soc/interrupts.h"
#include "blecore.h"

static const char *TAG = "irq";

#define CORE_BASE     0x60031000u
#define O_RWBLECNTL   0x000u
#define O_INTCNTL     0x00Cu
#define O_INTSTAT     0x010u
#define O_INTRAWSTAT  0x014u
#define O_INTACK      0x018u

#define SWINT_TRIGGER (1u << 27)     /* RWBLECNTL: measured, raises 0x1000 */
#define SWINT_STATUS  0x00001000u    /* INTRAWSTAT bit, inherited "software int" */

#define IRQ_LIMIT     32u            /* runaway guard */

static inline uint32_t rd(uint32_t off)
{
    return *(volatile uint32_t *)(CORE_BASE + off);
}

static inline void wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(CORE_BASE + off) = val;
}

static volatile uint32_t irq_count;
static volatile uint32_t irq_last_stat;
static volatile bool     irq_runaway;

static void IRAM_ATTR ble_isr(void *arg)
{
    uint32_t stat = rd(O_INTSTAT);
    irq_last_stat = stat;

    wr(O_INTACK, stat);              /* ack exactly what we were shown */

    if (++irq_count > IRQ_LIMIT) {
        wr(O_INTCNTL, 0);            /* give up rather than storm */
        irq_runaway = true;
    }
}

/* Set the sticky trigger and take it away again. Whether the source stays
 * asserted in between is exactly what stage 2 measures. */
static void pulse_trigger(void)
{
    wr(O_RWBLECNTL, rd(O_RWBLECNTL) | SWINT_TRIGGER);
    wr(O_RWBLECNTL, rd(O_RWBLECNTL) & ~SWINT_TRIGGER);
}

/* 1: INTSTAT is presumably INTRAWSTAT masked by INTCNTL, but that has never
 * been checked, and every later reading of INTSTAT depends on it. Safe to do
 * with no handler: the line is not routed yet. */
static void stage1_mask_semantics(void)
{
    ESP_LOGI(TAG, "--- 1: is INTSTAT == INTRAWSTAT & INTCNTL? ---");

    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);
    pulse_trigger();
    uint32_t raw_masked  = rd(O_INTRAWSTAT);
    uint32_t stat_masked = rd(O_INTSTAT);
    ESP_LOGI(TAG, "  INTCNTL=00000000  INTRAWSTAT=%08" PRIx32 " INTSTAT=%08" PRIx32,
             raw_masked, stat_masked);

    wr(O_INTACK, 0xffffffffu);
    wr(O_INTCNTL, SWINT_STATUS);
    pulse_trigger();
    uint32_t raw_open  = rd(O_INTRAWSTAT);
    uint32_t stat_open = rd(O_INTSTAT);
    ESP_LOGI(TAG, "  INTCNTL=%08" PRIx32 "  INTRAWSTAT=%08" PRIx32 " INTSTAT=%08" PRIx32,
             (uint32_t)SWINT_STATUS, raw_open, stat_open);

    bool raw_ignores_mask = (raw_masked & SWINT_STATUS) && (raw_open & SWINT_STATUS);
    bool stat_follows     = !(stat_masked & SWINT_STATUS) && (stat_open & SWINT_STATUS);

    ESP_LOGI(TAG, "  raw status ignores the mask : %s", raw_ignores_mask ? "yes" : "NO");
    ESP_LOGI(TAG, "  masked status follows INTCNTL: %s", stat_follows ? "yes" : "NO");
    ESP_LOGI(TAG, "1 %s", (raw_ignores_mask && stat_follows) ? "PASS" : "UNEXPECTED");

    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);
}

/* 2: the one that decides whether stage 3 is safe to run at all. */
static bool stage2_ack_protocol(void)
{
    ESP_LOGI(TAG, "--- 2: does INTACK deassert the source? (polled, no handler) ---");

    /* 2a: ack while the sticky trigger is still held. */
    wr(O_INTACK, 0xffffffffu);
    wr(O_RWBLECNTL, rd(O_RWBLECNTL) | SWINT_TRIGGER);
    uint32_t raw_set = rd(O_INTRAWSTAT);
    wr(O_INTACK, SWINT_STATUS);
    uint32_t raw_acked_held = rd(O_INTRAWSTAT);
    ESP_LOGI(TAG, "  trigger held: raw %08" PRIx32 " -> ack -> %08" PRIx32 "  %s",
             raw_set, raw_acked_held,
             (raw_acked_held & SWINT_STATUS) ? "STILL ASSERTED" : "cleared");

    /* 2b: drop the trigger first, then ack. */
    wr(O_RWBLECNTL, rd(O_RWBLECNTL) & ~SWINT_TRIGGER);
    uint32_t raw_dropped = rd(O_INTRAWSTAT);
    wr(O_INTACK, SWINT_STATUS);
    uint32_t raw_acked_free = rd(O_INTRAWSTAT);
    ESP_LOGI(TAG, "  trigger dropped: raw %08" PRIx32 " -> ack -> %08" PRIx32 "  %s",
             raw_dropped, raw_acked_free,
             (raw_acked_free & SWINT_STATUS) ? "STILL ASSERTED" : "cleared");

    bool ack_works_held = !(raw_acked_held & SWINT_STATUS);
    bool ack_works_free = !(raw_acked_free & SWINT_STATUS);

    if (ack_works_held) {
        ESP_LOGI(TAG, "2 PASS: ack clears the source even with the trigger held");
    } else if (ack_works_free) {
        ESP_LOGW(TAG, "2 PARTIAL: the sticky trigger holds the source asserted. "
                      "Safe protocol is DROP THE TRIGGER, THEN ACK.");
    } else {
        ESP_LOGE(TAG, "2 FAIL: nothing we tried deasserts a LEVEL source. "
                      "Installing a handler now would storm; stopping here.");
    }

    wr(O_INTACK, 0xffffffffu);
    return ack_works_held || ack_works_free;
}

/* 3: route the line and take a real interrupt. */
static void stage3_deliver(bool ack_needs_trigger_dropped)
{
    ESP_LOGI(TAG, "--- 3: route ETS_RWBLE_INTR_SOURCE (%d) and take one ---",
             ETS_RWBLE_INTR_SOURCE);

    intr_handle_t handle = NULL;
    esp_err_t err = esp_intr_alloc(ETS_RWBLE_INTR_SOURCE, ESP_INTR_FLAG_LEVEL1,
                                   ble_isr, NULL, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_intr_alloc failed: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "  handler installed");

    irq_count = 0;
    irq_last_stat = 0;
    irq_runaway = false;

    wr(O_INTACK, 0xffffffffu);
    wr(O_INTCNTL, SWINT_STATUS);

    /* If the sticky trigger holds a level source asserted, the handler would
     * re-enter until the guard trips. Drop it immediately in that case. */
    wr(O_RWBLECNTL, rd(O_RWBLECNTL) | SWINT_TRIGGER);
    if (ack_needs_trigger_dropped) {
        wr(O_RWBLECNTL, rd(O_RWBLECNTL) & ~SWINT_TRIGGER);
    }

    vTaskDelay(pdMS_TO_TICKS(100));

    wr(O_RWBLECNTL, rd(O_RWBLECNTL) & ~SWINT_TRIGGER);
    wr(O_INTCNTL, 0);

    ESP_LOGI(TAG, "  handler ran %" PRIu32 " time(s), last INTSTAT=%08" PRIx32 "%s",
             irq_count, irq_last_stat, irq_runaway ? "  <-- RUNAWAY GUARD TRIPPED" : "");
    ESP_LOGI(TAG, "  INTRAWSTAT now %08" PRIx32 " INTSTAT now %08" PRIx32,
             rd(O_INTRAWSTAT), rd(O_INTSTAT));

    if (irq_runaway) {
        ESP_LOGW(TAG, "3 PARTIAL: the interrupt is delivered, but the source "
                      "re-asserts faster than we clear it");
    } else if (irq_count == 1) {
        ESP_LOGI(TAG, "3 PASS: exactly one interrupt delivered and cleanly acked");
    } else if (irq_count > 1) {
        ESP_LOGW(TAG, "3 PARTIAL: delivered, but %" PRIu32 " times for one trigger",
                 irq_count);
    } else {
        ESP_LOGE(TAG, "3 FAIL: the handler never ran. The line is not reaching "
                      "the CPU, or source %d is not the right one",
                 ETS_RWBLE_INTR_SOURCE);
    }

    /* 4: with everything masked, the same trigger must produce nothing. */
    ESP_LOGI(TAG, "--- 4: does INTCNTL=0 actually suppress delivery? ---");
    uint32_t before = irq_count;
    wr(O_INTACK, 0xffffffffu);
    wr(O_INTCNTL, 0);
    pulse_trigger();
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "  handler ran %" PRIu32 " more time(s)", irq_count - before);
    ESP_LOGI(TAG, "4 %s", (irq_count == before) ? "PASS: masked means masked"
                                                : "FAIL: fired while masked");

    wr(O_INTACK, 0xffffffffu);
    esp_intr_free(handle);
    ESP_LOGI(TAG, "  handler removed");
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== interrupt delivery ===");

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }

    ESP_LOGI(TAG, "INTCNTL out of reset: %08" PRIx32, rd(O_INTCNTL));
    wr(O_INTCNTL, 0);

    stage1_mask_semantics();
    vTaskDelay(pdMS_TO_TICKS(200));

    bool safe = stage2_ack_protocol();
    vTaskDelay(pdMS_TO_TICKS(200));

    if (!safe) {
        ESP_LOGE(TAG, "stopping before stage 3: no safe ack protocol found");
    } else {
        /* Re-derive which protocol stage 2 endorsed. */
        wr(O_INTACK, 0xffffffffu);
        wr(O_RWBLECNTL, rd(O_RWBLECNTL) | SWINT_TRIGGER);
        wr(O_INTACK, SWINT_STATUS);
        bool held_ok = !(rd(O_INTRAWSTAT) & SWINT_STATUS);
        wr(O_RWBLECNTL, rd(O_RWBLECNTL) & ~SWINT_TRIGGER);
        wr(O_INTACK, 0xffffffffu);

        stage3_deliver(!held_ok);
    }

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
