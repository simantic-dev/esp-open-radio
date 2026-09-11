/* L4: the core-register configuration an advertising event needs.
 *
 * MEASURED (E70, 2026-09-11): the vendor's 670-store bringup, recorded on
 * silicon (E67) and replayed on a bare machine, was bisected with the on-chip
 * event oracle (fw/e57 arm 23, tools/trace/e57_bisect.py, 324 probes). Given
 * blecore_bringup() (power, clocks, EM mapping with the valid masks) and the
 * PHY's own enable, these seven writes are the only ones the core needs
 * beyond its reset values to fetch an entry, go on air on all three channels
 * and complete the event. Order is the vendor's. Names other than RWBLECNTL
 * are offsets on purpose: what each field means is not measured yet.
 */
#include "blecore.h"
#include "blecore_regs.h"

void blecore_core_init(void)
{
    blecore_em_publish();
    blecore_wr(0x080u, 0x00640064u);            /* E55 group +0x080..+0x08c: 100/100 */
    blecore_wr(0x074u, 0x00001020u);
    blecore_wr(0x0e0u, 0x0190012cu);            /* radio power-up/down times, 400/300 (RW-BLE RADIOPWRUPDN shape) */
    blecore_wr(0x120u, 0xffff02d9u);
    blecore_wr(0x024u, 0x00001000u);
    blecore_wr(BLECORE_O_RWBLECNTL, 0x0010070fu);
    *(volatile uint32_t *)0x6001104cu = 0xc3390214u;   /* baseband block +0x04c, the one BB write the event needs */
}
