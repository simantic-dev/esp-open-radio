/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* What does it take to make the core read Exchange Memory?
 *
 * Step B concluded that RWBLE_EN alone produces no EM traffic. That conclusion
 * stands, but its evidence was weaker than it was written up as, and the flaw
 * is worth stating plainly because it shapes this whole experiment:
 *
 *   B4 varied only EM page 0 and left pages 1..56 at a constant poison. If the
 *   core reads any offset at or above 0x400, it saw identical bytes in every
 *   trial -- so a LIVE map would have produced exactly the null result that was
 *   recorded. B4 could only ever have detected a fetch from page 0.
 *
 * The fix removes the guess entirely: fill the WHOLE buffer uniformly and vary
 * that. Then whatever offset the core reads, it reads the value under test, and
 * any byte that comes back different from the fill is a core write with no
 * ambiguity about which page it landed in.
 *
 * Three stages, each a superset of the last:
 *
 *   1. Whole-buffer variation under RWBLE_EN. This is B4 done properly.
 *
 *   2. RWBLE_EN paired with each other RWBLECNTL bit. The inventory found 26
 *      sticky bits and we understand two of them. "Something beyond RWBLE_EN is
 *      required" is a hypothesis with 25 cheap candidates, so test them all
 *      rather than reason about which is likeliest.
 *
 *   3. Every implemented register in 0x080..0x1FC as a candidate Exchange Table
 *      pointer: write a plausible EM offset into it, then vary the buffer. The
 *      survey narrowed this to seven by field width, but width is a weak filter
 *      and the sweep is affordable, so sweep the lot.
 *
 * Detection. Two independent signals per trial:
 *   - any word of the buffer differing from the uniform fill  (a core WRITE)
 *   - INTRAWSTAT differing between the two fills              (a core READ,
 *     inferred behaviourally, since a read leaves no trace in RAM)
 * INTRAWSTAT bit 0 is excluded from the comparison: the inventory established
 * it is a timer tick that appears on dwell alone, so it would fire on every
 * trial and mask everything else. Raw values are printed for any hit.
 *
 * Safety. PHY off. INTCNTL masked, and the interrupt path is now validated
 * (experiments/irq) so we know a raised interrupt cannot storm. Every candidate register
 * is restored immediately after its own trial. RWBLECNTL is returned to its
 * reset value between trials. VERSION is checked after each stage-3 candidate
 * and the core brought back up if it goes quiet. The crypto block at
 * 0x0b0..0x0c0 is skipped outright -- AES is out of scope, and the survey showed
 * poking it latches state.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "blecore.h"

static const char *TAG = "emhunt";

#define CORE_BASE     0x60031000u
#define O_RWBLECNTL   0x000u
#define O_VERSION     0x004u
#define O_INTCNTL     0x00Cu
#define O_INTRAWSTAT  0x014u
#define O_INTACK      0x018u

#define RWBLE_EN      (1u << 8)
#define SWINT_BIT     (1u << 27)     /* known: software interrupt, not useful here */
#define TIMER_BIT     0x00000001u    /* INTRAWSTAT: known timer tick, excluded */

#define EM_BANK0_OFF   0x204u
#define EM_BANK0_WORDS 49u
#define EM_BANK1_OFF   0x2e0u
#define EM_BANK1_WORDS 8u
#define EM_ENTRIES     (EM_BANK0_WORDS + EM_BANK1_WORDS)
#define EM_RAM_BASE    0x3fc00000u
#define EM_RAM_MASK    0x0003ffffu
#define EM_PAGE        1024u

#define CAND_OFF       0x080u
#define CAND_END       0x200u
#define CRYPTO_LO      0x0b0u        /* skipped: AES block, out of scope */
#define CRYPTO_HI      0x0c0u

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

static void program_map(void)
{
    for (unsigned i = 0; i < EM_ENTRIES; i++) {
        uint32_t ram = (uint32_t)(uintptr_t)(em_ram + i * EM_PAGE);
        wr(entry_off(i), ((i * EM_PAGE) >> 2) << 18
                         | (((ram - EM_RAM_BASE) >> 2) & EM_RAM_MASK));
    }
}

/* One trial: uniform fill, enable, dwell, disable. Returns INTRAWSTAT and
 * reports how many words came back different from the fill. */
static uint32_t trial(uint8_t fill, uint32_t cntl_extra, unsigned *written)
{
    memset(em_ram, fill, EM_ENTRIES * EM_PAGE);

    wr(O_INTACK, 0xffffffffu);
    wr(O_RWBLECNTL, RWBLE_EN | cntl_extra);
    vTaskDelay(pdMS_TO_TICKS(DWELL_MS));
    uint32_t raw = rd(O_INTRAWSTAT);
    wr(O_RWBLECNTL, 0);

    uint32_t want = (uint32_t)fill * 0x01010101u;
    const uint32_t *w = (const uint32_t *)em_ram;
    unsigned n = 0;
    for (unsigned k = 0; k < (EM_ENTRIES * EM_PAGE) / 4u; k++) {
        if (w[k] != want) {
            if (n < 4) {
                printf("      WRITE at em 0x%04x: %08" PRIx32 " (fill %08" PRIx32 ")\n",
                       (unsigned)(k * 4u), w[k], want);
            }
            n++;
        }
    }
    *written = n;
    return raw;
}

/* Run the same configuration against two different uniform fills and say
 * whether the core cared. Returns true on any signal. */
static bool probe(const char *what, uint32_t cntl_extra, bool verbose)
{
    unsigned w_zero = 0, w_ones = 0;
    uint32_t r_zero = trial(0x00, cntl_extra, &w_zero);
    uint32_t r_ones = trial(0xff, cntl_extra, &w_ones);

    bool wrote   = (w_zero || w_ones);
    bool differs = ((r_zero ^ r_ones) & ~TIMER_BIT) != 0;

    if (verbose || wrote || differs) {
        ESP_LOGI(TAG, "  %-34s raw %08" PRIx32 " / %08" PRIx32
                      "  writes %u / %u%s",
                 what, r_zero, r_ones, w_zero, w_ones,
                 (wrote || differs) ? "   <-- SIGNAL" : "");
    }
    return wrote || differs;
}

/* 1: B4 done properly -- vary the whole buffer, not just page 0. */
static bool stage1_whole_buffer(void)
{
    ESP_LOGI(TAG, "--- 1: whole-buffer variation under RWBLE_EN (B4, corrected) ---");
    bool hit = probe("RWBLE_EN alone", 0, true);
    ESP_LOGI(TAG, "1: %s", hit ? "SIGNAL -- the map is live"
                               : "no signal; RWBLE_EN alone still reads nothing");
    return hit;
}

/* 2: RWBLE_EN paired with every other implemented control bit. */
static bool stage2_cntl_pairs(void)
{
    ESP_LOGI(TAG, "--- 2: RWBLE_EN | each other RWBLECNTL bit ---");

    bool any = false;
    for (unsigned b = 0; b < 32; b++) {
        uint32_t bit = 1u << b;
        if (bit == RWBLE_EN || bit == SWINT_BIT) {
            continue;                     /* itself, and the known software int */
        }
        wr(O_RWBLECNTL, bit);             /* implemented? */
        bool live = (rd(O_RWBLECNTL) & bit) != 0;
        wr(O_RWBLECNTL, 0);
        if (!live) {
            continue;
        }

        char label[40];
        snprintf(label, sizeof label, "RWBLE_EN | bit %u", b);
        if (probe(label, bit, false)) {
            any = true;
        }
    }
    ESP_LOGI(TAG, "2: %s", any ? "at least one pairing produced a signal"
                               : "no pairing of RWBLE_EN with another bit reads EM");
    return any;
}

/* 3: every implemented register in the surveyed region as a candidate pointer. */
static bool stage3_pointer_sweep(void)
{
    ESP_LOGI(TAG, "--- 3: candidate Exchange Table pointers, 0x%03x..0x%03x ---",
             CAND_OFF, CAND_END - 4u);

    bool any = false;
    for (uint32_t off = CAND_OFF; off < CAND_END; off += 4u) {
        if (off >= CRYPTO_LO && off <= CRYPTO_HI) {
            continue;                     /* AES block, deliberately untouched */
        }

        uint32_t orig = rd(off);
        wr(off, 0xffffffffu);
        bool implemented = (rd(off) != orig) || (orig == 0xffffffffu);
        wr(off, orig);
        if (!implemented) {
            continue;
        }

        /* Point it at EM page 1. The buffer is uniform, so the exact offset
         * does not matter -- only that it addresses mapped EM. */
        wr(off, 0x0400u);
        uint32_t held = rd(off);

        char label[48];
        snprintf(label, sizeof label, "+0x%03x = 0x0400 (reads %08" PRIx32 ")",
                 (unsigned)off, held);
        if (probe(label, 0, false)) {
            any = true;
        }

        wr(off, orig);                    /* restore immediately */

        if (rd(O_VERSION) != BLECORE_VERSION_EXPECTED) {
            ESP_LOGW(TAG, "  +0x%03" PRIx32 " took the core down; bringing it back", off);
            blecore_bringup();
            wr(O_INTCNTL, 0);
            program_map();
        }
    }
    ESP_LOGI(TAG, "3: %s", any ? "at least one candidate produced a signal"
                               : "no register in the region turns on EM reads");
    return any;
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== what makes the core read Exchange Memory? ===");

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }
    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);

    em_ram = heap_caps_aligned_alloc(EM_PAGE, EM_ENTRIES * EM_PAGE,
                                     MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!em_ram) {
        ESP_LOGE(TAG, "could not allocate %u B", EM_ENTRIES * EM_PAGE);
        return;
    }
    program_map();
    ESP_LOGI(TAG, "map programmed, %u pages at %p", EM_ENTRIES, em_ram);

    bool s1 = stage1_whole_buffer();
    vTaskDelay(pdMS_TO_TICKS(200));

    bool s2 = stage2_cntl_pairs();
    vTaskDelay(pdMS_TO_TICKS(200));

    bool s3 = stage3_pointer_sweep();

    ESP_LOGI(TAG, "--- verdict ---");
    if (s1 || s2 || s3) {
        ESP_LOGI(TAG, "the core CAN be made to touch EM; see the SIGNAL lines above");
    } else {
        ESP_LOGW(TAG, "nothing in RWBLECNTL, and no register in 0x080..0x1FC, "
                      "makes the core read EM. Whatever arms the fetch is "
                      "outside the region we have mapped.");
    }
    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " VERSION=%08" PRIx32,
             rd(O_RWBLECNTL), rd(O_VERSION));

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
