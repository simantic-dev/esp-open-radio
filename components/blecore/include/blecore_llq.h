/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Pure logic shared by conn.c and ctrl.c (no hardware): the LL control PDU queue and the supervision limit.
 * Header-only so tests/host/run.sh can exercise it. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define LLQ_DEPTH 4u
#define LLQ_MAX   27u

/* LL control PDUs waiting for a free TX descriptor, oldest first. Kept apart from the one ACL buffer
 * so a reply never overwrites host data. */
typedef struct { uint8_t pdu[LLQ_DEPTH][LLQ_MAX], len[LLQ_DEPTH], llid[LLQ_DEPTH], head, n; unsigned dropped; } blecore_llq_t;

static inline bool llq_push(blecore_llq_t *q, uint8_t llid, const uint8_t *p, uint8_t len)
{
    if (q->n == LLQ_DEPTH || len > LLQ_MAX) { q->dropped++; return false; }   /* a peer procedure times out; far more than one outstanding per procedure cannot happen */
    unsigned i = (q->head + q->n++) % LLQ_DEPTH;
    memcpy(q->pdu[i], p, len); q->len[i] = len; q->llid[i] = llid; return true;
}
static inline bool llq_pop(blecore_llq_t *q, uint8_t *llid, uint8_t *p, uint8_t *len)
{
    if (!q->n) { return false; }
    *llid = q->llid[q->head]; *len = q->len[q->head]; memcpy(p, q->pdu[q->head], *len);
    q->head = (uint8_t)((q->head + 1u) % LLQ_DEPTH); q->n--; return true;
}

/* Used only when CONNECT_IND carried no usable timeout/interval. The count the bench validated before
 * this change; it is not tied to an E-number. */
#define LL_SUPERVISION_FALLBACK_EVENTS 40u

/* Connection events without a valid packet from the peer after which the link is lost: connSupervisionTimeout
 * (10 ms units) over connInterval (1.25 ms units), Core spec Vol 6 Part B 4.5.2. */
static inline unsigned ll_supervision_events(uint16_t timeout, uint16_t interval)
{
    if (!timeout || !interval) { return LL_SUPERVISION_FALLBACK_EVENTS; }
    unsigned n = (unsigned)timeout * 8u / interval;
    return n ? n : 1u;
}

/* Missed events after an interval change: the silence so far stays the same time, now counted in events of the new interval. */
static inline unsigned ll_missed_rescale(unsigned missed, uint16_t before, uint16_t now) { return missed * before / now; }

/* Sleep clock accuracy field of the CONNECT_IND (Vol 6 Part B 2.3.3.1), worst case in ppm. */
static inline uint32_t ll_sca_ppm(uint8_t sca)
{
    static const uint16_t PPM[8] = { 500, 250, 150, 100, 75, 50, 30, 20 };
    return PPM[sca & 7u];
}

/* Channel selection algorithm #1 (Vol 6 Part B 4.5.8.2): the data channel of the next event; `unmapped` is the state, 0 before the first. */
static inline uint8_t ll_csa1(uint8_t *unmapped, uint8_t hop, const uint8_t chmap[5])
{
    uint8_t used[37], n = 0;
    *unmapped = (uint8_t)((*unmapped + hop) % 37u);
    for (uint8_t k = 0; k < 37u; k++) { if (chmap[k / 8u] >> (k % 8u) & 1u) { used[n++] = k; } }
    return !n || (chmap[*unmapped / 8u] >> (*unmapped % 8u) & 1u) ? *unmapped : used[*unmapped % n];
}

/* Event-counter instants (16 bit, wrapping; Vol 6 Part B 5.1.1): true if `instant` is the next event or later,
 * given the counter of the event now running. Anything 32768 or more behind counts as passed. */
static inline bool ll_instant_ahead(uint16_t counter, uint16_t instant) { return (uint16_t)(instant - (uint16_t)(counter + 1u)) < 32768u; }

/* LE features we claim (Vol 6 Part B 4.6), octet 0: bit 0 LE Encryption, 1 Connection Parameters Request, 2 Extended Reject Indication,
 * 3 Peripheral-initiated Features Exchange, 4 LE Ping, 5 LE Data Length Extension (up to 251 octets), 6 LL Privacy; octet 1 bit 6 (feature 14)
 * Channel Selection Algorithm #2 -- every connection uses it (E89), and ADV_IND/ADV_DIRECT_IND carry ChSel=1.
 * Not claimed: 7 Extended Scanner Filter Policies, 8/11 2M/Coded PHY, 9/10 stable modulation index, 12/13 extended/periodic advertising. */
/* Connection parameters of an LL_CONNECTION_PARAM_REQ/RSP body (interval min/max, latency, timeout), Vol 6 Part B 2.4.2.1 and Vol 4 Part E 7.8.18:
 * interval 6..3200 (1.25 ms), latency <= 499, timeout 10..3200 (10 ms) and larger than (1 + latency) x interval_max x 2 (ms). */
static inline bool ll_cpr_valid(uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to)
{
    return imin >= 6u && imax >= imin && imax <= 3200u && lat <= 499u && to >= 10u && to <= 3200u && (uint32_t)to * 10u > (1u + lat) * imax * 2u * 5u / 4u;
}

/* Values a link can run on, from a CONNECT_IND or LL_CONNECTION_UPDATE_IND (Vol 6 Part B 2.3.3.1). A timeout that is only short for the interval
 * and latency is let through: such a link still works. */
static inline bool ll_link_valid(uint8_t winsize, uint16_t winoffset, uint16_t interval, uint16_t lat, uint16_t to)
{
    return interval >= 6u && interval <= 3200u && lat <= 499u && to >= 10u && to <= 3200u && winsize >= 1u && winsize <= 8u && winsize < interval && winoffset <= interval;
}
/* A channel map needs two of the 37 data channels (4.5.8.1). */
static inline bool ll_chmap_valid(const uint8_t m[5])
{
    unsigned n = 0;
    for (unsigned k = 0; k < 37u; k++) { n += m[k / 8u] >> (k % 8u) & 1u; }
    return n >= 2u;
}

#ifdef BLECORE_GEN2         /* gen2.c: no Channel Selection Algorithm #2, 1M only */
#define BLECORE_LL_FEATURES 0x7fu, 0x00u, 0u, 0u, 0u, 0u, 0u, 0u
#define BLECORE_PHY_MASK    0x01u
#elif defined(BLECORE_PHY_2M)      /* octet 1 bit 0: LE 2M PHY. Off unless the core is shown to run it (E111) */
#define BLECORE_LL_FEATURES 0x7fu, 0x41u, 0u, 0u, 0u, 0u, 0u, 0u
#define BLECORE_PHY_MASK    0x03u    /* LL PHY bits: 1 = 1M, 2 = 2M, 4 = Coded */
#else
#define BLECORE_LL_FEATURES 0x7fu, 0x40u, 0u, 0u, 0u, 0u, 0u, 0u
#define BLECORE_PHY_MASK    0x01u
#endif

/* Data Length Extension, 1M PHY (Vol 6 Part B 4.5.10): the longest packet time for a payload of `octets` is (octets + 14) x 8 us (27 -> 328, 251 -> 2120). */
static inline uint16_t ll_len_time(uint16_t octets) { return (uint16_t)((octets + 14u) * 8u); }

/* The effective maxima after an LL_LENGTH_REQ/RSP body `p` (MaxRxOctets, MaxRxTime, MaxTxOctets, MaxTxTime, each 16 bits LE):
 * we send no more than the peer can receive, nor than we can send; the receive side likewise. Never below 27 / 328. */
static inline void ll_len_effective(const uint8_t p[8], uint16_t our_max, uint16_t *txo, uint16_t *txt, uint16_t *rxo, uint16_t *rxt)
{
    uint16_t prxo = (uint16_t)(p[0] | p[1] << 8), prxt = (uint16_t)(p[2] | p[3] << 8), ptxo = (uint16_t)(p[4] | p[5] << 8), ptxt = (uint16_t)(p[6] | p[7] << 8);
    uint16_t our_t = ll_len_time(our_max);
    *txo = prxo < our_max ? prxo : our_max;  *txt = prxt < our_t ? prxt : our_t;
    *rxo = ptxo < our_max ? ptxo : our_max;  *rxt = ptxt < our_t ? ptxt : our_t;
    if (*txo < 27u) { *txo = 27u; }  if (*rxo < 27u) { *rxo = 27u; }
    if (*txt < 328u) { *txt = 328u; }  if (*rxt < 328u) { *rxt = 328u; }
}

/* Extra event window for payloads longer than 27 octets: both directions' extra bytes at 8 us each (E110 fits this). */
static inline uint16_t ll_dle_dur_extra(uint16_t tx_octets, uint16_t rx_octets) { return (uint16_t)(8u * (tx_octets - 27u + rx_octets - 27u)); }

/* Response timeout of an LL procedure the Link Layer initiated: 40 s (Vol 6 Part B 5.2), in connection events. */
/* Vol 6 Part B 2.1.2: a central's access address. Not the advertising one or one bit off it, not four equal octets, at most six equal
 * bits in a row, at most 24 transitions, at least two in the top six bits; for LE Coded also at least three ones in the low octet and at
 * most eleven transitions in the low 16 bits. */
static inline bool ll_aa_valid(uint32_t aa)
{
    uint32_t x = aa ^ 0x8e89bed6u;
    if (!(x & (x - 1u))) { return false; }
    if ((aa & 0xffu) * 0x01010101u == aa) { return false; }
    unsigned run = 1, tr = 0, tr_top = 0, tr_low = 0;
    for (unsigned i = 1; i < 32; i++) {
        if (((aa >> i) & 1u) == ((aa >> (i - 1u)) & 1u)) { if (++run > 6u) { return false; } continue; }
        run = 1; tr++;
        if (i >= 27u) { tr_top++; }
        if (i < 16u) { tr_low++; }
    }
    unsigned ones = 0; for (unsigned i = 0; i < 8; i++) { ones += (aa >> i) & 1u; }
    return tr <= 24u && tr_top >= 2u && ones >= 3u && tr_low <= 11u;
}

static inline uint32_t ll_proc_timeout_events(uint16_t interval)
{
    uint32_t n = interval ? 40000000u / (1250u * interval) : 1u;
    return n ? n : 1u;
}

/* CCM nonce for a data PDU (Vol 6 Part E 2.1): 39-bit packetCounter, the direction bit (1 = central to peripheral) as bit 7
 * of the fifth octet, then IV = IVm || IVs. */
static inline void ll_ccm_nonce(uint8_t n[13], uint64_t counter, bool central_to_peripheral, const uint8_t iv[8])
{
    for (int i = 0; i < 5; i++) { n[i] = (uint8_t)(counter >> (8 * i)); }
    n[4] = (uint8_t)((n[4] & 0x7fu) | (central_to_peripheral ? 0x80u : 0u));
    memcpy(n + 5, iv, 8);
}
