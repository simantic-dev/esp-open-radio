/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* L1 step 1: what is in the Exchange Memory mapping table after OUR bring-up?
 *
 * Every prior observation of this table was taken with the vendor controller
 * already running, so it cannot distinguish two very different worlds:
 *
 *   (a) the table is a hardware reset default -- we resolve through it, and
 *       EM lives at addresses the silicon chose;
 *   (b) the table is firmware-written allocation -- it is empty until someone
 *       fills it, and filling it is OUR job.
 *
 * The inherited evidence leans hard toward (b): read under two IDF versions the
 * EM-offset half was identical while the RAM-target half differed, which is
 * exactly what "same fixed IP layout, different heap allocation" looks like.
 * This test settles it by looking at the table when no vendor code has ever run.
 *
 * Three stages, in increasing order of risk, each printed before the next runs:
 *
 *   1. raw read of the whole 0x200..0x2FC window          (no writes at all)
 *   2. decode under the inherited encoding                (no writes at all)
 *   3. write/read-back/restore probe on the 56 table words, to establish
 *      whether they are RW and which bits are implemented
 *
 * Stage 3 writes only inside the window the inherited map names as the table,
 * and only while the core is idle (RWBLECNTL untouched since bring-up, no event
 * programmed, so nothing is fetching descriptors). Each word is restored
 * immediately after its own probe, not in a second pass, so an unexpected reset
 * leaves at most one word disturbed.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "blecore.h"

static const char *TAG = "l1";

/* The register window under test. Kept local to the probe rather than promoted
 * into the driver: the driver should not carry an address the bench has not
 * confirmed yet. */
#define CORE_BASE       0x60031000u
#define WIN_OFF         0x200u
#define WIN_WORDS       64u              /* 0x200 .. 0x2FC */

/* The inherited claim under test (docs/inherited-hardware-map.md S1):
 * 56 entries, indices 0..0x2F at 0x204+i*4 and 0x30..0x37 at 0x220+i*4. */
#define EM_NB_ENTRIES   56u

static inline volatile uint32_t *core_reg(uint32_t off)
{
    return (volatile uint32_t *)(CORE_BASE + off);
}

static uint32_t em_base_off(unsigned i)
{
    return (i < 0x30u) ? (0x204u + i * 4u) : (0x220u + i * 4u);
}

static void stage1_raw_window(uint32_t *snapshot)
{
    ESP_LOGI(TAG, "--- stage 1: raw window 0x%08x + 0x%03x, %u words ---",
             CORE_BASE, WIN_OFF, WIN_WORDS);

    for (unsigned i = 0; i < WIN_WORDS; i++) {
        snapshot[i] = *core_reg(WIN_OFF + i * 4u);
    }

    unsigned nonzero = 0;
    for (unsigned i = 0; i < WIN_WORDS; i += 4) {
        printf("  +0x%03x: %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
               WIN_OFF + i * 4u,
               snapshot[i], snapshot[i + 1], snapshot[i + 2], snapshot[i + 3]);
    }
    for (unsigned i = 0; i < WIN_WORDS; i++) {
        if (snapshot[i] != 0) {
            nonzero++;
        }
    }
    ESP_LOGI(TAG, "stage 1: %u of %u words non-zero", nonzero, WIN_WORDS);
}

/* Inherited encoding:  EM offset = (reg >> 18) << 2
 *                      RAM       = ((reg & 0x3ffff) << 2) | 0x3fc00000
 * An unmapped entry is said to read back as RAM 0x3fc00000, i.e. reg == 0. */
static void stage2_decode(void)
{
    ESP_LOGI(TAG, "--- stage 2: decode %u entries under the inherited encoding ---",
             EM_NB_ENTRIES);

    unsigned mapped = 0, page_aligned = 0;
    for (unsigned i = 0; i < EM_NB_ENTRIES; i++) {
        uint32_t reg = *core_reg(em_base_off(i));
        uint32_t em  = (reg >> 18) << 2;
        uint32_t ram = ((reg & 0x3ffffu) << 2) | 0x3fc00000u;

        if (reg != 0) {
            mapped++;
            if ((em & 0x3ffu) == 0) {
                page_aligned++;
            }
            printf("  [%2u] @+0x%03" PRIx32 " reg=%08" PRIx32
                   "  em=0x%04" PRIx32 "  ram=0x%08" PRIx32 "%s\n",
                   i, em_base_off(i), reg, em, ram,
                   (em & 0x3ffu) ? "   <-- NOT 1KB-page-aligned" : "");
        }
    }
    ESP_LOGI(TAG, "stage 2: %u of %u entries mapped, %u of those 1KB-page-aligned",
             mapped, EM_NB_ENTRIES, page_aligned);
    if (mapped == 0) {
        ESP_LOGW(TAG, "stage 2: table is EMPTY -- the map is firmware-written, "
                      "and programming it is our job");
    }
}

/* Establish RW-ness and the implemented-bit mask, one word at a time.
 * ones/zeros readback tells us which bits actually hold a written value. */
static void stage3_write_probe(const uint32_t *snapshot)
{
    ESP_LOGI(TAG, "--- stage 3: write/read-back/restore, %u entries ---",
             EM_NB_ENTRIES);
    ESP_LOGI(TAG, "core idle check: RWBLECNTL=%08" PRIx32 " INTSTAT=%08" PRIx32,
             *core_reg(0x000), *core_reg(0x010));

    uint32_t common_mask = 0xffffffffu;
    unsigned rw = 0, restored_ok = 0;

    for (unsigned i = 0; i < EM_NB_ENTRIES; i++) {
        uint32_t off  = em_base_off(i);
        uint32_t orig = *core_reg(off);

        *core_reg(off) = 0xffffffffu;
        uint32_t ones = *core_reg(off);
        *core_reg(off) = 0x00000000u;
        uint32_t zeros = *core_reg(off);

        *core_reg(off) = orig;                 /* restore immediately */
        if (*core_reg(off) == orig) {
            restored_ok++;
        }

        uint32_t mask = ones ^ zeros;          /* bits that followed what we wrote */
        if (mask != 0) {
            rw++;
            common_mask &= mask;
        }
        if (i < 4 || mask != 0xffffffffu) {
            printf("  [%2u] @+0x%03" PRIx32 " ones=%08" PRIx32 " zeros=%08" PRIx32
                   " writable=%08" PRIx32 "\n", i, off, ones, zeros, mask);
        }
    }

    ESP_LOGI(TAG, "stage 3: %u of %u entries writable, restored %u/%u, "
                  "bits writable in every entry: %08" PRIx32,
             rw, EM_NB_ENTRIES, restored_ok, EM_NB_ENTRIES,
             (rw == EM_NB_ENTRIES) ? common_mask : 0);

    /* Did probing the table disturb anything else in the window? */
    unsigned drift = 0;
    for (unsigned i = 0; i < WIN_WORDS; i++) {
        if (*core_reg(WIN_OFF + i * 4u) != snapshot[i]) {
            printf("  DRIFT +0x%03x: %08" PRIx32 " -> %08" PRIx32 "\n",
                   WIN_OFF + i * 4u, snapshot[i], *core_reg(WIN_OFF + i * 4u));
            drift++;
        }
    }
    ESP_LOGI(TAG, "stage 3: %u words of the window differ from the stage-1 snapshot",
             drift);
}

/* Stage 3 probed only the words the inherited map names as the table, so it can
 * only ever confirm the shape it was handed. "56 entries, in two banks with a
 * gap" is just as easily an artifact of how the vendor firmware USED the bank as
 * a fact about the silicon. Probe every word in the window instead and let the
 * boundaries appear on their own.
 *
 * +0x2d4 reads non-zero out of reset -- it is a live register of unknown
 * function sitting in the claimed gap, and it is the only word here we have any
 * reason to be careful with. It is probed last, alone, after every other result
 * has printed, so if writing it misbehaves we still have the rest. */
#define GUARDED_OFF   0x2d4u

static void stage4_bank_extent(void)
{
    ESP_LOGI(TAG, "--- stage 4: writability of every word in the window ---");

    uint32_t run_start = 0;
    bool in_run = false;

    for (unsigned i = 0; i <= WIN_WORDS; i++) {
        uint32_t off = WIN_OFF + i * 4u;
        bool writable = false;

        if (i < WIN_WORDS && off != GUARDED_OFF) {
            uint32_t orig = *core_reg(off);
            *core_reg(off) = 0xffffffffu;
            uint32_t ones = *core_reg(off);
            *core_reg(off) = 0x00000000u;
            uint32_t zeros = *core_reg(off);
            *core_reg(off) = orig;
            writable = (ones ^ zeros) == 0xffffffffu;
        }

        if (writable && !in_run) {
            run_start = off;
            in_run = true;
        } else if (!writable && in_run) {
            printf("  RW run: +0x%03x .. +0x%03x  (%u words)\n",
                   (unsigned)run_start, (unsigned)(off - 4u),
                   (unsigned)((off - run_start) / 4u));
            in_run = false;
        }
    }

    /* The one word we held back, alone and last. */
    uint32_t orig = *core_reg(GUARDED_OFF);
    *core_reg(GUARDED_OFF) = 0xffffffffu;
    uint32_t ones = *core_reg(GUARDED_OFF);
    *core_reg(GUARDED_OFF) = 0x00000000u;
    uint32_t zeros = *core_reg(GUARDED_OFF);
    *core_reg(GUARDED_OFF) = orig;
    printf("  guarded +0x%03x: orig=%08" PRIx32 " ones=%08" PRIx32
           " zeros=%08" PRIx32 " restored=%08" PRIx32 "\n",
           GUARDED_OFF, orig, ones, zeros, *core_reg(GUARDED_OFF));
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));   /* let the USB console attach */

    ESP_LOGI(TAG, "=== L1 step 1: Exchange Memory mapping table ===");

    esp_err_t err = blecore_bringup();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed (%s) -- nothing below is meaningful",
                 esp_err_to_name(err));
        return;
    }

    static uint32_t snapshot[WIN_WORDS];
    stage1_raw_window(snapshot);
    vTaskDelay(pdMS_TO_TICKS(200));    /* flush before the riskier stages */

    stage2_decode();
    vTaskDelay(pdMS_TO_TICKS(200));

    stage3_write_probe(snapshot);
    vTaskDelay(pdMS_TO_TICKS(200));

    stage4_bank_extent();

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
