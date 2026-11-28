/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* What does the vendor controller set that we do not?
 *
 * We are stuck on one question: nothing in RWBLECNTL and nothing in
 * 0x080..0x1FC makes the core read Exchange Memory (fw/emhunt). Rather than
 * keep sweeping address space for the enable, ask the hardware to show us --
 * bring the closed controller up and photograph the register block.
 *
 * ON THE CLEAN-ROOM RULE. This runs no decompiler and reads no vendor code.
 * It reads SILICON STATE: the value in a hardware register after the closed
 * firmware has configured it. Facts about how hardware is configured are not
 * anyone's copyrightable expression, and this is the same method that produced
 * the L0 bring-up sequence already recorded in docs/measured-behaviour.md under
 * "what does the vendor controller enable that public IDF calls do not". The
 * guardrail is about our conduct and is unchanged.
 *
 * THIS BINARY IS A MEASUREMENT INSTRUMENT, NOT PART OF THE CONTROLLER. It links
 * the vendor blob deliberately, which every other firmware in this tree is
 * forbidden to do. tools/verify_no_bt_link.sh must NOT be run against it, and
 * nothing here may be reused in components/blecore.
 *
 * What it does:
 *
 *   1. Photograph 0x000..0x3FF cold, before anything touches the core. This is
 *      the reset baseline, and it covers two regions we have never probed:
 *      0x024..0x07C was only ever swept read-only, and 0x300+ has never been
 *      looked at at all.
 *   2. esp_bt_controller_init() + enable(BLE). The vendor configures whatever
 *      it configures.
 *   3. Photograph again, and diff.
 *   4. Decode the mapping table the vendor wrote. That alone answers where EM
 *      actually lives, how many pages it really uses, and whether our
 *      57-entry, page-i-to-page-i layout resembles what the hardware expects.
 *   5. Call out changes in the regions we have not mapped, since the fetch
 *      enable is by elimination in one of them.
 *
 * The diff is the deliverable: it turns "sweep 1024 addresses and hope" into a
 * short list of registers that demonstrably matter.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"

static const char *TAG = "vdelta";

#define CORE_BASE   0x60031000u
#define BLK_WORDS   256u                 /* 0x000..0x3FC */

/* Counters we already understand; they move on their own and would otherwise
 * dominate the diff with noise. */
#define O_BASETIMECNT 0x01Cu
#define O_FINETIMECNT 0x020u

#define EM_BANK0_OFF   0x204u
#define EM_BANK0_WORDS 49u
#define EM_BANK1_OFF   0x2e0u
#define EM_BANK1_WORDS 8u
#define EM_ENTRIES     (EM_BANK0_WORDS + EM_BANK1_WORDS)
#define EM_RAM_BASE    0x3fc00000u
#define EM_RAM_MASK    0x0003ffffu

static uint32_t cold[BLK_WORDS];
static uint32_t warm[BLK_WORDS];

static inline uint32_t rd(uint32_t off)
{
    return *(volatile uint32_t *)(CORE_BASE + off);
}

static void photograph(uint32_t *into)
{
    for (unsigned i = 0; i < BLK_WORDS; i++) {
        into[i] = rd(i * 4u);
    }
}

static bool is_freerunning(uint32_t off)
{
    return off == O_BASETIMECNT || off == O_FINETIMECNT;
}

static const char *region_of(uint32_t off)
{
    if (off < 0x024u)  return "known";
    if (off < 0x080u)  return "0x024..0x07C  READ-ONLY SWEPT, never write-probed";
    if (off < 0x200u)  return "0x080..0x1FC  surveyed";
    if (off < 0x300u)  return "0x200..0x2FC  mapping table";
    return "0x300+        NEVER LOOKED AT";
}

static void dump_block(const char *what, const uint32_t *b)
{
    ESP_LOGI(TAG, "--- %s ---", what);
    for (unsigned i = 0; i < BLK_WORDS; i += 4) {
        if (b[i] || b[i + 1] || b[i + 2] || b[i + 3]) {
            printf("  +0x%03x: %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                   i * 4u, b[i], b[i + 1], b[i + 2], b[i + 3]);
        }
    }
}

static void diff(void)
{
    ESP_LOGI(TAG, "--- registers the vendor controller changed ---");

    unsigned n = 0;
    for (unsigned i = 0; i < BLK_WORDS; i++) {
        uint32_t off = i * 4u;
        if (is_freerunning(off) || cold[i] == warm[i]) {
            continue;
        }
        printf("  +0x%03x: %08" PRIx32 " -> %08" PRIx32 "   %s\n",
               (unsigned)off, cold[i], warm[i], region_of(off));
        n++;
    }
    ESP_LOGI(TAG, "%u registers differ", n);

    /* The point of the exercise: what changed where we have not looked. */
    ESP_LOGI(TAG, "--- of those, in regions we have NOT probed ---");
    unsigned m = 0;
    for (unsigned i = 0; i < BLK_WORDS; i++) {
        uint32_t off = i * 4u;
        if (is_freerunning(off) || cold[i] == warm[i]) {
            continue;
        }
        if ((off >= 0x024u && off < 0x080u) || off >= 0x300u) {
            printf("  +0x%03x: %08" PRIx32 " -> %08" PRIx32 "   <== CANDIDATE\n",
                   (unsigned)off, cold[i], warm[i]);
            m++;
        }
    }
    ESP_LOGI(TAG, "%u candidates in unprobed regions", m);
    if (m == 0) {
        ESP_LOGW(TAG, "none -- the fetch enable is not a BLE core register at "
                      "all, and bus-master arbitration outside the core is the "
                      "remaining explanation");
    }
}

/* The vendor's own mapping table, decoded with our encoding. If the encoding is
 * right, these are real addresses; if the layout is nothing like page-i to
 * page-i, our step-B assumption about how to fill it was wrong. */
static void decode_vendor_map(void)
{
    ESP_LOGI(TAG, "--- the mapping table as the vendor programmed it ---");

    unsigned mapped = 0;
    uint32_t lo = 0xffffffffu, hi = 0;
    for (unsigned i = 0; i < EM_ENTRIES; i++) {
        uint32_t off = (i < EM_BANK0_WORDS) ? (EM_BANK0_OFF + i * 4u)
                                            : (EM_BANK1_OFF + (i - EM_BANK0_WORDS) * 4u);
        uint32_t reg = warm[off / 4u];
        if (reg == 0) {
            continue;
        }
        uint32_t em  = (reg >> 18) << 2;
        uint32_t ram = ((reg & EM_RAM_MASK) << 2) | EM_RAM_BASE;
        mapped++;
        if (ram < lo) lo = ram;
        if (ram > hi) hi = ram;
        printf("  [%2u] @+0x%03" PRIx32 " reg=%08" PRIx32 "  em=0x%04" PRIx32
               "  ram=0x%08" PRIx32 "%s\n",
               i, off, reg, em, ram, (em & 0x3ffu) ? "  <-- not page-aligned" : "");
    }

    ESP_LOGI(TAG, "%u of %u entries mapped", mapped, EM_ENTRIES);
    if (mapped) {
        ESP_LOGI(TAG, "RAM targets span 0x%08" PRIx32 "..0x%08" PRIx32, lo, hi);
    } else {
        ESP_LOGW(TAG, "the vendor controller mapped NOTHING -- the table is not "
                      "how EM is reached, and step B's premise needs revisiting");
    }
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== vendor controller register delta ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BLOB on purpose; it is a "
                  "measurement instrument, not part of the controller");

    photograph(cold);
    dump_block("cold: 0x000..0x3FC before anything touches the core", cold);

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_bt_controller_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bt_controller_init failed: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "controller init done");

    err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bt_controller_enable failed: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "controller enabled in BLE mode");

    vTaskDelay(pdMS_TO_TICKS(1000));     /* let it settle into its idle state */

    photograph(warm);
    dump_block("warm: after vendor init + enable", warm);

    diff();
    decode_vendor_map();

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
