/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E57: replay the vendor's recorded bringup with the vendor CONTROLLER unlinked.
 *
 * WHAT. blecore brings the core up (clocks, power domains, EM mapping), the
 * vendor PHY is armed (libphy.a -- in scope, see README), and then every
 * core-register write and every exchange-memory store the vendor blob made
 * under emulation (experiments/e55 variant 0, docs/blob-trace.md) is replayed in the
 * recorded order -- minus the mapping table (ours), the time captures, the
 * +0x0ec/+0x0f0 timer and the START, which this firmware does itself with
 * its own clock. Then E54's per-event sequence, verified on silicon, with an
 * entry of status 0x02 at T = +0x0ec + 3.
 *
 *   E57_ARM 0  everything except the START      (the null)
 *   E57_ARM 1  the START                        (the experiment)
 *
 * Oracle: +0x2cc idle at slot<<2 after the replay; a burst reaching E15's
 * 09xx on-air states after START; ERRORTYPESTAT clean; entry status 0x02 ->
 * 0x12/0x1a. Outcomes: burst -> the recording is complete for one ADV_IND
 * and L5 is code; error/no burst -> the recording misses something a
 * CPU-side log cannot show (a read side effect, a non-core register, or
 * timing) and E58 bisects from here.
 *
 * SELF-CERTIFICATION: E57_ARM has no default; the block below is printed
 * from the build, and `started` is set only by the path that writes START.
 * NO VENDOR CONTROLLER IS LINKED: tools/verify_no_bt_link.sh on the map.
 */
#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_phy_init.h"
#include "nvs_flash.h"
#include "blecore.h"
#include "e57_table.h"
#include "chipdump.h"

#define E57_ARM 5   /* E58o: full replay incl. non-core MMIO (E59), then a whole-chip dump; no event */

static const char *TAG = "e57";
#define O_INTCNTL 0x00Cu
#define O_INTRAW  0x014u
#define O_INTACK  0x018u
#define O_EVTNEXT 0x0ECu
#define O_EVTPROG 0x100u
#define O_2CC     0x2CCu
#define O_2D8     0x2D8u
#define INT_B11   0x800u
#define HS_MASK   0x07ffffffu
#define BURST(v)  ((((v) >> 24) & 0xffu) != 0u)

#define CORE 0x60031000u
static inline uint32_t rd(uint32_t o) { return *(volatile uint32_t *)(CORE + o); }
static inline void wr(uint32_t o, uint32_t v) { *(volatile uint32_t *)(CORE + o) = v; }

static uint32_t now_hs(void)
{
    blecore_time_t t;
    return blecore_time_now(&t) ? t.halfslot : 0xffffffffu;
}

static void em_store(uint32_t off, unsigned w, uint32_t v)
{
    uint8_t *p = blecore_em_ptr(off);
    for (unsigned i = 0; i < w; i++) { p[i] = (uint8_t)(v >> (8 * i)); }
}

void app_main(void)
{
    printf("=== E57: replay the vendor's bringup without the vendor controller (arm %d) ===\n", E57_ARM);
    if (blecore_bringup() != ESP_OK) { ESP_LOGE(TAG, "bringup failed"); return; }
    if (blecore_em_init() != ESP_OK) { ESP_LOGE(TAG, "EM init failed"); return; }
    if (nvs_flash_init() != ESP_OK) { ESP_LOGE(TAG, "nvs init failed"); return; }
    esp_phy_enable(PHY_MODEM_BT);
    printf("  PHY armed; VERSION 0x%08" PRIx32 "\n", blecore_version());

    /* --- the replay --- */
    unsigned nreg = 0, nem = 0;
    for (unsigned i = 0; i < sizeof E57_SEQ / sizeof E57_SEQ[0]; i++) {
        if (E57_SEQ[i].kind == 0) { blecore_em_publish(); wr(E57_SEQ[i].addr, E57_SEQ[i].val); nreg++; }
        else if (E57_SEQ[i].kind == 2) { blecore_em_publish(); *(volatile uint32_t *)(0x60000000u + ((uint32_t)E57_SEQ[i].addr << 2)) = E57_SEQ[i].val; nreg++; }
        else { em_store(E57_SEQ[i].addr, E57_SEQ[i].w, E57_SEQ[i].val); nem++; }
    }
    blecore_em_publish();
    printf("  replayed %u register writes, %u EM stores\n", nreg, nem);
    printf("  after replay: +0x2cc %08" PRIx32 "  +0x2d8 %08" PRIx32 "  INTRAW %08" PRIx32 "  ERR %08" PRIx32 "  base %" PRIu32 "\n",
           rd(O_2CC), rd(O_2D8), rd(O_INTRAW), rd(0x060u), now_hs());

    chip_dump("replayed");
    printf("=== done ===\n");
}
