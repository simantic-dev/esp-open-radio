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
