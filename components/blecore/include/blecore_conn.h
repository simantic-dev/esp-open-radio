/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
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
#include "blecore_llq.h"

#define TXQ_N 6u   /* TX descriptors in the ring */
#ifndef BLECORE_MD_POLICY
#define BLECORE_MD_POLICY 0   /* E114: 0 = every queued PDU has MD (the M4-M8 behaviour), 1 = MD on a PDU only while another is queued behind it, 2 = never */
#endif
#ifndef BLECORE_DUR_WIDEN
#define BLECORE_DUR_WIDEN 1   /* E114: 1 = the event window grows by the air time of the PDUs queued behind the first, 0 = the single-PDU window whatever is queued */
#endif
#ifndef BLECORE_COMMIT_QUOTA
#define BLECORE_COMMIT_QUOTA 1   /* E134: 1 = an event announces only as many queued PDUs as its window holds (the others stay out of the ring until a later event), 0 = all of them (E114) */
#endif
#ifndef BLECORE_ROOM_MARGIN_US
#define BLECORE_ROOM_MARGIN_US 2500   /* the event window is at most interval minus this */
#endif
#ifndef BLECORE_TXQ_MAX
#define BLECORE_TXQ_MAX TXQ_N /* E114: PDUs queued at once (1 = the M4-M8 depth) */
#endif

/* enc_state */
enum { ENC_OFF, ENC_WAIT_LTK, ENC_WAIT_START_RSP, ENC_ON, ENC_WAIT_ENC_RSP, ENC_WAIT_START_REQ };   /* the last two: as central */
/* proc_pending bits */
enum { PROC_VERSION = 1, PROC_FEATURES = 2, PROC_ENC = 4, PROC_LENGTH = 8, PROC_PHY = 16, PROC_CPR = 32 };

typedef struct {
    /* LLData, as received */
    uint32_t aa, crcinit;
    uint8_t  winsize, sca, hop;
    uint16_t winoffset, interval, latency, timeout;   /* 1.25 ms / 10 ms units */
    uint8_t  chmap[5];
    uint16_t cs;            /* control structure: CS1 (peripheral) or CS0 (central, E124/E165) */
    bool     central;
    /* the event program */
    uint64_t entry;         /* time of the next exchange-table entry, half-microseconds on the core's clock */
    uint32_t T;             /* the same as (half-slot, fine) */
    uint64_t resume;        /* nonzero: event 0 was a dummy; the central's real first entry time */
    uint16_t fine;
    uint16_t dur_us;        /* entry +a */
    uint16_t widen;         /* us this entry is earlier, and its window later, than the last anchor says: clock drift */
    uint16_t rxwin;         /* CS +0x1a of the event now running */
    uint16_t fire_dur;      /* entry +a as written for the event now running (wider than dur_us with several PDUs queued) */
    uint16_t counter;       /* CS1 +0x50 */
    bool     csa1;          /* the CONNECT_IND had ChSel=0: channel selection algorithm #1 (Vol 6 Part B 4.5.8.1) */
    bool     synced;        /* a central packet has been received since the CONNECT_IND, or since an update's instant */
    unsigned slot;          /* last exchange-table slot STARTed */
    /* M5/E97: LL control TX (blecore_conn_rx), the TX ring (E93) */
    uint8_t  txbuf_slot;     /* next free slot in the buffer pool, EM 0x1c00 stride 0x1b, wraps at 16 */
    /* TX ring of TXQ_N descriptors (E114): q_head is the oldest not yet sent, q_n are queued, q_act were queued when the running event started */
    uint8_t  q_head, q_n, q_act, q_com;   /* q_com: of the q_n, how many were announced (bit 15 of +0 cleared) and not yet marked sent */
    uint8_t  q_op[TXQ_N], q_kind[TXQ_N], q_len[TXQ_N];   /* LL opcode (0 data); 0 control / 1 host data / 2 last fragment of a host buffer; payload length */
    uint8_t  sent_n, acl_done;   /* of the last event: descriptors the hardware sent, host buffers completed */
    bool     version_sent;   /* our LL_VERSION_IND has been queued once */
    bool     peer_ver_valid; /* the peer's LL_VERSION_IND has been received */
    uint8_t  peer_ver; uint16_t peer_comp, peer_sub;
    blecore_llq_t llq;       /* LL control replies, sent ahead of ACL data, one per event */
    bool     endseen; uint16_t waitus;   /* E134 trace: EVTEND seen by the wait, and how long the wait took */
    unsigned unsent;         /* times a queued PDU was not sent by the end of its event and was announced again */
    bool     terminated;     /* LL_TERMINATE_IND was received */
    uint8_t  term_reason;
    /* E100: LL_CHANNEL_MAP_IND (opcode 0x01, no reply defined) received but not yet applied */
    uint8_t  pending_chmap[5];
    uint16_t chmap_instant;   /* connEventCount (== c->counter) at which to apply pending_chmap */
    bool     chmap_pending;
    uint16_t chmap_rx_at, chmap_applied_at;   /* bench: connEventCount when LL_CHANNEL_MAP_IND arrived and when it was applied */
    /* LL_CONNECTION_UPDATE_IND received, applied by blecore_conn_end for the event at upd_instant */
    uint8_t  upd_winsize; uint16_t upd_winoffset, upd_interval, upd_latency, upd_timeout, upd_instant;
    bool     upd_pending;
    bool     upd_applied;     /* new interval/latency/timeout are now in effect; the owner clears it after telling the host */
    bool     instant_passed;  /* a procedure PDU arrived with an instant already past: the owner ends the link, reason 0x28 */
    /* feature exchange (Vol 6 Part B 5.1.4): the peer's set, from its LL_FEATURE_REQ/RSP */
    uint8_t  peer_feat[8];
    bool     peer_feat_valid;
    uint8_t  feat_result;     /* 0 none, 1 done (peer_feat valid), 2 peer answered LL_UNKNOWN_RSP, 3 LL_REJECT_EXT_IND (feat_err) */
    uint8_t  feat_err;
    /* Data Length Extension (5.1.9): the effective maxima in force, 27 octets / 328 us until a length exchange raises them */
    uint16_t tx_octets, tx_time, rx_octets, rx_time;
    bool     len_changed;     /* effective values changed: the owner reports LE Data Length Change, then clears this */
    /* Connection Parameters Request (5.1.7): the central's request waiting for the host (cpr_in: min, max, latency, timeout), our own request's failure */
    uint16_t cpr_in[4];
    bool     cpr_ask;         /* the owner reports LE Remote Connection Parameter Request, or answers by itself if the event is off, then clears this */
    uint8_t  cpr_fail;        /* our request was refused: HCI status for LE Connection Update Complete; the owner clears it */
    /* PHY (5.1.10): the PHYs in force (LL bits, 1 = 1M, 2 = 2M, 4 = Coded), and an LL_PHY_UPDATE_IND waiting for its instant */
    uint8_t  phy_tx, phy_rx, phy_upd_tx, phy_upd_rx;
    uint16_t phy_instant;
    bool     phy_pending;
    uint8_t  phy_event;       /* 1 report LE PHY Update Complete (status 0), 2 same with status 0x1a (the peer refused); the owner clears it */
    /* Initiated procedures awaiting a reply (PROC_* bits); proc_left counts events down to the 40 s response timeout */
    uint8_t  proc_pending;
    uint32_t proc_left;
    bool     proc_timeout;
    /* encryption (Vol 6 Part B 5.1.3, Part E): software AES-CCM on the data PDUs; the host owns the LTK */
    uint8_t  enc_state;       /* ENC_* */
    bool     enc_rx, enc_tx;  /* decrypt received / encrypt sent data PDUs */
    bool     pausing;         /* LL_PAUSE_ENC_REQ seen: the next start reports a key refresh */
    bool     ltk_req;         /* the owner asks the host for the LTK (enc_rand, enc_ediv), then clears this */
    uint8_t  enc_event;       /* 1 Encryption Change (on, or off with enc_err), 2 Key Refresh Complete, 3 Encryption Change (off, pause); owner clears */
    uint8_t  enc_err;         /* as central: why the peer refused LL_ENC_REQ */
    uint8_t  enc_rand[8]; uint16_t enc_ediv;
    uint8_t  skd[16], iv[8], sk[16];
    uint64_t tx_ctr, rx_ctr;  /* packetCounter, one per direction (39 bit) */
#ifdef BLECORE_TRACE
    uint8_t  op_rx[32], op_tx[32];   /* bench: LL control opcodes seen / sent, saturating */
    uint16_t tq_nidx[TXQ_N], tq_ctr[TXQ_N], tr_ptr0, tr_cs0;   /* tr_*: CS1 +0x1c and +0x00 as the event started, before the writes of blecore_conn_fire */
    uint16_t tq_dummy;   /* E134: per queued PDU, the notification index in its payload (0xffff: none) and its packet counter (0xffff: not encrypted) */
    uint8_t  r01_hdr, r01_len, r01_pdu[12]; uint16_t r01_at;   /* bench: the last LL opcode 1 seen */
    uint8_t  mic_hdr, mic_len; uint64_t mic_ctr; uint8_t mic_tail[8];   /* bench: the PDU a MIC failure was reported for */
#endif
#ifdef BLECORE_EVCAP
    uint16_t ec_nidx[TXQ_N], ec_ctr[TXQ_N];   /* per queued PDU: notification index in its payload (0xffff none), packet counter (0xffff plain) */
#endif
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
bool blecore_conn_start(blecore_conn_t *c, const uint8_t *pdu, uint8_t hdr_lo, uint32_t rx_hs, uint16_t rx_fine, unsigned slot);

/* Central (E124/E165): the core sent the CONNECT_IND carrying `ll` (LLData, 22 octets) after the ADV_IND received at (adv_hs,
 * adv_fine) with `adv_len` payload octets. Programs CS0 and the TX ring, arms the first event. False if its anchor is already too close. */
bool blecore_conn_start_central(blecore_conn_t *c, const uint8_t ll[22], uint32_t adv_hs, uint16_t adv_fine, uint8_t adv_len);
/* The LLData of a CONNECT_IND into `c`; false if a value is out of range. */
bool blecore_conn_parse(blecore_conn_t *c, const uint8_t ll[22]);

/* Peripheral: true if this event's start is already past. An entry programmed then never runs and blocks every later one, so a dummy
 * listen just ahead of now is armed instead (it advances the channel sequence) and the central's schedule resumes after it. */
bool blecore_conn_late(blecore_conn_t *c);

/* The timer-fire handler: per-event CS1 fields, the entry for this event, START. */
unsigned blecore_conn_fire(blecore_conn_t *c);

/* Move a waiting LL reply into the TX ring, encrypted if the link is. Call before waiting for the event: it takes about 650 us on the S3. */
void blecore_conn_queue_reply(blecore_conn_t *c);

/* The event-end handler. If a central packet arrived this event pass its RX
 * timestamp: the next entry is re-anchored on it; otherwise the window widens. */
void blecore_conn_end(blecore_conn_t *c, bool got_rx, uint32_t rx_hs, uint16_t rx_fine);
/* Vol 6 Part B 5.1.3.1: packets received after the peripheral sent LL_START_ENC_REQ are encrypted, also within the same event. Call before delivering the nth reception of an event. */
void blecore_conn_enc_rx_check(blecore_conn_t *c, unsigned nth_rx);

/* E97/E102: handle one RX descriptor's payload from a connection event. `hdr`
 * is the descriptor's data-PDU header byte (LLID bits 0-1, NESN 2, SN 3, MD
 * 4), `len` its payload length. LLID 1 (continuation) is ignored. LLID 2
 * (start of an L2CAP PDU): only CID 0x0004 (ATT) is decoded -- opcode
 * ATT_EXCHANGE_MTU_REQ (0x02) gets ATT_EXCHANGE_MTU_RSP (server MTU 23);
 * any other ATT request (even opcode 0x04..0x1a) gets ATT_ERROR_RSP,
 * Attribute Not Found; everything else on CID 0x0004, and any other CID, is
 * ignored. LLID 3 (LL control): LL_VERSION_IND and LL_FEATURE_REQ get queued
 * replies (blecore_conn_fire sends the queued PDU on the following event);
 * LL_CHANNEL_MAP_IND (0x01) and LL_CONNECTION_UPDATE_IND (0x00) store the new
 * parameters and instant for blecore_conn_fire / blecore_conn_end to apply, no
 * reply (the spec defines none); LL_FEATURE_REQ/RSP, LL_LENGTH_REQ (answered at
 * 27 octets), LL_PHY_REQ (1M both ways), LL_PING_REQ, LL_ENC_REQ,
 * LL_START_ENC_RSP and LL_PAUSE_ENC_REQ are answered (encryption: see
 * blecore_conn_ltk); anything else gets LL_UNKNOWN_RSP. With enc_rx set the
 * payload is decrypted first and a bad MIC ends the link (reason 0x3d). LL_TERMINATE_IND sets `terminated`/`term_reason`
 * and is not replied to. Returns `c->terminated`. */
bool blecore_conn_rx(blecore_conn_t *c, const uint8_t *pdu, uint8_t hdr, uint8_t len);

/* M6: when set, LLID 1/2 payloads (L2CAP, i.e. ACL data) go to this hook and the
 * built-in ATT stub above is bypassed. NULL (default) keeps the stub, which
 * examples/peripheral relies on. LL control PDUs are always handled here. */
extern void (*blecore_conn_acl_rx)(uint8_t llid, const uint8_t *pdu, uint8_t len);
/* M6: queue one PDU for the next event (LLID 1/2 = host data, 3 = LL control, <= 27 bytes; `last`: final fragment of a host buffer). False if the ring is full (control: not empty), or (host data only) LL control replies are waiting: those go first and the
 * caller keeps its data and retries. LL replies from blecore_conn_rx wait in c->llq and are moved to a
 * TX descriptor by blecore_conn_queue_reply, so they can never overwrite a queued PDU. */
bool blecore_conn_tx(blecore_conn_t *c, uint8_t llid, const uint8_t *payload, uint8_t len, bool last);

/* The host answered LE Long Term Key Request: ltk (16 bytes, LSO first as on HCI) or NULL for the negative reply.
 * Derives the session key and queues LL_START_ENC_REQ, or rejects the LL_ENC_REQ (PIN or Key Missing). */
void blecore_conn_ltk(blecore_conn_t *c, const uint8_t *ltk);
/* As central (Vol 6 Part B 5.1.3.1): send LL_ENC_REQ; enc_event reports the result. */
void blecore_conn_start_enc(blecore_conn_t *c, const uint8_t rand[8], uint16_t ediv, const uint8_t ltk[16]);
/* Start an initiated procedure's 40 s response timer (set by PROC_* bit); stopped when the reply arrives. */
void blecore_conn_proc_begin(blecore_conn_t *c, uint8_t proc);
/* LL_PERIPHERAL_FEATURE_REQ, unless the peer's features are already known (feat_result then says so). */
void blecore_conn_request_features(blecore_conn_t *c);
/* Data Length Extension: send LL_LENGTH_REQ asking for `octets` (27..251) in both directions. */
/* PHY: send LL_PHY_REQ for the given LL PHY masks (already limited to BLECORE_PHY_MASK). */
void blecore_conn_request_phy(blecore_conn_t *c, uint8_t tx, uint8_t rx);
/* Connection Parameters Request: ours to the central (LE Connection Update), and our answer to the central's (accept with the given
 * values, or refuse with an HCI error code). */
void blecore_conn_request_params(blecore_conn_t *c, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to);
void blecore_conn_params_reply(blecore_conn_t *c, bool accept, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to, uint8_t reason);
void blecore_conn_request_length(blecore_conn_t *c, uint16_t octets);

/* RX status word: bit 0 is the miss marker, the buffer holds an older packet (E98b, E110). Bit 3 marks a reception the core refused (E145):
 * the peer sends it again under the same SN, so it must not count even when it is empty (E282). */
static inline bool blecore_rx_good(uint16_t own)
{
#ifdef BLECORE_DROP_BADRX
    return !(own & 9u);
#else
    return !(own & 1u);
#endif
}

/* Vol 6 Part B 4.5.9: a received PDU (empty ones included) is new iff its SN equals our NESN; accepting it flips NESN. */
static inline bool blecore_rx_is_new(uint8_t *nesn, uint8_t hdr_lo)
{
    if (((hdr_lo >> 3) & 1u) != *nesn) { return false; }
    *nesn ^= 1u;
    return true;
}

#ifdef BLECORE_TRACE   /* E134: one record per connection event: the TX ring as the event ended and each PDU that was announced for it */
#define BLECORE_PDULOG_N 512u
struct blecore_pdurec { uint16_t cev; uint8_t qact, qn, sent, nrx, endseen; uint16_t waitus; uint16_t ptr0, cs0, ptr; uint8_t idx[6]; uint16_t hdr[6], nidx[6], ctr[6], ring[TXQ_N], rxh[6], rxo[6], rxg[6]; uint16_t dw[6][7]; uint16_t cs[41]; };
extern struct blecore_pdurec blecore_pdulog[BLECORE_PDULOG_N]; extern unsigned blecore_pdulog_n;
#endif

#ifdef BLECORE_EVCAP   /* E142: RAM-only per-event capture, plain stores in the event path, printed by blecore_evcap_dump after the link is down (OPENBLE_EVCAP=1 at build time) */
#define BLECORE_EVCAP_N 1024u
struct blecore_evrec {   /* 96 bytes, little endian; tools/evcap_decode.py has the same layout */
    uint16_t cev, rsv; uint32_t T;
    uint16_t ptr0, cs18_0, ptr1;                       /* CS1 +0x1c and +0x18 as the fire began, CS1 +0x1c at the end */
    uint8_t  q0[4], q1[4];                             /* q_head,q_n,q_com,q_act after the announce / after the marks were taken */
    uint8_t  sent_n, nrx;
    struct { uint8_t idx, rsv; uint16_t w0f, hdr, nidx, ctr, w0e; } d[3];   /* announced descriptors: +0 after the announce, header word, notification index, counter, +0 at the end */
    struct { uint16_t own; uint8_t hdr, len; uint16_t t; uint8_t fl, rsv; } r[4];   /* RX descriptors: status word, header byte, length, us after the entry, fl: 1 mirror_new, 2 deliver, 4 s_nesn after, 8 SN rule new */
};
void blecore_evcap_rx(blecore_conn_t *c, uint16_t own, uint8_t hdr, uint8_t len, uint32_t hs, uint16_t fine, uint8_t fl);
void blecore_evcap_rxt(blecore_conn_t *c, uint16_t own, uint16_t hdr, uint16_t ptr, const uint8_t *em, uint32_t hs, uint8_t mirror_new);   /* E145: every RX descriptor, idle events too */
void blecore_evcap_snap(blecore_conn_t *c);   /* E147 */
void blecore_evcap_micfail(void);
void blecore_evcap_badrx(blecore_conn_t *c, uint16_t own, uint16_t hdr, uint32_t hs, uint8_t dropped);   /* E146 */
void blecore_evcap_reset(void);
void blecore_evcap_dump(void);
void blecore_evcap_dump_idle(void);
#endif
