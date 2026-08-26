/* RW-BLE core register offsets.
 *
 * Layout is the RivieraWaves RW-BLE IP core's, from public licensee
 * documentation (docs/rw-ble-public-map.md, docs/rw-ble-registers.md).
 * The base address is C3-specific and was measured on our own board
 * (docs/measured-behaviour.md).
 *
 * Offsets above ~0x0B0 are provisional: the C3 reports core TYP=0x09 while the
 * documented parts are TYP=0x07, and there is evidence of a constant 0x10 shift
 * in that region. Nothing above 0x0B0 is used yet.
 */
#pragma once

#include <stdint.h>

#define BLECORE_BASE            0x60031000u

#define BLECORE_O_RWBLECNTL     0x000u
#define BLECORE_O_VERSION       0x004u
#define BLECORE_O_RWBLECONF     0x008u
#define BLECORE_O_INTCNTL       0x00Cu
#define BLECORE_O_INTSTAT       0x010u
#define BLECORE_O_INTRAWSTAT    0x014u
#define BLECORE_O_INTACK        0x018u
#define BLECORE_O_BASETIMECNT   0x01Cu
#define BLECORE_O_FINETIMECNT   0x020u

static inline uint32_t blecore_rd(uint32_t off)
{
    return *(volatile uint32_t *)(BLECORE_BASE + off);
}

static inline void blecore_wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(BLECORE_BASE + off) = val;
}
