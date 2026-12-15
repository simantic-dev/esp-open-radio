/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* What is at 0x080..0x1FF?
 *
 * The only fine-grained sweep this project has ever done covered
 * 0x60031000..0x6003107c -- offsets 0x000..0x07c -- plus the mapping-table
 * window at +0x200. Everything between them, 0x080..0x1FC, 96 words, has never
 * been read. That gap is almost certainly where the answers we are stuck on
 * live: step B ended needing to know where the core looks for the Exchange
 * Table, and nothing in the region we have surveyed points anywhere.
 *
 * Two questions, and the second is the reason to bother:
 *
 *   1. What is implemented? Reset value, which bits are writable, and whether
 *      a word is a register at all. This is the same read/write/restore probe
 *      that mapped the table bank, and it is the cheapest thing available.
 *
 *   2. Which words are POINTERS? A register that holds an Exchange Memory
 *      offset has a shape: it accepts a 14- or 16-bit value, and the bits above
 *      that are dead. A register that holds a RAM address has a different one.
 *      Sorting 96 unknown words by writable width is what turns a hex dump into
 *      a list of candidates, so the probe records the mask and the summary
 *      groups by it rather than making us eyeball 96 lines.
 *
 * It also settles a carried-over ambiguity that blocks step C outright: there
 * is a suspicion of a constant 0x10 address shift above ~0x0B0, inherited from
 * a core reporting TYP=0x09 where the documented parts are TYP=0x07. Every
 * scheduler register we need is in that region, so any address we use there is
 * currently unsafe to trust. A dense map of reset values and widths either
 * shows the shift as a recognisable pattern displaced by four words, or removes
 * the worry.
 *
 * Risk. This writes to 96 unknown registers. Mitigations, in order:
 *
 *   - INTCNTL is masked first, and the interrupt path is now validated
 *     (experiments/irq), so we know what a raised interrupt looks like and that it
 *     cannot storm.
 *   - Each word is restored immediately after its own probe, not in a second
 *     pass, so an unexpected reset leaves at most one word disturbed.
 *   - VERSION is checked after every word. A core that goes quiet is brought
 *     back up before the next one, and the offset is recorded.
 *   - RWBLECNTL is left at its reset value throughout: nothing is enabled, so
 *     a register that arms something has nothing to arm.
 *   - The PHY is off, so nothing here can key the radio up.
 *   - The whole region is snapshotted first and re-read at the end, so we can
 *     see whether probing one word disturbed another.
 */
#include <inttypes.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "blecore.h"

static const char *TAG = "survey";

#define CORE_BASE     0x60031000u
#define O_RWBLECNTL   0x000u
#define O_VERSION     0x004u
#define O_INTCNTL     0x00Cu
#define O_INTRAWSTAT  0x014u
#define O_INTACK      0x018u

#define SURVEY_OFF    0x080u
#define SURVEY_END    0x200u
#define SURVEY_WORDS  ((SURVEY_END - SURVEY_OFF) / 4u)   /* 96 */

/* The timebase counters live below this region and are known-live; nothing
 * here should be, but record anything that moves on its own. */
static inline uint32_t rd(uint32_t off)
{
    return *(volatile uint32_t *)(CORE_BASE + off);
}

static inline void wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(CORE_BASE + off) = val;
}

static uint32_t snap_a[SURVEY_WORDS];
static uint32_t snap_b[SURVEY_WORDS];
static uint32_t wmask[SURVEY_WORDS];
static bool     broke[SURVEY_WORDS];

/* Read the region twice, so a counter is not mistaken for a constant. */
static void stage1_read_only(void)
{
    ESP_LOGI(TAG, "--- 1: read 0x%03x..0x%03x twice, no writes ---",
             SURVEY_OFF, SURVEY_END - 4u);

    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        snap_a[i] = rd(SURVEY_OFF + i * 4u);
    }
    vTaskDelay(pdMS_TO_TICKS(50));
    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        snap_b[i] = rd(SURVEY_OFF + i * 4u);
    }

    unsigned nonzero = 0, moving = 0;
    for (unsigned i = 0; i < SURVEY_WORDS; i += 4) {
        printf("  +0x%03x: %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
               SURVEY_OFF + i * 4u,
               snap_a[i], snap_a[i + 1], snap_a[i + 2], snap_a[i + 3]);
    }
    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        if (snap_a[i] != 0) {
            nonzero++;
        }
        if (snap_a[i] != snap_b[i]) {
            moving++;
            printf("  MOVING +0x%03x: %08" PRIx32 " -> %08" PRIx32 "\n",
                   SURVEY_OFF + i * 4u, snap_a[i], snap_b[i]);
        }
    }
    ESP_LOGI(TAG, "1: %u of %u words non-zero, %u changed between reads",
             nonzero, SURVEY_WORDS, moving);
}

/* Write/read-back/restore, one word at a time, VERSION checked after each. */
static void stage2_widths(void)
{
    ESP_LOGI(TAG, "--- 2: writable width of each word ---");

    unsigned resets = 0;
    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        uint32_t off  = SURVEY_OFF + i * 4u;
        uint32_t orig = rd(off);

        wr(off, 0xffffffffu);
        uint32_t ones = rd(off);
        wr(off, 0x00000000u);
        uint32_t zeros = rd(off);

        wr(off, orig);                       /* restore immediately */

        wmask[i] = ones ^ zeros;
        broke[i] = (rd(O_VERSION) != BLECORE_VERSION_EXPECTED);

        if (broke[i]) {
            resets++;
            ESP_LOGW(TAG, "  +0x%03" PRIx32 " took the core down; bringing it back",
                     off);
            blecore_bringup();
            wr(O_INTCNTL, 0);
        }
    }
    ESP_LOGI(TAG, "2: %u words took the core down", resets);
}

/* Group by writable width. A 96-line hex dump is not an answer; "these six
 * words accept exactly 14 bits" is. */
static void stage3_classify(void)
{
    ESP_LOGI(TAG, "--- 3: candidates, grouped by writable width ---");

    unsigned implemented = 0;
    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        if (wmask[i] != 0) {
            implemented++;
        }
    }
    ESP_LOGI(TAG, "  %u of %u words are implemented at all",
             implemented, SURVEY_WORDS);

    /* Contiguous bottom-bit fields are the interesting shape. */
    for (unsigned width = 1; width <= 32; width++) {
        uint32_t want = (width == 32) ? 0xffffffffu : ((1u << width) - 1u);
        bool any = false;
        for (unsigned i = 0; i < SURVEY_WORDS; i++) {
            if (wmask[i] == want) {
                if (!any) {
                    printf("  %2u-bit fields:", width);
                    any = true;
                }
                printf(" +0x%03x", SURVEY_OFF + i * 4u);
            }
        }
        if (any) {
            printf("\n");
        }
    }

    /* Anything that is implemented but not a clean bottom-bit field. */
    bool any_odd = false;
    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        uint32_t m = wmask[i];
        if (m == 0) {
            continue;
        }
        bool clean = ((m + 1u) & m) == 0;     /* 0b0...01...1 */
        if (!clean) {
            if (!any_odd) {
                ESP_LOGI(TAG, "  split/odd masks (not a bottom-bit field):");
                any_odd = true;
            }
            printf("    +0x%03x mask %08" PRIx32 " reset %08" PRIx32 "\n",
                   SURVEY_OFF + i * 4u, m, snap_a[i]);
        }
    }

    /* EM-offset-shaped candidates. The mapping table encodes an EM offset in
     * 14 bits, so a register that carries one should accept about that. */
    ESP_LOGI(TAG, "  EM-pointer-shaped (12..18 bit fields, the interesting ones):");
    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        uint32_t m = wmask[i];
        if (m == 0) {
            continue;
        }
        unsigned bits = 0;
        for (unsigned b = 0; b < 32; b++) {
            if (m & (1u << b)) {
                bits++;
            }
        }
        if (bits >= 12 && bits <= 18) {
            printf("    +0x%03x mask %08" PRIx32 " (%u bits) reset %08" PRIx32 "\n",
                   SURVEY_OFF + i * 4u, m, bits, snap_a[i]);
        }
    }
}

static void stage4_drift(void)
{
    unsigned drift = 0;
    for (unsigned i = 0; i < SURVEY_WORDS; i++) {
        uint32_t now = rd(SURVEY_OFF + i * 4u);
        if (now != snap_a[i]) {
            printf("  DRIFT +0x%03x: %08" PRIx32 " -> %08" PRIx32 "\n",
                   SURVEY_OFF + i * 4u, snap_a[i], now);
            drift++;
        }
    }
    ESP_LOGI(TAG, "4: %u words differ from the pre-probe snapshot", drift);
    ESP_LOGI(TAG, "   RWBLECNTL=%08" PRIx32 " VERSION=%08" PRIx32
                  " INTRAWSTAT=%08" PRIx32,
             rd(O_RWBLECNTL), rd(O_VERSION), rd(O_INTRAWSTAT));
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== register survey 0x080..0x1FF ===");

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }

    ESP_LOGI(TAG, "INTCNTL %08" PRIx32 " -> masked; RWBLECNTL left at %08" PRIx32,
             rd(O_INTCNTL), rd(O_RWBLECNTL));
    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);

    stage1_read_only();
    vTaskDelay(pdMS_TO_TICKS(300));

    stage2_widths();
    vTaskDelay(pdMS_TO_TICKS(300));

    stage3_classify();
    vTaskDelay(pdMS_TO_TICKS(300));

    stage4_drift();

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
