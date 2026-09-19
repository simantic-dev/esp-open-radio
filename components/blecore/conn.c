/* M4: the peripheral side of one connection. See blecore_conn.h. */
#include <string.h>
#include "blecore.h"
#include "blecore_conn.h"
#include "blecore_regs.h"

#define EM_CS1       (BLECORE_EM_CS + 0x5au)   /* 0x45a; the entry's CS pointer is 0x22d (E91, E92) */
#define EM_TXRING_A  0x147eu                    /* two empty 14-byte TX descriptors in a ring (E93) */
#define EM_TXRING_B  0x148cu
#define EM_TXBUF        0x1c00u   /* LL control PDU buffer pool, stride 0x1b (E93) */
#define EM_TXBUF_STRIDE 0x1bu
#define EM_TXBUF_SLOTS  16u        /* generous; E93 saw 4 PDUs never reuse a slot in 30 s */

/* LL control opcodes we act on (E97, E100). */
#define LL_CHANNEL_MAP_IND 0x01u
#define LL_TERMINATE_IND 0x02u
#define LL_FEATURE_REQ   0x08u
#define LL_FEATURE_RSP   0x09u
#define LL_VERSION_IND   0x0cu
#define LL_UNKNOWN_RSP   0x07u

/* ATT, carried over L2CAP CID 0x0004 (LLID 2 = start of an L2CAP PDU) (E102). */
#define ATT_CID              0x0004u
#define ATT_EXCHANGE_MTU_REQ 0x02u
#define ATT_EXCHANGE_MTU_RSP 0x03u
#define ATT_ERROR_RSP        0x01u
#define ATT_ECODE_ATTR_NOT_FOUND 0x0au

/* Our LL_VERSION_IND: VersNr 0x09 (Bluetooth 5.0), CompId 0x02e5 -- the
 * company ID the vendor blob itself queues (E95 trace, EM 0x1c00: 0c 09 e5 02
 * 16 00) -- SubVersNr 0x0016 copied from the same trace (arbitrary otherwise;
 * stated here rather than picked silently). */
#ifndef CONN_NO_REPLY
static const uint8_t OUR_VERSION_IND[6] = { LL_VERSION_IND, 0x09u, 0xe5u, 0x02u, 0x16u, 0x00u };
#endif

#define HS_WRAP      ((uint64_t)1 << 27)        /* BASETIMECNT width */
#define HALFUS(hs, fine) ((uint64_t)(hs) * 625u + (624u - (fine)))   /* fine counts down (timebase.c) */

/* Air timing (spec: 1 Mbit/s, 8 us per byte) and the vendor's placements (E92, E94c). */
#define US_PREAMBLE_AA       40u    /* the RX timestamp is taken at the end of the access address (E94c) */
#define US_CONNECT_IND_TAIL  312u   /* header 2 + payload 34 + CRC 3 after the access address */
#define US_ENTRY_BEFORE_WINDOW 35u  /* E92: the first entry sits 35 us before the transmit window opens */
#define US_ENTRY_BEFORE_ANCHOR 48u  /* E92: entry 2 = entry 1 + interval + 110.5 us, the anchor 159 us after entry 1 */
#define US_DUR_STEADY        0x54fu /* E92 entry +a for events after the first, max RX 27 */
#define INT_CONN             0x200u /* INTCNTL bit 9: enabled by the vendor at connection start (E95) */

static uint32_t sca_ppm(uint8_t sca)
{
    static const uint16_t PPM[8] = { 500, 250, 150, 100, 75, 50, 30, 20 };
    return PPM[sca & 7u];
}

static void set_entry_time(blecore_conn_t *c, uint64_t t)
{
    t %= HS_WRAP * 625u;
    c->entry = t;
    c->T = (uint32_t)(t / 625u);
    c->fine = (uint16_t)(624u - (uint16_t)(t % 625u));
}

static void arm(const blecore_conn_t *c)
{
    blecore_wr(BLECORE_O_EVTNEXT, (c->T - 3u) & BLECORE_BASETIME_MASK);
    blecore_wr(BLECORE_O_EVTNEXTCFG, c->fine);       /* the entry's own fine time, not 0x270 (E95) */
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | BLECORE_INT_EVT);
}

/* Queue an LL control PDU into whichever TX descriptor isn't currently
 * armed, alternating A/B as E93 measured. Sent on the event that follows
 * (blecore_conn_fire promotes armed_next -> armed_active and sets CS1
 * +0x00/the entry's status byte for it); finalized at that event's end. */
static void queue_tx(blecore_conn_t *c, const uint8_t *payload, uint8_t len, uint8_t llid)
{
    uint8_t *em = blecore_em_ptr(0);
    uint32_t buf = EM_TXBUF + (uint32_t)c->txbuf_slot * EM_TXBUF_STRIDE;
    c->txbuf_slot = (uint8_t)((c->txbuf_slot + 1u) % EM_TXBUF_SLOTS);
    memcpy(em + buf, payload, len);                                    /* E93 step 1 */
    uint32_t desc  = c->next_desc ? EM_TXRING_B : EM_TXRING_A;
    uint32_t other = c->next_desc ? EM_TXRING_A : EM_TXRING_B;
    blecore_em_w16(desc + 2u, (uint16_t)(((uint16_t)len << 8) | 0x10u | llid));  /* E93 step 2: LLID | MD (E102: LLID 2 for ATT) */
    blecore_em_w16(desc + 4u, (uint16_t)buf);                            /* E93 step 3 */
    blecore_em_w16(desc, (uint16_t)other);                               /* E93 step 4: bit15 cleared, not empty */
    c->armed_desc = c->next_desc;
    c->armed_next = true;
    c->next_desc ^= 1u;
}

/* E93 step 5, done to whichever descriptor's event just ran: clear the MD
 * bit. E98 measured (readback before this function runs) that the hardware
 * itself ORs 0x8000 into the descriptor's own +0 word right after sending it
 * -- unconditionally re-writing that word here (the old MODELED
 * SIMPLIFICATION) is a departure from what's on the wire in EM: it happened
 * to match the hardware's own value in the one run that was traced, but
 * nothing computes it from what the hardware actually left behind, and nothing
 * needs to -- the hardware already marks the descriptor empty. Leave +0 alone. */
static void finalize_tx(blecore_conn_t *c)
{
    uint32_t desc = c->armed_desc ? EM_TXRING_B : EM_TXRING_A;
    uint16_t hdr = blecore_em_r16(desc + 2u);
    blecore_em_w16(desc + 2u, hdr & ~0x10u);
    c->armed_active = false;
}

bool blecore_conn_rx(blecore_conn_t *c, const uint8_t *pdu, uint8_t hdr, uint8_t len)
{
    uint8_t llid = hdr & 0x03u;
    if (llid == 2u) {   /* E102: start of an L2CAP PDU -- only ATT (CID 0x0004) is handled, others ignored */
        if (len >= 5u && (uint16_t)(pdu[2] | (uint16_t)pdu[3] << 8) == ATT_CID) {
            uint8_t opcode = pdu[4];
            if (opcode == ATT_EXCHANGE_MTU_REQ) {
                static const uint8_t rsp[] = { 0x03u, 0x00u, 0x04u, 0x00u, ATT_EXCHANGE_MTU_RSP, 0x17u, 0x00u };   /* server MTU 23 */
                queue_tx(c, rsp, sizeof rsp, 2u);
            } else if (opcode >= 0x04u && opcode <= 0x1au && (opcode & 1u) == 0u) {   /* even opcode = ATT request, 0x1e excluded (confirmation) */
                uint16_t handle = (len >= 7u) ? (uint16_t)(pdu[5] | (uint16_t)pdu[6] << 8) : 0u;
                uint8_t err[] = { 0x05u, 0x00u, 0x04u, 0x00u, ATT_ERROR_RSP, opcode,
                                   (uint8_t)handle, (uint8_t)(handle >> 8), ATT_ECODE_ATTR_NOT_FOUND };
                queue_tx(c, err, sizeof err, 2u);
            }
        }
        return c->terminated;
    }
    if (llid != 3u || len == 0u) { return c->terminated; }   /* LLID 1 continuation ignored; LLID 3 = LL control */
    switch (pdu[0]) {
    case LL_TERMINATE_IND:
        c->terminated = true;
        c->term_reason = (len >= 2u) ? pdu[1] : 0u;
        break;
    case LL_CHANNEL_MAP_IND:   /* E100: no reply defined; apply at the instant, in blecore_conn_fire */
        if (len == 8u) {
            memcpy(c->pending_chmap, pdu + 1, 5);
            c->chmap_instant = (uint16_t)(pdu[6] | (uint16_t)pdu[7] << 8);
            c->chmap_pending = true;
        }
        break;
#ifndef CONN_NO_REPLY   /* E98 step 1: decode only, never queue_tx -- isolates the TX/finalize_tx path from drain_rx */
    case LL_VERSION_IND:
        if (!c->version_sent) { queue_tx(c, OUR_VERSION_IND, sizeof OUR_VERSION_IND, 3u); c->version_sent = true; }
        break;
    case LL_FEATURE_REQ: {
        uint8_t rsp[9] = { LL_FEATURE_RSP, 0, 0, 0, 0, 0, 0, 0, 0 };   /* no optional features (E97 choice) */
        queue_tx(c, rsp, sizeof rsp, 3u);
        break;
    }
    default: {
        uint8_t rsp[2] = { LL_UNKNOWN_RSP, pdu[0] };   /* LL_PHY_REQ, LL_LENGTH_REQ ... (E97: not implemented yet) */
        queue_tx(c, rsp, sizeof rsp, 3u);
        break;
    }
#else
    default:
        break;
#endif
    }
    return c->terminated;
}

bool blecore_conn_start(blecore_conn_t *c, const uint8_t *p, uint32_t rx_hs, uint16_t rx_fine, unsigned slot)
{
    memset(c, 0, sizeof *c);
    c->slot = slot;
    const uint8_t *ll = p + 12;                       /* after InitA and AdvA */
    c->aa        = (uint32_t)ll[0] | (uint32_t)ll[1] << 8 | (uint32_t)ll[2] << 16 | (uint32_t)ll[3] << 24;
    c->crcinit   = (uint32_t)ll[4] | (uint32_t)ll[5] << 8 | (uint32_t)ll[6] << 16;
    c->winsize   = ll[7];
    c->winoffset = (uint16_t)(ll[8] | ll[9] << 8);
    c->interval  = (uint16_t)(ll[10] | ll[11] << 8);
    c->latency   = (uint16_t)(ll[12] | ll[13] << 8);
    c->timeout   = (uint16_t)(ll[14] | ll[15] << 8);
    memcpy(c->chmap, ll + 16, 5);
    c->hop = ll[21] & 0x1fu;
    c->sca = ll[21] >> 5;
    if (c->interval < 6u || c->winoffset > c->interval || c->hop < 5u) { return false; }

    /* CS1, in the vendor's order (E91; values E91/E92b, +0x1e/+0x20 fitted to two connections: 2 x interval - 4) */
    uint16_t twoint = (uint16_t)(2u * c->interval - 4u);
    blecore_em_w16(EM_CS1 + 0x00u, 0x0003u);
    blecore_em_w16(EM_CS1 + 0x04u, 0x1100u);
    blecore_em_w16(EM_CS1 + 0x02u, 0x0801u);
    blecore_em_w16(EM_CS1 + 0x0cu, (uint16_t)c->aa);
    blecore_em_w16(EM_CS1 + 0x0eu, (uint16_t)(c->aa >> 16));
    blecore_em_w16(EM_CS1 + 0x10u, (uint16_t)c->crcinit);
    blecore_em_w16(EM_CS1 + 0x12u, (uint16_t)(c->crcinit >> 16));
    blecore_em_w16(EM_CS1 + 0x16u, 0xce00u);        /* E92b/E95 value; E91 had 0xc500. Meaning unknown. */
    blecore_em_w16(EM_CS1 + 0x18u, 0x0000u);
    blecore_em_w16(EM_CS1 + 0x18u, 0x000bu);
    blecore_em_w16(EM_CS1 + 0x20u, twoint);
    blecore_em_w16(EM_CS1 + 0x1eu, twoint);
    blecore_em_w16(EM_CS1 + 0x28u, 0x00fbu);        /* 251 */
    blecore_em_w16(EM_CS1 + 0x2au, 0x0000u);
    blecore_em_w16(EM_CS1 + 0x1au, 0x001eu);
    blecore_em_w16(EM_CS1 + 0x22u, (uint16_t)(c->chmap[0] | c->chmap[1] << 8));
    blecore_em_w16(EM_CS1 + 0x24u, (uint16_t)(c->chmap[2] | c->chmap[3] << 8));
    blecore_em_w16(EM_CS1 + 0x26u, (uint16_t)(c->chmap[4] | c->hop << 8));
    /* the TX ring: both descriptors empty (next | 0x8000), the hardware sends the empty PDUs (E93) */
    blecore_em_w16(EM_TXRING_A, 0x8000u | EM_TXRING_B); blecore_em_w16(EM_TXRING_A + 2u, 0); blecore_em_w16(EM_TXRING_A + 4u, 0);
    blecore_em_w16(EM_TXRING_B, 0x8000u | EM_TXRING_A); blecore_em_w16(EM_TXRING_B + 2u, 0); blecore_em_w16(EM_TXRING_B + 4u, 0);
    blecore_em_w16(EM_CS1 + 0x1cu, EM_TXRING_A);
    blecore_em_w16(EM_CS1 + 0x50u, 0x0000u);
    blecore_em_publish();

    /* First entry: 35 us before the transmit window, which opens 1.25 ms + WinOffset x 1.25 ms
     * after the CONNECT_IND ends (E92, with the RX timestamp at the end of the access address, E94c). */
    uint64_t rx = HALFUS(rx_hs, rx_fine);
    uint64_t window = rx + 2u * (US_CONNECT_IND_TAIL + 1250u * (1u + (uint32_t)c->winoffset));
    set_entry_time(c, window - 2u * US_ENTRY_BEFORE_WINDOW);
    c->dur_us = (uint16_t)(US_DUR_STEADY + 1250u * c->winsize - 25u);   /* E92: 0x13dc for WinSize 3 */

    blecore_time_t now;
    if (!blecore_time_now(&now)) { return false; }
    uint32_t lead = (c->T - 3u - now.halfslot) & BLECORE_BASETIME_MASK;
    if (lead > (1u << 20)) { return false; }   /* the fire time is already past */
    /* E103: a WinOffset-0 central (Zephyr) puts the fire half-slot T-3 about one half-slot after the
     * CONNECT_IND ends, which is where this code runs; "same half-slot" is not "past" -- the timer also
     * compares the fine counter (EVTNEXTCFG = c->fine, counting down), so the fire is still ahead while
     * now.fine > c->fine. Measured 3/3 rejected here with 0 half-slots of lead before this was allowed. */
    if (lead == 0u && now.fine <= c->fine) { return false; }

    blecore_wr(BLECORE_O_INTACK, INT_CONN);
    blecore_wr(BLECORE_O_INTACK2, INT_CONN);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | INT_CONN);
    arm(c);
    return true;
}

unsigned blecore_conn_fire(blecore_conn_t *c)
{
    /* the timer-fire handshake, as advertising (E54/E68) */
    (void)blecore_rd(BLECORE_O_INTSTAT);
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT);
    uint32_t cntl = blecore_rd(BLECORE_O_INTCNTL) & ~BLECORE_INT_EVT;
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    /* E100: apply a pending LL_CHANNEL_MAP_IND at its instant, before this
     * event's CS1 fields are written -- same fields blecore_conn_start writes
     * for the CONNECT_IND map, hop kept. (uint16_t)(instant - counter) >=
     * 32768 covers an instant already passed. */
    if (c->chmap_pending && (c->counter == c->chmap_instant || (uint16_t)(c->chmap_instant - c->counter) >= 32768u)) {
        blecore_em_w16(EM_CS1 + 0x22u, (uint16_t)(c->pending_chmap[0] | c->pending_chmap[1] << 8));
        blecore_em_w16(EM_CS1 + 0x24u, (uint16_t)(c->pending_chmap[2] | c->pending_chmap[3] << 8));
        blecore_em_w16(EM_CS1 + 0x26u, (uint16_t)(c->pending_chmap[4] | c->hop << 8));
        memcpy(c->chmap, c->pending_chmap, 5);
        c->chmap_pending = false;
    }
    /* per-event CS1 fields (E91 values; E95 order) */
    blecore_em_w16(EM_CS1 + 0x50u, c->counter);
    blecore_em_w16(EM_CS1 + 0x18u, (c->counter & 1u) ? 0x600bu : 0x500bu);
    if (c->counter == 0u) {   /* +0x330: the vendor builds it up on the first event (E95), E89 saw 0x00850050 on silicon */
        blecore_wr(0x330u, 0x00000000u); blecore_wr(0x330u, 0x00000050u); blecore_wr(0x330u, 0x00050050u);
        blecore_wr(0x330u, 0x00850050u);
    }
    blecore_wr(0x330u, 0x80850050u);
    /* a PDU queued for this event (E97): CS1 +0x00 is 0x0603, not 0x0003 (E91) */
    bool ctrl_this_event = c->armed_next;
    if (ctrl_this_event) { c->armed_active = true; c->armed_next = false; }
    blecore_em_w16(EM_CS1 + 0x00u, ctrl_this_event ? 0x0603u : 0x0003u);
    blecore_em_w16(EM_CS1 + 0x00u, ctrl_this_event ? 0x0603u : 0x0003u);
    blecore_em_w16(EM_CS1 + 0x1au, c->counter == 0u ? 0x0787u : (c->counter & 1u) ? 0x0045u : 0x0046u);   /* E91 values, meaning unknown */
#ifdef CONN_RXWIN_PROBE
    if (c->counter != 0u && c->rxwin_probe != 0u) { blecore_em_w16(EM_CS1 + 0x1au, c->rxwin_probe); }   /* E105 probe */
#endif
    /* the entry (E92 order: ROM +2 +4 +6 +a +c, blob +e +8, +0 last) */
    c->slot = (c->slot + 1u) & 0x0fu;
    uint32_t off = BLECORE_EM_ET + c->slot * 16u;
    blecore_em_w16(off + 2u, (uint16_t)(c->T & 0xffffu));
    blecore_em_w16(off + 4u, (uint16_t)((c->T >> 16) & 0x07ffu));
    blecore_em_w16(off + 6u, c->fine);
    blecore_em_w16(off + 0xau, c->dur_us);
    blecore_em_w16(off + 0xcu, 0x0000u);
    blecore_em_w16(off + 0xeu, 0x0f00u);
    blecore_em_w16(off + 8u, (uint16_t)(EM_CS1 / 2u));
    /* E97: leaves +0 as 0x7002/0xf802 always. Setting the high byte to 0x8002
     * on ctrl_this_event (E92's "control PDU sent" marker) was tried and
     * stalled the very next event -- INTRAW never got the EVTEND bit and
     * every later event stuck at entry status 0x02 (never ran). Not
     * understood; the marker is left off rather than fought with. */
    blecore_em_w16(off, c->synced ? 0x7002u : 0xf802u);
    blecore_em_publish();
    blecore_wr(BLECORE_O_EVTPROG, c->slot | 0x80000000u);
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    return c->slot;
}

void blecore_conn_end(blecore_conn_t *c, bool got_rx, uint32_t rx_hs, uint16_t rx_fine)
{
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
    if (c->armed_active) { finalize_tx(c); }   /* the just-finished event sent the queued PDU (E93 step 5) */
    uint32_t interval_us = 1250u * c->interval;
    if (got_rx) {   /* only a timestamp inside this event's window can be an anchor */
        uint64_t d = (HALFUS(rx_hs, rx_fine) + HS_WRAP * 625u - c->entry) % (HS_WRAP * 625u);
        if (d > 2u * ((uint64_t)c->dur_us + 1000u)) { got_rx = false; }
    }
    if (got_rx) {
        /* re-anchor: the central's packet started 40 us before its RX timestamp; the next entry sits 48 us before the next one (E92) */
        uint64_t anchor = HALFUS(rx_hs, rx_fine) - 2u * US_PREAMBLE_AA;
        uint64_t nominal = anchor + 2u * (interval_us - US_ENTRY_BEFORE_ANCHOR);
        uint16_t dur = US_DUR_STEADY;
#ifdef CONN_FINE_GUARD
        /* E101b guard, DEFAULT OFF -- not a resting-state constant. Forced
         * fine 624 never starts (2/2, e101a1/e101a4) and natural fails sat at
         * 616, 63 and 3, but forced 600, 592, 560, 96, 64 and 32 all started,
         * so "a band of fine values" does not fit the data; and every probe run
         * that shifted the entry earlier by more than a few tens of us lost
         * reception from event 2 on even with dur widened by the shift, so
         * moving an entry earlier is not neutral either (the RX window is not
         * simply entry..entry+dur). Kept for the next experiment only. */
        /* Original note: an entry whose fine lands in
         * [608..624] never starts (entry status 0x0a then 0x02 forever) --
         * forced fails at exactly 624, 2/2, e101a1/e101a4; natural fails at
         * 616 (e97a) and 3/63 (e98d-a/e98d-c, low side, not reproduced by
         * force here and not covered by this guard, see docs/measured-
         * behaviour.md E101b); this session's forced sweep passed cleanly at
         * 32, 64, 96, 560, 592, 600 -- 608 = 616 - 8 counts margin. Move the
         * entry EARLIER to fine 0, just past the half-slot wrap (E92: dur
         * widens only the end), and record it for the post-loop report. */
        {
            uint16_t fine_nominal = (uint16_t)(624u - (uint16_t)(nominal % 625u));
            if (fine_nominal >= 608u) {
                uint16_t s = (uint16_t)(625u - fine_nominal);
                nominal -= s;
                dur = (uint16_t)(dur + s / 2u);
                if (c->fine_guard_hits < sizeof c->fine_guard_hist / sizeof c->fine_guard_hist[0]) {
                    c->fine_guard_hist[c->fine_guard_hits] = fine_nominal;
                }
                c->fine_guard_hits++;
            }
        }
#endif
#ifdef CONN_FINE_PROBE
        /* E101b probe (default off): does an entry whose fine time is near the
         * half-slot edge start, and how wide is the no-start band? Shift the
         * entry EARLIER by s half-microseconds (window end untouched -- dur
         * widens only the end, E92 -- so reception must be unaffected unless
         * the hardware objects to the fine value itself) so the resulting
         * fine lands on the requested target (0..624). Not a resting-state
         * constant, a probe only. */
        if (c->fine_probe_target >= 0) {
            uint16_t fine_nominal = (uint16_t)(624u - (uint16_t)(nominal % 625u));
            uint16_t target = (uint16_t)c->fine_probe_target;
            uint16_t s = (uint16_t)(((int32_t)target - (int32_t)fine_nominal + 625) % 625);   /* <= 625, one half-slot */
            nominal -= s;
            dur = (uint16_t)(dur + s / 2u);
        }
#endif
#ifdef CONN_RXWIN_PROBE
        if (c->shift_probe_halfus) { nominal -= c->shift_probe_halfus; dur = (uint16_t)(dur + c->shift_probe_halfus / 2u); }   /* E105 probe: earlier entry, same window end */
#endif
        set_entry_time(c, nominal);
        c->dur_us = dur;
        c->synced = true;
    } else {
        /* no anchor: keep the interval, widen by both clocks' drift over it (spec SCA; ours taken as 500 ppm) */
        set_entry_time(c, c->entry + 2u * interval_us);
        c->dur_us = (uint16_t)(c->dur_us + 2u * (sca_ppm(c->sca) + 500u) * interval_us / 1000000u);
    }
    c->counter++;
    arm(c);
}
