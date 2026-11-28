/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Duplicate-PDU filter (Vol 6 Part B 4.5.9): new iff SN == NESN, empty PDUs count. The central sends `per_ev` PDUs per event
 * (MD set), SN alternating over every new PDU, data and empty alike; a retransmission repeats the previous PDU's SN. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "blecore_conn.h"

/* the rule this replaced: compare with the last delivered non-empty PDU's SN, when that was in this or the previous event */
static bool legacy_drop(bool *valid, uint8_t *last_sn, unsigned *last_ev, unsigned ev, uint8_t hdr, unsigned len)
{
    uint8_t sn = (hdr >> 3) & 1u;
    if (!len) { return false; }
    if (*valid && sn == *last_sn && ev - *last_ev <= 1u) { return true; }
    *last_sn = sn; *last_ev = ev; *valid = true; return false;
}

static void run(unsigned per_ev, unsigned events, unsigned repeat_every, unsigned *legacy_wrong)
{
    uint8_t nesn = 0, sn = 0; unsigned sent_new = 0, got_new = 0, wrong = 0, ev, i, n = 0;
    bool lv = false; uint8_t lsn = 0; unsigned lev = 0;
    for (ev = 0; ev < events; ev++) {
        for (i = 0; i < per_ev; i++, n++) {
            bool retx = repeat_every && n % repeat_every == repeat_every - 1u && sent_new;   /* the central did not see our ack: same SN again */
            uint8_t s = retx ? (uint8_t)(sn ^ 1u) : sn;                                      /* sn already advanced past the last new PDU */
            unsigned len = (n % 3u == 0u) ? 20u : 0u;                                        /* data PDUs between empties: odd and even runs of empties */
            uint8_t hdr = (uint8_t)(0x01u | (s << 3));
            bool is_new = blecore_rx_is_new(&nesn, hdr);
            assert(is_new == !retx);
            if (is_new) { got_new++; }
            if (!retx) { sent_new++; sn ^= 1u; }
            if (legacy_drop(&lv, &lsn, &lev, ev, hdr, len) == (len && !retx)) { wrong++; }
        }
    }
    assert(got_new == sent_new);   /* nothing legitimate dropped, every repeat dropped */
    *legacy_wrong += wrong;
}

int main(void)
{
    unsigned lw = 0;
    for (unsigned per_ev = 1; per_ev <= 6; per_ev++) {   /* odd and even PDU counts per event */
        run(per_ev, 40, 0, &lw);   /* no repeats */
        run(per_ev, 40, 5, &lw);   /* a repeat every fifth PDU */
    }
    assert(lw > 0);   /* the old rule gets some of these wrong; the new one none */
    uint8_t n = 0; assert(blecore_rx_is_new(&n, 0x01) && !blecore_rx_is_new(&n, 0x01) && blecore_rx_is_new(&n, 0x09));   /* first SN 0, repeat, then SN 1 */
    printf("test_rx ok (old rule wrong %u times)\n", lw);
    return 0;
}
