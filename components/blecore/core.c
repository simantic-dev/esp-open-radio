/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* L4: the core, baseband and coex registers an ADV_IND on air needs.
 *
 * MEASURED (E70, 2026-09-11): the vendor's 670-store bringup, recorded on
 * silicon (E67) and replayed on a bare machine, bisected first with the
 * on-chip event oracle (11 rows: the core fetches, schedules and completes
 * an event -- that nobody can receive) and then with the E69 receiver as the
 * oracle (experiments/e57 arm 27, tools/trace/e57_bisect.py with E70_S3 set): given
 * blecore_bringup() (power, clocks, EM mapping with the valid masks) and the
 * PHY's own enable, these 15 writes, in the vendor's order, put ADV_IND
 * packets on air that a vendor scanner decodes (E69), at the vendor's rate (E74). The last single-row
 * pass of that bisection was interrupted by the bench; a row here may still
 * prove removable. Names other than RWBLECNTL are offsets on purpose.
 */
#include "blecore.h"
#include "blecore_regs.h"

#define BB(off)   (*(volatile uint32_t *)(0x60011000u + (off)))
#define COEX(off) (*(volatile uint32_t *)(0x60035000u + (off)))

void blecore_core_init(void)
{
    blecore_em_publish();
    blecore_wr(0x080u, 0x00640064u);
    blecore_wr(0x0e0u, 0x01be00fau);            /* radio power-up/down times (RW-BLE RADIOPWRUPDN shape) */
    blecore_wr(0x070u, 0x00000000u);
    blecore_wr(0x074u, 0x00001020u);
    BB(0x00cu)   = 0x0199a1a8u;                 /* baseband block */
    BB(0x008u)   = 0x02000000u;
    COEX(0x09cu) = 0x00140064u;                 /* coex/arbiter block */
    COEX(0x084u) = 0x00003c03u;
    COEX(0x084u) = 0x0c003c03u;
    blecore_wr(0x120u, 0xffff02d9u);
    blecore_wr(0x130u, 0x000c0c00u);
    blecore_wr(0x024u, 0x00001000u);            /* E74: without it a third of the packets arrive (11 vs 35 reports in 12 s): one channel of three */
    BB(0x04cu)   = 0xc3390214u;
#ifdef CORE_E99B   /* E99b: five writes E99's B3 table found the vendor makes here that this function did not */
    blecore_wr(0x178u, 0x801d6fc6u);   /* blob-trace.md already has 0x178/0x17c here as "(random seeds)" */
    blecore_wr(0x17cu, 0x802a0c8au);
#endif
    blecore_wr(BLECORE_O_RWBLECNTL, 0x8010070fu);   /* bit 31: the vendor's master reset strobe, then 0x0010070f */
#ifdef CORE_E99B
    blecore_wr(0x150u, 0x00000013u);   /* vendor's order: this precedes the 0xf3 below */
    blecore_wr(0x0f8u, 0x00000331u);
#endif
    blecore_wr(0x150u, 0x000000f3u);
#ifdef CORE_E99B
    blecore_wr(0x048u, 0x0003fff7u);
#endif
}
