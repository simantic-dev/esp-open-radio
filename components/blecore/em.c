/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* L1: Exchange Memory.
 *
 * On a stock RW-BLE core, Exchange Memory is dedicated SRAM at a fixed base and
 * the hardware simply has it. On the C3 it is not: EM is a WINDOW ONTO ORDINARY
 * DRAM, and the translation is a table of 56 registers that FIRMWARE writes.
 * Nothing populates it for you, so building it is a controller job -- this file.
 *
 * MEASURED (experiments/vendordelta, experiments/vendorem; docs/measured-behaviour.md):
 *
 *   entry encoding   EM offset = (reg >> 18) << 2
 *                    RAM       = ((reg & 0x3ffff) << 2) | 0x3fc00000
 *   56 entries       0x204..0x2c0 (48) and 0x2e0..0x2fc (8)
 *   content-addressed, not indexed -- the entry names its own page, and the
 *                    vendor's entry 2 carries EM offset 0xc00, which is page 3
 *   the RAM behind an entry is sized to the structure, NOT to a 1 KB page: the
 *                    vendor's entry 0 and entry 1 are 0x154 apart, and the
 *                    exchange table plus the channel table end at EM 0x150
 *
 * We allocate one contiguous block and map page i to page i, which is a valid
 * superset of what the vendor does and much simpler to reason about. It costs
 * memory we do not need yet; that is a deliberate trade while L4 is unsettled.
 */
#include "blecore.h"
#include "blecore_regs.h"

#include <string.h>
#include "esp_log.h"
#include "esp_heap_caps.h"

static const char *TAG = "blecore.em";

#define BANK0_OFF   0x204u
#define BANK0_N     48u
#define BANK1_OFF   0x2e0u
#define BANK1_N     8u
#define RAM_BASE    0x3fc00000u
#define RAM_MASK    0x0003ffffu

static uint8_t *s_em;

static uint32_t entry_reg(unsigned i)
{
    return (i < BANK0_N) ? (BANK0_OFF + i * 4u)
                         : (BANK1_OFF + (i - BANK0_N) * 4u);
}

esp_err_t blecore_em_init(void)
{
    if (s_em) {
        return ESP_OK;
    }

    /* Internal DRAM only. The mapping entry stores RAM >> 2, so 4-byte
     * alignment is all the encoding needs; page alignment just keeps the
     * page-i-to-page-i arithmetic obvious. */
    s_em = heap_caps_aligned_alloc(BLECORE_EM_PAGE, BLECORE_EM_BYTES,
                                   MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_em) {
        ESP_LOGE(TAG, "could not allocate %u B of internal DRAM", BLECORE_EM_BYTES);
        return ESP_ERR_NO_MEM;
    }
    memset(s_em, 0, BLECORE_EM_BYTES);

    /* The mapping entry stores (RAM - 0x3fc00000) >> 2 in 18 bits, so the
     * encoding can only name 0x3fc00000..0x3fcffffc. Check BOTH ends: a buffer
     * outside that window encodes to an address that silently aliases somewhere
     * else, which would be a very hard bug to find later.
     *
     * ON DMA REACHABILITY, since the core reads this memory as a bus master and
     * not through the CPU: on the C3 this is a non-issue and it is worth writing
     * down so nobody re-derives it. SOC_DMA_LOW == SOC_DRAM_LOW == 0x3fc80000
     * and SOC_DMA_HIGH == SOC_DRAM_HIGH == 0x3fce0000, so ALL internal DRAM is
     * DMA-capable and MALLOC_CAP_INTERNAL already gives reachable memory.
     * Internal SRAM is also uncached on this chip -- the cache serves SPI
     * flash/PSRAM -- so there is no coherency flush to do either. */
    uint32_t ram = (uint32_t)(uintptr_t)s_em;
    if (ram < RAM_BASE || (ram + BLECORE_EM_BYTES) > (RAM_BASE + 0x100000u)) {
        ESP_LOGE(TAG, "buffer at %p is outside the 0x%08" PRIx32 "..0x%08" PRIx32
                      " window the mapping encoding can express",
                 s_em, (uint32_t)RAM_BASE, (uint32_t)(RAM_BASE + 0x100000u));
        heap_caps_free(s_em);
        s_em = NULL;
        return ESP_ERR_INVALID_STATE;
    }

    blecore_em_map(true);
    ESP_LOGI(TAG, "EM at %p, %u pages of %u B, mapped",
             s_em, BLECORE_EM_PAGES, (unsigned)BLECORE_EM_PAGE);
    return ESP_OK;
}

void blecore_em_map(bool on)
{
    for (unsigned i = 0; i < BLECORE_EM_PAGES; i++) {
        uint32_t ram = (uint32_t)(uintptr_t)(s_em + i * BLECORE_EM_PAGE);
        uint32_t reg = (((i * BLECORE_EM_PAGE) >> 2) << 18)
                     | (((ram - RAM_BASE) >> 2) & RAM_MASK);
        blecore_wr(entry_reg(i), on ? reg : 0u);
    }
    /* MEASURED (E68, 2026-09-10): an entry is only used once its bit in the
     * valid mask is set -- +0x2c4 for entries 0..31, +0x2c8 for 32..63. The
     * vendor sets bit i as it programs entry i. With the mask short of the
     * page that holds the TX payload, an advertising event starts, goes on
     * air and dies there with ERRORTYPESTAT bit 21 (E57 arms 10-17); with
     * the mask covering every page it completes (arm 20). */
    uint32_t lo = 0, hi = 0;
    for (unsigned i = 0; i < BLECORE_EM_PAGES; i++) { if (i < 32u) { lo |= 1u << i; } else { hi |= 1u << (i - 32u); } }
    blecore_wr(BLECORE_O_EMVALID0, on ? lo : 0u);
    blecore_wr(BLECORE_O_EMVALID1, on ? hi : 0u);
}

uint8_t *blecore_em_ptr(uint32_t off)
{
    return (off < BLECORE_EM_BYTES) ? (s_em + off) : NULL;
}

void blecore_em_w16(uint32_t off, uint16_t v)
{
    s_em[off]     = (uint8_t)(v & 0xffu);
    s_em[off + 1] = (uint8_t)(v >> 8);
}

uint16_t blecore_em_r16(uint32_t off)
{
    return (uint16_t)(s_em[off] | ((uint16_t)s_em[off + 1] << 8));
}

/* Publish EM writes before touching a core register.
 *
 * `volatile` orders the COMPILER, not the hardware. Our EM writes go to DRAM and
 * the register write that follows goes to the peripheral bus -- two different
 * paths, with no ordering between them unless we ask for it. Without this the
 * core can be told to look at an entry whose bytes have not landed yet, and the
 * symptom would be a stale or half-written entry rather than an obvious fault:
 * exactly the kind of bug that gets misdiagnosed as "the scheduler ignored us".
 *
 * Call this after building any structure in EM and before ringing anything. It
 * is a full fence, which is heavier than strictly needed and costs nothing at
 * the rate we use it. */
void blecore_em_publish(void)
{
    __sync_synchronize();
}

/* WHAT CAN AND CANNOT BE TESTED HERE, STATED PLAINLY.
 *
 * The obvious test -- alias two EM offsets onto one page, write through one and
 * read through the other -- CANNOT WORK, and it is worth saying why before
 * someone writes it. The CPU reaches DRAM directly; only the CORE goes through
 * the translation. Any read the CPU performs bypasses the table entirely, so
 * such a test would be checking our own arithmetic against itself and would
 * pass whether or not the hardware honours a single entry. It would be a
 * tautology dressed as a measurement.
 *
 * Proving the core honours the table needs the core to fetch, which needs the
 * scheduler, which is the thing that does not work. That circularity is real
 * and is not resolved here.
 *
 * What IS testable, and is worth having:
 *
 *   1  Does our encoder agree with the vendor's own table, bit for bit? We have
 *      two entries measured out of a WORKING controller (experiments/vendorem), with
 *      both their EM offsets and their RAM targets known. Feeding those RAM
 *      addresses into our encoder must reproduce the exact register words the
 *      vendor programmed. This is a real test against ground truth: it would
 *      catch a wrong shift, a wrong mask, or a wrong base.
 *
 *   2  Do the mapping registers hold what we write? Cheap, and it rules out a
 *      whole failure class -- read-only or ignored registers -- that would
 *      otherwise look exactly like a dead scheduler.
 */
bool blecore_em_selftest(void)
{
    /* MEASURED (experiments/vendorem): the first two entries of the vendor's table while
     * it was advertising, with the EM offsets they carry and the RAM they name. */
    static const struct { uint32_t em, ram, reg; } VENDOR[] = {
        { 0x0000u, 0x3fca0504u, 0x00028141u },   /* exchange + channel table */
        { 0x0400u, 0x3fca0658u, 0x04028196u },   /* control structure array  */
    };

    bool ok = true;

    for (unsigned i = 0; i < sizeof VENDOR / sizeof VENDOR[0]; i++) {
        uint32_t enc = ((VENDOR[i].em >> 2) << 18)
                     | (((VENDOR[i].ram - RAM_BASE) >> 2) & RAM_MASK);
        bool match = (enc == VENDOR[i].reg);
        ok &= match;
        ESP_LOGI(TAG, "  encode EM 0x%04" PRIx32 " -> 0x%08" PRIx32 " (RAM 0x%08" PRIx32
                      "): vendor programmed 0x%08" PRIx32 "  %s",
                 VENDOR[i].em, enc, VENDOR[i].ram, VENDOR[i].reg,
                 match ? "MATCH" : "MISMATCH");
    }

    /* Do the entries hold what we write? Check every one, then restore. */
    unsigned stuck = 0;
    for (unsigned i = 0; i < BLECORE_EM_PAGES; i++) {
        uint32_t want = (uint32_t)(0x00000001u * (i + 1u));
        blecore_wr(entry_reg(i), want);
        if (blecore_rd(entry_reg(i)) != want) {
            stuck++;
        }
    }
    blecore_em_map(true);
    ESP_LOGI(TAG, "  %u of %u mapping entries are writable and read back",
             BLECORE_EM_PAGES - stuck, BLECORE_EM_PAGES);
    ok &= (stuck == 0);

    ESP_LOGW(TAG, "  NOTE: this does NOT prove the core honours the table. Only "
                  "the core uses the translation, so nothing the CPU reads can "
                  "test it. That needs a working fetch.");
    return ok;
}
