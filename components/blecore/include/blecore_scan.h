/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* M3: passive legacy scanning on the core, as code.
 *
 * Everything here was measured out of the vendor controller on silicon
 * (docs/measured-behaviour.md E81-E85): the scan control structure, the
 * per-window exchange-table entry, the RX descriptor ring and its buffer
 * recycling, and the interrupt handshakes. Built by this module, not replayed.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    uint8_t  addr[6];        /* own public address, as printed (big-endian) */
    uint32_t window_us;      /* scan window (10000 = the vendor's default 10 ms) */
    uint32_t interval_hs;    /* scan interval in half-slots; == window: back to back as the vendor schedules it */
    bool     active;         /* active scan: the core sends SCAN_REQ to a connectable/scannable advertiser (E122) */
    bool     initiate;       /* E124: the initiating image: the core sends CONNECT_IND to `peer` (central role, stage 1; no connection state yet) */
    uint8_t  peer[6];        /* initiate: the advertiser's address as printed (big-endian) */
    bool     peer_random;    /* initiate: its address type (RxAdd of the CONNECT_IND) */
    uint8_t  lldata[22];     /* initiate: the CONNECT_IND LLData: AA, CRCInit, WinSize, WinOffset, Interval, Latency, Timeout, ChM, Hop|SCA */
} blecore_scan_cfg_t;

typedef struct {
    uint8_t pdu_type;        /* low nibble of the PDU header byte */
    bool    txadd;           /* header bit 6: random advertiser address */
    uint8_t channel;         /* 37..39 */
    int8_t  rssi;            /* dBm, from the descriptor's raw byte */
    uint8_t addr[6];         /* AdvA as printed (big-endian) */
    uint8_t len;             /* AdvData length */
    uint8_t data[31];
} blecore_scan_report_t;

/* Build the exchange-memory image for one passive scanner and program the core's scan registers. */
esp_err_t blecore_scan_program(const blecore_scan_cfg_t *cfg);

/* Arm the event timer `delay_hs` half-slots from now. Returns the fire time. */
uint32_t blecore_scan_arm(uint32_t delay_hs);

/* Block until INTRAW bit 11 (the timer) or the timeout. */
bool blecore_scan_wait_fire(uint32_t timeout_us);

/* The vendor's timer-fire handler for a scan window: ack, rewrite the three
 * per-window control-structure fields, write the next slot's entry with start
 * time fire + 3 and the window length, START it. Returns the slot used. */
unsigned blecore_scan_fire(uint32_t fire_hs);

/* INTRAW bit 2: packets received. Ack, consume every descriptor the hardware
 * has released (calling `cb` per packet), free them. Returns the packet count. */
unsigned blecore_scan_rx(void (*cb)(const blecore_scan_report_t *, void *), void *arg);

/* INTRAW bit 5: window over. Ack, rewrite the control structure as the vendor's
 * end-of-frame handler does, refill freed descriptors, re-arm the timer.
 * Returns the new fire time. */
uint32_t blecore_scan_end(uint32_t prev_fire_hs);

/* Poll INTRAW: bit 2 and bit 5, without acking. */
uint32_t blecore_scan_pending(void);

/* How many blecore_scan_rx calls found all nine RX buffers full, i.e. the drain did not keep up. */
unsigned blecore_scan_overruns(void);

/* E165: end-of-access-address timestamp of the last descriptor blecore_scan_rx drained (half-slot, fine count-down). */
extern uint32_t blecore_scan_rx_hs; extern uint16_t blecore_scan_rx_fine, blecore_scan_rx_hdr;
/* The RX ring position blecore_scan_rx has reached (the next descriptor the core fills, the chain end): a connection started from initiating continues from it. */
void blecore_scan_ring(unsigned *desc, unsigned *empty);
