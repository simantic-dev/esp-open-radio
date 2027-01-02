/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* M4: the peripheral side of one connection. See blecore_conn.h. */
#include "blecore_mark.h"
#include <stdio.h>
#include <string.h>
#include "blecore.h"
#include "blecore_conn.h"
#ifdef BLECORE_GEN2
#include "gen2.h"
#else
#include "blecore_regs.h"
#endif
#include "hci_priv.h"

#define EM_CS1       (BLECORE_EM_CS + 0x5au)   /* 0x45a; the entry's CS pointer is 0x22d (E91, E92) */
#define EM_TXRING    0x3c00u                    /* TXQ_N 14-byte TX descriptors in a ring; the vendor's is two at 0x147e (E93), ours is deeper (E114) */
#define TXD(i)       (EM_TXRING + 14u * (uint32_t)(i))
#define EM_TXBUF        0x3000u   /* TX buffer pool. The vendor's is at 0x1c00 with stride 0x1b (E93); ours moved to unused EM (the RX buffers are 0x7800+, advertising data 0x2400) for 251-octet PDUs */
#define EM_TXBUF_STRIDE 0x100u  /* 251 payload + 4 MIC fit in 255 */
#define EM_TXBUF_SLOTS  12u        /* 12 x 0x100 ends at 0x3c00; generous; E93 saw 4 PDUs never reuse a slot in 30 s */

/* LL control opcodes we act on (E97, E100). */
#define LL_CONNECTION_UPDATE_IND 0x00u
#define LL_CHANNEL_MAP_IND 0x01u
#define LL_TERMINATE_IND 0x02u
#define LL_ENC_REQ       0x03u
#define LL_ENC_RSP       0x04u
#define LL_START_ENC_REQ 0x05u
#define LL_START_ENC_RSP 0x06u
#define LL_UNKNOWN_RSP   0x07u
#define LL_REJECT_IND    0x0du
#define LL_FEATURE_REQ   0x08u
#define LL_FEATURE_RSP   0x09u
#define LL_PAUSE_ENC_REQ 0x0au
#define LL_PAUSE_ENC_RSP 0x0bu
#define LL_VERSION_IND   0x0cu
#define LL_CONNECTION_PARAM_REQ 0x0fu
#define LL_CONNECTION_PARAM_RSP 0x10u
#define LL_PERIPHERAL_FEATURE_REQ 0x0eu
#define LL_REJECT_EXT_IND 0x11u
#define LL_PING_REQ      0x12u
#define LL_PING_RSP      0x13u
#define LL_LENGTH_REQ    0x14u
#define LL_LENGTH_RSP    0x15u
#define LL_PHY_REQ       0x16u
#define LL_PHY_RSP       0x17u
#define LL_PHY_UPDATE_IND 0x18u
#define ERR_PIN_OR_KEY_MISSING 0x06u
#define ERR_COLLISION    0x23u
#define ERR_INVALID_LL_PARAMS 0x1eu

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
#define US_PREAMBLE_AA       40u    /* the RX timestamp is taken at the end of the access address (E94c): 1M preamble 8 us + AA 32 us */
#define US_PREAMBLE_AA_2M    88u    /* 2M: the spec air time would be 24 us, but the RX timestamp of a 2M packet keeps a link in step for any value 64..112 and for none below 56 (E111, fitted: 88 is mid-range) */
#define CS1_RATE_RX_2M       0x0004u /* CS1 +0x04 bit 2: the only single-bit flip of CS1 words 0x00-0x16 under which the C3 kept receiving the S3 at 2M (E111) */
#define US_CONNECT_IND_TAIL  312u   /* header 2 + payload 34 + CRC 3 after the access address */
#define US_ENTRY_BEFORE_WINDOW 35u  /* E92: the first entry sits 35 us before the transmit window opens */
#define US_ENTRY_BEFORE_ANCHOR 48u  /* E92: entry 2 = entry 1 + interval + 110.5 us, the anchor 159 us after entry 1 */
#define US_DUR_STEADY        0x54fu /* E92 entry +a for events after the first, max RX 27 */
#define RXWIN_OPEN           0x0787u /* +0x1a until the first anchor: 625 x WinSize + 52 for the WinSize 3 of E91; in 2 us from the entry (E105) */
#define WIDEN_MAX_US         1850u  /* shortcut: keeps the steady +0x1a within RXWIN_OPEN, the largest value measured; raise it when a larger one is tried on a board */
#define OUR_SCA_PPM          50u    /* the crystal runs all the time: active clock accuracy, Vol 6 Part B 4.2.1 */
#define INT_CONN             0x200u /* INTCNTL bit 9: enabled by the vendor at connection start (E95) */

/* Data Length Extension: what we can take and send. 1M: time = (octets + 14) x 8 us. */
#define DLE_MAX_OCTETS 251u
static const uint8_t OUR_LENGTH[9] = { 0u /* opcode, set by the caller */, DLE_MAX_OCTETS, 0u, 0x48u, 0x08u, DLE_MAX_OCTETS, 0u, 0x48u, 0x08u };   /* 2120 us = 0x0848 */

#ifdef BLECORE_GEN2
#define queue_tx blecore_g2_queue
#else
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

/* Queue one PDU at the tail of the TX ring (E93: five steps per PDU, here for a ring of TXQ_N). It goes out on the next event;
 * blecore_conn_end finishes it (E93 step 5). `kind`: 0 LL control, 1 host data, 2 last fragment of a host buffer. */
static void queue_tx(blecore_conn_t *c, const uint8_t *payload, uint8_t len, uint8_t llid, uint8_t kind)
{
    uint8_t *em = blecore_em_ptr(0);
    uint32_t buf = EM_TXBUF + (uint32_t)c->txbuf_slot * EM_TXBUF_STRIDE;
    c->txbuf_slot = (uint8_t)((c->txbuf_slot + 1u) % EM_TXBUF_SLOTS);
    uint8_t idx = (uint8_t)((c->q_head + c->q_n) % TXQ_N);
    c->q_op[idx] = llid == 3u ? payload[0] : 0u;
    c->q_kind[idx] = kind;
    c->q_len[idx] = len;
#ifdef BLECORE_TRACE
    if (llid == 3u && c->op_tx[payload[0] & 31u] < 255u) { c->op_tx[payload[0] & 31u]++; }
    c->tq_nidx[idx] = (llid == 2u && len >= 9u && payload[4] == 0x1bu) ? (uint16_t)(payload[7] | payload[8] << 8) : 0xffffu;   /* L2CAP 4 + ATT opcode 0x1b + handle 2, then the value */
    c->tq_ctr[idx] = c->enc_tx && len ? (uint16_t)c->tx_ctr : 0xffffu;
#endif
#ifdef BLECORE_EVCAP
    c->ec_nidx[idx] = (llid == 2u && len >= 9u && payload[4] == 0x1bu) ? (uint16_t)(payload[7] | payload[8] << 8) : 0xffffu;
    c->ec_ctr[idx] = c->enc_tx && len ? (uint16_t)c->tx_ctr : 0xffffu;
#endif
    if (c->enc_tx && len) {   /* Vol 6 Part E 2: AES-CCM, 4-byte MIC; header NESN/SN/MD are masked out of the AAD, CP/RFU are 0 */
        uint8_t nonce[13]; ll_ccm_nonce(nonce, c->tx_ctr++, c->central, c->iv);
        hci_ccm_crypt(true, c->sk, nonce, llid, payload, len, em + buf, em + buf + len);
        len += 4u;
    } else {
        memcpy(em + buf, payload, len);                                /* E93 step 1 */
    }
    uint32_t desc = TXD(idx);
    blecore_em_w16(desc + 2u, (uint16_t)(((uint16_t)len << 8) | (BLECORE_MD_POLICY == 0 ? 0x10u : 0u) | llid));  /* E93 step 2: LLID (E102: LLID 2 for ATT); MD per BLECORE_MD_POLICY */
    blecore_em_w16(desc + 4u, (uint16_t)buf);                            /* E93 step 3 */
    /* E93 step 4 (+0 without bit 15 = not empty) is done by blecore_conn_fire, for the PDUs that go out in that event (E134) */
#if BLECORE_MD_POLICY == 1
    if (c->q_n) {   /* the PDU before this one now has another behind it */
        uint32_t prev = TXD((idx + TXQ_N - 1u) % TXQ_N);
        blecore_em_w16(prev + 2u, blecore_em_r16(prev + 2u) | 0x10u);
    }
#endif
    c->q_n++;
}

/* E93 step 5, done to a descriptor the hardware has sent: clear the MD bit. E98 measured (readback before this function runs) that
 * the hardware itself ORs 0x8000 into the descriptor's own +0 word right after sending it -- leave +0 alone. */
static void finalize_tx(uint8_t idx)
{
    uint32_t desc = TXD(idx);
    blecore_em_w16(desc + 2u, blecore_em_r16(desc + 2u) & ~0x10u);
}
#endif

#ifdef BLECORE_TRACE
struct blecore_pdurec blecore_pdulog[BLECORE_PDULOG_N]; unsigned blecore_pdulog_n;
#endif
void (*blecore_conn_acl_rx)(uint8_t llid, const uint8_t *pdu, uint8_t len);

bool blecore_conn_tx(blecore_conn_t *c, uint8_t llid, const uint8_t *payload, uint8_t len, bool last)
{
    if (len > HCI_ACL_MAX) { return false; }
    if (llid == 3u) {   /* control PDUs go alone: the procedures they start change how the PDUs after them are sent */
        if (c->q_n) { return false; }
    } else {            /* host data waits for control replies, and queues behind data only */
        if (c->central && c->enc_state != ENC_OFF && c->enc_state != ENC_ON) { return false; }   /* Vol 6 Part B 5.1.3.1: no data while encryption starts */
        if (c->q_n >= BLECORE_TXQ_MAX || c->llq.n || (c->q_n && c->q_kind[(c->q_head + c->q_n - 1u) % TXQ_N] == 0u)) { return false; }
    }
    queue_tx(c, payload, len, llid, llid == 3u ? 0u : last ? 2u : 1u);
    return true;
}

/* Replies wait in c->llq; blecore_conn_fire moves one into a TX descriptor per event. */
static void ll_reply(blecore_conn_t *c, const uint8_t *payload, uint8_t len, uint8_t llid) { llq_push(&c->llq, llid, payload, len); }

static const uint8_t PHY_NO_CHANGE[5] = { LL_PHY_UPDATE_IND, 0, 0, 0, 0 };   /* what we send as central (5.1.10) */

static void reject_ext(blecore_conn_t *c, uint8_t op, uint8_t err)
{
    const uint8_t r[3] = { LL_REJECT_EXT_IND, op, err };
    ll_reply(c, r, sizeof r, 3u);
}

static void proc_done(blecore_conn_t *c, uint8_t proc)
{
    c->proc_pending &= (uint8_t)~proc;
    if (!c->proc_pending) { c->proc_left = 0; }
}

void blecore_conn_proc_begin(blecore_conn_t *c, uint8_t proc)
{
    c->proc_pending |= proc;
    c->proc_left = ll_proc_timeout_events(c->interval);
}

void blecore_conn_request_features(blecore_conn_t *c)
{
    uint8_t F[9] = { LL_PERIPHERAL_FEATURE_REQ, BLECORE_LL_FEATURES };
    if (c->peer_feat_valid) { c->feat_result = 1u; return; }
    if (c->central) { F[0] = LL_FEATURE_REQ; }
    ll_reply(c, F, sizeof F, 3u);
    blecore_conn_proc_begin(c, PROC_FEATURES);
}

/* LL_CONNECTION_PARAM_REQ / _RSP body (Vol 6 Part B 2.4.2.17): interval min/max, latency, timeout, preferred periodicity 0,
 * reference event counter, six offsets all 0xffff (invalid: no preference) */
static void cpr_pdu(blecore_conn_t *c, uint8_t op, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to)
{
    uint8_t r[24] = { op };
    r[1] = (uint8_t)imin; r[2] = (uint8_t)(imin >> 8); r[3] = (uint8_t)imax; r[4] = (uint8_t)(imax >> 8);
    r[5] = (uint8_t)lat;  r[6] = (uint8_t)(lat >> 8);  r[7] = (uint8_t)to;   r[8] = (uint8_t)(to >> 8);
    r[10] = (uint8_t)c->counter; r[11] = (uint8_t)(c->counter >> 8);
    memset(r + 12, 0xff, 12);
    ll_reply(c, r, sizeof r, 3u);
}

/* 5.1.1, as central: tell the peripheral the new parameters and when they start; blecore_conn_end moves our own events then.
 * WinSize 1, WinOffset 0. The instant is at least 6 events the peripheral listens to away (5.5), plus 2 for our queue. */
static void update_ind(blecore_conn_t *c, uint16_t interval, uint16_t lat, uint16_t to)
{
    uint16_t at = (uint16_t)(c->counter + 6u * (c->latency + 1u) + 2u);
    c->upd_winsize = 1u; c->upd_winoffset = 0u; c->upd_interval = interval; c->upd_latency = lat; c->upd_timeout = to; c->upd_instant = at; c->upd_pending = true;
    const uint8_t r[12] = { LL_CONNECTION_UPDATE_IND, 1, 0, 0, (uint8_t)interval, (uint8_t)(interval >> 8), (uint8_t)lat, (uint8_t)(lat >> 8),
                            (uint8_t)to, (uint8_t)(to >> 8), (uint8_t)at, (uint8_t)(at >> 8) };
    ll_reply(c, r, sizeof r, 3u);
}

void blecore_conn_request_params(blecore_conn_t *c, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to)
{
    if (c->central) { update_ind(c, imax, lat, to); return; }
    cpr_pdu(c, LL_CONNECTION_PARAM_REQ, imin, imax, lat, to);
    blecore_conn_proc_begin(c, PROC_CPR);
}

void blecore_conn_params_reply(blecore_conn_t *c, bool accept, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to, uint8_t reason)
{
    c->cpr_ask = false;
    if (accept && c->central) { update_ind(c, imax, lat, to); }
    else if (accept) { cpr_pdu(c, LL_CONNECTION_PARAM_RSP, imin, imax, lat, to); } else { reject_ext(c, LL_CONNECTION_PARAM_REQ, reason); }
}

void blecore_conn_request_phy(blecore_conn_t *c, uint8_t tx, uint8_t rx)
{
    const uint8_t r[3] = { LL_PHY_REQ, tx, rx };
    ll_reply(c, r, sizeof r, 3u);
    blecore_conn_proc_begin(c, PROC_PHY);
}

void blecore_conn_request_length(blecore_conn_t *c, uint16_t octets)
{
    uint8_t r[9]; memcpy(r, OUR_LENGTH, sizeof r); r[0] = LL_LENGTH_REQ;
    r[1] = r[5] = (uint8_t)octets; r[2] = r[6] = (uint8_t)(octets >> 8);
    r[3] = r[7] = (uint8_t)ll_len_time(octets); r[4] = r[8] = (uint8_t)(ll_len_time(octets) >> 8);
    ll_reply(c, r, sizeof r, 3u);
    blecore_conn_proc_begin(c, PROC_LENGTH);
}

/* Vol 6 Part B 4.5.10: what we send is limited by the peer's receive maxima, what we receive by its transmit maxima. */
static void length_apply(blecore_conn_t *c, const uint8_t *p)
{
    uint16_t before[4] = { c->tx_octets, c->tx_time, c->rx_octets, c->rx_time };
    ll_len_effective(p, DLE_MAX_OCTETS, &c->tx_octets, &c->tx_time, &c->rx_octets, &c->rx_time);
    c->len_changed |= before[0] != c->tx_octets || before[1] != c->tx_time || before[2] != c->rx_octets || before[3] != c->rx_time;
}

void blecore_conn_ltk(blecore_conn_t *c, const uint8_t *ltk)
{
    static const uint8_t START[1] = { LL_START_ENC_REQ };
    if (c->enc_state != ENC_WAIT_LTK) { return; }
    if (!ltk) { reject_ext(c, LL_ENC_REQ, ERR_PIN_OR_KEY_MISSING); c->enc_state = ENC_OFF; return; }
    uint8_t k[16], p[16];
    for (int i = 0; i < 16; i++) { k[i] = ltk[15 - i]; p[i] = c->skd[15 - i]; }   /* both are little-endian numbers; AES wants them big-endian */
    hci_aes128_ecb(k, p, c->sk);                                                    /* SK = e(LTK, SKD), used as the CCM key as is */
    c->tx_ctr = c->rx_ctr = 0;
    ll_reply(c, START, sizeof START, 3u);
    c->enc_state = ENC_WAIT_START_RSP;
    blecore_conn_proc_begin(c, PROC_ENC);
}

void blecore_conn_start_enc(blecore_conn_t *c, const uint8_t rand[8], uint16_t ediv, const uint8_t ltk[16])
{
    uint8_t req[23] = { LL_ENC_REQ };
    if (c->enc_state != ENC_OFF || c->enc_rx || c->enc_tx) { return; }
    memcpy(c->sk, ltk, 16);                                    /* held here until LL_ENC_RSP brings SKDs */
    hci_random(c->skd, 8); hci_random(c->iv, 4);               /* SKDm, IVm */
    memcpy(req + 1, rand, 8); req[9] = (uint8_t)ediv; req[10] = (uint8_t)(ediv >> 8);
    memcpy(req + 11, c->skd, 8); memcpy(req + 19, c->iv, 4);
    ll_reply(c, req, sizeof req, 3u);
    c->enc_state = ENC_WAIT_ENC_RSP;
    blecore_conn_proc_begin(c, PROC_ENC);
}

static void enc_refused(blecore_conn_t *c, uint8_t err)
{
    if (!c->central || (c->enc_state != ENC_WAIT_ENC_RSP && c->enc_state != ENC_WAIT_START_REQ)) { return; }
    c->enc_state = ENC_OFF; c->enc_err = err ? err : 0x01u; c->enc_event = 1u; proc_done(c, PROC_ENC);
}

bool blecore_conn_rx(blecore_conn_t *c, const uint8_t *pdu, uint8_t hdr, uint8_t len)
{
    uint8_t llid = hdr & 0x03u, plain[HCI_ACL_MAX];
    if (c->enc_rx && !(c->pausing && len == 1u && pdu[0] == LL_PAUSE_ENC_RSP)) {   /* the central's PAUSE_ENC_RSP comes unencrypted; an encrypted PDU is at least 5 bytes */
        uint8_t nonce[13]; ll_ccm_nonce(nonce, c->rx_ctr, !c->central, c->iv);
        if (len < 5u || !hci_ccm_crypt(false, c->sk, nonce, hdr & 0xe3u, pdu, (size_t)len - 4u, plain, (uint8_t *)pdu + len - 4)) {
#ifdef BLECORE_TRACE
            c->mic_hdr = hdr; c->mic_len = len; c->mic_ctr = c->rx_ctr; memcpy(c->mic_tail, pdu + (len > 8u ? len - 8u : 0u), len > 8u ? 8u : len);
#endif
#ifdef BLECORE_EVCAP
            blecore_evcap_micfail();
#endif
            c->terminated = true; c->term_reason = 0x3du;   /* MIC Failure */
            return true;
        }
        c->rx_ctr++; pdu = plain; len -= 4u;
        if (len == 0u) { return c->terminated; }
    }
    if (blecore_conn_acl_rx && (llid == 1u || llid == 2u)) {   /* M6: a host owns L2CAP/ATT; no stub */
        blecore_conn_acl_rx(llid, pdu, len);
        return c->terminated;
    }
    if (llid == 2u) {   /* E102: start of an L2CAP PDU -- only ATT (CID 0x0004) is handled, others ignored */
        if (len >= 5u && (uint16_t)(pdu[2] | (uint16_t)pdu[3] << 8) == ATT_CID) {
            uint8_t opcode = pdu[4];
            if (opcode == ATT_EXCHANGE_MTU_REQ) {
                static const uint8_t rsp[] = { 0x03u, 0x00u, 0x04u, 0x00u, ATT_EXCHANGE_MTU_RSP, 0x17u, 0x00u };   /* server MTU 23 */
                ll_reply(c, rsp, sizeof rsp, 2u);
            } else if (opcode >= 0x04u && opcode <= 0x1au && (opcode & 1u) == 0u) {   /* even opcode = ATT request, 0x1e excluded (confirmation) */
                uint16_t handle = (len >= 7u) ? (uint16_t)(pdu[5] | (uint16_t)pdu[6] << 8) : 0u;
                uint8_t err[] = { 0x05u, 0x00u, 0x04u, 0x00u, ATT_ERROR_RSP, opcode,
                                   (uint8_t)handle, (uint8_t)(handle >> 8), ATT_ECODE_ATTR_NOT_FOUND };
                ll_reply(c, err, sizeof err, 2u);
            }
        }
        return c->terminated;
    }
    if (llid != 3u || len == 0u) { return c->terminated; }   /* LLID 1 continuation ignored; LLID 3 = LL control */
#ifdef BLECORE_TRACE
    if (c->op_rx[pdu[0] & 31u] < 255u) { c->op_rx[pdu[0] & 31u]++; }
    if (pdu[0] == 1u) { c->r01_hdr = hdr; c->r01_len = len; c->r01_at = c->counter; memcpy(c->r01_pdu, pdu, len > 12u ? 12u : len); }
#endif
    static const uint32_t FROM_CENTRAL = 1u << LL_CONNECTION_UPDATE_IND | 1u << LL_CHANNEL_MAP_IND | 1u << LL_ENC_REQ | 1u << LL_PAUSE_ENC_REQ | 1u << LL_PHY_UPDATE_IND;
    if (c->central && pdu[0] < 32u && (FROM_CENTRAL >> pdu[0] & 1u)) {   /* #185: only we may send these */
        const uint8_t rsp[2] = { LL_UNKNOWN_RSP, pdu[0] };
        ll_reply(c, rsp, sizeof rsp, 3u);
        return c->terminated;
    }
    switch (pdu[0]) {
    case LL_TERMINATE_IND:
        c->terminated = true;
        c->term_reason = (len >= 2u) ? pdu[1] : 0u;
        break;
    case LL_CONNECTION_UPDATE_IND:   /* Core spec Vol 6 Part B 5.1.1: WinSize, WinOffset, Interval, Latency, Timeout, Instant; no reply */
        if (len == 12u && !c->upd_pending) {
            c->upd_winsize = pdu[1];
            c->upd_winoffset = (uint16_t)(pdu[2] | pdu[3] << 8); c->upd_interval = (uint16_t)(pdu[4] | pdu[5] << 8);
            c->upd_latency = (uint16_t)(pdu[6] | pdu[7] << 8);   c->upd_timeout = (uint16_t)(pdu[8] | pdu[9] << 8);
            c->upd_instant = (uint16_t)(pdu[10] | pdu[11] << 8);
            if (!ll_instant_ahead(c->counter, c->upd_instant) || !ll_link_valid(c->upd_winsize, c->upd_winoffset, c->upd_interval, c->upd_latency, c->upd_timeout)) { c->instant_passed = true; }   /* the central moves whatever we do: end the link rather than run on it */
            else { c->upd_pending = true; }
        }
        break;
    case LL_CHANNEL_MAP_IND:   /* E100: no reply defined; apply at the instant, in blecore_conn_fire */
        if (len == 8u && !ll_chmap_valid(pdu + 1)) { c->instant_passed = true; }
        else if (len == 8u) {
            memcpy(c->pending_chmap, pdu + 1, 5);
            c->chmap_instant = (uint16_t)(pdu[6] | (uint16_t)pdu[7] << 8);
            c->chmap_pending = true; c->chmap_rx_at = c->counter;
        }
        break;
#ifndef CONN_NO_REPLY   /* E98 step 1: decode only, never queue_tx -- isolates the TX/finalize_tx path from drain_rx */
    case LL_VERSION_IND:
        if (len == 6u) { c->peer_ver = pdu[1]; c->peer_comp = (uint16_t)(pdu[2] | pdu[3] << 8); c->peer_sub = (uint16_t)(pdu[4] | pdu[5] << 8); c->peer_ver_valid = true; proc_done(c, PROC_VERSION); }
        if (!c->version_sent) { ll_reply(c, OUR_VERSION_IND, sizeof OUR_VERSION_IND, 3u); c->version_sent = true; }
        break;
    case LL_PERIPHERAL_FEATURE_REQ:   /* as central (E166: the S3 needs this answer before its host reports the connection) */
    case LL_FEATURE_REQ: {   /* 5.1.4: answer with our set; the request carries the peer's */
        uint8_t rsp[9] = { LL_FEATURE_RSP, BLECORE_LL_FEATURES };
        if (len == 9u) { memcpy(c->peer_feat, pdu + 1, 8); c->peer_feat_valid = true; }
        ll_reply(c, rsp, sizeof rsp, 3u);
        break;
    }
    case LL_FEATURE_RSP:     /* the answer to our LL_PERIPHERAL_FEATURE_REQ */
        if (len == 9u) { memcpy(c->peer_feat, pdu + 1, 8); c->peer_feat_valid = true; c->feat_result = 1u; proc_done(c, PROC_FEATURES); }
        break;
    case LL_CONNECTION_PARAM_REQ:   /* 5.1.7: the peer proposes; the host (or we, if it is not listening) answers: as peripheral with LL_CONNECTION_PARAM_RSP, as central with LL_CONNECTION_UPDATE_IND */
        if (len == 24u) {
            uint16_t v[4]; for (int i = 0; i < 4; i++) { v[i] = (uint16_t)(pdu[1 + 2 * i] | pdu[2 + 2 * i] << 8); }
            if ((c->proc_pending & PROC_CPR) || c->cpr_ask || c->upd_pending) { reject_ext(c, LL_CONNECTION_PARAM_REQ, ERR_COLLISION); }
            else if (!ll_cpr_valid(v[0], v[1], v[2], v[3])) { reject_ext(c, LL_CONNECTION_PARAM_REQ, ERR_INVALID_LL_PARAMS); }
            else { memcpy(c->cpr_in, v, sizeof v); c->cpr_ask = true; }
        }
        break;
    case LL_CONNECTION_PARAM_RSP:   /* only a central sends it, to a request we never make: ignore */
        break;
    case LL_UNKNOWN_RSP:
        if (len == 2u && (pdu[1] == LL_PERIPHERAL_FEATURE_REQ || pdu[1] == LL_FEATURE_REQ)) { c->feat_result = 2u; proc_done(c, PROC_FEATURES); }
        if (len == 2u && pdu[1] == LL_CONNECTION_PARAM_REQ) { c->cpr_fail = 0x1au; proc_done(c, PROC_CPR); }   /* Unsupported Remote Feature */
        if (len == 2u && pdu[1] == LL_ENC_REQ) { enc_refused(c, 0x1au); }
        break;
    case LL_REJECT_IND:      /* 5.1.3.1: the peripheral has no LTK */
        if (len == 2u) { enc_refused(c, pdu[1]); }
        break;
    case LL_REJECT_EXT_IND:
        if (len == 3u && (pdu[1] == LL_PERIPHERAL_FEATURE_REQ || pdu[1] == LL_FEATURE_REQ)) { c->feat_result = 3u; c->feat_err = pdu[2]; proc_done(c, PROC_FEATURES); }
        if (len == 3u && pdu[1] == LL_CONNECTION_PARAM_REQ) { c->cpr_fail = pdu[2] ? pdu[2] : 0x01u; proc_done(c, PROC_CPR); }
        if (len == 3u && pdu[1] == LL_ENC_REQ) { enc_refused(c, pdu[2]); }
        break;
    case LL_PING_REQ: {      /* 5.1.9: the peer checks we are alive; any valid PDU also proves it, but the answer is mandatory */
        static const uint8_t R[1] = { LL_PING_RSP };
        ll_reply(c, R, sizeof R, 3u);
        break;
    }
    case LL_LENGTH_REQ:      /* 5.1.9: Data Length Extension: answer with our maxima (251 octets), then both sides use the smaller */
        if (len == 9u) {
            uint8_t r[9]; memcpy(r, OUR_LENGTH, sizeof r); r[0] = LL_LENGTH_RSP;
            ll_reply(c, r, sizeof r, 3u); length_apply(c, pdu + 1);
        }
        break;
    case LL_LENGTH_RSP:
        if (len == 9u) { length_apply(c, pdu + 1); proc_done(c, PROC_LENGTH); }
        break;
    case LL_PHY_REQ: {       /* 5.1.10: offer every PHY we run, both ways; the central then chooses in LL_PHY_UPDATE_IND */
        static const uint8_t R[3] = { LL_PHY_RSP, BLECORE_PHY_MASK, BLECORE_PHY_MASK };
        if (len == 3u) { if (c->central) { ll_reply(c, PHY_NO_CHANGE, sizeof PHY_NO_CHANGE, 3u); } else { ll_reply(c, R, sizeof R, 3u); } }
        break;
    }
    case LL_PHY_RSP:         /* the answer to our LL_PHY_REQ: the central decides next */
        if (c->central && len == 3u && (c->proc_pending & PROC_PHY)) { ll_reply(c, PHY_NO_CHANGE, sizeof PHY_NO_CHANGE, 3u); proc_done(c, PROC_PHY); c->phy_event = 1u; }
        break;
    case LL_PHY_UPDATE_IND:  /* C_TO_P (our receive), P_TO_C (our transmit), instant; 0 = keep */
        if (len == 5u) {
            uint8_t ctop = pdu[1], ptoc = pdu[2];
            uint16_t instant = (uint16_t)(pdu[3] | pdu[4] << 8);
            proc_done(c, PROC_PHY);
            if (!ctop && !ptoc) { c->phy_event = c->phy_event ? c->phy_event : 1u; break; }   /* no change */
            if ((ctop & ~BLECORE_PHY_MASK) || (ptoc & ~BLECORE_PHY_MASK) || (ctop & (ctop - 1u)) || (ptoc & (ptoc - 1u))) { c->instant_passed = true; break; }   /* not a PHY we offered */
            if (!ll_instant_ahead(c->counter, instant)) { c->instant_passed = true; break; }
            c->phy_upd_rx = ctop; c->phy_upd_tx = ptoc; c->phy_instant = instant; c->phy_pending = true;
        }
        break;
    case LL_ENC_REQ:         /* 5.1.3.1 */
        if (len != 23u) { break; }
        if (c->enc_state != ENC_OFF || c->enc_rx || c->enc_tx) { reject_ext(c, LL_ENC_REQ, ERR_COLLISION); break; }
        {
            uint8_t rsp[13] = { LL_ENC_RSP };
            memcpy(c->enc_rand, pdu + 1, 8); c->enc_ediv = (uint16_t)(pdu[9] | pdu[10] << 8);
            memcpy(c->skd, pdu + 11, 8); memcpy(c->iv, pdu + 19, 4);   /* SKDm, IVm */
            hci_random(c->skd + 8, 8); hci_random(c->iv + 4, 4);       /* SKDs, IVs */
            memcpy(rsp + 1, c->skd + 8, 8); memcpy(rsp + 9, c->iv + 4, 4);
            ll_reply(c, rsp, sizeof rsp, 3u);
            c->enc_state = ENC_WAIT_LTK; c->ltk_req = true;
        }
        break;
    case LL_ENC_RSP:         /* 5.1.3.1, as central: SKDs and IVs; SK as blecore_conn_ltk; the peripheral then sends LL_START_ENC_REQ */
        if (len == 13u && c->central && c->enc_state == ENC_WAIT_ENC_RSP) {
            uint8_t k[16], p[16];
            memcpy(c->skd + 8, pdu + 1, 8); memcpy(c->iv + 4, pdu + 9, 4);
            for (int i = 0; i < 16; i++) { k[i] = c->sk[15 - i]; p[i] = c->skd[15 - i]; }
            hci_aes128_ecb(k, p, c->sk);
            c->tx_ctr = c->rx_ctr = 0; c->enc_state = ENC_WAIT_START_REQ;
        }
        break;
    case LL_START_ENC_REQ:   /* 5.1.3.1, as central: arrives plain; both directions encrypted from here, answered encrypted */
        if (c->central && c->enc_state == ENC_WAIT_START_REQ) {
            static const uint8_t R[1] = { LL_START_ENC_RSP };
            c->enc_rx = c->enc_tx = true; c->enc_state = ENC_WAIT_START_RSP;
            ll_reply(c, R, sizeof R, 3u);
        }
        break;
    case LL_START_ENC_RSP:   /* encrypted, from the central: answer encrypted and report */
        if (c->central && c->enc_state == ENC_WAIT_START_RSP) { c->enc_state = ENC_ON; c->enc_err = 0; c->enc_event = 1u; proc_done(c, PROC_ENC); break; }   /* as central: the peripheral's answer ends it */
        if (c->enc_state == ENC_WAIT_START_RSP) {
            static const uint8_t R[1] = { LL_START_ENC_RSP };
            c->enc_tx = true; c->enc_state = ENC_ON; proc_done(c, PROC_ENC);
            ll_reply(c, R, sizeof R, 3u);
            c->enc_event = c->pausing ? 2u : 1u; c->pausing = false;
        }
        break;
    case LL_PAUSE_ENC_REQ:   /* 5.1.3.2: answer encrypted; encryption ends when that answer is out and the central's plain PAUSE_ENC_RSP is in */
        if (c->enc_state == ENC_ON) {
            static const uint8_t R[1] = { LL_PAUSE_ENC_RSP };
            c->pausing = true; ll_reply(c, R, sizeof R, 3u);
        }
        break;
    case LL_PAUSE_ENC_RSP:
        if (c->pausing) { c->enc_rx = false; }
        break;
    default: {
        uint8_t rsp[2] = { LL_UNKNOWN_RSP, pdu[0] };   /* LL_CONNECTION_PARAM_REQ, LL_MIN_USED_CHANNELS_IND ... : features we do not claim */
        ll_reply(c, rsp, sizeof rsp, 3u);
        break;
    }
#else
    default:
        break;
#endif
    }
    return c->terminated;
}

#if defined(BLECORE_KEEP_PARITY) && !defined(BLECORE_GEN2)
static uint16_t s_p18 = 0xffffu;
#endif
#ifdef BLECORE_EVCAP
static struct blecore_evrec s_evc[BLECORE_EVCAP_N]; static unsigned s_evc_n;   /* s_evc_n records committed; s_evc[s_evc_n % N] is the event in flight */
/* E146: receptions with RX status bit 3 set, per link: how many were seen, how many dropped (BLECORE_DROP_BADRX), and the first 8 */
static struct { uint32_t hs; uint16_t cev, own, hdr, rxc, txc; uint8_t enc, drop; } s_bx[8]; static unsigned s_bx_seen, s_bx_drop;
void blecore_evcap_reset(void) { s_evc_n = 0; s_bx_seen = s_bx_drop = 0; }
void blecore_evcap_badrx(blecore_conn_t *c, uint16_t own, uint16_t hdr, uint32_t hs, uint8_t dropped)
{
    if (s_bx_seen < 8u) { __typeof__(s_bx[0]) *B = &s_bx[s_bx_seen]; B->hs = hs; B->cev = c->counter; B->own = own; B->hdr = hdr; B->rxc = (uint16_t)c->rx_ctr; B->txc = (uint16_t)c->tx_ctr; B->enc = c->enc_rx; B->drop = dropped; }
    s_bx_seen++; s_bx_drop += dropped;
}
void blecore_evcap_rx(blecore_conn_t *c, uint16_t own, uint8_t hdr, uint8_t len, uint32_t hs, uint16_t fine, uint8_t fl)
{
    struct blecore_evrec *R = &s_evc[s_evc_n % BLECORE_EVCAP_N];
    if (R->nrx < 4u) { uint64_t d = (HALFUS(hs, fine) + HS_WRAP * 625u - c->entry) % (HS_WRAP * 625u); R->r[R->nrx].own = own; R->r[R->nrx].hdr = hdr; R->r[R->nrx].len = len; R->r[R->nrx].t = (uint16_t)(d / 2u); R->r[R->nrx].fl = fl; }
    R->nrx++;
}
/* E145: tail ring of the last 64 RX descriptors, kept for idle events as well (the per-event ring above holds only events with a queued PDU) */
static struct { uint32_t hs; uint16_t cev, own, hdr, ptr, rxc, txc; uint8_t fl, b[8]; } s_rxt[64]; static unsigned s_rxt_n;
void blecore_evcap_rxt(blecore_conn_t *c, uint16_t own, uint16_t hdr, uint16_t ptr, const uint8_t *em, uint32_t hs, uint8_t mirror_new)
{
    __typeof__(s_rxt[0]) *R = &s_rxt[s_rxt_n++ % 64u]; unsigned len = hdr >> 8;
    R->hs = hs; R->cev = c->counter; R->own = own; R->hdr = hdr; R->ptr = ptr; R->rxc = (uint16_t)c->rx_ctr; R->txc = (uint16_t)c->tx_ctr;
    R->fl = (uint8_t)((c->enc_rx ? 1u : 0u) | (c->enc_tx ? 2u : 0u) | (mirror_new ? 4u : 0u));
    for (unsigned k = 0; k < 8u; k++) { R->b[k] = k < len ? em[ptr + (len > 8u ? len - 8u : 0u) + k] : 0u; }   /* last 8 octets: the MIC is the last 4 */
}
/* E147: per-event register snapshot at event end (plain loads of registers the Dialog map lists as read-only, taken before this function's first write), kept for idle events too */
#define RS_N 512u
static struct { uint16_t cev, cs18, cs1c, cs00; uint32_t r[10]; } s_rs[RS_N]; static unsigned s_rs_n;
static const uint16_t s_rs_off[10] = { 0x010, 0x014, 0x020, 0x02c, 0x054, 0x060, 0x0d8, 0x0dc, 0x2cc, 0x2d8 };   /* INTSTAT INTRAWSTAT FINETIMECNT CURRENTRXDESCPTR DIAGSTAT ERRORTYPESTAT TXMICVAL RXMICVAL SEQSTATE EVTHANDSHAKE */
void blecore_evcap_snap(blecore_conn_t *c)
{
    __typeof__(s_rs[0]) *R = &s_rs[s_rs_n++ % RS_N];
    for (unsigned k = 0; k < 10u; k++) { R->r[k] = blecore_rd(s_rs_off[k]); }
    R->cev = c->counter; R->cs18 = blecore_em_r16(c->cs + 0x18u); R->cs1c = blecore_em_r16(c->cs + 0x1cu); R->cs00 = blecore_em_r16(c->cs);
}
void blecore_evcap_micfail(void) { if (s_rxt_n) { s_rxt[(s_rxt_n - 1u) % 64u].fl |= 0x80u; } }
void blecore_evcap_dump(void)
{
    printf("bad_rx seen=%u dropped=%u\n", s_bx_seen, s_bx_drop);
    { unsigned n = s_rs_n, from = n > RS_N ? n - RS_N : 0u; printf("RS begin n=%u\n", n);
      for (unsigned i = from; i < n; i++) { __typeof__(s_rs[0]) *R = &s_rs[i % RS_N];
          printf("RS %u cev=%u cs18=%04x cs1c=%04x cs00=%04x", i, R->cev, R->cs18, R->cs1c, R->cs00); for (unsigned k = 0; k < 10u; k++) { printf(" %08x", (unsigned)R->r[k]); } printf("\n"); }
      printf("RS end\n"); s_rs_n = 0; }
    for (unsigned i = 0; i < s_bx_seen && i < 8u; i++) { printf("BX %u cev=%u own=%04x hdr=%04x rxc=%u txc=%u enc=%u drop=%u hs=%u\n", i, s_bx[i].cev, s_bx[i].own, s_bx[i].hdr, s_bx[i].rxc, s_bx[i].txc, s_bx[i].enc, s_bx[i].drop, (unsigned)s_bx[i].hs); }
    { unsigned n = s_rxt_n, from = n > 64u ? n - 64u : 0u; printf("RXT begin n=%u\n", n);
      for (unsigned i = from; i < n; i++) { __typeof__(s_rxt[0]) *R = &s_rxt[i % 64u];
          printf("RT %u cev=%u own=%04x hdr=%04x ptr=%04x rxc=%u txc=%u fl=%02x hs=%u b=%02x%02x%02x%02x%02x%02x%02x%02x\n", i, R->cev, R->own, R->hdr, R->ptr, R->rxc, R->txc, R->fl, (unsigned)R->hs, R->b[0], R->b[1], R->b[2], R->b[3], R->b[4], R->b[5], R->b[6], R->b[7]); }
      printf("RXT end\n"); s_rxt_n = 0; }
    unsigned n = s_evc_n, from = n > BLECORE_EVCAP_N ? n - BLECORE_EVCAP_N : 0u;
    printf("EVCAP begin n=%u size=%u\n", n, (unsigned)sizeof(struct blecore_evrec));
    for (unsigned i = from; i < n; i++) {
        const uint8_t *b = (const uint8_t *)&s_evc[i % BLECORE_EVCAP_N]; char h[2 * sizeof(struct blecore_evrec) + 1];
        for (unsigned k = 0; k < sizeof(struct blecore_evrec); k++) { sprintf(h + 2u * k, "%02x", b[k]); }
        printf("EC %u %s\n", i, h);
    }
    printf("EVCAP end\n");
    s_evc_n = 0;
}
#endif

bool blecore_conn_parse(blecore_conn_t *c, const uint8_t ll[22])
{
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
    if (!ll_link_valid(c->winsize, c->winoffset, c->interval, c->latency, c->timeout) || !ll_chmap_valid(c->chmap) || c->hop < 5u) { printf("cs-fail params int=%u win=%u hop=%u\n", c->interval, c->winoffset, c->hop); return false; }
    return true;
}

#ifdef BLECORE_GEN2   /* gen2.c has the event code */
void blecore_conn_proc_done(blecore_conn_t *c, uint8_t proc) { proc_done(c, proc); }
#else
bool blecore_conn_start(blecore_conn_t *c, const uint8_t *p, uint8_t hdr_lo, uint32_t rx_hs, uint16_t rx_fine, unsigned slot)
{
    memset(c, 0, sizeof *c);
#ifdef BLECORE_EVCAP
    blecore_evcap_reset();
#endif
    c->slot = slot; c->cs = EM_CS1;
    c->csa1 = !(hdr_lo & 0x20u);   /* ChSel=0: Vol 6 Part B 4.5 says channel selection algorithm #1, whatever we advertised */
    c->tx_octets = c->rx_octets = 27u; c->tx_time = c->rx_time = 328u; c->phy_tx = c->phy_rx = 1u;
    if (!blecore_conn_parse(c, p + 12)) { return false; }   /* after InitA and AdvA */

    /* CS1, in the vendor's order (E91; values E91/E92b, +0x1e/+0x20 fitted to two connections: 2 x interval - 4) */
    uint16_t twoint = (uint16_t)(2u * c->interval - 4u);
    blecore_em_w16(c->cs + 0x00u, 0x0003u);
    blecore_em_w16(c->cs + 0x04u, 0x1100u);
    blecore_em_w16(c->cs + 0x02u, 0x0801u);
    blecore_em_w16(c->cs + 0x0cu, (uint16_t)c->aa);
    blecore_em_w16(c->cs + 0x0eu, (uint16_t)(c->aa >> 16));
    blecore_em_w16(c->cs + 0x10u, (uint16_t)c->crcinit);
    blecore_em_w16(c->cs + 0x12u, (uint16_t)(c->crcinit >> 16));
    /* E92b/E95 value 0xce00; E91 had 0xc500. Bit 14 set = algorithm #2 (hop ignored); clear with Hop in bits 12:8 = algorithm #1 (#155, silicon C3: 5 of 5 links answered, 0 off the sequence). */
    blecore_em_w16(c->cs + 0x16u, c->csa1 ? (uint16_t)(0x8000u | c->hop << 8) : 0xce00u);
    blecore_em_w16(c->cs + 0x18u, 0x0000u);
    blecore_em_w16(c->cs + 0x18u, 0x000bu);
#ifdef BLECORE_KEEP_PARITY
    s_p18 = 0xffffu;
#endif
    blecore_em_w16(c->cs + 0x20u, twoint);
    blecore_em_w16(c->cs + 0x1eu, twoint);
    blecore_em_w16(c->cs + 0x28u, 0x00fbu);        /* 251 */
    blecore_em_w16(c->cs + 0x2au, 0x0000u);
    blecore_em_w16(c->cs + 0x1au, 0x001eu);
    blecore_em_w16(c->cs + 0x22u, (uint16_t)(c->chmap[0] | c->chmap[1] << 8));
    blecore_em_w16(c->cs + 0x24u, (uint16_t)(c->chmap[2] | c->chmap[3] << 8));
    blecore_em_w16(c->cs + 0x26u, (uint16_t)(c->chmap[4] | c->hop << 8));
    /* the TX ring: both descriptors empty (next | 0x8000), the hardware sends the empty PDUs (E93) */
    for (unsigned i = 0; i < TXQ_N; i++) { blecore_em_w16(TXD(i), (uint16_t)(0x8000u | TXD((i + 1u) % TXQ_N))); blecore_em_w16(TXD(i) + 2u, 0); blecore_em_w16(TXD(i) + 4u, 0); }
    blecore_em_w16(c->cs + 0x1cu, (uint16_t)TXD(0));
    blecore_em_w16(c->cs + 0x50u, 0x0000u);
    blecore_em_publish();

    /* First entry: 35 us before the transmit window, which opens 1.25 ms + WinOffset x 1.25 ms
     * after the CONNECT_IND ends (E92, with the RX timestamp at the end of the access address, E94c). */
    uint64_t rx = HALFUS(rx_hs, rx_fine);
    uint64_t window = rx + 2u * (US_CONNECT_IND_TAIL + 1250u * (1u + (uint32_t)c->winoffset));
    set_entry_time(c, window - 2u * US_ENTRY_BEFORE_WINDOW);
    c->dur_us = (uint16_t)(US_DUR_STEADY + 1250u * c->winsize - 25u);   /* E92: 0x13dc for WinSize 3 */

    blecore_time_t now;
    if (!blecore_time_now(&now)) { printf("cs-fail time_now\n"); return false; }
    uint32_t lead = (c->T - 3u - now.halfslot) & BLECORE_BASETIME_MASK;
    /* The window already opened (WinOffset small: the controller stays in the advertising event until its third
     * channel ends, 1.25-1.5 ms after the CONNECT_IND). Run event 0 as a dummy listen just ahead of now, so the
     * hardware's channel sequence advances, and resume the central's schedule from the real first anchor. */
    c->resume = 0;
    if (lead > (1u << 20) || (lead == 0u && now.fine <= c->fine)) {
        /* More than an interval late: the event after the catch-up listen would already be in the past. Leave the CONNECT_IND
         * unanswered and keep advertising; the central reports a failed establishment and tries again (#94). */
        if (lead > (1u << 20) && (BLECORE_BASETIME_MASK + 1u - lead) + 11u >= 4u * (uint32_t)c->interval) { return false; }
        c->resume = c->entry;
        set_entry_time(c, (uint64_t)(now.halfslot + 8u) * 625u);
        c->dur_us = US_DUR_STEADY;
    }
    blecore_wr(BLECORE_O_INTACK, INT_CONN);
    blecore_wr(BLECORE_O_INTACK2, INT_CONN);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | INT_CONN);
    arm(c);
    return true;
}

bool blecore_conn_start_central(blecore_conn_t *c, const uint8_t ll[22], uint32_t adv_hs, uint16_t adv_fine, uint8_t adv_len)
{
    memset(c, 0, sizeof *c);
    c->cs = BLECORE_EM_CS; c->central = true;
    c->tx_octets = c->rx_octets = 27u; c->tx_time = c->rx_time = 328u; c->phy_tx = c->phy_rx = 1u;
    c->aa = (uint32_t)ll[0] | (uint32_t)ll[1] << 8 | (uint32_t)ll[2] << 16 | (uint32_t)ll[3] << 24;
    c->crcinit = (uint32_t)ll[4] | (uint32_t)ll[5] << 8 | (uint32_t)ll[6] << 16;
    c->winsize = ll[7]; c->winoffset = blecore_em_r16(c->cs + 0x44u);   /* E165: what the core put on the air */
    c->interval = (uint16_t)(ll[10] | ll[11] << 8); c->latency = (uint16_t)(ll[12] | ll[13] << 8); c->timeout = (uint16_t)(ll[14] | ll[15] << 8);
    memcpy(c->chmap, ll + 16, 5); c->hop = ll[21] & 0x1fu; c->sca = ll[21] >> 5;
    /* The first anchor: the transmit window opens 1.25 ms + WinOffset x 1.25 ms after the CONNECT_IND ends and lasts WinSize x 1.25 ms
     * (Vol 6 Part B 4.5.3). The CONNECT_IND ends adv_rx + the rest of the ADV_IND + T_IFS + the CONNECT_IND (access address 40 us,
     * header+payload+CRC 312 us). MODELED SIMPLIFICATION: we transmit in the middle of the window (rounded up to a half-slot); the vendor
     * transmitted 2.0 ms into a 2.5 ms window (E165), any point of the window is allowed. */
    uint64_t t = HALFUS(adv_hs, adv_fine) + 2u * (8u * (2u + adv_len + 3u) + 150u + 40u + 312u);
    t += 2u * 1250u * (1u + (uint32_t)c->winoffset) + 1250u * c->winsize;
    set_entry_time(c, (t + 624u) / 625u * 625u);   /* fine 0x270 as E124 */
    c->dur_us = 0x04e2u;   /* E165: the vendor's value for every event of an empty-PDU link; what it carries is not known */
    blecore_time_t now;
    if (!blecore_time_now(&now)) { return false; }
    uint32_t lead = (c->T - 3u - now.halfslot) & BLECORE_BASETIME_MASK;
    if (lead > (1u << 20) || lead < 2u) { return false; }
    /* the connected CS0 image the vendor writes right after the CONNECT_IND (E124, E165); the rest of CS0 is the initiating image's */
    uint16_t twoint = (uint16_t)(2u * c->interval - 4u);
    blecore_em_w16(c->cs + 0x00u, 0x0002u); blecore_em_w16(c->cs + 0x04u, 0x1100u);
    blecore_em_w16(c->cs + 0x0cu, (uint16_t)c->aa); blecore_em_w16(c->cs + 0x0eu, (uint16_t)(c->aa >> 16));
    blecore_em_w16(c->cs + 0x10u, (uint16_t)c->crcinit); blecore_em_w16(c->cs + 0x12u, (uint16_t)(c->crcinit >> 16));
    blecore_em_w16(c->cs + 0x16u, 0xca00u); blecore_em_w16(c->cs + 0x1au, 0x001eu);
    blecore_em_w16(c->cs + 0x1eu, twoint); blecore_em_w16(c->cs + 0x20u, twoint);
    blecore_em_w16(c->cs + 0x22u, (uint16_t)(c->chmap[0] | c->chmap[1] << 8)); blecore_em_w16(c->cs + 0x24u, (uint16_t)(c->chmap[2] | c->chmap[3] << 8));
    blecore_em_w16(c->cs + 0x26u, (uint16_t)(c->chmap[4] | c->hop << 8)); blecore_em_w16(c->cs + 0x28u, 0x00fbu);
    blecore_em_w16(c->cs + 0x56u, 0x0101u);
    for (unsigned i = 0; i < TXQ_N; i++) { blecore_em_w16(TXD(i), (uint16_t)(0x8000u | TXD((i + 1u) % TXQ_N))); blecore_em_w16(TXD(i) + 2u, 0); blecore_em_w16(TXD(i) + 4u, 0); }
    blecore_em_w16(c->cs + 0x1cu, (uint16_t)TXD(0));   /* E122/E124: +0x1c points at the descriptor the core sends next */
    blecore_em_w16(c->cs + 0x50u, 0x0000u);
    blecore_em_publish();
    c->slot = blecore_rd(BLECORE_O_EVTPROG) & 0x0fu;
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);   /* the initiating window's end, without re-arming */
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
    arm(c);
    return true;
}

bool blecore_conn_late(blecore_conn_t *c)
{
    blecore_time_t now;
    if (c->central || !blecore_time_now(&now)) { return false; }
    uint32_t lead = (c->T - now.halfslot) & BLECORE_BASETIME_MASK;
    if (lead >= 2u && lead <= BLECORE_BASETIME_MASK / 2u) { return false; }
    if (!c->resume) { c->resume = c->entry + 2u * c->widen; }   /* when it would start with no drift: blecore_conn_end() widens from there */
    set_entry_time(c, (uint64_t)(now.halfslot + 8u) * 625u);
    c->dur_us = US_DUR_STEADY;
    arm(c);
    return true;
}

void blecore_conn_queue_reply(blecore_conn_t *c)
{
    if (c->q_n) { return; }   /* a queued LL reply goes out on the next event, alone; host data already queued keeps its place */
    uint8_t llid, len, pdu[LLQ_MAX];
    if (llq_pop(&c->llq, &llid, pdu, &len)) { queue_tx(c, pdu, len, llid, 0u); }
}

unsigned blecore_conn_fire(blecore_conn_t *c)
{
    MARK_HI(MARK_EV);
    if (c->q_com) { MARK_PULSE(); }   /* announced before and still unmarked: the previous event did not send it */
    /* the timer-fire handshake, as advertising (E54/E68) */
    (void)blecore_rd(BLECORE_O_INTSTAT);
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT | BLECORE_INT_EVTEND);   /* a leftover event end would be read as this event's (E237) */
    uint32_t cntl = blecore_rd(BLECORE_O_INTCNTL) & ~BLECORE_INT_EVT;
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    if (!c->enc_tx) { blecore_conn_queue_reply(c); }   /* encrypting takes most of the time left before the start: that reply waits for the next event */
    MARK_HI(MARK_RX);
    {   /* E134: announce only as many queued PDUs as the event window holds (the others are not in the ring yet); announcing more sent PDUs twice at 7.5 ms */
        uint32_t dur = c->dur_us, room = 1250u * c->interval > BLECORE_ROOM_MARGIN_US ? 1250u * c->interval - BLECORE_ROOM_MARGIN_US : 0u;
        unsigned n = c->q_n ? 1u : 0u;
        for (unsigned k = 1; k < c->q_n; k++) {
            uint32_t d = dur + (c->q_len[(c->q_head + k) % TXQ_N] + 14u) * 8u + 300u + (c->rx_octets + 10u) * 8u;
            if (BLECORE_COMMIT_QUOTA && d > room) { break; }
            dur = d; n++;
        }
        if (n < c->q_com) { n = c->q_com; }   /* announced before and not yet marked: it stays in the ring */
        for (unsigned k = c->q_com; k < n; k++) { uint8_t i = (uint8_t)((c->q_head + k) % TXQ_N); blecore_em_w16(TXD(i), (uint16_t)TXD((i + 1u) % TXQ_N)); }
        c->q_act = c->q_com = (uint8_t)n;
#ifdef BLECORE_DATA_FIRST   /* E157 idea B: the core's TX pointer starts at the head of what is announced */
        if (n) { blecore_em_w16(c->cs + 0x1cu, (uint16_t)TXD(c->q_head)); }
#endif
    }
    MARK_LO(MARK_RX);
#ifdef BLECORE_EVCAP
    {   /* E142: plain stores/reads only; one record per event, kept at the end if a PDU was queued or something was received */
        struct blecore_evrec *R = &s_evc[s_evc_n % BLECORE_EVCAP_N]; memset(R, 0, sizeof *R);
        R->cev = c->counter; R->T = c->T; R->ptr0 = blecore_em_r16(c->cs + 0x1cu); R->cs18_0 = blecore_em_r16(c->cs + 0x18u);
        R->q0[0] = c->q_head; R->q0[1] = c->q_n; R->q0[2] = c->q_com; R->q0[3] = c->q_act;
        for (unsigned k = 0; k < c->q_act && k < 3u; k++) { uint8_t i = (uint8_t)((c->q_head + k) % TXQ_N); R->d[k].idx = i; R->d[k].w0f = blecore_em_r16(TXD(i)); R->d[k].hdr = blecore_em_r16(TXD(i) + 2u); R->d[k].nidx = c->ec_nidx[i]; R->d[k].ctr = c->ec_ctr[i]; }
    }
#endif
#ifdef BLECORE_TRACE
    c->tr_ptr0 = blecore_em_r16(c->cs + 0x1cu); c->tr_cs0 = blecore_em_r16(c->cs + 0x00u);
#endif
    /* E100: apply a pending LL_CHANNEL_MAP_IND at its instant, before this
     * event's CS1 fields are written -- same fields blecore_conn_start writes
     * for the CONNECT_IND map, hop kept. (uint16_t)(instant - counter) >=
     * 32768 covers an instant already passed. */
    if (c->chmap_pending && (c->counter == c->chmap_instant || (uint16_t)(c->chmap_instant - c->counter) >= 32768u)) {
        blecore_em_w16(c->cs + 0x22u, (uint16_t)(c->pending_chmap[0] | c->pending_chmap[1] << 8));
        blecore_em_w16(c->cs + 0x24u, (uint16_t)(c->pending_chmap[2] | c->pending_chmap[3] << 8));
        blecore_em_w16(c->cs + 0x26u, (uint16_t)(c->pending_chmap[4] | c->hop << 8));
        memcpy(c->chmap, c->pending_chmap, 5);
        c->chmap_pending = false; c->chmap_applied_at = c->counter;
    }
    /* PHY: switch at the instant of LL_PHY_UPDATE_IND, before this event's CS1 fields are written */
    if (c->phy_pending && (c->counter == c->phy_instant || (uint16_t)(c->phy_instant - c->counter) >= 32768u)) {
        if (c->phy_upd_tx) { c->phy_tx = c->phy_upd_tx; }
        if (c->phy_upd_rx) { c->phy_rx = c->phy_upd_rx; }
        c->phy_pending = false; c->phy_event = 1u;
        blecore_em_w16(c->cs + 0x04u, (uint16_t)(0x1100u | (c->phy_rx == 2u ? CS1_RATE_RX_2M : 0u)));
    }
    /* per-event CS1 fields (E91 values; E95 order) */
    blecore_em_w16(c->cs + 0x50u, c->counter);
    if (c->central) { blecore_em_w16(c->cs, c->q_act ? 0x0602u : 0x0002u); goto entry; }   /* master.c held 701/701 events without +0x18, +0x330, +0x1a (E165) */
#ifdef BLECORE_KEEP_PARITY   /* E143: leave the hardware's rewrite of the parity word (it tracks SN/NESN state) */
    { uint16_t want = (c->counter & 1u) ? 0x600bu : 0x500bu;
      if (s_p18 == 0xffffu || blecore_em_r16(c->cs + 0x18u) == s_p18) { blecore_em_w16(c->cs + 0x18u, want); s_p18 = want; } }
#else
    blecore_em_w16(c->cs + 0x18u, (c->counter & 1u) ? 0x600bu : 0x500bu);
#endif
    if (c->counter == 0u) {   /* +0x330: the vendor builds it up on the first event (E95), E89 saw 0x00850050 on silicon */
        blecore_wr(0x330u, 0x00000000u); blecore_wr(0x330u, 0x00000050u); blecore_wr(0x330u, 0x00050050u);
        blecore_wr(0x330u, 0x00850050u);
    }
    blecore_wr(0x330u, 0x80850050u);
    /* a PDU queued for this event (E97): CS1 +0x00 is 0x0603, not 0x0003 (E91) */
    bool ctrl_this_event = c->q_act != 0u;
    blecore_em_w16(c->cs + 0x00u, ctrl_this_event ? 0x0603u : 0x0003u);
    blecore_em_w16(c->cs + 0x00u, ctrl_this_event ? 0x0603u : 0x0003u);
    /* The receive window size (RXWINCNTL in the public RW-BLE layout; E91 values). Wide until the first anchor, and again from an
     * update's instant: the central may transmit anywhere in its transmit window, and the event that finds it need not be the
     * first (#94, E233). `widen` is the clocks' drift, on both sides: the entry is that much earlier. */
    uint16_t open = (uint16_t)(625u * c->winsize + 52u);
    c->rxwin = (uint16_t)((c->synced ? ((c->counter & 1u) ? 0x0045u : 0x0046u) : open > RXWIN_OPEN ? open : RXWIN_OPEN) + c->widen);
    blecore_em_w16(c->cs + 0x1au, c->rxwin);
#ifdef CONN_RXWIN_PROBE
    if (c->counter != 0u && c->rxwin_probe != 0u) { blecore_em_w16(c->cs + 0x1au, c->rxwin_probe); }   /* E105 probe */
#endif
entry:
    /* the entry (E92 order: ROM +2 +4 +6 +a +c, blob +e +8, +0 last) */
    c->slot = (c->slot + 1u) & 0x0fu;
    uint32_t off = BLECORE_EM_ET + c->slot * 16u;
    blecore_em_w16(off + 2u, (uint16_t)(c->T & 0xffffu));
    blecore_em_w16(off + 4u, (uint16_t)((c->T >> 16) & 0x07ffu));
    blecore_em_w16(off + 6u, c->fine);
    {   /* room for the PDUs queued behind the first: our packet, the gap, the central's longest reply, the gap */
        uint32_t dur = c->dur_us, room = 1250u * c->interval > BLECORE_ROOM_MARGIN_US ? 1250u * c->interval - BLECORE_ROOM_MARGIN_US : 0u;
        for (unsigned k = 1; BLECORE_DUR_WIDEN && k < c->q_act; k++) { dur += (c->q_len[(c->q_head + k) % TXQ_N] + 14u) * 8u + 300u + (c->rx_octets + 10u) * 8u; }
        if (dur > room && dur > c->dur_us) { dur = room > c->dur_us ? room : c->dur_us; }
        blecore_em_w16(off + 0xau, (uint16_t)dur); c->fire_dur = (uint16_t)(dur > 2u * c->rxwin ? dur : 2u * c->rxwin);   /* a catch-up listen lasts as long as its receive window */
    }
    blecore_em_w16(off + 0xcu, 0x0000u);
    blecore_em_w16(off + 0xeu, 0x0f00u);
    blecore_em_w16(off + 8u, (uint16_t)(c->cs / 2u));
    /* E97: leaves +0 as 0x7002/0xf802 always. Setting the high byte to 0x8002
     * on ctrl_this_event (E92's "control PDU sent" marker) was tried and
     * stalled the very next event -- INTRAW never got the EVTEND bit and
     * every later event stuck at entry status 0x02 (never ran). Not
     * understood; the marker is left off rather than fought with. */
    blecore_em_w16(off, c->synced ? 0x7002u : 0xf802u);
    if (c->central) { c->synced = true; }
    blecore_em_publish();
    blecore_wr(BLECORE_O_EVTPROG, c->slot | 0x80000000u);
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    return c->slot;
}

void blecore_conn_enc_rx_check(blecore_conn_t *c, unsigned nth_rx)
{
    for (unsigned k = 0; k < nth_rx && k < c->q_act; k++) {   /* the kth transmission precedes the (k+1)th reception of the event */
        uint8_t idx = (uint8_t)((c->q_head + k) % TXQ_N);
        if (c->q_op[idx] == LL_START_ENC_REQ && (blecore_em_r16(TXD(idx)) & 0x8000u)) { c->enc_rx = true; }
    }
}

void blecore_conn_end(blecore_conn_t *c, bool got_rx, uint32_t rx_hs, uint16_t rx_fine)
{
#ifdef BLECORE_EVCAP
    blecore_evcap_snap(c);
#endif
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
    /* E98: the hardware marks a descriptor empty (+0 bit 15) when it has sent it. One that was not sent stays queued and is announced again. */
    c->sent_n = c->acl_done = 0;
#ifdef BLECORE_TRACE
    struct blecore_pdurec *R = &blecore_pdulog[blecore_pdulog_n++ % BLECORE_PDULOG_N]; memset(R, 0, sizeof *R);
    R->cev = c->counter; R->qact = c->q_act; R->qn = c->q_n; R->ptr0 = c->tr_ptr0; R->cs0 = c->tr_cs0; R->ptr = blecore_em_r16(c->cs + 0x1cu);
    for (unsigned k = 0; k < TXQ_N; k++) { R->ring[k] = blecore_em_r16(TXD(k)); }
    for (unsigned k = 0; k < c->q_act && k < 6u; k++) { uint8_t i2 = (uint8_t)((c->q_head + k) % TXQ_N); R->idx[k] = i2; R->hdr[k] = blecore_em_r16(TXD(i2) + 2u); R->nidx[k] = c->tq_nidx[i2]; R->ctr[k] = c->tq_ctr[i2]; }
    for (unsigned k = 0; k < c->q_act && k < 6u; k++) { uint8_t i2 = (uint8_t)((c->q_head + k) % TXQ_N); for (unsigned w = 0; w < 7u; w++) { R->dw[k][w] = blecore_em_r16(TXD(i2) + 2u * w); } }
    for (unsigned w = 0; w < 41u; w++) { R->cs[w] = blecore_em_r16(c->cs + 2u * w); }
#endif
#ifdef BLECORE_EVCAP
    struct blecore_evrec *EC = &s_evc[s_evc_n % BLECORE_EVCAP_N];
    EC->ptr1 = blecore_em_r16(c->cs + 0x1cu);
    for (unsigned k = 0; k < c->q_act && k < 3u; k++) { EC->d[k].w0e = blecore_em_r16(TXD(EC->d[k].idx)); }
#endif
    for (unsigned k = 0; k < c->q_act; k++) {
        uint8_t idx = c->q_head;
        if (!(blecore_em_r16(TXD(idx)) & 0x8000u)) { if (k == 0u) { MARK_PULSE(); } c->unsent++; break; }
        if (c->q_op[idx] == LL_START_ENC_REQ) { c->enc_rx = true; }   /* from here the central's data PDUs are encrypted */
        else if (c->q_op[idx] == LL_PAUSE_ENC_RSP) { c->enc_tx = false; c->enc_state = ENC_OFF; }
        if (c->q_kind[idx] == 2u) { c->acl_done++; }
        finalize_tx(idx);
        c->q_head = (uint8_t)((idx + 1u) % TXQ_N); c->q_n--; c->q_com--; c->sent_n++;
    }
#ifdef BLECORE_TRACE
    R->sent = c->sent_n;
#endif
#ifdef BLECORE_EVCAP
    EC->sent_n = c->sent_n; EC->q1[0] = c->q_head; EC->q1[1] = c->q_n; EC->q1[2] = c->q_com; EC->q1[3] = c->q_act;
    if (c->q_act != 0u) { s_evc_n++; }   /* events without a queued PDU are not kept, so the ring holds a whole run */
#endif
    c->q_act = 0;
    if (c->proc_left && --c->proc_left == 0) { c->proc_timeout = true; }
    uint32_t interval_us = 1250u * c->interval;
    /* Vol 6 Part B 5.1.1: the event at the instant listens in a transmit window of WinSize starting WinOffset
     * after (previous anchor + old interval); later events use the new parameters. The anchor re-sync below
     * already follows whatever the central does inside the window. */
    bool upd = c->upd_pending && (uint16_t)(c->counter + 1u) == c->upd_instant;
    uint32_t win_us = upd ? 1250u * c->upd_winoffset : 0u, wide_us = upd ? 1250u * c->upd_winsize : 0u;
    uint32_t pre = c->phy_rx == 2u ? US_PREAMBLE_AA_2M : US_PREAMBLE_AA;
    if (got_rx) {   /* only a timestamp inside this event's window can be an anchor; once in step that is the receive window, so a later packet of the event, or a stray one, cannot move the schedule (#224) */
        uint64_t d = (HALFUS(rx_hs, rx_fine) + HS_WRAP * 625u - c->entry) % (HS_WRAP * 625u);
        if (d > 2u * (c->synced && !c->central ? 2u * (uint64_t)c->rxwin + pre + 50u : (uint64_t)c->dur_us + 1000u)) { got_rx = false; }
    }
    /* Vol 6 Part B 4.2.4: the window widens by both clocks' accuracy over the time since the last anchor */
    uint32_t drift_us = (uint32_t)((uint64_t)(ll_sca_ppm(c->sca) + OUR_SCA_PPM) * (interval_us + win_us) / 1000000u) + 1u;
    if (c->central) {   /* the central keeps its own schedule */
        set_entry_time(c, c->entry + 2u * (interval_us + win_us + wide_us / 2u));   /* at an update's instant: the middle of the transmit window */
    } else if (got_rx) {
        /* re-anchor: the central's packet started 40 us before its RX timestamp; the next entry sits 48 us before the next one (E92) */
        uint64_t anchor = HALFUS(rx_hs, rx_fine) - 2u * pre;
        c->widen = (uint16_t)(drift_us < WIDEN_MAX_US ? drift_us : WIDEN_MAX_US);
        uint64_t nominal = anchor + 2u * (interval_us + win_us - US_ENTRY_BEFORE_ANCHOR - c->widen);
        uint16_t dur = (uint16_t)(US_DUR_STEADY + wide_us + 2u * c->widen + ll_dle_dur_extra(c->tx_octets, c->rx_octets));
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
        c->resume = 0;
        set_entry_time(c, nominal);
        c->dur_us = dur;
        c->synced = true;
    } else {
        /* no anchor: keep the interval, widen by both clocks' drift over it (spec SCA; ours taken as 500 ppm) */
        uint64_t from = c->resume ? c->resume : c->entry + 2u * c->widen;
        drift_us += c->widen; c->widen = (uint16_t)(drift_us < WIDEN_MAX_US ? drift_us : WIDEN_MAX_US);
        set_entry_time(c, from + 2u * (interval_us + win_us - c->widen));
        if (c->resume) { c->resume = 0; c->dur_us = (uint16_t)(US_DUR_STEADY + 1250u * c->winsize); }
        uint32_t dur = c->dur_us + wide_us + 2u * (ll_sca_ppm(c->sca) + 500u) * (interval_us / 1000u) / 1000u;
        c->dur_us = (uint16_t)(dur < 0xffffu ? dur : 0xffffu);
    }
    if (upd) {
        c->interval = c->upd_interval; c->latency = c->upd_latency; c->timeout = c->upd_timeout;
        uint16_t twoint = (uint16_t)(2u * c->interval - 4u);
        blecore_em_w16(c->cs + 0x20u, twoint);
        blecore_em_w16(c->cs + 0x1eu, twoint);
        c->upd_pending = false; c->upd_applied = true; proc_done(c, PROC_CPR);
        if (!c->central) { c->winsize = c->upd_winsize; c->synced = false; }   /* look for the central in the whole transmit window */
    }
    c->counter++;
    arm(c);
    MARK_LO(MARK_EV);
}
#endif
