/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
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
#define BLECORE_O_EMVALID0      0x2C4u   /* MEASURED E68: mapping entries 0..31 valid, bit per entry */
#define BLECORE_O_EMVALID1      0x2C8u   /* MEASURED E68: entries 32..63 */
#define BLECORE_O_INTACK        0x018u
#define BLECORE_O_BASETIMECNT   0x01Cu
#define BLECORE_O_FINETIMECNT   0x020u

/* Timebase encoding, measured on our own board (docs/measured-behaviour.md).
 * Deliberately NOT the datasheet's: it documents BASETIMECNT as a 625 us slot
 * counter and FINETIMECNT as a 1 us up-counter. Both are wrong for the C3. */
#define BLECORE_BASETIME_MASK       0x07ffffffu  /* [26:0] half-slot counter   */
#define BLECORE_BASETIME_SAMP       0x80000000u  /* capture handshake, self-clears */
#define BLECORE_FINETIME_MASK       0x000003ffu  /* [9:0]                      */
#define BLECORE_FINE_PER_HALFSLOT   625u         /* 625 counts of 0.5 us       */
#define BLECORE_FINE_MAX            624u         /* counts DOWN from here to 0 */
#define BLECORE_HALFSLOT_US         312.5        /* measured 312.5054 over 5 s */

static inline uint32_t blecore_rd(uint32_t off)
{
    return *(volatile uint32_t *)(BLECORE_BASE + off);
}

static inline void blecore_wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(BLECORE_BASE + off) = val;
}

/* ---- Event scheduling and the per-event handshake (MEASURED, E54/E67/E68) ---- */
#define BLECORE_O_ERRORTYPESTAT 0x060u   /* bit 4+22: EM access error on fetch (E33); bit 21 then 9: on-air step with an unmapped EM block (E68) */
#define BLECORE_O_EVTNEXT       0x0ECu   /* half-slot at which INTRAW bit 11 rises (E26) */
#define BLECORE_O_EVTNEXTCFG    0x0F0u   /* the vendor writes 0x270 with every EVTNEXT */
#define BLECORE_O_EVTPROG       0x100u   /* slot | 0x80000000 = START; low nibble reads the current slot */
#define BLECORE_O_SEQSTATE      0x2CCu   /* event sequencer oracle: high byte nonzero while an event runs, 09xx on air */
#define BLECORE_O_EVTHANDSHAKE  0x2D8u   /* hardware sets bit 21 (+5) at the timer fire and bit 15 at event end; software acks with bit 0 (E68) */
#define BLECORE_O_PREFETCH      0x32Cu   /* the vendor writes 0x0d, 0x0d, 0x0d, 0x4000000d before every START (E54) */
#define BLECORE_O_INTACK2       0x38Cu   /* the vendor writes 0x800 wherever it acks bit 11 (E54) */
#define BLECORE_INT_EVT         0x800u   /* INTRAW/INTACK/INTCNTL bit 11: the EVTNEXT timer */
#define BLECORE_INT_EVTEND      0x020u   /* INTACK bit 5 at event end (E67) */
