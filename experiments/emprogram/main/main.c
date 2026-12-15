/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Step B: program the Exchange Memory map, and find out whether the hardware
 * reads it.
 *
 * Step 1 (experiments/emmap) established what the table IS: 57 words at +0x204..+0x2c4
 * and +0x2e0..+0x2fc, empty out of reset, every bit writable. That settled
 * ownership -- the map is firmware state and filling it is our job -- but it
 * did NOT establish that anything consumes it. A 57-word scratchpad that no
 * hardware reads would behave identically in that experiment.
 *
 * So the question here is consumption, not layout:
 *
 *   B1  Does our encoding round-trip? We program from a real DRAM allocation
 *       and decode what we read back. If the addresses do not come out again,
 *       the inherited encoding is wrong and everything above it is too.
 *
 *   B2  Is an idle core really idle? Poison the backing RAM and leave it alone.
 *       Anything that changes without us asking means the core is already
 *       reading or writing EM, which would rewrite what "idle" means for every
 *       experiment we have run so far.
 *
 *   B3  Does the Exchange Table pre-fetch touch our RAM? RWBLE_EN (bit 8) is
 *       documented as enabling the Exchange Table PRE-FETCH -- not the core, as
 *       step A proved when the timebase ran with RWBLECNTL still 0. It is
 *       therefore the smallest possible thing we can switch on that would make
 *       the core go and read EM. If our poison comes back changed, the map is
 *       live and we have found the path from table to memory.
 *
 * Ordered by risk, and B3 is guarded hard:
 *
 *   - INTCNTL stays 0 throughout. We poll INTRAWSTAT instead, so no BLE
 *     interrupt is ever delivered to a CPU that has no handler installed.
 *     "First goal is to not make it crash" applies most sharply right here.
 *   - EM page 0 is zero-filled rather than poisoned before the pre-fetch runs.
 *     If the Exchange Table lives at EM offset 0 -- which we do not know -- an
 *     all-zero descriptor is the most benign thing we can hand the core. The
 *     poison that we watch for changes lives in pages 1 and up.
 *   - The enable is brief and is cleared again before anything else runs.
 *
 * The backing buffer is static and never freed: the map would otherwise be
 * left pointing at memory the heap had handed to someone else.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "blecore.h"

static const char *TAG = "stepB";

/* Register access is local to the probe, as it is in experiments/emmap: blecore_regs.h
 * is private to the component, and the EM table offsets below are not in the
 * driver anyway -- the driver should not carry an address until an experiment
 * has forced it to. */
#define CORE_BASE       0x60031000u
#define O_RWBLECNTL     0x000u
#define O_INTCNTL       0x00Cu
#define O_INTRAWSTAT    0x014u

static inline uint32_t core_rd(uint32_t off)
{
    return *(volatile uint32_t *)(CORE_BASE + off);
}

static inline void core_wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(CORE_BASE + off) = val;
}

/* The table, as measured in step 1: two banks with a live register in the gap.
 * 49 words then 8, not the 56 the inherited map claimed. */
#define EM_BANK0_OFF    0x204u
#define EM_BANK0_WORDS  49u              /* +0x204 .. +0x2c4 */
#define EM_BANK1_OFF    0x2e0u
#define EM_BANK1_WORDS  8u               /* +0x2e0 .. +0x2fc */
#define EM_ENTRIES      (EM_BANK0_WORDS + EM_BANK1_WORDS)   /* 57 */

/* Inherited encoding (docs/prior-hypotheses.md S1), under test here:
 *   EM offset   = (reg >> 18) << 2
 *   RAM address = ((reg & 0x3ffff) << 2) | 0x3fc00000
 * Verified by construction to span all of C3 DRAM: 0x3fc80000 encodes to
 * field 0x20000 and 0x3fce0000 to 0x38000, both inside 18 bits. */
#define EM_RAM_BASE     0x3fc00000u
#define EM_RAM_MASK     0x0003ffffu
#define EM_PAGE         1024u            /* offsets resolve by 1 KB page */

#define RWBLE_EN        (1u << 8)

#define POISON          0xA5A5A5A5u

static uint8_t *em_ram;                  /* EM_ENTRIES pages, 1 KB aligned */

static uint32_t entry_off(unsigned i)
{
    return (i < EM_BANK0_WORDS) ? (EM_BANK0_OFF + i * 4u)
                                : (EM_BANK1_OFF + (i - EM_BANK0_WORDS) * 4u);
}

static uint32_t encode(uint32_t em_offset, uint32_t ram)
{
    return ((em_offset >> 2) << 18) | (((ram - EM_RAM_BASE) >> 2) & EM_RAM_MASK);
}

static uint32_t decode_em(uint32_t reg)  { return (reg >> 18) << 2; }
static uint32_t decode_ram(uint32_t reg) { return ((reg & EM_RAM_MASK) << 2) | EM_RAM_BASE; }

/* B1: program every entry so EM page i lands on page i of our buffer, then read
 * the table back and decode it. Both halves must survive the round trip. */
static bool stage1_program(void)
{
    ESP_LOGI(TAG, "--- B1: program %u entries from a real allocation ---", EM_ENTRIES);
    ESP_LOGI(TAG, "backing buffer: %p .. %p (%u pages of %u B)",
             em_ram, em_ram + EM_ENTRIES * EM_PAGE, EM_ENTRIES, EM_PAGE);

    unsigned bad = 0;
    for (unsigned i = 0; i < EM_ENTRIES; i++) {
        uint32_t em   = i * EM_PAGE;
        uint32_t ram  = (uint32_t)(uintptr_t)(em_ram + i * EM_PAGE);
        uint32_t want = encode(em, ram);

        core_wr(entry_off(i), want);
        uint32_t got = core_rd(entry_off(i));

        if (got != want || decode_em(got) != em || decode_ram(got) != ram) {
            bad++;
            printf("  [%2u] @+0x%03" PRIx32 " wrote %08" PRIx32 " read %08" PRIx32
                   "  em 0x%04" PRIx32 " (want 0x%04" PRIx32 ")"
                   "  ram 0x%08" PRIx32 " (want 0x%08" PRIx32 ")\n",
                   i, entry_off(i), want, got,
                   decode_em(got), em, decode_ram(got), ram);
        } else if (i < 3 || i == EM_ENTRIES - 1) {
            printf("  [%2u] @+0x%03" PRIx32 " reg=%08" PRIx32
                   "  em=0x%04" PRIx32 "  ram=0x%08" PRIx32 "  OK\n",
                   i, entry_off(i), got, decode_em(got), decode_ram(got));
        }
    }

    ESP_LOGI(TAG, "B1 %s: %u of %u entries round-tripped",
             bad ? "FAIL" : "PASS", EM_ENTRIES - bad, EM_ENTRIES);
    return bad == 0;
}

/* Count pages whose poison has been disturbed, and report the first word that
 * differs so a real core write can be told apart from our own footprint. */
static unsigned scan_poison(const char *when, unsigned first_page)
{
    unsigned touched = 0;
    const uint32_t *w = (const uint32_t *)em_ram;

    for (unsigned p = first_page; p < EM_ENTRIES; p++) {
        for (unsigned k = 0; k < EM_PAGE / 4u; k++) {
            uint32_t v = w[p * (EM_PAGE / 4u) + k];
            if (v != POISON) {
                printf("  %s: page %u word %u (em 0x%04x) = %08" PRIx32 "\n",
                       when, p, k, (unsigned)(p * EM_PAGE + k * 4u), v);
                touched++;
                break;
            }
        }
    }
    return touched;
}

/* B2: with the map programmed and the core otherwise untouched, nothing should
 * move. This is the control for B3 -- without it, any change there could just
 * be something that was happening all along. */
static void stage2_quiescent(void)
{
    ESP_LOGI(TAG, "--- B2: poison the backing RAM, confirm an idle core is idle ---");

    memset(em_ram, 0xA5, EM_ENTRIES * EM_PAGE);
    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " INTRAWSTAT=%08" PRIx32 " (before wait)",
             core_rd(O_RWBLECNTL), core_rd(O_INTRAWSTAT));

    vTaskDelay(pdMS_TO_TICKS(500));

    unsigned touched = scan_poison("B2 disturbed", 0);
    ESP_LOGI(TAG, "B2 %s: %u of %u pages disturbed after 500 ms idle",
             touched ? "UNEXPECTED" : "PASS", touched, EM_ENTRIES);
    ESP_LOGI(TAG, "     INTRAWSTAT=%08" PRIx32, core_rd(O_INTRAWSTAT));
}

/* B3: the smallest switch that should make the core read EM.
 *
 * Page 0 is zeroed first: if the Exchange Table sits at EM offset 0, a table of
 * zeroes is the most harmless thing to hand a pre-fetcher. Pages 1.. keep their
 * poison, and those are what we watch. */
static void stage3_prefetch(void)
{
    ESP_LOGI(TAG, "--- B3: enable Exchange Table pre-fetch (RWBLE_EN) ---");

    memset(em_ram, 0xA5, EM_ENTRIES * EM_PAGE);
    memset(em_ram, 0x00, EM_PAGE);                 /* page 0 benign */

    /* INTCNTL is NOT zero out of reset -- measured 0x0060003f, i.e. several
     * sources are already enabled before anyone asked. Nothing crashed on the
     * first run only because the aggregated RWBLE line is not routed to a CPU
     * handler; that is luck, not a guard. Mask it explicitly. */
    uint32_t intcntl_reset = core_rd(O_INTCNTL);
    ESP_LOGI(TAG, "INTCNTL=%08" PRIx32 " out of reset; masking to 0", intcntl_reset);
    core_wr(O_INTCNTL, 0);
    ESP_LOGI(TAG, "INTCNTL=%08" PRIx32 " (masked)", core_rd(O_INTCNTL));

    uint32_t raw_before = core_rd(O_INTRAWSTAT);

    core_wr(O_RWBLECNTL, core_rd(O_RWBLECNTL) | RWBLE_EN);
    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32, core_rd(O_RWBLECNTL));

    vTaskDelay(pdMS_TO_TICKS(200));

    uint32_t raw_after = core_rd(O_INTRAWSTAT);

    /* Off again before anything else runs. */
    core_wr(O_RWBLECNTL, core_rd(O_RWBLECNTL) & ~RWBLE_EN);
    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " (pre-fetch off again)",
             core_rd(O_RWBLECNTL));

    ESP_LOGI(TAG, "INTRAWSTAT %08" PRIx32 " -> %08" PRIx32 "%s",
             raw_before, raw_after,
             (raw_before != raw_after) ? "   <-- core raised something" : "");

    /* Page 0 was handed over zeroed, so report it separately from the poison. */
    unsigned page0 = 0;
    const uint32_t *w0 = (const uint32_t *)em_ram;
    for (unsigned k = 0; k < EM_PAGE / 4u; k++) {
        if (w0[k] != 0) {
            printf("  B3 page 0 word %u (em 0x%04x) = %08" PRIx32 "\n",
                   k, (unsigned)(k * 4u), w0[k]);
            if (++page0 >= 8) {
                break;
            }
        }
    }

    unsigned touched = scan_poison("B3 written", 1);

    if (page0 || touched) {
        ESP_LOGI(TAG, "B3 RESULT: the map is LIVE -- the core reached our RAM "
                      "(page 0: %u words changed, pages 1..: %u pages touched)",
                 page0, touched);
    } else {
        ESP_LOGW(TAG, "B3 RESULT: no write reached our RAM. Either the pre-fetch "
                      "only READS (invisible here), or the table needs more than "
                      "RWBLE_EN before it is consulted.");
    }
}

/* B4: is the map actually consulted?
 *
 * B3 showed the core reacts to RWBLE_EN -- INTRAWSTAT went 0x00000000 ->
 * 0x00600001 -- but it wrote nothing, so "it read our RAM" and "it errored
 * without ever looking" produce the same evidence. A pre-fetch that only reads
 * is invisible to a poison scan.
 *
 * The way to watch a read without a bus monitor is to change what is there and
 * see whether the reaction changes with it. If INTRAWSTAT depends on the bytes
 * in our buffer, the core fetched those bytes, and the map is live. If it is
 * identical no matter what we put there -- including with the table blanked
 * back to unmapped -- then nothing is resolving through it yet.
 *
 * Every trial acks the status back to zero first, so each result stands alone
 * rather than accumulating the previous trial's bits. */
#define O_INTACK  0x018u

static uint32_t trial(const char *what, uint8_t fill, bool map_programmed)
{
    /* Table either points at our buffer or is blanked to unmapped. */
    for (unsigned i = 0; i < EM_ENTRIES; i++) {
        uint32_t ram = (uint32_t)(uintptr_t)(em_ram + i * EM_PAGE);
        core_wr(entry_off(i), map_programmed ? encode(i * EM_PAGE, ram) : 0u);
    }

    memset(em_ram, POISON & 0xff, EM_ENTRIES * EM_PAGE);
    memset(em_ram, fill, EM_PAGE);              /* page 0 is what the ET would sit in */

    core_wr(O_INTACK, 0xffffffffu);             /* start from a clean status */
    uint32_t before = core_rd(O_INTRAWSTAT);

    core_wr(O_RWBLECNTL, core_rd(O_RWBLECNTL) | RWBLE_EN);
    vTaskDelay(pdMS_TO_TICKS(100));
    uint32_t after = core_rd(O_INTRAWSTAT);
    core_wr(O_RWBLECNTL, core_rd(O_RWBLECNTL) & ~RWBLE_EN);

    unsigned touched = 0;
    const uint32_t *w = (const uint32_t *)em_ram;
    for (unsigned k = 0; k < EM_PAGE / 4u; k++) {
        uint32_t want = (uint32_t)fill * 0x01010101u;
        if (w[k] != want) {
            touched++;
        }
    }

    ESP_LOGI(TAG, "  %-28s map=%-3s  INTRAWSTAT %08" PRIx32 " -> %08" PRIx32
                  "   page0 words changed: %u",
             what, map_programmed ? "yes" : "no", before, after, touched);
    return after;
}

static void stage4_is_the_map_consulted(void)
{
    ESP_LOGI(TAG, "--- B4: does the core's reaction depend on what we put in RAM? ---");

    core_wr(O_INTCNTL, 0);                      /* stay masked throughout */

    uint32_t r_zero = trial("page0 = 0x00, mapped",   0x00, true);
    uint32_t r_ones = trial("page0 = 0xff, mapped",   0xff, true);
    uint32_t r_a5   = trial("page0 = 0xa5, mapped",   0xa5, true);
    uint32_t r_unm  = trial("page0 = 0x00, UNMAPPED", 0x00, false);

    bool content_matters = (r_zero != r_ones) || (r_zero != r_a5);
    bool mapping_matters = (r_zero != r_unm);

    ESP_LOGI(TAG, "B4: reaction varies with page-0 CONTENT: %s",
             content_matters ? "YES -- the core read our RAM" : "no");
    ESP_LOGI(TAG, "B4: reaction varies with the MAP being programmed: %s",
             mapping_matters ? "YES -- the table is resolved through" : "no");

    if (content_matters || mapping_matters) {
        ESP_LOGI(TAG, "B4 RESULT: the EM map is LIVE");
    } else {
        ESP_LOGW(TAG, "B4 RESULT: inconclusive -- the pre-fetch reacts to being "
                      "enabled but not to anything we placed behind the map. "
                      "Something beyond RWBLE_EN is still required.");
    }

    /* Leave the table pointing at real memory rather than half a trial. */
    for (unsigned i = 0; i < EM_ENTRIES; i++) {
        core_wr(entry_off(i), encode(i * EM_PAGE,
                (uint32_t)(uintptr_t)(em_ram + i * EM_PAGE)));
    }
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));   /* let the USB console attach */

    ESP_LOGI(TAG, "=== Step B: program the EM map, does the hardware read it? ===");

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }

    /* Static for the run's lifetime: a map pointing into freed heap would be a
     * loaded gun aimed at whatever allocated next. */
    em_ram = heap_caps_aligned_alloc(EM_PAGE, EM_ENTRIES * EM_PAGE,
                                     MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!em_ram) {
        ESP_LOGE(TAG, "could not allocate %u B of internal RAM",
                 EM_ENTRIES * EM_PAGE);
        return;
    }
    if (((uint32_t)(uintptr_t)em_ram & 3u) != 0 ||
        (uint32_t)(uintptr_t)em_ram < EM_RAM_BASE) {
        ESP_LOGE(TAG, "buffer at %p is not encodable in the table", em_ram);
        return;
    }

    if (!stage1_program()) {
        ESP_LOGE(TAG, "encoding does not round-trip -- stopping before B2/B3");
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(200));

    stage2_quiescent();
    vTaskDelay(pdMS_TO_TICKS(200));

    stage3_prefetch();
    vTaskDelay(pdMS_TO_TICKS(200));

    stage4_is_the_map_consulted();

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
