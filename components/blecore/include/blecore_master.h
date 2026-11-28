/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Central role, stage 2 (E165): the master side of one connection, after the core has sent our CONNECT_IND
 * (blecore_scan_cfg_t.initiate, E124/E164). The structures are the vendor controller's as measured in E124/E164/E165, the data side
 * (TX descriptor ring, exchange-table entry, RX ring) is the one the peripheral uses (E92, E93, E85). Empty-PDU keep-alive events and
 * LL_TERMINATE_IND only: no HCI, no LL procedures, no encryption, one link. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint8_t  lldata[22];      /* the LLData that was sent (AA, CRCInit, WinSize, WinOffset, Interval, Latency, Timeout, ChM, Hop|SCA) */
    uint16_t win_off;         /* WinOffset actually on the air: the core writes it to CS0 +0x44 (E165), not the LLData field */
    uint32_t T;               /* anchor of the next event, half-slots; fine is 0x270 (a whole half-slot) as in every master entry (E124) */
    uint16_t interval;        /* units of 1.25 ms */
    uint16_t counter;         /* next event counter */
    unsigned slot;            /* last exchange-table slot used */
    uint8_t  txq;             /* a PDU is announced in the TX ring for the next event */
    uint8_t  pend[12], pend_len, tx_b, tx_n; bool ver_sent, term;   /* one LL reply or the TERMINATE_IND waiting for the next event; next descriptor (A/B); buffer slot */
    unsigned pdus_sent;
    /* results */
    unsigned events, rx_events, rx_pdus, miss_run, miss_max;
    bool     terminated_sent, lost;
    uint16_t first_hdr; uint8_t first_chan;
} blecore_master_t;

/* Call at the end of the initiating window in which the CONNECT_IND went out (CS0 +0x44 holds WinOffset). adv_rx_hs/adv_rx_fine/adv_len:
 * the descriptor of the ADV_IND the core answered (end of access address stamp; len = payload octets incl. AdvA). Writes the connected CS0
 * image and the TX ring, computes the first anchor inside the transmit window and arms the event timer. false if the window is already past. */
bool blecore_master_start(blecore_master_t *m, const uint8_t lldata[22], uint32_t adv_rx_hs, uint16_t adv_rx_fine, uint8_t adv_len);

/* Run `events` connection events (empty PDUs), then send LL_TERMINATE_IND(reason) in one more event if reason != 0xff.
 * Returns when done or when the supervision timeout passed without a reception (m->lost). */
void blecore_master_run(blecore_master_t *m, unsigned events, uint8_t reason);
