/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Host-side self-test of conn.c's LL procedures: connection update at its instant, feature/length/PHY/ping,
 * encryption state machine, procedure timeout. Registers and EM are stubs; AES/CCM are fakes (the real ones
 * are checked on silicon against a stock controller). Run: tests/host/run.sh */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "blecore.h"
#include "blecore_conn.h"

static uint8_t em[0x4000];
uint32_t blecore_rd(uint32_t off) { (void)off; return 0; }
void blecore_wr(uint32_t off, uint32_t v) { (void)off; (void)v; }
uint8_t *blecore_em_ptr(uint32_t off) { return em + off; }
void blecore_em_w16(uint32_t off, uint16_t v) { em[off] = (uint8_t)v; em[off + 1] = (uint8_t)(v >> 8); }
uint16_t blecore_em_r16(uint32_t off) { return (uint16_t)(em[off] | em[off + 1] << 8); }
void blecore_em_publish(void) {}
static uint32_t s_now_hs;
bool blecore_time_now(blecore_time_t *t) { t->halfslot = s_now_hs; t->fine = 0; return true; }
void hci_random(uint8_t *out, size_t n) { for (size_t i = 0; i < n; i++) { out[i] = (uint8_t)(0x40 + i); } }
void hci_aes128_ecb(const uint8_t k[16], const uint8_t in[16], uint8_t out[16]) { for (int i = 0; i < 16; i++) { out[i] = k[i] ^ in[i]; } }
static unsigned ccm_calls; static bool ccm_ok = true; static uint8_t ccm_dir;
bool hci_ccm_crypt(bool enc, const uint8_t key[16], const uint8_t nonce[13], uint8_t aad, const uint8_t *in, size_t n, uint8_t *out, uint8_t *mic)
{   /* fake: xor with key[0], MIC = aad ^ nonce[0] ^ 0x5a repeated */
    ccm_calls++; ccm_dir = nonce[4] >> 7;
    for (size_t i = 0; i < n; i++) { out[i] = in[i] ^ key[0]; }
    uint8_t m = (uint8_t)(aad ^ nonce[0] ^ 0x5a);
    if (enc) { memset(mic, m, 4); return true; }
    return ccm_ok && mic[0] == m && mic[3] == m;
}

#define TXD(i) (0x3c00u + 14u * (unsigned)(i))

static void ctl(blecore_conn_t *c, const uint8_t *p, uint8_t n) { c->terminated = false; blecore_conn_rx(c, p, 3, n); }
static bool pop(blecore_conn_t *c, uint8_t *p, uint8_t *n) { uint8_t llid; return llq_pop(&c->llq, &llid, p, n); }
static void fresh(blecore_conn_t *c)
{
    memset(c, 0, sizeof *c); c->interval = 24; c->latency = 0; c->timeout = 400; c->counter = 10; c->dur_us = 1359; c->tx_octets = c->rx_octets = 27; c->tx_time = c->rx_time = 328; c->phy_tx = c->phy_rx = 1; c->entry = 1000000;
    for (unsigned i = 0; i < TXQ_N; i++) { blecore_em_w16(TXD(i), 0x8000u | TXD((i + 1u) % TXQ_N)); }
}

/* #185: values no link can run on, and PDUs only a central may send (Vol 6 Part B 2.3.3.1, 2.4.2, 4.5.8) */
static void bad_values(void)
{
    static const uint8_t CI[22] = { 1, 2, 3, 4, 5, 6, 7, 2 /*WinSize*/, 0, 0 /*WinOffset*/, 24, 0 /*Interval*/, 0, 0 /*Latency*/, 0x90, 1 /*Timeout*/, 0xff, 0xff, 0xff, 0xff, 0x1f, 0xa7 /*SCA, Hop*/ };
    static const uint8_t UP[12] = { 0x00, 2, 0, 0, 24, 0, 0, 0, 0x90, 1, 20, 0 };
    /* value, 16 bit, and whether a link can run on it; `ci` and `up` are where it sits in the CONNECT_IND and the update */
    static const struct { uint8_t ci, up, wide; uint16_t v; bool ok; } F[] = {
        { 7, 1, 0, 0, false }, { 7, 1, 0, 1, true }, { 7, 1, 0, 8, true }, { 7, 1, 0, 9, false },
        { 8, 2, 1, 24, true }, { 8, 2, 1, 25, false },
        { 10, 4, 1, 5, false }, { 10, 4, 1, 6, true }, { 10, 4, 1, 3200, true }, { 10, 4, 1, 3201, false }, { 10, 4, 1, 0xffff, false },
        { 12, 6, 1, 499, true }, { 12, 6, 1, 500, false },
        { 14, 8, 1, 0, false }, { 14, 8, 1, 9, false }, { 14, 8, 1, 10, true }, { 14, 8, 1, 3200, true }, { 14, 8, 1, 3201, false } };
    blecore_conn_t c; uint8_t b[22], p[40], n;
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++) {
        memcpy(b, CI, 22); b[F[i].ci] = (uint8_t)F[i].v; if (F[i].wide) { b[F[i].ci + 1] = (uint8_t)(F[i].v >> 8); }
        fresh(&c); assert(blecore_conn_parse(&c, b) == F[i].ok);
        memcpy(b, UP, 12); b[F[i].up] = (uint8_t)F[i].v; if (F[i].wide) { b[F[i].up + 1] = (uint8_t)(F[i].v >> 8); }
        fresh(&c); ctl(&c, b, 12); assert(c.upd_pending == F[i].ok && c.instant_passed == !F[i].ok && c.interval == 24);
    }
    static const struct { uint8_t m[5]; bool ok; } M[] = { { { 0 }, false }, { { 1 }, false }, { { 0, 0, 0, 0, 0xe0 }, false }, { { 1, 0, 0, 0, 0xe0 }, false }, { { 3 }, true }, { { 0, 0, 0, 0, 0x18 }, true } };   /* bits 37 to 39 are no channels */
    for (unsigned i = 0; i < sizeof M / sizeof M[0]; i++) {
        memcpy(b, CI, 22); memcpy(b + 16, M[i].m, 5); fresh(&c); assert(blecore_conn_parse(&c, b) == M[i].ok);
        uint8_t cm[8] = { 0x01, 0, 0, 0, 0, 0, 20, 0 }; memcpy(cm + 1, M[i].m, 5); fresh(&c); ctl(&c, cm, 8); assert(c.chmap_pending == M[i].ok && c.instant_passed == !M[i].ok);
    }
    /* as central: refused as unknown, and nothing of it is kept */
    static const struct { uint8_t op, len; } C[] = { { 0x00, 12 }, { 0x01, 8 }, { 0x03, 23 }, { 0x0a, 1 }, { 0x18, 5 } };
    for (unsigned i = 0; i < sizeof C / sizeof C[0]; i++) {
        uint8_t q[23]; memset(q, 1, sizeof q); q[0] = C[i].op;
        fresh(&c); c.central = true; c.enc_state = C[i].op == 0x0a ? ENC_ON : ENC_OFF; blecore_conn_t was = c; ctl(&c, q, C[i].len);
        assert(pop(&c, p, &n) && n == 2 && p[0] == 0x07 && p[1] == C[i].op && !c.llq.n);
        assert(!c.upd_pending && !c.chmap_pending && !c.phy_pending && !c.pausing && !c.instant_passed && !c.ltk_req && c.enc_state == was.enc_state);
    }
}

/* CS +0x18 holds the core's SN and NESN: once the link has started only the core changes it, whatever was received, also when the event counter wraps (#279) */
static void sequence_bits(void)
{
    blecore_conn_t c; fresh(&c); c.cs = 0x200; c.synced = true; c.interval = 24; c.counter = 0xfffeu;
    for (unsigned i = 0; i < 4u; i++) {
        uint16_t core = (uint16_t)(0x400bu | i << 12); blecore_em_w16(c.cs + 0x18u, core);
        for (int k = 0; k < 3; k++) { blecore_conn_fire(&c); blecore_conn_end(&c, false, 0, 0); assert(blecore_em_r16(c.cs + 0x18u) == core); }
    }
}

/* Vol 6 Part B 4.5.8.2, worked by hand: hop 7 from 0, then the same with channels 0 to 8 off (28 used, 9 to 36). */
static void csa1(void)
{
    static const uint8_t ALL[5] = { 0xff, 0xff, 0xff, 0xff, 0x1f }, HIGH[5] = { 0x00, 0xfe, 0xff, 0xff, 0x1f };
    uint8_t u = 0;
    assert(ll_csa1(&u, 7, ALL) == 7 && ll_csa1(&u, 7, ALL) == 14 && ll_csa1(&u, 7, ALL) == 21 && ll_csa1(&u, 7, ALL) == 28 && ll_csa1(&u, 7, ALL) == 35 && ll_csa1(&u, 7, ALL) == 5);
    u = 0;
    assert(ll_csa1(&u, 7, HIGH) == 16 && ll_csa1(&u, 7, HIGH) == 14);   /* 7 is off: used[7 mod 28] = 16; the unmapped channel goes on from 7 */
}

/* A central on the air and the core's receive window as measured (E105): a packet is heard only if it starts inside
 * entry .. entry + 2 x CS +0x1a us. `drift` is the central's clock error in ppm; packets start 48 us after a fresh entry (E92). */
typedef struct { uint64_t at; int drift; uint16_t interval; } air_t;   /* half-us */
static bool air_event(blecore_conn_t *c, air_t *a, bool lost)
{
    blecore_conn_fire(c);
    uint64_t win = 4u * (blecore_em_r16(c->cs + 0x1au) & 0x7fffu), ts = a->at + 2u * 40u;
    bool heard = !lost && a->at >= c->entry && a->at - c->entry <= win;
    blecore_conn_end(c, heard, (uint32_t)(ts / 625u), (uint16_t)(624u - ts % 625u));
    int64_t step = 2500 * (int64_t)a->interval; a->at += (uint64_t)(step + step * a->drift / 1000000);
    return heard;
}
static void air_link(blecore_conn_t *c, air_t *a, uint16_t interval, uint8_t sca, int drift)
{
    fresh(c); c->cs = 0x200; c->synced = true; c->interval = interval; c->sca = sca; c->entry = 1000000;
    *a = (air_t){ .at = c->entry + 96u, .drift = drift, .interval = interval };
    for (int i = 0; i < 20; i++) { assert(air_event(c, a, false)); }
}
/* Vol 6 Part B 4.2.4 (window widening), 4.5.7, 5.1.1 */
static void rx_window(void)
{
    blecore_conn_t c; air_t a;
    /* an interval change: the central may send anywhere in the transmit window, and the event that finds it need not be the first */
    for (unsigned ws = 1; ws <= 8; ws++) { for (unsigned at = 0; at <= 1250u * ws; at += 125u) { for (unsigned miss = 0; miss < 3; miss++) {
        air_link(&c, &a, 24, 5, 0);
        uint16_t inst = (uint16_t)(c.counter + 6u); uint8_t u[12] = { 0, (uint8_t)ws, 2, 0, 12, 0, 0, 0, 0x90, 1, (uint8_t)inst, (uint8_t)(inst >> 8) }; ctl(&c, u, 12);
        for (int i = 0; i < 6; i++) { assert(air_event(&c, &a, false)); }
        assert(c.interval == 12); a.interval = 12; a.at += 2u * (2u * 1250u + at);
        for (unsigned i = 0; i < miss; i++) { air_event(&c, &a, true); }
        for (int i = 0; i < 20; i++) { assert(air_event(&c, &a, false)); }
        assert(blecore_em_r16(c.cs + 0x1au) < 0x80u);   /* narrow again once found */
    } } }
    /* silence, then the central again: it has drifted by its stated accuracy; and a 2 s interval needs the same with no loss */
    for (int sign = -1; sign <= 1; sign += 2) {
        for (uint8_t sca = 0; sca < 8; sca++) {
            air_link(&c, &a, 40, sca, sign * (int)ll_sca_ppm(sca));
            for (int i = 0; i < 60; i++) { air_event(&c, &a, true); }   /* 3 s */
            for (int i = 0; i < 20; i++) { assert(air_event(&c, &a, false)); }
            air_link(&c, &a, 1600, sca, sign * (int)ll_sca_ppm(sca));
        }
    }
    /* one packet far outside the window is no anchor: the schedule stays (#224) */
    air_link(&c, &a, 24, 5, 0);
    uint64_t e = c.entry, ts = a.at + 2u * (40u + 1024u); blecore_conn_fire(&c); blecore_conn_end(&c, true, (uint32_t)(ts / 625u), (uint16_t)(624u - ts % 625u)); a.at += 2500u * 24u;
    assert(c.entry <= e + 2500u * 24u && air_event(&c, &a, false));
    /* the task was held up past the start of several events: each becomes a dummy just ahead of now, then the central is heard again (#145) */
    for (int sign = -1; sign <= 1; sign += 2) { for (uint8_t sca = 0; sca < 8; sca++) { for (int n = 1; n <= 12; n++) {
        air_link(&c, &a, 40, sca, sign * (int)ll_sca_ppm(sca));
        s_now_hs = c.T - 10u; assert(!blecore_conn_late(&c));   /* in time: nothing changes */
        for (int i = 0; i < n; i++) { s_now_hs = c.T + 5u; assert(blecore_conn_late(&c) && c.T == s_now_hs + 8u && !blecore_conn_late(&c)); air_event(&c, &a, true); }
        for (int i = 0; i < 20; i++) { assert(air_event(&c, &a, false)); }
    } } }
    s_now_hs = 0;
    /* an encrypted reply is queued before the wait, never in the time left before the start: that event goes without it */
    for (int enc = 0; enc < 2; enc++) {
        static const uint8_t REP[2] = { 0x07, 0x3f };
        fresh(&c); c.cs = 0x200; c.synced = true; c.interval = 24; c.enc_tx = enc;
        llq_push(&c.llq, 3u, REP, 2u); blecore_conn_fire(&c); assert(c.q_act == (enc ? 0u : 1u));
        if (enc) { blecore_conn_end(&c, false, 0, 0); blecore_conn_queue_reply(&c); blecore_conn_fire(&c); assert(c.q_act == 1u); }
    }
    /* events without a packet are counted in the interval they had: 49 at 15 ms are 14 at 50 ms, not 49 */
    assert(ll_missed_rescale(49, 12, 40) == 14 && ll_missed_rescale(0, 12, 40) == 0 && ll_missed_rescale(10, 40, 12) == 33);
}

int main(void)
{
    sequence_bits();
    bad_values();
    csa1();
    rx_window();
    blecore_conn_t c; uint8_t p[40], n;

    /* connection update: applied by the end of the event before the instant, with the transmit window on the instant event */
    fresh(&c);
    const uint8_t upd[12] = { 0x00, 2 /*win size*/, 3, 0 /*offset*/, 40, 0 /*interval*/, 1, 0 /*latency*/, 0x90, 0x01 /*timeout*/, 13, 0 /*instant*/ };
    ctl(&c, upd, 12); assert(c.upd_pending && c.upd_instant == 13 && !c.instant_passed);
    uint64_t t0 = c.entry; blecore_conn_end(&c, true, 100, 0);   /* event 10 -> next is 11: old interval */
    assert(c.interval == 24 && c.counter == 11 && c.upd_pending);
    blecore_conn_end(&c, true, 100 + 24 * 4, 0);                 /* event 11 -> 12 */
    assert(c.interval == 24 && c.upd_pending);
    uint64_t a = c.entry, w = c.dur_us; blecore_conn_end(&c, true, 100 + 48 * 4, 0);   /* event 12 -> 13 = the instant: old interval + WinOffset, window of WinSize */
    assert(!c.upd_pending && c.upd_applied && c.interval == 40 && c.latency == 1 && c.timeout == 400 && c.counter == 13);
    assert(c.dur_us >= 1359u + 1250u * 2 - 1u && c.dur_us > w);
    (void)a; (void)t0;
    blecore_conn_end(&c, true, 100 + 72 * 4, 0); assert(c.interval == 40 && c.counter == 14);
    /* the same across the 16-bit wrap: counter 65534, instant 1 */
    fresh(&c); c.counter = 65534u;
    uint8_t wrap[12] = { 0x00, 1, 0, 0, 30, 0, 0, 0, 0x90, 0x01, 1, 0 }; ctl(&c, wrap, 12); assert(c.upd_pending);
    blecore_conn_end(&c, true, 10, 0); assert(c.counter == 65535 && c.interval == 24);
    blecore_conn_end(&c, true, 20, 0); assert(c.counter == 0 && c.interval == 24);
    blecore_conn_end(&c, true, 30, 0); assert(c.counter == 1 && c.interval == 30 && c.upd_applied);   /* instant 1 reached after the wrap */
    /* an instant already past: refused, the owner ends the link (0x28) */
    fresh(&c); uint8_t past[12] = { 0x00, 1, 0, 0, 30, 0, 0, 0, 0x90, 0x01, 5, 0 }; ctl(&c, past, 12); assert(c.instant_passed && !c.upd_pending);

    /* features: the central's request is answered with ours and remembered; ours to the central is cached */
    fresh(&c); uint8_t fr[9] = { 0x08, 0x1f, 0xf9, 1, 0, 0, 0, 0, 0 }; ctl(&c, fr, 9);
    assert(pop(&c, p, &n) && n == 9 && p[0] == 0x09 && (p[1] & 1) && (p[1] & 2) && c.peer_feat_valid && c.peer_feat[1] == 0xf9);
    blecore_conn_request_features(&c); assert(c.feat_result == 1 && !c.llq.n);   /* known already: no PDU */
    fresh(&c); blecore_conn_request_features(&c); assert(pop(&c, p, &n) && n == 9 && p[0] == 0x0e && (c.proc_pending & PROC_FEATURES) && c.proc_left == 1333u);
    uint8_t rsp[9] = { 0x09, 0xff, 0xf9, 1, 0, 0, 0, 0, 0 }; ctl(&c, rsp, 9);
    assert(c.feat_result == 1 && c.peer_feat[0] == 0xff && !c.proc_pending && c.proc_left == 0);
    fresh(&c); blecore_conn_request_features(&c); uint8_t unk[2] = { 0x07, 0x0e }; ctl(&c, unk, 2); assert(c.feat_result == 2 && !c.proc_pending);
    fresh(&c); blecore_conn_request_features(&c); uint8_t rej[3] = { 0x11, 0x0e, 0x1a }; ctl(&c, rej, 3); assert(c.feat_result == 3 && c.feat_err == 0x1a);
    /* 40 s response timeout counts connection events */
    fresh(&c); c.interval = 3200; blecore_conn_proc_begin(&c, PROC_VERSION); assert(c.proc_left == 10u);
    for (int i = 0; i < 9; i++) { blecore_conn_end(&c, true, 100u + i, 0); assert(!c.proc_timeout); }
    blecore_conn_end(&c, true, 200, 0); assert(c.proc_timeout);

    /* length, PHY, ping, anything unclaimed */
    fresh(&c); uint8_t len[9] = { 0x14, 251, 0, 0x48, 0x08, 251, 0, 0x48, 0x08 }; ctl(&c, len, 9);
    assert(pop(&c, p, &n) && n == 9 && p[0] == 0x15 && p[1] == 251 && p[3] == 0x48 && p[4] == 0x08 && p[5] == 251);
    assert(c.tx_octets == 251 && c.rx_octets == 251 && c.tx_time == 2120 && c.len_changed);
    /* a peer that takes 100 octets and sends 27: we send 100, receive 27 */
    fresh(&c); uint8_t l2[9] = { 0x14, 100, 0, 0xa0, 0x03, 27, 0, 0x48, 0x01 }; ctl(&c, l2, 9);
    assert(c.tx_octets == 100 && c.tx_time == 928 && c.rx_octets == 27 && c.rx_time == 328 && c.len_changed);
    /* no change from the default: no event */
    fresh(&c); uint8_t l3[9] = { 0x14, 27, 0, 0x48, 0x01, 27, 0, 0x48, 0x01 }; ctl(&c, l3, 9); assert(!c.len_changed);
    /* our own request, answered */
    fresh(&c); blecore_conn_request_length(&c, 200); assert(pop(&c, p, &n) && n == 9 && p[0] == 0x14 && p[1] == 200 && p[3] == 0xb0 && p[4] == 0x06 && (c.proc_pending & PROC_LENGTH));
    uint8_t lr[9] = { 0x15, 251, 0, 0x48, 0x08, 251, 0, 0x48, 0x08 }; ctl(&c, lr, 9); assert(c.tx_octets == 251 && !c.proc_pending && c.len_changed);
    /* a longer exchange widens the event window */
    assert(ll_dle_dur_extra(251, 251) == 3584 && ll_dle_dur_extra(27, 27) == 0);
    /* a 251-octet PDU is queued whole */
    { static uint8_t big[251]; assert(blecore_conn_tx(&c, 2, big, 251, true) && (blecore_em_r16(TXD(0) + 2) >> 8) == 251); }
    uint8_t phy[3] = { 0x16, 0x03, 0x03 }; ctl(&c, phy, 3); assert(pop(&c, p, &n) && n == 3 && p[0] == 0x17 && p[1] == BLECORE_PHY_MASK && p[2] == BLECORE_PHY_MASK);
    uint8_t pu[5] = { 0x18, 0, 0, 20, 0 }; ctl(&c, pu, 5); assert(!c.llq.n);                              /* no change: nothing to answer */
    /* PHY update: a PHY we do not run ends the link (instant_passed -> 0x28); a run one waits for its instant, then reports */
    fresh(&c); uint8_t pu4[5] = { 0x18, 4, 4, 20, 0 }; ctl(&c, pu4, 5); assert(c.instant_passed && !c.phy_pending);
    fresh(&c); uint8_t pu1[5] = { 0x18, 1, 0, 20, 0 }; ctl(&c, pu1, 5); assert(c.phy_pending && c.phy_upd_rx == 1 && c.phy_upd_tx == 0 && c.phy_instant == 20);
    c.counter = 20; blecore_conn_fire(&c); assert(!c.phy_pending && c.phy_event == 1 && c.phy_rx == 1 && c.phy_tx == 1);
    fresh(&c); c.phy_tx = c.phy_rx = 1; uint8_t pu0[5] = { 0x18, 0, 0, 20, 0 }; ctl(&c, pu0, 5); assert(c.phy_event == 1 && !c.phy_pending);   /* no change: reported once, nothing to apply */
    fresh(&c); blecore_conn_request_phy(&c, 1, 1); assert(pop(&c, p, &n) && n == 3 && p[0] == 0x16 && (c.proc_pending & PROC_PHY));
#ifdef BLECORE_PHY_2M
    fresh(&c); c.phy_tx = c.phy_rx = 1; uint8_t pu2[5] = { 0x18, 2, 2, 20, 0 }; ctl(&c, pu2, 5); c.counter = 20; blecore_conn_fire(&c); assert(c.phy_tx == 2 && c.phy_rx == 2);
#endif
    uint8_t ping[1] = { 0x12 }; ctl(&c, ping, 1); assert(pop(&c, p, &n) && n == 1 && p[0] == 0x13);
    uint8_t mu[2] = { 0x23, 0x01 }; ctl(&c, mu, 2); assert(pop(&c, p, &n) && n == 2 && p[0] == 0x07 && p[1] == 0x23);   /* LL_MIN_USED_CHANNELS_IND: not claimed */

    /* Connection Parameters Request: the central's, asked of the host, answered with LL_CONNECTION_PARAM_RSP (or a refusal) */
    fresh(&c); uint8_t cq[24] = { 0x0f, 12, 0, 24, 0, 0, 0, 200, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }; ctl(&c, cq, 24);
    assert(c.cpr_ask && c.cpr_in[0] == 12 && c.cpr_in[1] == 24 && c.cpr_in[3] == 200 && !c.llq.n);
    blecore_conn_params_reply(&c, true, 12, 24, 0, 200, 0); assert(!c.cpr_ask && pop(&c, p, &n) && n == 24 && p[0] == 0x10 && p[1] == 12 && p[3] == 24 && p[7] == 200 && p[12] == 0xff);
    ctl(&c, cq, 24); blecore_conn_params_reply(&c, false, 0, 0, 0, 0, 0x0d); assert(pop(&c, p, &n) && n == 3 && p[0] == 0x11 && p[1] == 0x0f && p[2] == 0x0d);
    cq[3] = 6; ctl(&c, cq, 24); assert(!c.cpr_ask && pop(&c, p, &n) && p[0] == 0x11 && p[2] == 0x1e);   /* max below min: invalid LL parameters */
    cq[3] = 24; ctl(&c, cq, 24); ctl(&c, cq, 24); assert(c.cpr_ask && pop(&c, p, &n) && p[0] == 0x11 && p[2] == 0x23);                    /* a second one while the host is asked: collision */
    /* ours to the central: refused, unsupported, or answered by an update at its instant */
    fresh(&c); blecore_conn_request_params(&c, 12, 24, 0, 200); assert(pop(&c, p, &n) && n == 24 && p[0] == 0x0f && p[1] == 12 && p[7] == 200 && (c.proc_pending & PROC_CPR));
    uint8_t rj[3] = { 0x11, 0x0f, 0x0c }; ctl(&c, rj, 3); assert(c.cpr_fail == 0x0c && !c.proc_pending);
    fresh(&c); blecore_conn_request_params(&c, 12, 24, 0, 200); uint8_t uk[2] = { 0x07, 0x0f }; ctl(&c, uk, 2); assert(c.cpr_fail == 0x1a && !c.proc_pending);
    assert(!ll_cpr_valid(6, 6, 0, 9) && ll_cpr_valid(6, 6, 0, 10) && !ll_cpr_valid(40, 40, 0, 10) && ll_cpr_valid(40, 40, 0, 11) && !ll_cpr_valid(6, 40, 499, 3000) && ll_cpr_valid(24, 40, 4, 600));

    /* encryption: ENC_REQ -> ENC_RSP + LTK request; LTK -> START_ENC_REQ; its transmission turns RX decryption on;
     * the central's START_ENC_RSP turns TX encryption on and is answered encrypted */
    fresh(&c); c.interval = 24;
    uint8_t er[23] = { 0x03, 1,2,3,4,5,6,7,8, 0x34, 0x12, 0xa0,0xa1,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7, 0xb0,0xb1,0xb2,0xb3 }; ctl(&c, er, 23);
    assert(pop(&c, p, &n) && n == 13 && p[0] == 0x04 && p[1] == 0x40 /* SKDs from hci_random */ && p[9] == 0x40 /* IVs */);
    assert(c.ltk_req && c.enc_state == ENC_WAIT_LTK && c.enc_ediv == 0x1234 && c.enc_rand[7] == 8 && c.skd[0] == 0xa0 && c.skd[8] == 0x40 && c.iv[0] == 0xb0 && c.iv[4] == 0x40);
    ctl(&c, er, 23); assert(pop(&c, p, &n) && p[0] == 0x11 && p[1] == 0x03 && p[2] == 0x23);                 /* a second ENC_REQ: collision */
    uint8_t ltk[16]; memset(ltk, 0x11, sizeof ltk);
    blecore_conn_ltk(&c, ltk); assert(c.enc_state == ENC_WAIT_START_RSP && (c.proc_pending & PROC_ENC) && !c.enc_rx && !c.enc_tx);
    assert(pop(&c, p, &n) && n == 1 && p[0] == 0x05);
    /* send it for real through the TX ring: the hardware marks the descriptor empty when it goes out */
    assert(blecore_conn_tx(&c, 3, p, 1, false)); blecore_conn_fire(&c); assert(c.q_act == 1 && c.q_op[c.q_head] == 0x05);
    blecore_conn_end(&c, true, 100, 0); assert(c.q_act == 0 && c.q_n == 1 && c.unsent == 1 && !c.enc_rx);   /* not sent: announced again, no decryption yet */
    blecore_conn_fire(&c); assert(c.q_act == 1); blecore_em_w16(TXD(c.q_head), 0x8000u);                    /* ...now the hardware sends it */
    blecore_conn_end(&c, true, 200, 0); assert(c.enc_rx && !c.q_n);
    unsigned calls = ccm_calls; uint8_t sr[5] = { (uint8_t)(0x06 ^ c.sk[0]), 0, 0, 0, 0 };                                  /* encrypted LL_START_ENC_RSP: payload ^ key[0] ... */
    memset(sr + 1, (uint8_t)(0x03 ^ 0 ^ 0x5a), 4); blecore_conn_rx(&c, sr, 3, 5); assert(ccm_calls == calls + 1 && c.rx_ctr == 1);
    assert(c.enc_tx && c.enc_state == ENC_ON && c.enc_event == 1 && !c.proc_pending);
    assert(pop(&c, p, &n) && n == 1 && p[0] == 0x06);
    /* the answer goes out encrypted: one MIC added, counter advanced */
    assert(blecore_conn_tx(&c, 3, p, 1, false)); assert(c.tx_ctr == 1 && blecore_em_r16(TXD(c.q_head) + 2) >> 8 == 5);
    /* a bad MIC ends the link: MIC Failure */
    ccm_ok = false; uint8_t bad[6] = { 1, 2, 3, 4, 5, 6 }; c.terminated = false; assert(blecore_conn_rx(&c, bad, 2, 6) && c.term_reason == 0x3d); ccm_ok = true;
    /* too short to carry a MIC */
    c.terminated = false; assert(blecore_conn_rx(&c, bad, 2, 3) && c.term_reason == 0x3d);

    /* LTK negative reply: rejected with PIN or Key Missing */
    fresh(&c); ctl(&c, er, 23); (void)pop(&c, p, &n); blecore_conn_ltk(&c, NULL);
    assert(pop(&c, p, &n) && p[0] == 0x11 && p[1] == 0x03 && p[2] == 0x06 && c.enc_state == ENC_OFF);

    /* pause: answered encrypted, then both directions drop to plain and a new ENC_REQ is accepted; the restart reports a key refresh */
    c.enc_state = ENC_ON; c.enc_rx = c.enc_tx = true; uint8_t pa[1] = { 0x0a };
    c.terminated = false; { uint8_t x[5] = { 0x0a, 0, 0, 0, 0 }; memset(x + 1, (uint8_t)(3 ^ c.rx_ctr ^ 0x5a), 4); blecore_conn_rx(&c, x, 3, 5); (void)pa; }
    assert(c.pausing && pop(&c, p, &n) && p[0] == 0x0b);
    c.q_n = c.q_act = 1; c.q_op[c.q_head] = 0x0b; blecore_em_w16(TXD(c.q_head), 0x8000u);
    blecore_conn_end(&c, true, 300, 0); assert(!c.enc_tx && c.enc_state == ENC_OFF && c.enc_rx);
    uint8_t prsp[1] = { 0x0b }; blecore_conn_rx(&c, prsp, 3, 1); assert(!c.enc_rx);                          /* the central's plain PAUSE_ENC_RSP */
    ctl(&c, er, 23); assert(c.enc_state == ENC_WAIT_LTK); (void)pop(&c, p, &n);
    blecore_conn_ltk(&c, ltk); (void)pop(&c, p, &n); c.enc_rx = true; c.enc_state = ENC_WAIT_START_RSP;
    { uint8_t x[5] = { (uint8_t)(0x06 ^ c.sk[0]), 0, 0, 0, 0 }; memset(x + 1, (uint8_t)(3 ^ c.rx_ctr ^ 0x5a), 4); blecore_conn_rx(&c, x, 3, 5); }
    assert(c.enc_event == 2 && c.enc_state == ENC_ON);

    /* as central (5.1.1): the host's update goes out as LL_CONNECTION_UPDATE_IND and our own events move at its instant, into the middle of the window */
    fresh(&c); c.central = true; c.latency = 0; { unsigned old = c.interval; uint16_t at = (uint16_t)(c.counter + 8u);
      blecore_conn_request_params(&c, 30, 80, 1, 500);
      assert(pop(&c, p, &n) && n == 12 && p[0] == 0x00 && p[1] == 1 && p[4] == 80 && p[6] == 1 && (p[8] | p[9] << 8) == 500 && (p[10] | p[11] << 8) == at && !c.proc_pending);
      while ((uint16_t)(c.counter + 1u) != at) { uint64_t e = c.entry; blecore_conn_end(&c, true, 0, 0); assert(c.interval == old && c.entry - e == 2500u * old); }
      uint64_t e = c.entry; blecore_conn_end(&c, true, 0, 0); assert(c.interval == 80 && c.latency == 1 && c.timeout == 500 && c.upd_applied && c.entry - e == 2500u * old + 1250u);
      e = c.entry; blecore_conn_end(&c, true, 0, 0); assert(c.entry - e == 2500u * 80u); }
    /* the peripheral's request: accepted with an update, refused with a reason; LL_PHY_RSP is answered with no change */
    fresh(&c); c.central = true; cq[3] = 24; ctl(&c, cq, 24); assert(c.cpr_ask); blecore_conn_params_reply(&c, true, 12, 24, 0, 200, 0); assert(pop(&c, p, &n) && n == 12 && p[0] == 0x00 && p[4] == 24 && c.upd_pending);
    fresh(&c); c.central = true; ctl(&c, cq, 24); blecore_conn_params_reply(&c, false, 0, 0, 0, 0, 0x3b); assert(pop(&c, p, &n) && n == 3 && p[0] == 0x11 && p[2] == 0x3b && !c.upd_pending);
    fresh(&c); c.central = true; blecore_conn_request_phy(&c, 1, 1); assert(pop(&c, p, &n) && p[0] == 0x16); { uint8_t pr[3] = { 0x17, 1, 1 }; ctl(&c, pr, 3); }
    assert(pop(&c, p, &n) && n == 5 && p[0] == 0x18 && !p[1] && !p[2] && c.phy_event && !c.proc_pending);
    /* as central (5.1.3.1): ENC_REQ, then ENC_RSP gives SK; plain START_ENC_REQ turns both directions on and is answered
     * encrypted; the encrypted START_ENC_RSP reports. No host data meanwhile. Nonce direction bit: 1 central to peripheral. */
    fresh(&c); c.central = true; memset(ltk, 0x11, sizeof ltk);
    { uint8_t rnd[8] = { 1,2,3,4,5,6,7,8 }; blecore_conn_start_enc(&c, rnd, 0x1234, ltk); }
    assert(pop(&c, p, &n) && n == 23 && p[0] == 0x03 && p[1] == 1 && p[9] == 0x34 && p[10] == 0x12 && p[11] == 0x40 /* SKDm */ && p[19] == 0x40 /* IVm */);
    assert(c.enc_state == ENC_WAIT_ENC_RSP && (c.proc_pending & PROC_ENC));
    { uint8_t d[4] = { 0 }; assert(!blecore_conn_tx(&c, 2, d, 4, true)); }
    { uint8_t r[13] = { 0x04, 0xc0,0xc1,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7, 0xd0,0xd1,0xd2,0xd3 }; ctl(&c, r, 13); }
    assert(c.enc_state == ENC_WAIT_START_REQ && c.skd[8] == 0xc0 && c.iv[4] == 0xd0 && c.sk[0] == (uint8_t)(0x11 ^ 0xc7) && !c.enc_rx && !c.enc_tx);
    { uint8_t r[1] = { 0x05 }; ctl(&c, r, 1); }
    assert(c.enc_rx && c.enc_tx && c.enc_state == ENC_WAIT_START_RSP && pop(&c, p, &n) && n == 1 && p[0] == 0x06);
    assert(blecore_conn_tx(&c, 3, p, 1, false) && c.tx_ctr == 1 && ccm_dir == 1);
    { uint8_t x[5] = { (uint8_t)(0x06 ^ c.sk[0]), 0, 0, 0, 0 }; memset(x + 1, (uint8_t)(3 ^ 0 ^ 0x5a), 4); ctl(&c, x, 5); }
    assert(ccm_dir == 0 && c.enc_state == ENC_ON && c.enc_event == 1 && !c.enc_err && !c.proc_pending && !pop(&c, p, &n));
    /* refused: LL_REJECT_IND (no LTK) or LL_REJECT_EXT_IND for ENC_REQ; back to plain with the peer's error */
    fresh(&c); c.central = true; { uint8_t rnd[8] = { 0 }; blecore_conn_start_enc(&c, rnd, 0, ltk); } (void)pop(&c, p, &n);
    { uint8_t r[2] = { 0x0d, 0x06 }; ctl(&c, r, 2); } assert(c.enc_state == ENC_OFF && c.enc_event == 1 && c.enc_err == 0x06 && !c.proc_pending);
    fresh(&c); c.central = true; { uint8_t rnd[8] = { 0 }; blecore_conn_start_enc(&c, rnd, 0, ltk); } (void)pop(&c, p, &n);
    { uint8_t r[3] = { 0x11, 0x03, 0x1a }; ctl(&c, r, 3); } assert(c.enc_state == ENC_OFF && c.enc_err == 0x1a);

    /* E114: several PDUs queued behind each other; MD only while another follows; control waits for an empty ring, host data for control replies */
    fresh(&c); c.interval = 100; { uint8_t d[20] = { 0 };
    assert(blecore_conn_tx(&c, 2, d, 20, false) && blecore_conn_tx(&c, 1, d, 20, false) && blecore_conn_tx(&c, 1, d, 10, true) && c.q_n == 3);
#if BLECORE_MD_POLICY == 1
    assert((blecore_em_r16(TXD(0) + 2) & 0x10) && (blecore_em_r16(TXD(1) + 2) & 0x10) && !(blecore_em_r16(TXD(2) + 2) & 0x10));   /* MD only while another PDU follows */
#elif BLECORE_MD_POLICY == 0
    assert((blecore_em_r16(TXD(0) + 2) & 0x10) && (blecore_em_r16(TXD(1) + 2) & 0x10) && (blecore_em_r16(TXD(2) + 2) & 0x10));      /* the default image: every queued PDU has MD */
#endif
    assert(!blecore_conn_tx(&c, 3, d, 2, false));                                   /* control only into an empty ring */
    blecore_conn_fire(&c); assert(c.q_act == 3 && blecore_em_r16(c.slot * 16u + 0xau) > c.dur_us);   /* the event is widened for the extra exchanges */
    blecore_em_w16(TXD(0), 0x8000u); blecore_em_w16(TXD(1), 0x8000u);                  /* the hardware sent two of the three */
    blecore_conn_end(&c, true, 100, 0); assert(c.sent_n == 2 && c.acl_done == 0 && c.q_n == 1 && c.q_head == 2 && c.unsent == 1 && !(blecore_em_r16(TXD(0) + 2) & 0x10));
    blecore_conn_fire(&c); assert(c.q_act == 1); blecore_em_w16(TXD(2), 0x8000u); blecore_conn_end(&c, true, 200, 0); assert(c.acl_done == 1 && !c.q_n);
    for (unsigned i = 0; i < TXQ_N; i++) { assert(blecore_conn_tx(&c, 1, d, 5, false)); } assert(!blecore_conn_tx(&c, 1, d, 5, false));   /* full ring */
    fresh(&c); llq_push(&c.llq, 3, d, 1); assert(!blecore_conn_tx(&c, 1, d, 5, false));
    /* E134: at 7.5 ms with 251-octet PDUs the window holds one exchange; the second PDU stays out of the ring (+0 empty) until the first is sent */
    fresh(&c); c.interval = 6; c.tx_octets = c.rx_octets = 251; c.dur_us = 3151; { static uint8_t big[247];
    assert(blecore_conn_tx(&c, 2, big, 247, true) && blecore_conn_tx(&c, 2, big, 247, true) && c.q_n == 2);
    blecore_conn_fire(&c); assert(c.q_act == 1 && !(blecore_em_r16(TXD(0)) & 0x8000u) && (blecore_em_r16(TXD(1)) & 0x8000u));
    blecore_em_w16(TXD(0), 0x8000u | TXD(1)); blecore_conn_end(&c, true, 100, 0); assert(c.sent_n == 1 && c.q_n == 1 && c.q_com == 0);
    blecore_conn_fire(&c); assert(c.q_act == 1 && !(blecore_em_r16(TXD(1)) & 0x8000u)); }
    }
    /* #94: the receive window stays wide until the first anchor, whatever the event number, and is narrow after it */
    fresh(&c); c.cs = 0x200; c.synced = false; c.counter = 3; blecore_conn_fire(&c);   /* a control structure clear of the entry table */ assert(blecore_em_r16(c.cs + 0x1au) == 0x0787u);
    c.synced = true; blecore_conn_fire(&c); assert(blecore_em_r16(c.cs + 0x1au) == 0x0045u || blecore_em_r16(c.cs + 0x1au) == 0x0046u);
    puts("conn host tests passed"); return 0;
}
