/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Replay the vendor's register state and see if EM comes alive.
 *
 * Everything so far has looked for a single enable and not found one:
 * RWBLE_EN alone, RWBLE_EN paired with each of 25 other control bits, all 96
 * registers in 0x080..0x1FC, and finally the vendor's own RWBLECNTL word
 * 0x0010070f. Zero bytes written into a mapped buffer in every case.
 *
 * experiments/vendordelta photographed what the closed controller actually holds. This
 * program writes that state back with OUR bring-up and NO vendor blob linked,
 * and asks the only question left: does the core read EM when it is configured
 * the way the hardware evidently expects?
 *
 * ON METHOD. Register values read out of silicon are hardware measurements, the
 * same tier as everything else in docs/measured-behaviour.md, and no decompiler
 * is involved. But a wholesale replay is a DIAGNOSTIC, not a design -- copying
 * 43 values we do not understand is not a controller. So stage 3 minimises:
 * drop each register in turn and keep it only if the signal dies without it.
 * Only the minimal, understood subset earns a place in components/blecore.
 *
 * TWO DELIBERATE DEVIATIONS from a literal replay, both for safety:
 *   - the mapping table points at OUR buffer, not the vendor's RAM
 *   - +0x380 likewise. Its reset value 0x3fc88000 sits below the IDF heap in
 *     static/BSS; if the core ever writes through it we would corrupt
 *     ourselves. Pointing it into our own buffer keeps any write contained.
 * INTCNTL is also held at 0 rather than the vendor's 0x00640166: we poll, and
 * an interrupt mask cannot plausibly gate a fetch. It is tried as a variant.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "blecore.h"

static const char *TAG = "replay";

#define CORE_BASE   0x60031000u
#define O_RWBLECNTL 0x000u
#define O_VERSION   0x004u
#define O_INTCNTL   0x00Cu
#define O_INTRAW    0x014u
#define O_INTACK    0x018u
#define O_EMBASE    0x380u

#define VENDOR_CNTL 0x0010070fu
#define VENDOR_INTCNTL 0x00640166u
#define TIMER_BITS  0x00000801u

#define EM_B0_OFF   0x204u
#define EM_B0_N     48u
#define EM_B1_OFF   0x2e0u
#define EM_B1_N     8u
#define EM_N        (EM_B0_N + EM_B1_N)
#define EM_RAMBASE  0x3fc00000u
#define EM_RAMMASK  0x0003ffffu
#define EM_PAGE     1024u
#define DWELL_MS    100

/* Captured from the running vendor controller by experiments/vendordelta.
 * RWBLECNTL is applied last, separately; the map and +0x380 are repointed. */
typedef struct { uint16_t off; uint32_t val; } reg_t;

static const reg_t VENDOR[] = {
    {0x008, 0x0f22d0b0}, {0x024, 0x00001000}, {0x048, 0x0003fff7},
    {0x070, 0x00000002}, {0x074, 0x00001020}, {0x078, 0x0cc10100},
    {0x07c, 0xe400e400}, {0x080, 0x00640064}, {0x084, 0x00640064},
    {0x088, 0x00640064}, {0x08c, 0x00000064}, {0x090, 0x00200408},
    {0x094, 0x00020407}, {0x098, 0x0f020407}, {0x09c, 0x0a020008},
    {0x0e0, 0x0190012c}, {0x0f8, 0x00001221}, {0x120, 0xffff02d9},
    {0x124, 0x00010001}, {0x130, 0x000c0c00}, {0x134, 0x00000c00},
    {0x138, 0x000c0c00}, {0x13c, 0x00000c00}, {0x148, 0x00000010},
    {0x150, 0x000000f3}, {0x15c, 0x8888888f}, {0x170, 0x000a0c60},
    {0x174, 0x00000c60}, {0x178, 0x003473b2}, {0x17c, 0x001d58aa},
    {0x184, 0x000a0000}, {0x1a4, 0x000a0000}, {0x1c4, 0x000a0000},
    {0x2c4, 0x07fe007f}, {0x2d4, 0x000000ff}, {0x2d8, 0x0000001e},
    {0x310, 0x0001efef}, {0x364, 0xc0007900}, {0x378, 0x02006241},
    {0x384, 0x00000007},
};
#define NVENDOR (sizeof VENDOR / sizeof VENDOR[0])

static uint8_t *em_ram;
static bool     use_reg[NVENDOR];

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

static void apply(bool with_intcntl)
{
    for (unsigned i = 0; i < NVENDOR; i++) {
        if (use_reg[i]) {
            wr(VENDOR[i].off, VENDOR[i].val);
        }
    }
    wr(O_EMBASE, (uint32_t)(uintptr_t)em_ram);   /* contained, not 0x3fc88000 */
    wr(O_INTCNTL, with_intcntl ? VENDOR_INTCNTL : 0u);
}

static uint32_t run(uint8_t fill, bool mapped, bool with_intcntl, unsigned *written)
{
    memset(em_ram, fill, EM_N * EM_PAGE);
    set_map(mapped);
    apply(with_intcntl);

    wr(O_INTACK, 0xffffffffu);
    wr(O_RWBLECNTL, VENDOR_CNTL);
    vTaskDelay(pdMS_TO_TICKS(DWELL_MS));
    uint32_t raw = rd(O_INTRAW);
    wr(O_RWBLECNTL, 0);
    wr(O_INTCNTL, 0);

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

static bool probe(const char *what, bool mapped, bool with_intcntl, bool loud)
{
    unsigned w0 = 0, w1 = 0;
    uint32_t r0 = run(0x00, mapped, with_intcntl, &w0);
    uint32_t r1 = run(0xff, mapped, with_intcntl, &w1);
    bool sig = (w0 || w1) || (((r0 ^ r1) & ~TIMER_BITS) != 0);
    if (loud || sig) {
        ESP_LOGI(TAG, "  %-34s raw %08" PRIx32 " / %08" PRIx32 "  writes %u / %u%s",
                 what, r0, r1, w0, w1, sig ? "   <== SIGNAL" : "");
    }
    return sig;
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== replay the vendor register state, no blob linked ===");

    if (blecore_bringup() != ESP_OK) { ESP_LOGE(TAG, "L0 failed"); return; }
    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);

    em_ram = heap_caps_aligned_alloc(EM_PAGE, EM_N * EM_PAGE,
                                     MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!em_ram) { ESP_LOGE(TAG, "alloc failed"); return; }
    ESP_LOGI(TAG, "buffer %p, %u pages; replaying %u registers",
             em_ram, EM_N, (unsigned)NVENDOR);

    for (unsigned i = 0; i < NVENDOR; i++) { use_reg[i] = true; }

    ESP_LOGI(TAG, "--- 1: full replay ---");
    bool full    = probe("all 40 + RWBLECNTL, mapped", true,  false, true);
    bool blanked = probe("all 40, table BLANKED",      false, false, true);
    bool with_ic = probe("all 40 + INTCNTL, mapped",   true,  true,  true);

    if (!full && !with_ic) {
        ESP_LOGW(TAG, "1: no signal even with the vendor's own register state. "
                      "The core needs a scheduled EVENT, not just configuration.");
        ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " VERSION=%08" PRIx32,
                 rd(O_RWBLECNTL), rd(O_VERSION));
        ESP_LOGI(TAG, "=== done ===");
        while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
    }
    if (blanked) {
        ESP_LOGW(TAG, "1: signal survives an unmapped table -- not the map. "
                      "Not minimising a result that its own control falsifies.");
        ESP_LOGI(TAG, "=== done ===");
        while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
    }

    ESP_LOGI(TAG, "--- 2: minimise -- drop each register, keep only what matters ---");
    unsigned kept = 0;
    for (unsigned i = 0; i < NVENDOR; i++) {
        use_reg[i] = false;
        if (probe("", true, with_ic && !full, false)) {
            continue;                     /* still works without it: leave out */
        }
        use_reg[i] = true;                /* signal died: this one is required */
        kept++;
        ESP_LOGI(TAG, "  REQUIRED +0x%03x = %08" PRIx32,
                 VENDOR[i].off, VENDOR[i].val);
    }

    ESP_LOGI(TAG, "--- minimal configuration: %u of %u registers ---",
             kept, (unsigned)NVENDOR);
    for (unsigned i = 0; i < NVENDOR; i++) {
        if (use_reg[i]) {
            printf("    +0x%03x = %08" PRIx32 "\n", VENDOR[i].off, VENDOR[i].val);
        }
    }
    probe("minimal set, re-verified", true, with_ic && !full, true);

    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " VERSION=%08" PRIx32,
             rd(O_RWBLECNTL), rd(O_VERSION));
    ESP_LOGI(TAG, "=== done ===");
    while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
