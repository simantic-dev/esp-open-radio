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
 *   E57_ARM 0  everything (as arm 5) except the START   (the null)
 *   E57_ARM 4  arm 1 + the blob's baseband/0x60033/0x60035/+0x530 writes (E59)
 *   E57_ARM 5  arm 4 + the blob's RF-block (0x6001c000) writes
 *   E57_ARM 1  the START                        (the experiment)
 *   E57_ARM 15 E67: the whole table from silicon (core/BB/coex/RF/EM), START; 16 = null
 *   E57_ARM 17 arm 15 + the vendor's +0x2d8 <- 0x0020003f at timer fire; 18 = null
 *   E57_ARM 19 arm 15's replay, then E58's whole-chip dump, no START (for the at-rest diff)
 *   E57_ARM 20 arm 15 + the mapping-valid masks +0x2c4/+0x2c8 for all 56 of our pages (E68); 21 = null
 *   E57_ARM 22 arm 15, then keeps advertising for 30 s (the per-event sequence in a loop) for the E69 receiver
 *   E57_ARM 23 E70: arm 15 with rows skipped per a host-written flash bitmap (0x1F0000), 5-event oracle line
 *   E57_ARM 24 E71: core-register replay only; EM and the per-event handshake from components/blecore/adv.c
 *   E57_ARM 26 E72: no table: blecore_core_init() (the 7 writes E70 kept) + blecore adv.c -- the product path
 *   E57_ARM 27 E70b: arm 24 + the skip bitmap, for the bisection with the on-air oracle (experiments/e69 forever)
 *   E57_ARM 28 E73: arm 24 with esp_phy_enable(PHY_MODEM_WIFI): no libbtbb in the link; does it still reach the air?
 *   E57_ARM 29 E75: every load/store of RF 0x6001c08c (the PHY's PLL-cal poll) across bringup + esp_phy_enable; 30 = same, no esp_phy_enable (null)
 *   E57_ARM 31 E76: 0x6001c08c sampled against esp_timer for 3 s after esp_phy_enable, every change logged; 32 = same, no esp_phy_enable
 *   E57_ARM 33 E77: every load/store in the whole RF block 0x6001c000..0x6001cfff across esp_phy_enable (which register does calibration poll?)
 *   E57_ARM 34 E78: arm 33 with 0x6001c08c and 0x6001c02c performed but not logged, so the ring reaches PLL calibration
 *   E57_ARM 35 E79: all peripheral space 0x60000000..0x600fffff across esp_phy_enable, per-address table (where does PLL calibration poll?)
 *   E57_ARM 36 E79b: arm 35 over 0x60000000..0x6003ffff (no INTC, no USB-SJ, no SYSTEM); 37 = 0x60000000..0x6001ffff (also no systimer/APB_CTRL)
 *   E57_ARM 38 E80: analog-I2C block 0x6000e000 logged only while inside wait_rfpll_cal_end (execute-trigger gate), with ra per access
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
#include "riscv/rv_utils.h"
#include "nvs_flash.h"
#include "blecore.h"
#include "blecore_adv.h"
#include "e57_table.h"

#ifndef E57_ARM
#error "E57_ARM not set: build with  EXTRA_CFLAGS=-DE57_ARM=<0..38>  (10 = silicon-recorded table, START; 11 = same, null) idf.py build  (environment variable, not -D)"
#endif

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

static void f8_walk(unsigned A, unsigned B)
{
    uint32_t cur = 0;
    wr(0x0f8u, cur);
    for (unsigned a = 0; a < A; a++) {
        cur = (cur & ~0x1f00u) | (a << 8); wr(0x0f8u, cur);
        for (unsigned b = 0; b < B; b++) {
            cur = (cur & ~0xf0u) | (b << 4); wr(0x0f8u, cur);
            wr(0x0f8u, cur | 1u); wr(0x0f8u, cur); wr(0x0f8u, cur);
        }
    }
}
static uint32_t em_skipped;
static void em_store(uint32_t off, unsigned w, uint32_t v)
{
    uint8_t *p = blecore_em_ptr(off);
    if (!p) { em_skipped++; return; }               /* beyond our 56 KB EM: reported, never stored */
    for (unsigned i = 0; i < w; i++) { p[i] = (uint8_t)(v >> (8 * i)); }
}

#if E57_ARM == 12 || E57_ARM == 29 || E57_ARM == 30 || E57_ARM == 33 || E57_ARM == 34 || E57_ARM == 35 || E57_ARM == 36 || E57_ARM == 37 || E57_ARM == 38
#include "tracer.h"
#endif
#if E57_ARM == 19
#include "chipdump.h"   /* E58's whole-chip dump, after the arm-15 replay, before any START (null) */
#endif
#if E57_ARM == 23 || E57_ARM == 27
/* E70: bisection of the silicon table. The host writes a skip bitmap to flash
 * at 0x1F0000 (outside every partition): 8 bytes "E57SKIP1", u32 row count,
 * u32 crc-ish tag, then one bit per table row (1 = skip). No rebuild between
 * probes; the oracle line at the end reports the tag it ran with. */
#include "esp_flash.h"
static uint8_t skipmap[256]; static uint32_t skip_rows, skip_tag, nskipped_bisect;
static void skip_load(void)
{
    uint8_t hdr[16]; esp_flash_read(NULL, hdr, 0x1F0000u, 16);
    if (memcmp(hdr, "E57SKIP1", 8) == 0) {
        memcpy(&skip_rows, hdr + 8, 4); memcpy(&skip_tag, hdr + 12, 4);
        if (skip_rows > sizeof skipmap * 8u) { skip_rows = sizeof skipmap * 8u; }
        esp_flash_read(NULL, skipmap, 0x1F0010u, (skip_rows + 7u) / 8u);
    } else { skip_rows = 0; skip_tag = 0; memset(skipmap, 0, sizeof skipmap); }
    unsigned n = 0; for (unsigned i = 0; i < sizeof skipmap; i++) { for (unsigned b = 0; b < 8; b++) { n += (skipmap[i] >> b) & 1u; } }
    printf("  E70 skip bitmap: %s, %" PRIu32 " rows, tag %08" PRIx32 ", %u bits set\n", skip_rows ? "present" : "absent", skip_rows, skip_tag, n);
}
#endif
void app_main(void)
{
    printf("=== E57: replay the vendor's bringup without the vendor controller (arm %d) ===\n", E57_ARM);
#if E57_ARM == 23 || E57_ARM == 27
    skip_load();
#endif
#if E57_ARM == 12
    /* E66: our own firmware's stores to the baseband/coex/RF blocks during
     * bringup + esp_phy_enable, on silicon, so the RF allow-list can be
     * silicon-vs-silicon (experiments/e65 traces the vendor the same way). */
    trace_install();
    trace_arm(0x60011000u, 0x1000u); trace_arm_n(1, 0x60035000u, 0x100u); trace_arm_n(2, 0x6001c000u, 0x1000u);
#endif
#if E57_ARM == 29 || E57_ARM == 30
    /* E75: what the vendor PHY reads from and writes to RF 0x6001c08c while
     * it calibrates. The emulator's PHY polls this register and logs
     * "pll_cal exceeds 2ms", so the bit it waits for is unmeasured. Loads are
     * logged with the value silicon returned. Arm 30 arms the same watch over
     * the same bringup but never enables the PHY: any record there did not
     * come from the PHY. */
    trace_install();
    uint32_t e75_before = *(volatile uint32_t *)0x6001c08cu;
    trace_arm_rw(0, 0x6001c08cu, 4u);
#endif
#if E57_ARM == 38
    /* E80: the PHY's wait_rfpll_cal_end polls g_phyFuns[110](98,1,7,1,1), a
     * ROM analog-I2C read of BBPLL register 7 bit 1, through 0x6000e000.
     * Log that block only while the CPU is inside wait_rfpll_cal_end. */
    trace_install();
    uint32_t e75_before = *(volatile uint32_t *)0x6001c08cu;
    extern void wait_rfpll_cal_end(void);
    trace_gate_arm((uint32_t)&wait_rfpll_cal_end);
    trace_arm_rw(0, 0x6000e000u, 0x1000u);
#endif
#if E57_ARM == 35 || E57_ARM == 36 || E57_ARM == 37
    /* E79: E78 found no PLL-calibration access anywhere in the RF block.
     * Watch every peripheral register, keep a per-address table. */
    trace_install();
    uint32_t e75_before = *(volatile uint32_t *)0x6001c08cu;
#endif
#if E57_ARM == 33 || E57_ARM == 34
    /* E77: the whole RF block, loads and stores, across esp_phy_enable.
     * E78 (arm 34): E77's ring filled with the RX calibration's two hot
     * registers before anything else; exclude them from the log. */
    trace_install();
#if E57_ARM == 34
    trace_excl[0] = 0x6001c08cu; trace_excl[1] = 0x6001c02cu;
#endif
    uint32_t e75_before = *(volatile uint32_t *)0x6001c08cu;
    trace_arm_rw(0, 0x6001c000u, 0x1000u);
#endif
    if (blecore_bringup() != ESP_OK) { ESP_LOGE(TAG, "bringup failed"); return; }
    if (blecore_em_init() != ESP_OK) { ESP_LOGE(TAG, "EM init failed"); return; }
    if (nvs_flash_init() != ESP_OK) { ESP_LOGE(TAG, "nvs init failed"); return; }
#if E57_ARM == 35 || E57_ARM == 36 || E57_ARM == 37
    /* E79 run 2: armed before bringup, the console's own register accesses
     * trapped and the app hung after its first log line. Arm only around
     * esp_phy_enable, with logging muted so the PHY's log lines do not go
     * through the watched console. */
    printf("E79 arming\n"); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(200));
    esp_log_level_set("*", ESP_LOG_NONE);
    trace_table_mode = 1u;
#if E57_ARM == 35
    trace_arm_rw(0, 0x60000000u, 0x100000u);
#elif E57_ARM == 36
    trace_arm_rw(0, 0x60000000u, 0x40000u);
#else
    trace_arm_rw(0, 0x60000000u, 0x20000u);
#endif
#endif
#if E57_ARM == 30 || E57_ARM == 32
    /* E75/E76 null: no esp_phy_enable */
#elif E57_ARM == 28
    esp_phy_enable(PHY_MODEM_WIFI);   /* E73: the PHY without libbtbb (PHY_MODEM_BT links bt_bb_v2.o); the baseband writes come from the table */
#else
    esp_phy_enable(PHY_MODEM_BT);
#endif
#if E57_ARM == 12
    trace_disarm();
    printf("=== E66 TRACE BEGIN (cyc addr val pc ins) ===\n");
    const trace_rec_t *tr = trace_ring();
    for (uint32_t i = 0; i < trace_count(); i++) { printf("%08lx %08lx %08lx %08lx %08lx\n", (unsigned long)tr[i].cyc, (unsigned long)tr[i].addr, (unsigned long)tr[i].val, (unsigned long)tr[i].pc, (unsigned long)tr[i].ins); }
    printf("=== E66 TRACE END: %lu records, dropped %lu ===\n", (unsigned long)trace_count(), (unsigned long)trace_dropped());
    return;
#endif
#if E57_ARM == 29 || E57_ARM == 30 || E57_ARM == 33 || E57_ARM == 34 || E57_ARM == 35 || E57_ARM == 36 || E57_ARM == 37 || E57_ARM == 38
    trace_disarm();
#if E57_ARM == 38
    rv_utils_clear_breakpoint(1); rv_utils_clear_breakpoint(2);
    printf("E80 gate: entry %08lx enters %lu exits %lu active %lu\n", (unsigned long)trace_gate_entry, (unsigned long)trace_gate_enters, (unsigned long)trace_gate_exits, (unsigned long)trace_gate_active);
#endif
#if E57_ARM == 35 || E57_ARM == 36 || E57_ARM == 37
    esp_log_level_set("*", ESP_LOG_INFO);
    printf("E79 disarmed\n");
#endif
    uint32_t e75_after = *(volatile uint32_t *)0x6001c08cu;
    printf("=== E75 TRACE BEGIN arm %d (cyc addr val pc ins), 0x6001c08c before %08lx after %08lx ===\n",
           E57_ARM, (unsigned long)e75_before, (unsigned long)e75_after);
    const trace_rec_t *t75 = trace_ring();
#if E57_ARM == 38
    const uint32_t *t75ra = trace_ring_ra();
    for (uint32_t i = 0; i < trace_count() && i < trace_cap(); i++) { printf("%08lx %08lx %08lx %08lx %08lx %08lx\n", (unsigned long)t75[i].cyc, (unsigned long)t75[i].addr, (unsigned long)t75[i].val, (unsigned long)t75[i].pc, (unsigned long)t75[i].ins, (unsigned long)t75ra[i]); }
#else
    for (uint32_t i = 0; i < trace_count() && i < trace_cap(); i++) { printf("%08lx %08lx %08lx %08lx %08lx\n", (unsigned long)t75[i].cyc, (unsigned long)t75[i].addr, (unsigned long)t75[i].val, (unsigned long)t75[i].pc, (unsigned long)t75[i].ins); }
#endif
    printf("=== E75 TRACE END: %lu records, dropped %lu, excluded %lu ===\n", (unsigned long)trace_count(), (unsigned long)trace_dropped(), (unsigned long)trace_n_excl);
#if E57_ARM == 35 || E57_ARM == 36 || E57_ARM == 37
    printf("=== E79 TABLE BEGIN: %lu addresses, overflow %lu (addr n loads stores changes v_first v_last pc_first pc_last) ===\n",
           (unsigned long)trace_table_count(), (unsigned long)trace_table_overflow());
    const trace_tab_t *tb = trace_table();
    for (uint32_t k = 0; k < trace_table_count(); k++) {
        printf("%08lx %lu %lu %lu %lu %08lx %08lx %08lx %08lx\n", (unsigned long)tb[k].addr, (unsigned long)tb[k].n, (unsigned long)tb[k].loads,
               (unsigned long)tb[k].stores, (unsigned long)tb[k].changes, (unsigned long)tb[k].v_first, (unsigned long)tb[k].v_last,
               (unsigned long)tb[k].pc_first, (unsigned long)tb[k].pc_last);
    }
    printf("=== E79 TABLE END ===\n");
#endif
    return;
#endif
#if E57_ARM == 31 || E57_ARM == 32
    {
        /* E76: E75 showed the PHY only ever LOADS 0x6001c08c, ~10k times,
         * and sees 0x03fffa00 then 0x03fff9ff; the null arm reads 0x03fffa00
         * with no PHY at all. Is it a free-running counter, and how fast? */
        static struct { int64_t t_us; uint32_t v; } ch[600];
        unsigned nch = 0; uint64_t nreads = 0;
        volatile uint32_t *r = (volatile uint32_t *)0x6001c08cu;
        uint32_t prev = *r; int64_t t0 = esp_timer_get_time(), now = t0;
        uint32_t first = prev;
        while ((now = esp_timer_get_time()) - t0 < 3000000) {
            uint32_t v = *r; nreads++;
            if (v != prev) { if (nch < 600u) { ch[nch].t_us = now - t0; ch[nch].v = v; } nch++; prev = v; }
        }
        printf("=== E76 BEGIN arm %d: 0x6001c08c first %08lx, %llu reads in 3 s, %u changes (t_us value) ===\n",
               E57_ARM, (unsigned long)first, (unsigned long long)nreads, nch);
        for (unsigned i = 0; i < nch && i < 600u; i++) { printf("%lld %08lx\n", (long long)ch[i].t_us, (unsigned long)ch[i].v); }
        printf("=== E76 END arm %d: last %08lx ===\n", E57_ARM, (unsigned long)prev);
    }
    return;
#endif
    printf("  PHY armed; VERSION 0x%08" PRIx32 "\n", blecore_version());
    printf("=== CORE RESET VALUES (bare machine, after blecore_bringup + esp_phy_enable, before any replay) ===\n");
    for (unsigned k = 0; k < 256u; k++) { uint32_t v = rd(k * 4u); if (v) { printf("%08lx %08lx\n", (unsigned long)(CORE + k * 4u), (unsigned long)v); } }
    for (unsigned k = 0; k < 64u; k++) { uint32_t v = *(volatile uint32_t *)(0x60035000u + k * 4u); if (v) { printf("%08lx %08lx\n", (unsigned long)(0x60035000u + k * 4u), (unsigned long)v); } }
    printf("=== END CORE RESET VALUES ===\n");
#if E57_ARM == 6
    /* E60: the blob's +0x0f8 strobe walk (66 writes, from the emulated log)
     * replayed on a bare machine with a readback after every write, plus
     * the neighbours 0x0f4/0x0fc. What silicon returns is what the model
     * must return; the blob's loop bound comes from these reads. */
    {
#include "f8_writes.h"
        printf("=== E60 +0x0f8 WALK: write -> readback (0f4,0f8,0fc) ===\n");
        printf("  before: %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n", rd(0x0f4u), rd(0x0f8u), rd(0x0fcu));
        for (unsigned i = 0; i < sizeof F8_SEQ / sizeof F8_SEQ[0]; i++) {
            wr(0x0f8u, F8_SEQ[i]);
            printf("  [%2u] W %08" PRIx32 " -> %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n", i, F8_SEQ[i], rd(0x0f4u), rd(0x0f8u), rd(0x0fcu));
        }
        printf("=== E60 END ===\n");
        return;
    }
#endif
    printf("  reset values before any replay: +0x048 %08" PRIx32 "  +0x0f8 %08" PRIx32 "  +0x530 %08" PRIx32 "  60010010 %08lx  60010000 %08lx\n",
           rd(0x048u), rd(0x0f8u), rd(0x530u), (unsigned long)*(volatile uint32_t *)0x60010010u, (unsigned long)*(volatile uint32_t *)0x60010000u);

    /* --- the replay --- */
    unsigned nreg = 0, nem = 0, nabs = 0, nskip = 0; bool walked = false; (void)walked;
    for (unsigned i = 0; i < sizeof E57_SEQ / sizeof E57_SEQ[0]; i++) {
#if E57_ARM == 8 || E57_ARM == 9
        /* E64: the +0x0f8 table is 3x3 on silicon (E61-E63: hardware sets bit 12
         * only after a 3x3 walk; the model's 4x4 walk clears it). Replace the
         * recorded 4x4 walk with a 3x3 one at the same position. */
        if (E57_SEQ[i].kind == 0 && E57_SEQ[i].addr == 0x0f8u) {
            if (!walked) { walked = true; blecore_em_publish(); f8_walk(3, 3); nreg++;
                printf("  3x3 walk done at row %u: +0x0f8 reads %08" PRIx32 " then %08" PRIx32 "\n", i, rd(0x0f8u), rd(0x0f8u)); }
            continue;
        }
#endif
#if E57_ARM == 23 || E57_ARM == 27
        if (skipmap[i >> 3] & (1u << (i & 7u))) { nskipped_bisect++; continue; }   /* E70: row skipped by the host's bitmap */
#endif
#if E57_ARM == 26
        nskip++; continue;   /* E72: no table at all -- blecore_core_init() + blecore_adv_* */
#endif
        if (E57_SEQ[i].kind == 0) { blecore_em_publish(); wr(E57_SEQ[i].addr, E57_SEQ[i].val); nreg++; }
        else if (E57_SEQ[i].kind == 2) {   /* the blob's MMIO writes outside the core window (E59 diff) */
            uint32_t abs = 0x60000000u + ((uint32_t)E57_SEQ[i].addr << 2);
            bool rf = (abs >= 0x6001c000u && abs < 0x6001d000u);
            bool bb = (abs >= 0x60011000u && abs < 0x60012000u) || (abs >= 0x60033000u && abs < 0x60036000u) || abs == 0x60031530u || abs == 0x60010010u;
#if E57_ARM == 4
            if (!bb) { nskip++; continue; }
#elif E57_ARM == 5 || E57_ARM == 0 || E57_ARM == 8 || E57_ARM == 9 || E57_ARM == 10 || E57_ARM == 11 || E57_ARM == 13 || E57_ARM == 14 || E57_ARM == 15 || E57_ARM == 16 || E57_ARM == 17 || E57_ARM == 18 || E57_ARM == 19 || E57_ARM == 20 || E57_ARM == 21 || E57_ARM == 22 || E57_ARM == 23 || E57_ARM == 24 || E57_ARM == 26 || E57_ARM == 27 || E57_ARM == 28
            if (!bb && !rf) { nskip++; continue; }
#else
            if (abs != 0x60031530u && abs != 0x60010010u) { nskip++; continue; }
#endif
            blecore_em_publish();
            *(volatile uint32_t *)abs = E57_SEQ[i].val; nabs++;
        }
        else {
#if E57_ARM == 24 || E57_ARM == 27 || E57_ARM == 28
            nskip++; continue;   /* E71: no EM from the table; blecore_adv_program() builds it */
#endif
            em_store(E57_SEQ[i].addr, E57_SEQ[i].w, E57_SEQ[i].val); nem++;
        }
    }
    blecore_em_publish();
    printf("  replayed %u register writes, %u EM stores (%" PRIu32 " beyond our EM, skipped), %u MMIO writes outside the core (%u skipped by arm)\n", nreg, nem, em_skipped, nabs, nskip);
#if E57_ARM == 26
    blecore_core_init();
    printf("  E72 blecore_core_init done: +0x000 %08" PRIx32 "  +0x0e0 %08" PRIx32 "\n", rd(0x000u), rd(0x0e0u));
#endif
#if E57_ARM == 24 || E57_ARM == 26 || E57_ARM == 27 || E57_ARM == 28
    /* E71: the advertiser as code (components/blecore/adv.c) on top of the
     * replayed core-register bringup: builds EM itself, runs the vendor's
     * per-event handshake for 5 events (oracle), then keeps going for E69. */
    {
#ifndef OPENBLE_ADDR
#define OPENBLE_ADDR 0x14, 0x63, 0x93, 0x00, 0x00, 0x01   /* override: EXTRA_CFLAGS="-DOPENBLE_ADDR=0xAA,0xBB,..." (display order) */
#endif
        static const uint8_t DATA[] = { 0x02, 0x01, 0x06, 0x08, 0x09, 'E', '6', '5', 'R', 'U', 'N', 0x00 };
        blecore_adv_cfg_t cfg = { .addr = { OPENBLE_ADDR }, .data = DATA, .len = sizeof DATA, .interval_hs = 320u };
        esp_err_t r = blecore_adv_program(&cfg);
        printf("  E71 blecore_adv_program: %s\n", esp_err_to_name(r));
        uint32_t fire = blecore_adv_arm(320u);
        unsigned ok = 0, fail = 0; uint32_t err_first = 0; bool onair = false;
        for (int ev = 0; ev < 300; ev++) {
            if (!blecore_adv_wait_fire(300000)) { printf("  E71 event %d: timer never fired\n", ev); break; }
            unsigned sl = blecore_adv_fire(fire);
            if (ev == 0) {   /* the oracle: watch +0x2cc for the on-air state during the first event */
                for (uint32_t k = 0; k < 200000u; k++) { if ((rd(O_2CC) & 0xff00ff00u) == 0x09000900u) { onair = true; break; } }
                vTaskDelay(pdMS_TO_TICKS(20)); err_first = rd(0x060u);
            } else { vTaskDelay(pdMS_TO_TICKS(20)); }
            uint8_t st = blecore_adv_last_status();
            if (st == 0x1au) { ok++; } else { fail++; }
            if (ev == 4) {
                printf("E57 ORACLE arm %d slot %u first-event %s/%02x/%08" PRIx32 " loop %u/5 pass %d\n", E57_ARM, sl, onair ? "onair" : "noair", st, err_first, ok, (onair && ok == 5u && err_first == 0u) ? 1 : 0);
            }
            if ((ev % 50) == 49) { printf("  E71 advertiser: %d events, %u completed, %u not; err %08" PRIx32 "\n", ev + 1, ok, fail, rd(0x060u)); }
            fire = blecore_adv_end(fire, cfg.interval_hs);
        }
        printf("=== done ===\n");
        return;
    }
#endif
#if E57_ARM == 19
    chip_dump("ours after the arm-15 replay, before START");
#endif
    printf("  after replay: +0x2c4 %08" PRIx32 "  +0x2c8 %08" PRIx32 "  (vendor after init: +0x2c4 climbs 0,1,3,7.. to 07fe007f)\n", rd(0x2c4u), rd(0x2c8u));
#if E57_ARM == 20 || E57_ARM == 21
    /* E68: +0x2c4/+0x2c8 are the mapping-valid masks (bit i = entry i, +0x2c8 from
     * entry 32): the blob sets bit i as it programs entry i (RMW, silicon), and
     * bit 7 last, at SET_ADV_DATA, when the ROM allocator maps its 0x2400 block.
     * The replay installs the vendor's mask (07fe00ff) over OUR contiguous
     * mapping, where EM 0x2400 -- the TX payload -- is page 9, bit clear. Arm 20 =
     * arm 15 + masks for all 56 of our pages; 21 = the same without the START. */
    wr(0x2c4u, 0xffffffffu); wr(0x2c8u, 0x00ffffffu);
    printf("  arm 20/21: +0x2c4 <- ffffffff, +0x2c8 <- 00ffffff; read back %08" PRIx32 " %08" PRIx32 "\n", rd(0x2c4u), rd(0x2c8u));
#endif
    printf("  after replay: +0x2cc %08" PRIx32 "  +0x2d8 %08" PRIx32 "  INTRAW %08" PRIx32 "  ERR %08" PRIx32 "  base %" PRIu32 "\n",
           rd(O_2CC), rd(O_2D8), rd(O_INTRAW), rd(0x060u), now_hs());

#if E57_ARM == 3
    /* E58 arm 3: the single core-window word the blob leaves different on
     * silicon than under emulation right after init (0x048 = 0x3fff7 vs the
     * replayed 0x1f0), plus the three 0x60035000 config words the vendor
     * sets at enable. Copied values, one boot, with readback. */
    wr(0x048u, 0x0003fff7u);
    *(volatile uint32_t *)0x60035084u = 0x0c003c03u;
    *(volatile uint32_t *)0x60035098u = 0x06400000u;
    *(volatile uint32_t *)0x6003509cu = 0x00140064u;
    printf("  arm 3: readback +0x048 %08" PRIx32 "  60035084 %08lx  60035098 %08lx  6003509c %08lx\n", rd(0x048u),
           (unsigned long)*(volatile uint32_t *)0x60035084u, (unsigned long)*(volatile uint32_t *)0x60035098u, (unsigned long)*(volatile uint32_t *)0x6003509cu);
#endif
#if E57_ARM == 2
    /* E58 arm 2: the 13 baseband words (0x60011000, the block the vendor's
     * crash dump calls BB DIAG) and 3 words at 0x60035000 that the four-way
     * whole-chip diff (E58) found differing vendor-vs-ours identically on
     * both chips, copied from the vendor's idle advertising machine. */
    static const struct { uint32_t a, v; } BB[] = {
        {0x60011008u,0x02000000u},{0x6001100cu,0x0199a1a8u},{0x60011018u,0x20102801u},{0x60011020u,0x21c19946u},
        {0x60011024u,0xb4460a30u},{0x60011028u,0xfffff0a8u},{0x60011038u,0x01862b44u},{0x6001104cu,0xc3390214u},
        {0x60011050u,0x711e02d0u},{0x60011064u,0x10208904u},{0x60011068u,0x10da1860u},{0x6001106cu,0x000b5380u},
        {0x60011078u,0x8e89bed6u},
        {0x60035084u,0x0c003c03u},{0x60035098u,0x06400000u},{0x6003509cu,0x00140064u},
    };
    for (unsigned i = 0; i < sizeof BB / sizeof BB[0]; i++) { *(volatile uint32_t *)BB[i].a = BB[i].v; }
    printf("  arm 2: wrote %u baseband words; readback 0x6001106c %08lx 0x60011078 %08lx\n",
           (unsigned)(sizeof BB / sizeof BB[0]), (unsigned long)*(volatile uint32_t *)0x6001106cu, (unsigned long)*(volatile uint32_t *)0x60011078u);
#endif
    volatile uint8_t *et = blecore_em_ptr(0x0000);
    uint8_t rec[16]; memcpy(rec, (const void *)et, 16);   /* the recorded entry 0 */
    printf("  recorded entry 0:"); for (int k = 0; k < 16; k++) { printf(" %02x", rec[k]); } printf("\n");
    /* the ET slot we will use: +0x100's nibble + 1, as the vendor does */
    unsigned prev = rd(O_EVTPROG) & 0x0fu, slot = (prev + 1u) & 0x0fu;
    volatile uint8_t *e = et + slot * 16u;

    /* --- arm the vendor's timer as it does at SET_ADV_DATA: +0x0ec = now + N --- */
    wr(O_INTACK, 0xffffffffu);
    uint32_t nx = (now_hs() + 320u) & HS_MASK;   /* ~100 ms out */
    wr(O_EVTNEXT, nx); wr(0x0F0u, 0x270u);
    uint32_t T = (nx + 3u) & HS_MASK;
    printf("  +0x0ec <- %" PRIu32 ", T = %" PRIu32 ", slot %u (prev %u)\n", nx, T, slot, prev);

    unsigned int lvl = portSET_INTERRUPT_MASK_FROM_ISR();
    uint32_t spins = 0;
    while (!(rd(O_INTRAW) & INT_B11) && spins < 200000000u) { spins++; }
    uint32_t fired = rd(O_INTRAW);

    /* --- E54's sequence, verified on silicon --- */
    (void)rd(0x010u);
    uint32_t d8_fire0 = rd(O_2D8), d8_fire1 = 0, c4_fire = rd(0x2c4u), c8_fire = rd(0x2c8u);
#if E57_ARM == 17 || E57_ARM == 18
    /* E67: the first store of the vendor's timer-fire handler, every event
     * (silicon): +0x2d8 <- 0x0020003f, before the INTACK. The replay table
     * carries the same store ~100 ms earlier and the register reads 0x1e again
     * by the time our event fires. Arm 17 = arm 15 + this; 18 = its null. */
    wr(O_2D8, 0x0020003fu); d8_fire1 = rd(O_2D8);
#endif
    wr(O_INTACK, INT_B11);
    uint32_t cntl = rd(O_INTCNTL) & ~INT_B11;
    wr(O_INTCNTL, cntl);
    wr(0x38cu, 0x800u);
    (void)now_hs(); (void)rd(0x020u);
    { uint32_t v = rd(0x32cu); for (int k = 0; k < 4; k++) { wr(0x32cu, v); (void)rd(0x32cu); } }
    {
        volatile uint16_t *h = (volatile uint16_t *)e;
        const uint16_t *sh = (const uint16_t *)rec;
        h[1] = (uint16_t)(T & 0xffffu);
        h[2] = (uint16_t)((sh[2] & 0xf000u) | ((T >> 16) & 0x0fffu));
        h[3] = sh[3]; h[5] = sh[5]; h[6] = sh[6]; h[7] = sh[7]; h[4] = sh[4];
        h[0] = (uint16_t)(0x02u | ((uint32_t)rec[1] << 8));
        blecore_em_publish();
    }
    (void)now_hs(); (void)rd(0x020u);
    uint32_t started = 0, bb_e0_before = 0, bb_e0_after = 0;
#if E57_ARM != 0 && E57_ARM != 9 && E57_ARM != 11 && E57_ARM != 14 && E57_ARM != 16 && E57_ARM != 18 && E57_ARM != 19 && E57_ARM != 21
    wr(O_EVTPROG, slot | 0x80000000u);
    started = 1;
#endif
#if E57_ARM == 13 || E57_ARM == 14
    /* E67: the blob sets bit 29 of baseband +0x0e0 right after every START
     * (0x02006080 -> 0x22006080) and clears it at event end. Arm 13 = arm 10 +
     * this write; arm 14 = the same without the START (null). */
    { volatile uint32_t *bbe0 = (volatile uint32_t *)0x600110e0u; bb_e0_before = *bbe0; *bbe0 = bb_e0_before | 0x20000000u; bb_e0_after = *bbe0; }
#endif
    (void)now_hs(); (void)rd(0x020u);
    wr(O_INTCNTL, cntl);
    wr(0x38cu, 0x800u);
    (void)rd(O_2D8);

    uint32_t err0 = rd(0x060u), cc0 = rd(O_2CC);
    uint32_t p024 = rd(0x024u), rf88 = *(volatile uint32_t *)0x6001cc88u, rf5c = *(volatile uint32_t *)0x6001cc5cu, rfc4 = *(volatile uint32_t *)0x6001ccc4u, bb70 = *(volatile uint32_t *)0x60011070u;
    { int64_t t0 = esp_timer_get_time(); while (esp_timer_get_time() - t0 < 20) { } }
    uint32_t err20 = rd(0x060u);
    /* +0x2cc trace, registers only, ~100 ms (arm 10 stalled at 0x0900 inside the
     * old 5 ms window); ERRORTYPESTAT changes are logged as rows with idx bit 31 set */
    uint32_t cc_tr[64], idx_tr[64]; unsigned nrow = 0; bool burst = false;
    uint32_t c = rd(O_2CC); cc_tr[0] = c; idx_tr[0] = 0; nrow = 1; if (BURST(c)) { burst = true; }
    uint32_t er = rd(0x060u);
    for (uint32_t s = 1; s < 200000u && nrow < 64u; s++) {
        uint32_t n = rd(O_2CC);
        if (n != c) { cc_tr[nrow] = n; idx_tr[nrow] = s; nrow++; if (BURST(n)) { burst = true; } c = n; }
        uint32_t ne = rd(0x060u);
        if (ne != er && nrow < 64u) { cc_tr[nrow] = ne; idx_tr[nrow] = s | 0x80000000u; nrow++; er = ne; }
    }
    uint32_t err_end = rd(0x060u);
    uint32_t bb6c = *(volatile uint32_t *)0x6001106cu, bb78 = *(volatile uint32_t *)0x60011078u;
    uint32_t intraw_end = rd(O_INTRAW), d8_end = rd(O_2D8);
    uint8_t after[16]; memcpy(after, (const void *)e, 16);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);
    vTaskDelay(pdMS_TO_TICKS(300));
#if E57_ARM == 22 || E57_ARM == 23
    /* E69: keep advertising for the receiver. The vendor's per-event sequence
     * (E67/E68, silicon) repeated every 100 ms for 30 s: event end -> INTACK
     * 0x20, +0x2d8 <- 0x803f, +0x0ec <- now + 320, INTCNTL b11 set; at the
     * fire -> +0x2d8 <- 0x0020003f, INTACK b11, INTCNTL b11 clear, +0x38c, the
     * next slot's entry (T = +0x0ec + 3), START. Interrupts stay live here. */
    {
        unsigned ok = 0, fail = 0;
        const int nev = (E57_ARM == 22) ? 300 : 5;
        for (int ev = 0; ev < nev; ev++) {
            wr(O_INTACK, 0x20u); wr(O_2D8, 0x0000803fu);
            uint32_t nx2 = (now_hs() + 320u) & HS_MASK;
            wr(O_EVTNEXT, nx2); wr(0x0F0u, 0x270u);
            wr(O_INTCNTL, rd(O_INTCNTL) | INT_B11);
            uint32_t T2 = (nx2 + 3u) & HS_MASK;
            int64_t t0 = esp_timer_get_time();
            while (!(rd(O_INTRAW) & INT_B11) && esp_timer_get_time() - t0 < 300000) { }
            wr(O_2D8, 0x0020003fu);
            wr(O_INTACK, INT_B11);
            uint32_t c2 = rd(O_INTCNTL) & ~INT_B11; wr(O_INTCNTL, c2); wr(0x38cu, 0x800u);
            slot = (slot + 1u) & 0x0fu; e = et + slot * 16u;
            {
                volatile uint16_t *h = (volatile uint16_t *)e; const uint16_t *sh = (const uint16_t *)rec;
                h[1] = (uint16_t)(T2 & 0xffffu); h[2] = (uint16_t)((sh[2] & 0xf000u) | ((T2 >> 16) & 0x0fffu));
                h[3] = sh[3]; h[5] = sh[5]; h[6] = sh[6]; h[7] = sh[7]; h[4] = sh[4];
                h[0] = (uint16_t)(0x02u | ((uint32_t)rec[1] << 8)); blecore_em_publish();
            }
            wr(O_EVTPROG, slot | 0x80000000u);
            wr(O_INTCNTL, c2); wr(0x38cu, 0x800u);
            vTaskDelay(pdMS_TO_TICKS(20));
            if (e[0] == 0x1au) { ok++; } else { fail++; }
            if ((ev % 50) == 49) { printf("  E69 advertiser: %d events, %u completed (0x1a), %u not; last status %02x err %08" PRIx32 "\n", ev + 1, ok, fail, e[0], rd(0x060u)); }
            vTaskDelay(pdMS_TO_TICKS(60));
        }
#if E57_ARM == 23
        bool onair = false; for (unsigned i = 0; i < nrow; i++) { if ((cc_tr[i] & 0xff00ff00u) == 0x09000900u) { onair = true; } }
        printf("E57 ORACLE arm 23 tag %08" PRIx32 " skipped %" PRIu32 " first-event %s/%02x/%08" PRIx32 " loop %u/%d pass %d\n",
               skip_tag, nskipped_bisect, onair ? "onair" : "noair", after[0], err_end, ok, nev,
               (onair && after[0] == 0x1au && err_end == 0u && ok == (unsigned)nev) ? 1 : 0);
#endif
    }
#endif
    /* E67 probe (after the experiment, harmless): +0x160 reads 0x300000dc on our
     * machine after the replay although the table wrote 0 to it three times; the
     * vendor's reads 0 from AFTER_INIT on. Does the write take at all, and does
     * it take right after +0x15c as the blob's ROM helper does it? */
    {
        uint32_t a = rd(0x160u); wr(0x160u, 0u); uint32_t b1 = rd(0x160u);
        wr(0x15cu, 0x8888888fu); wr(0x160u, 0u); uint32_t c = rd(0x160u);
        printf("  +0x160 probe: after window %08" PRIx32 "  after <-0 %08" PRIx32 "  after +0x15c<-0x8888888f,+0x160<-0 %08" PRIx32 "  +0x15c %08" PRIx32 "\n", a, b1, c, rd(0x15cu));
    }

    printf("  E57 RESULT arm %d (built)  started %" PRIu32 " (ran)  fired INTRAW %08" PRIx32 " after %" PRIu32 " spins\n", E57_ARM, started, fired, spins);
    printf("  BB+0x0e0: before %08" PRIx32 "  after %08" PRIx32 "  (arm 13/14 sets bit 29 after START; others 0)\n", bb_e0_before, bb_e0_after);
    printf("  +0x2d8 at fire: before %08" PRIx32 "  after the arm-17/18 write %08" PRIx32 " (0 when not written)   +0x2c4 %08" PRIx32 "  +0x2c8 %08" PRIx32 "  (vendor at fire: +0x2d8 0020003e)\n", d8_fire0, d8_fire1, c4_fire, c8_fire);
    printf("  right after START: +0x024 %08" PRIx32 "  RF+0xc88 %08" PRIx32 "  RF+0xc5c %08" PRIx32 "  RF+0xcc4 %08" PRIx32 "  BB+0x70 %08" PRIx32 "\n", p024, rf88, rf5c, rfc4, bb70);
    printf("  end of window:     +0x024 %08" PRIx32 "  RF+0xc88 %08" PRIx32 "  RF+0xc5c %08" PRIx32 "  RF+0xcc4 %08" PRIx32 "  BB+0x70 %08" PRIx32 "\n", rd(0x024u), *(volatile uint32_t *)0x6001cc88u, *(volatile uint32_t *)0x6001cc5cu, *(volatile uint32_t *)0x6001ccc4u, *(volatile uint32_t *)0x60011070u);
    printf("  ERRORTYPESTAT: after START %08" PRIx32 "  +20us %08" PRIx32 "  end %08" PRIx32 "   +0x2cc after START %08" PRIx32 "\n", err0, err20, err_end, cc0);
    printf("  entry after: "); for (int k = 0; k < 16; k++) { printf(" %02x", after[k]); } printf("\n");
    printf("  burst: %s   +0x2cc trace: %u rows\n", burst ? "YES" : "no", nrow);
    for (unsigned i = 0; i < nrow; i++) {
        if (idx_tr[i] & 0x80000000u) { printf("    [%2u] idx %6" PRIu32 "  ERR %08" PRIx32 "\n", i, idx_tr[i] & 0x7fffffffu, cc_tr[i]); }
        else { printf("    [%2u] idx %6" PRIu32 "  %08" PRIx32 "%s\n", i, idx_tr[i], cc_tr[i], BURST(cc_tr[i]) ? "  BURST" : ""); }
    }
    printf("  end of window: INTRAW %08" PRIx32 "  +0x2d8 %08" PRIx32 "  BB+0x6c %08" PRIx32 "  BB+0x78 %08" PRIx32 "\n", intraw_end, d8_end, bb6c, bb78);
    printf("=== done ===\n");
}
