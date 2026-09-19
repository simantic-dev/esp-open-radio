/* M4: the peripheral side of one connection, as code.
 *
 * Built from what the vendor controller was measured doing on silicon
 * (docs/measured-behaviour.md E90-E93: CONNECT_IND parse, CS1 setup and
 * per-event fields, exchange-table entry and anchor rule, TX ring) with the
 * ordering and the core-register program taken from the vendor blob's own
 * write stream under emulation (docs/blob-trace.md E95; emulated = hypothesis,
 * every number here is the silicon's where silicon has one).
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    /* LLData, as received */
    uint32_t aa, crcinit;
    uint8_t  winsize, sca, hop;
    uint16_t winoffset, interval, latency, timeout;   /* 1.25 ms / 10 ms units */
    uint8_t  chmap[5];
    /* the event program */
    uint64_t entry;         /* time of the next exchange-table entry, half-microseconds on the core's clock */
    uint32_t T;             /* the same as (half-slot, fine) */
    uint16_t fine;
    uint16_t dur_us;        /* entry +a */
    uint16_t counter;       /* CS1 +0x50 */
    bool     synced;        /* a central packet has been received since the CONNECT_IND */
    unsigned slot;          /* last exchange-table slot STARTed */
    /* M5/E97: LL control TX (blecore_conn_rx), the TX ring (E93) */
    uint8_t  txbuf_slot;     /* next free slot in the buffer pool, EM 0x1c00 stride 0x1b, wraps at 16 */
    uint8_t  next_desc;      /* which of the two TX descriptors gets filled next: 0 = A, 1 = B (E93: alternates) */
    uint8_t  armed_desc;     /* the descriptor a PDU was queued into, valid while armed_next or armed_active */
    bool     armed_next;     /* a PDU was queued for the event about to fire */
    bool     armed_active;   /* that PDU's event is running; finalize it (E93 step 5) at conn_end */
    bool     version_sent;   /* our LL_VERSION_IND has been queued once */
    bool     terminated;     /* LL_TERMINATE_IND was received */
    uint8_t  term_reason;
    /* E100: LL_CHANNEL_MAP_IND (opcode 0x01, no reply defined) received but not yet applied */
    uint8_t  pending_chmap[5];
    uint16_t chmap_instant;   /* connEventCount (== c->counter) at which to apply pending_chmap */
    bool     chmap_pending;
    /* E101b: fine-time probe, CONN_FINE_PROBE only -- -1 off, 0..624 = the
     * target fine value the re-anchored entry is shifted to hit */
    int16_t  fine_probe_target;
    /* E105 probes (CONN_RXWIN_PROBE only): shift every re-anchored entry EARLIER by this many half-microseconds
     * (dur widened by the same), and, when non-zero, the value written to CS1 +0x1a for events after the first
     * instead of the vendor's 0x0045/0x0046 -- to find what bounds the RX window (E101b: not entry..entry+dur). */
    uint16_t shift_probe_halfus;
    uint16_t rxwin_probe;
    /* E101b: the no-start-band guard (always on, see blecore_conn_end) --
     * how many times it fired, and the nominal fine value it moved away
     * from each of the first few times, for the post-loop report */
    unsigned fine_guard_hits;
    uint16_t fine_guard_hist[8];
} blecore_conn_t;

/* CONNECT_IND payload (34 bytes: InitA, AdvA, LLData) received at the RX
 * descriptor's timestamp (half-slot, fine). Parses it, programs CS1 and the TX
 * ring, arms the timer for the first event. False if the transmit window is
 * already too close to arm. `slot` is the exchange-table slot last used by
 * advertising (blecore_adv_fire's return). */
bool blecore_conn_start(blecore_conn_t *c, const uint8_t *pdu, uint32_t rx_hs, uint16_t rx_fine, unsigned slot);

/* The timer-fire handler: per-event CS1 fields, the entry for this event, START. */
unsigned blecore_conn_fire(blecore_conn_t *c);

/* The event-end handler. If a central packet arrived this event pass its RX
 * timestamp: the next entry is re-anchored on it; otherwise the window widens. */
void blecore_conn_end(blecore_conn_t *c, bool got_rx, uint32_t rx_hs, uint16_t rx_fine);

/* E97/E102: handle one RX descriptor's payload from a connection event. `hdr`
 * is the descriptor's data-PDU header byte (LLID bits 0-1, NESN 2, SN 3, MD
 * 4), `len` its payload length. LLID 1 (continuation) is ignored. LLID 2
 * (start of an L2CAP PDU): only CID 0x0004 (ATT) is decoded -- opcode
 * ATT_EXCHANGE_MTU_REQ (0x02) gets ATT_EXCHANGE_MTU_RSP (server MTU 23);
 * any other ATT request (even opcode 0x04..0x1a) gets ATT_ERROR_RSP,
 * Attribute Not Found; everything else on CID 0x0004, and any other CID, is
 * ignored. LLID 3 (LL control): LL_VERSION_IND and LL_FEATURE_REQ get queued
 * replies (blecore_conn_fire sends the queued PDU on the following event);
 * LL_CHANNEL_MAP_IND (0x01) stores the new map and instant for
 * blecore_conn_fire to apply, no reply (the spec defines none); anything
 * else gets LL_UNKNOWN_RSP. LL_TERMINATE_IND sets `terminated`/`term_reason`
 * and is not replied to. Returns `c->terminated`. */
bool blecore_conn_rx(blecore_conn_t *c, const uint8_t *pdu, uint8_t hdr, uint8_t len);
