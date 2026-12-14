/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Is RWBLECNTL bit 30 the thing that arms the Exchange Memory fetch?
 *
 * The sweep in experiments/emhunt found exactly one signal in 32 control bits and 96
 * registers: with RWBLE_EN | bit 30 set, INTRAWSTAT read 0x00600801 when our
 * buffer was filled with 0x00 and 0x00000801 when it was filled with 0xff. The
 * core's status followed the contents of our RAM, which is what a live map
 * looks like.
 *
 * That is one observation, and there is a specific reason to distrust it:
 * INTRAWSTAT bits 21/22 have been seen before, in step B, where they turned out
 * to MIRROR INTCNTL rather than report anything. They are exactly the bits that
 * moved here. So the job of this program is to try hard to kill the result, and
 * only report it if it survives.
 *
 * Five tests, and the third is the one that decides it:
 *
 *   A  Reproducibility. Alternate the two fills eight times. A real dependence
 *      is deterministic; drift, warm-up or a one-off is not.
 *
 *   B  Is it a function of the DATA? Sweep five fill patterns. If bits 21/22
 *      track something about the bytes rather than flipping arbitrarily, that
 *      is a fetch being decoded.
 *
 *   C  THE CONTROL. Blank the mapping table to unmapped and repeat A. The core
 *      then cannot reach our RAM at all. If the content dependence SURVIVES
 *      unmapping, it was never about the map and the result is an artifact --
 *      this is the test that can falsify the whole thing.
 *
 *   D  Does bit 30 need RWBLE_EN, or does it work alone? Separates "bit 30 arms
 *      the fetch" from "bit 30 and bit 8 together do".
 *
 *   E  Does anything get WRITTEN? A read is inferred behaviourally; a write
 *      would be direct evidence and would tell us the fetch has a status
 *      write-back path.
 *
 * Safety is unchanged from the sweep: PHY off, INTCNTL masked throughout, the
 * interrupt path validated, RWBLECNTL returned to reset between trials, and the
 * crypto block never touched.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "blecore.h"

static const char *TAG = "bit30";

#define CORE_BASE     0x60031000u
#define O_RWBLECNTL   0x000u
#define O_VERSION     0x004u
#define O_INTCNTL     0x00Cu
#define O_INTRAWSTAT  0x014u
#define O_INTACK      0x018u

#define RWBLE_EN      (1u << 8)
#define BIT30         (1u << 30)
#define TIMER_BITS    0x00000801u    /* known: timer ticks, vary on dwell alone */
#define WATCH_BITS    0x00600000u    /* the bits that moved */

#define EM_BANK0_OFF   0x204u
#define EM_BANK0_WORDS 49u
#define EM_BANK1_OFF   0x2e0u
#define EM_BANK1_WORDS 8u
#define EM_ENTRIES     (EM_BANK0_WORDS + EM_BANK1_WORDS)
#define EM_RAM_BASE    0x3fc00000u
#define EM_RAM_MASK    0x0003ffffu
#define EM_PAGE        1024u

#define DWELL_MS       80

static uint8_t *em_ram;

static inline uint32_t rd(uint32_t off)
{
    return *(volatile uint32_t *)(CORE_BASE + off);
}

static inline void wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(CORE_BASE + off) = val;
}

static uint32_t entry_off(unsigned i)
{
    return (i < EM_BANK0_WORDS) ? (EM_BANK0_OFF + i * 4u)
                                : (EM_BANK1_OFF + (i - EM_BANK0_WORDS) * 4u);
}

static void set_map(bool mapped)
{
    for (unsigned i = 0; i < EM_ENTRIES; i++) {
        uint32_t ram = (uint32_t)(uintptr_t)(em_ram + i * EM_PAGE);
        wr(entry_off(i), mapped ? (((i * EM_PAGE) >> 2) << 18
                                   | (((ram - EM_RAM_BASE) >> 2) & EM_RAM_MASK))
                                : 0u);
    }
}

static uint32_t run(uint8_t fill, uint32_t cntl, unsigned *written)
{
    memset(em_ram, fill, EM_ENTRIES * EM_PAGE);

    wr(O_INTACK, 0xffffffffu);
    wr(O_RWBLECNTL, cntl);
    vTaskDelay(pdMS_TO_TICKS(DWELL_MS));
    uint32_t raw = rd(O_INTRAWSTAT);
    wr(O_RWBLECNTL, 0);

    if (written) {
        uint32_t want = (uint32_t)fill * 0x01010101u;
        const uint32_t *w = (const uint32_t *)em_ram;
        unsigned n = 0;
        for (unsigned k = 0; k < (EM_ENTRIES * EM_PAGE) / 4u; k++) {
            if (w[k] != want) {
                if (n < 6) {
                    printf("    WRITE em 0x%04x: %08" PRIx32 " (fill %08" PRIx32 ")\n",
                           (unsigned)(k * 4u), w[k], want);
                }
                n++;
            }
        }
        *written = n;
    }
    return raw;
}

/* A: is it deterministic? */
static bool test_a_reproducible(void)
{
    ESP_LOGI(TAG, "--- A: alternate the two fills 8 times, mapped ---");
    set_map(true);

    unsigned agree = 0;
    for (unsigned i = 0; i < 8; i++) {
        uint8_t fill = (i & 1u) ? 0xff : 0x00;
        uint32_t raw = run(fill, RWBLE_EN | BIT30, NULL);
        bool watch = (raw & WATCH_BITS) != 0;
        bool expect = (fill == 0x00);          /* 0x00 showed the bits, 0xff did not */
        if (watch == expect) {
            agree++;
        }
        ESP_LOGI(TAG, "  fill %02x -> raw %08" PRIx32 "  watched bits %s %s",
                 fill, raw, watch ? "SET  " : "clear",
                 (watch == expect) ? "" : " <-- against the pattern");
    }
    ESP_LOGI(TAG, "A: %u of 8 trials matched the pattern", agree);
    return agree == 8;
}

/* B: what is it a function of? */
static void test_b_patterns(void)
{
    ESP_LOGI(TAG, "--- B: five fill patterns, mapped ---");
    set_map(true);

    static const uint8_t fills[] = { 0x00, 0x11, 0x55, 0xa5, 0xff };
    for (unsigned i = 0; i < sizeof fills; i++) {
        uint32_t raw = run(fills[i], RWBLE_EN | BIT30, NULL);
        ESP_LOGI(TAG, "  fill %02x -> raw %08" PRIx32 "  watched %08" PRIx32,
                 fills[i], raw, raw & WATCH_BITS);
    }
}

/* C: the control that can falsify everything. */
static bool test_c_unmapped_control(void)
{
    ESP_LOGI(TAG, "--- C: CONTROL -- same thing with the table BLANKED ---");
    ESP_LOGI(TAG, "    the core cannot reach our RAM at all here.");
    ESP_LOGI(TAG, "    if the pattern survives, it was never about the map.");
    set_map(false);

    unsigned agree = 0;
    for (unsigned i = 0; i < 8; i++) {
        uint8_t fill = (i & 1u) ? 0xff : 0x00;
        uint32_t raw = run(fill, RWBLE_EN | BIT30, NULL);
        bool watch = (raw & WATCH_BITS) != 0;
        bool expect = (fill == 0x00);
        if (watch == expect) {
            agree++;
        }
        ESP_LOGI(TAG, "  fill %02x -> raw %08" PRIx32 "  watched bits %s",
                 fill, raw, watch ? "SET  " : "clear");
    }
    ESP_LOGI(TAG, "C: %u of 8 trials still matched the pattern", agree);

    set_map(true);
    return agree == 8;
}

/* D: does bit 30 need RWBLE_EN? */
static void test_d_bit30_alone(void)
{
    ESP_LOGI(TAG, "--- D: bit 30 with and without RWBLE_EN ---");
    set_map(true);

    uint32_t a0 = run(0x00, BIT30, NULL);
    uint32_t a1 = run(0xff, BIT30, NULL);
    ESP_LOGI(TAG, "  bit 30 alone      : %08" PRIx32 " / %08" PRIx32 "  %s",
             a0, a1, ((a0 ^ a1) & ~TIMER_BITS) ? "content-dependent" : "no difference");

    uint32_t b0 = run(0x00, RWBLE_EN | BIT30, NULL);
    uint32_t b1 = run(0xff, RWBLE_EN | BIT30, NULL);
    ESP_LOGI(TAG, "  RWBLE_EN | bit 30 : %08" PRIx32 " / %08" PRIx32 "  %s",
             b0, b1, ((b0 ^ b1) & ~TIMER_BITS) ? "content-dependent" : "no difference");
}

/* E: does the core write anything back? */
static void test_e_writes(void)
{
    ESP_LOGI(TAG, "--- E: does anything get written into EM? ---");
    set_map(true);

    unsigned w0 = 0, w1 = 0;
    run(0x00, RWBLE_EN | BIT30, &w0);
    run(0xff, RWBLE_EN | BIT30, &w1);
    ESP_LOGI(TAG, "E: %u / %u words written across the whole %u KB buffer",
             w0, w1, (EM_ENTRIES * EM_PAGE) / 1024u);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== is RWBLECNTL bit 30 the EM fetch enable? ===");

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }
    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);
    ESP_LOGI(TAG, "INTCNTL masked to %08" PRIx32, rd(O_INTCNTL));

    em_ram = heap_caps_aligned_alloc(EM_PAGE, EM_ENTRIES * EM_PAGE,
                                     MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!em_ram) {
        ESP_LOGE(TAG, "could not allocate %u B", EM_ENTRIES * EM_PAGE);
        return;
    }
    ESP_LOGI(TAG, "buffer at %p, %u pages", em_ram, EM_ENTRIES);

    bool repro   = test_a_reproducible();
    vTaskDelay(pdMS_TO_TICKS(200));
    test_b_patterns();
    vTaskDelay(pdMS_TO_TICKS(200));
    bool survives_unmapped = test_c_unmapped_control();
    vTaskDelay(pdMS_TO_TICKS(200));
    test_d_bit30_alone();
    vTaskDelay(pdMS_TO_TICKS(200));
    test_e_writes();

    ESP_LOGI(TAG, "--- verdict ---");
    if (!repro) {
        ESP_LOGW(TAG, "NOT REPRODUCIBLE: the sweep hit was noise. Bit 30 does "
                      "not reliably tie INTRAWSTAT to EM contents.");
    } else if (survives_unmapped) {
        ESP_LOGW(TAG, "ARTIFACT: the pattern holds even with the table blanked, "
                      "so the core is not reading our RAM. Something else about "
                      "the trial -- not the map -- drives those bits.");
    } else {
        ESP_LOGI(TAG, "CONFIRMED: reproducible when mapped, and it DISAPPEARS "
                      "when the table is blanked. The core is reading EM through "
                      "the map, and bit 30 is what arms it.");
    }
    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " VERSION=%08" PRIx32,
             rd(O_RWBLECNTL), rd(O_VERSION));

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
