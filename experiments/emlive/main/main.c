/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Does RWBLECNTL = 0x0010070f make the core read Exchange Memory?
 *
 * experiments/emhunt swept all 32 control bits and all 96 registers in 0x080..0x1FC and
 * found nothing that turns on an EM fetch. experiments/vendordelta then photographed the
 * register block with the closed controller running and showed why the sweep
 * missed it: the vendor leaves RWBLECNTL at 0x0010070f -- bits 0,1,2,3,8,9,10
 * and 20 together. The sweep only ever tried bit 8 alone, and bit 8 paired with
 * one other bit at a time. A combination of eight was never in its search space.
 *
 * So: set the whole word and use the detector that already works -- fill the
 * entire mapped buffer uniformly, vary the fill, and watch for either a byte
 * that differs from the fill (a core WRITE) or a status that depends on the
 * contents (a core READ, inferred behaviourally).
 *
 * Four configurations, so a positive result says WHICH part mattered:
 *
 *   1. RWBLE_EN alone            -- the known negative, as a control
 *   2. 0x0010070f                -- what the vendor actually holds
 *   3. 0x0010070f, table blanked -- the falsifier. If a signal survives the map
 *                                   being unmapped, it is not the map.
 *   4. 0x0010070f + 0x380        -- vendordelta found a bare RAM address at
 *                                   +0x380 (0x3fc88000), in a region never
 *                                   looked at. Point it at our buffer and see
 *                                   if it matters.
 *
 * Risk. 0x0010070f enables considerably more than anything we have set before,
 * and we do not know what all eight bits do. The PHY is off so nothing can
 * radiate, INTCNTL is masked, the dwell is short, and RWBLECNTL is returned to
 * zero after every trial. VERSION is checked at the end.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "blecore.h"

static const char *TAG = "emlive";

#define CORE_BASE   0x60031000u
#define O_RWBLECNTL 0x000u
#define O_VERSION   0x004u
#define O_INTCNTL   0x00Cu
#define O_INTRAW    0x014u
#define O_INTACK    0x018u
#define O_EMBASE    0x380u          /* vendordelta: held 0x3fc88000 */

#define RWBLE_EN    (1u << 8)
#define VENDOR_CNTL 0x0010070fu     /* MEASURED from the running vendor stack */
#define TIMER_BITS  0x00000801u

#define EM_B0_OFF   0x204u
#define EM_B0_N     48u             /* indices 0x00..0x2F, per the vendor's own use */
#define EM_B1_OFF   0x2e0u
#define EM_B1_N     8u              /* indices 0x30..0x37 */
#define EM_N        (EM_B0_N + EM_B1_N)
#define EM_RAMBASE  0x3fc00000u
#define EM_RAMMASK  0x0003ffffu
#define EM_PAGE     1024u
#define DWELL_MS    100

static uint8_t *em_ram;

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE_BASE + o); }
static inline void wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE_BASE + o) = v; }

static uint32_t ent(unsigned i)
{
    return (i < EM_B0_N) ? (EM_B0_OFF + i * 4u) : (EM_B1_OFF + (i - EM_B0_N) * 4u);
}

static void set_map(bool mapped)
{
    for (unsigned i = 0; i < EM_N; i++) {
        uint32_t ram = (uint32_t)(uintptr_t)(em_ram + i * EM_PAGE);
        wr(ent(i), mapped ? ((((i * EM_PAGE) >> 2) << 18)
                             | (((ram - EM_RAMBASE) >> 2) & EM_RAMMASK)) : 0u);
    }
}

static uint32_t run(uint8_t fill, uint32_t cntl, unsigned *written)
{
    memset(em_ram, fill, EM_N * EM_PAGE);
    wr(O_INTACK, 0xffffffffu);
    wr(O_RWBLECNTL, cntl);
    vTaskDelay(pdMS_TO_TICKS(DWELL_MS));
    uint32_t raw = rd(O_INTRAW);
    wr(O_RWBLECNTL, 0);

    uint32_t want = (uint32_t)fill * 0x01010101u;
    const uint32_t *w = (const uint32_t *)em_ram;
    unsigned n = 0;
    for (unsigned k = 0; k < (EM_N * EM_PAGE) / 4u; k++) {
        if (w[k] != want) {
            if (n < 8) {
                printf("    WRITE em 0x%04x: %08" PRIx32 " (fill %08" PRIx32 ")\n",
                       (unsigned)(k * 4u), w[k], want);
            }
            n++;
        }
    }
    *written = n;
    return raw;
}

static bool probe(const char *what, uint32_t cntl)
{
    unsigned w0 = 0, w1 = 0;
    uint32_t r0 = run(0x00, cntl, &w0);
    uint32_t r1 = run(0xff, cntl, &w1);
    bool wrote = (w0 || w1);
    bool diff  = ((r0 ^ r1) & ~TIMER_BITS) != 0;
    ESP_LOGI(TAG, "  %-30s raw %08" PRIx32 " / %08" PRIx32 "  writes %u / %u%s",
             what, r0, r1, w0, w1, (wrote || diff) ? "   <== SIGNAL" : "");
    return wrote || diff;
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== does the vendor's RWBLECNTL word turn on EM? ===");

    if (blecore_bringup() != ESP_OK) { ESP_LOGE(TAG, "L0 failed"); return; }
    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);

    em_ram = heap_caps_aligned_alloc(EM_PAGE, EM_N * EM_PAGE,
                                     MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!em_ram) { ESP_LOGE(TAG, "alloc failed"); return; }
    ESP_LOGI(TAG, "buffer %p, %u pages of %u B", em_ram, EM_N, EM_PAGE);

    set_map(true);
    bool s1 = probe("RWBLE_EN alone (control)", RWBLE_EN);
    bool s2 = probe("0x0010070f (vendor word)", VENDOR_CNTL);

    set_map(false);
    bool s3 = probe("0x0010070f, table BLANKED", VENDOR_CNTL);
    set_map(true);

    uint32_t emb_before = rd(O_EMBASE);
    wr(O_EMBASE, (uint32_t)(uintptr_t)em_ram);
    ESP_LOGI(TAG, "  +0x380: %08" PRIx32 " -> wrote %08" PRIx32 ", reads %08" PRIx32,
             emb_before, (uint32_t)(uintptr_t)em_ram, rd(O_EMBASE));
    bool s4 = probe("0x0010070f + 0x380=buffer", VENDOR_CNTL);
    wr(O_EMBASE, emb_before);

    ESP_LOGI(TAG, "--- verdict ---");
    if (s3) {
        ESP_LOGW(TAG, "signal survives the table being blanked -- not the map");
    } else if (s2 || s4) {
        ESP_LOGI(TAG, "CONFIRMED: the vendor's RWBLECNTL word makes the core "
                      "reach EM through our map%s", s4 && !s2 ? " (needs +0x380)" : "");
    } else {
        ESP_LOGW(TAG, "still nothing -- RWBLECNTL is not sufficient either");
    }
    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " VERSION=%08" PRIx32, rd(O_RWBLECNTL), rd(O_VERSION));
    ESP_LOGI(TAG, "=== done ===");
    while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
