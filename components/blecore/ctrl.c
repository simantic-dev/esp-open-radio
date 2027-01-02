/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* The task that owns the radio: one role at a time (idle, advertising, scanning,
 * one connection), driven by what HCI asked for in hci.c.
 *
 * The event loops are those of examples/scan and examples/peripheral (E81-E108),
 * minus the measurement prints, plus: sleeping instead of spinning between
 * events so the host runs, and ACL data in and out of the connection.
 * The task blocks (esp_timer + task notification) until BLECORE_WAKE_MARGIN_US before an event and only
 * spins that last stretch.
 * shortcut: one connection, one ACL buffer, advertising stops when it connects
 * (as HCI says) -- upgrade when the core can do more than one at once.
 */
#include "blecore_mark.h"
#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_attr.h"
#include "esp_system.h"

#include "esp_phy_init.h"
#include "blecore.h"
#include "blecore_adv.h"
#include "blecore_scan.h"
#include "blecore_conn.h"
#include "blecore_hci.h"
#ifdef BLECORE_GEN2
#include "gen2.h"
#else
#include "blecore_regs.h"
#endif
#include "hci_priv.h"

#ifndef BLECORE_CTRL_PRIO
#define BLECORE_CTRL_PRIO (configMAX_PRIORITIES - 3)   /* above the NimBLE host task, so an event is never preempted */
#endif
/* How long before an event the task wakes and starts spinning on INTRAW. NOT a measurement: the old
 * 2.5 ms was a guess too. It must exceed esp_timer's task-dispatch latency plus one FreeRTOS switch
 * (tens of us on a C3 at 160 MHz); 400 us leaves ample room and still lets the host run for all but
 * the last 0.4 ms. Silicon experiment: find the smallest value with no late wake (docs/silicon-test-plan.md). */
#ifndef BLECORE_WAKE_MARGIN_US
#define BLECORE_WAKE_MARGIN_US 400
#endif
/* Simulator images only (tools/sim_images.sh): pause between two looks at INTRAW, which the simulator skips. Not for boards:
 * with 5 us an ESP32-S3 failed 3 of 13 runs against a stock central, without it 0 of 11. */
#ifndef BLECORE_POLL_US
#define BLECORE_POLL_US 0
#endif
/* Queueing a 251-octet PDU takes up to 1.4 ms of CCM (E110); not started closer to the event than this. */
#define BLECORE_PUMP_MIN_US 3000
#define EM_DESCLIST 0x1000u
#define N_DESC      10u

enum { MODE_IDLE, MODE_ADV, MODE_SCAN, MODE_CONN, MODE_INIT };
static volatile int  s_mode;
static volatile bool s_want_adv, s_want_scan, s_want_init, s_reset, s_conn_up, s_disc_req;
static volatile uint8_t s_disc_reason;
static volatile bool s_conn_ver_valid, s_rv_req, s_rf_req, s_ltk_new, s_ltk_neg;
static uint8_t s_ltk[16];
static volatile bool s_enc_start;   /* as central: LE Start Encryption, s_ltk + s_enc_rand/s_enc_ediv */
static uint8_t s_enc_rand[8]; static uint16_t s_enc_ediv;
static volatile uint8_t s_phy_req_tx, s_phy_req_rx;   /* LE Set PHY: LL masks to ask for, 0 = nothing pending */
static volatile bool s_cu_req, s_cpr_ans, s_cpr_ok; static uint16_t s_cu[4];   /* LE Connection Update: min, max, latency, timeout; the host's answer to a remote request */
static volatile uint8_t s_cpr_reason;
static volatile uint16_t s_dl_req;   /* LE Set Data Length asked for this many octets: send LL_LENGTH_REQ */
static volatile uint8_t s_rv_ver; static volatile uint16_t s_rv_comp, s_rv_sub;
/* Host data (E114): HCI_ACL_BUFS buffers the host holds credits for. The host task fills s_hq at s_hq_w, the controller task drains it at s_hq_r
 * (each side writes its own index), sending the head entry in pieces (s_hq_off octets so far) when the link takes fewer octets than it holds. */
static struct { uint8_t llid, len, data[HCI_ACL_MAX]; } s_hq[HCI_ACL_BUFS];
static volatile unsigned s_hq_w, s_hq_r; static uint8_t s_hq_off;
static bool s_local_term;
/* host buffers sent whose acknowledgement is awaited: the connection event each went out in */
static unsigned s_ackq[HCI_ACL_BUFS], s_ackq_r, s_ackq_n;
static blecore_conn_t s_conn;
static struct { unsigned seen, started, rejected, late; } s_ci;   /* every CONNECT_IND the advertiser received, and what became of it (printed off the connect path: a printf there would make the start late) */
static TaskHandle_t s_task;
static esp_timer_handle_t s_wake;

static void wake_cb(void *arg) { (void)arg; xTaskNotifyGive(s_task); }
static void kick(void) { if (s_task) { xTaskNotifyGive(s_task); } }
/* Block until `us` pass or something calls kick(). */
static void sleep_us(int64_t us)
{
    esp_timer_stop(s_wake);
    esp_timer_start_once(s_wake, (uint64_t)us);
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(us / 1000) + 2);   /* the tick bound only covers a lost timer */
}

/* ---- host-facing requests (hci.c calls these from the host task) ---- */
uint8_t ctrl_adv_enable(bool on)
{
    if (!on) { s_want_adv = false; kick(); return 0; }
    if (s_mode == MODE_CONN || s_want_scan || s_want_init) { return 0x0c; }   /* Command Disallowed: one role at a time */
    s_want_adv = true; return 0;
}
uint8_t ctrl_scan_enable(bool on)
{
    if (!on) { s_want_scan = false; kick(); return 0; }
#ifdef BLECORE_GEN2
    return 0x0c;   /* gen2.c is a peripheral only */
#endif
    if (s_mode == MODE_CONN || s_want_adv || s_want_init) { return 0x0c; }
    s_want_scan = true; return 0;
}
static uint8_t s_init_peer[6], s_init_ptype; static uint16_t s_init_p[3];   /* LE Create Connection: peer (HCI order), interval, latency, timeout */
uint8_t ctrl_create_conn(const uint8_t peer[6], uint8_t peer_type, uint16_t interval, uint16_t latency, uint16_t timeout)
{
#ifdef BLECORE_GEN2
    return 0x0c;   /* as for scanning */
#endif
    if (s_mode == MODE_CONN || s_want_adv || s_want_scan || s_want_init) { return 0x0c; }
    memcpy(s_init_peer, peer, 6); s_init_ptype = peer_type; s_init_p[0] = interval; s_init_p[1] = latency; s_init_p[2] = timeout;
    s_want_init = true; kick(); return 0;
}
uint8_t ctrl_create_cancel(void)
{
    if (!s_want_init) { return 0x0c; }   /* ponytail: a CONNECT_IND sent just before the cancel still reports a connection */
    s_want_init = false; kick(); return 0;
}
uint8_t ctrl_disconnect(uint16_t handle, uint8_t reason)
{
    if (handle != HCI_HANDLE || !s_conn_up) { return 0x02; }
    if (s_disc_req) { return 0x0c; }
    s_disc_reason = reason; s_disc_req = true; return 0;
}
uint8_t ctrl_acl_tx(uint8_t llid, const uint8_t *data, uint8_t len)
{
    if (!s_conn_up) { return 0x02; }
    if (s_hq_w - s_hq_r >= HCI_ACL_BUFS) { return 0x0c; }
    typeof(s_hq[0]) *e = &s_hq[s_hq_w % HCI_ACL_BUFS];
    memcpy(e->data, data, len); e->len = len; e->llid = llid; s_hq_w++; kick(); return 0;
}
bool ctrl_conn_up(uint16_t handle) { return handle == HCI_HANDLE && s_conn_up; }
uint8_t ctrl_read_remote_version(uint16_t handle, bool *ready, uint8_t *ver, uint16_t *comp, uint16_t *sub)
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    *ready = s_conn_ver_valid; *ver = s_rv_ver; *comp = s_rv_comp; *sub = s_rv_sub;
    if (!*ready) { s_rv_req = true; }
    return 0;
}
uint8_t ctrl_read_remote_features(uint16_t handle, bool *ready, uint8_t feat[8])
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    *ready = s_conn.peer_feat_valid; memcpy(feat, s_conn.peer_feat, 8);
    if (!*ready) { s_rf_req = true; }
    return 0;
}
uint8_t ctrl_set_data_len(uint16_t handle, uint16_t octets)
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    s_dl_req = octets; return 0;
}
uint8_t ctrl_conn_update(uint16_t handle, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to)
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    if (!s_conn.central && s_conn.peer_feat_valid && !(s_conn.peer_feat[0] & 2u)) { return 0x1a; }   /* the central lacks the Connection Parameters Request procedure; the host falls back to L2CAP */
    if ((s_conn.proc_pending & PROC_CPR) || s_cu_req || s_conn.upd_pending) { return 0x0c; }
    s_cu[0] = imin; s_cu[1] = imax; s_cu[2] = lat; s_cu[3] = to; s_cu_req = true; return 0;
}
uint8_t ctrl_cpr_reply(uint16_t handle, const uint16_t *v, uint8_t reason)
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    if (!s_conn.cpr_ask || s_cpr_ans) { return 0x0c; }
    if (v) { memcpy(s_cu, v, sizeof s_cu); }   /* the central's request is answered with these (the host may have changed them) */
    s_cpr_ok = v != NULL; s_cpr_reason = reason; s_cpr_ans = true; return 0;
}
uint8_t ctrl_set_phy(uint16_t handle, uint8_t tx, uint8_t rx)
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    s_phy_req_tx = tx; s_phy_req_rx = rx; return 0;
}
uint8_t ctrl_read_phy(uint16_t handle, uint8_t *tx, uint8_t *rx)
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    *tx = s_conn.phy_tx; *rx = s_conn.phy_rx; return 0;
}
/* Core Vol 4 Part E 7.8.20: the map of the last received CONNECT_IND or LL_CHANNEL_MAP_IND, so a map that is
 * received but not yet at its instant is the one to report. */
uint8_t ctrl_read_chan_map(uint16_t handle, uint8_t map[5])
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    memcpy(map, s_conn.chmap_pending ? s_conn.pending_chmap : s_conn.chmap, 5); return 0;
}
uint8_t ctrl_ltk_reply(uint16_t handle, const uint8_t *ltk)
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    if (s_ltk_new) { return 0x0c; }
    if (ltk) { memcpy(s_ltk, ltk, 16); }
    s_ltk_neg = !ltk; s_ltk_new = true; return 0;
}
uint8_t ctrl_start_enc(uint16_t handle, const uint8_t rand[8], uint16_t ediv, const uint8_t ltk[16])
{
    if (!ctrl_conn_up(handle)) { return 0x02; }
    if (!s_conn.central) { return 0x0c; }
    if (s_enc_start || s_ltk_new || s_conn.enc_state != ENC_OFF) { return 0x0c; }   /* re-encryption is not implemented */
    memcpy(s_ltk, ltk, 16); memcpy(s_enc_rand, rand, 8); s_enc_ediv = ediv; s_enc_start = true; return 0;
}
void ctrl_reset(void)
{
    s_reset = true; kick();
    for (int i = 0; s_reset && i < 1000; i++) { vTaskDelay(1); }
}

/* ---- waiting ---- */
static bool stop_wanted(void)
{
    return s_reset || (s_mode == MODE_ADV && !s_want_adv) || (s_mode == MODE_SCAN && !s_want_scan) || (s_mode == MODE_INIT && !s_want_init);
}

/* 1 = the timer fired, 0 = `timeout_us` passed, -1 = asked to stop. Blocks until
 * BLECORE_WAKE_MARGIN_US before EVTNEXT (the host runs meanwhile), then spins. */
static bool conn_pump(int64_t deadline_us);
#ifdef BLECORE_GEN2
static int64_t wake_time(int64_t t0) { (void)t0; return blecore_g2_conn_open_us(&s_conn) - BLECORE_WAKE_MARGIN_US; }
/* Sleep until shortly before the receiver has to open; blecore_g2_conn_event spins the rest. */
static bool wait_open(void)
{
    int64_t wake = wake_time(0);
    for (int64_t t; (t = esp_timer_get_time()) < wake; ) {
        if (stop_wanted()) { return false; }
        if (wake - t > BLECORE_PUMP_MIN_US && conn_pump(wake)) { continue; }
        sleep_us(wake - t);
    }
    return true;
}
#else
/* When the task should start spinning for the event the timer is armed for, on esp_timer's clock. */
static int64_t wake_time(int64_t t0)
{
    blecore_time_t now; blecore_time_now(&now);
    int32_t rem = (int32_t)((blecore_rd(BLECORE_O_EVTNEXT) - now.halfslot) << 5) >> 5;   /* 27-bit signed half-slots */
    return t0 + (int64_t)rem * 312 - BLECORE_WAKE_MARGIN_US;
}

static int wait_fire(uint32_t timeout_us)
{
    int64_t t0 = esp_timer_get_time();
    int64_t wake = wake_time(t0);
    for (int64_t t; (t = esp_timer_get_time()) < wake; ) {
        if (stop_wanted()) { return -1; }
        if (t - t0 > timeout_us) { return 0; }
        if (s_mode == MODE_CONN && wake - t > BLECORE_PUMP_MIN_US && conn_pump(wake)) { continue; }   /* host data that arrived while waiting (E114); the clock is read again, queueing took time */
        sleep_us(wake - t);
    }
    for (;;) {
        if (blecore_rd(BLECORE_O_INTRAWSTAT) & BLECORE_INT_EVT) { return 1; }
        if (esp_timer_get_time() - t0 > timeout_us) { return 0; }
        if (stop_wanted()) { return -1; }
        if (BLECORE_POLL_US) { esp_rom_delay_us(BLECORE_POLL_US); }
    }
}

static uint32_t wait_end(uint32_t us)
{
    uint32_t seen = 0; int64_t t0 = esp_timer_get_time();
    for (;;) {
        uint32_t p = blecore_rd(BLECORE_O_INTRAWSTAT); seen |= p;
        if ((p & BLECORE_INT_EVTEND) || esp_timer_get_time() - t0 > us) { return seen; }
        if (BLECORE_POLL_US) { esp_rom_delay_us(BLECORE_POLL_US); }
    }
}

/* Leave a role: move the timer out of reach and let any running event finish
 * (E103-E105: otherwise a stale fire leaves EVTEND out of phase for good). */
static void quiesce(uint16_t dur_us, unsigned slot)
{
    blecore_time_t t; blecore_time_now(&t);
    uint32_t intraw = blecore_rd(BLECORE_O_INTRAWSTAT);
    uint8_t status = blecore_em_ptr(slot * 16u)[0];
    blecore_wr(BLECORE_O_EVTNEXT, (t.halfslot + 0x100000u) & BLECORE_BASETIME_MASK);
    if (intraw & BLECORE_INT_EVT) { blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT); }
    if ((intraw & BLECORE_INT_EVT) || status == 0x12u) {
        if (wait_end(dur_us + 20000u) & BLECORE_INT_EVTEND) { blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND); }
    }
}

/* ---- RX descriptor ring (E85, E94, E97, E98b) ---- */
typedef struct { unsigned n; uint32_t hs; uint16_t fine; bool anchor_valid, connect_ind; uint8_t pdu[40], hdr_lo, len;
#ifdef BLECORE_TRACE
    uint16_t dbg[4][3], hl[6], ho[6], hg[6]; uint64_t last_ts;
#endif
} rx_t;
static unsigned s_desc, s_empty = N_DESC - 1u;
/* Silicon (E109): an event that runs its exchange twice (n >= 4 descriptors) can deliver the central's PDU twice. */
static unsigned s_ev, s_dups, s_resync_log, s_badop_log; static uint8_t s_nesn; static int s_last_sn = -1;   /* the NESN we owe the peer (Vol 6 Part B 4.5.9): a PDU is new iff its SN equals it */

static bool drain_rx(rx_t *r, blecore_conn_t *conn)
{
    const uint8_t *em = blecore_em_ptr(0);
    r->n = 0; r->connect_ind = false; r->anchor_valid = false;
    bool terminated = false;
    MARK_HI(MARK_RX);
    for (unsigned scanned = 0; scanned < N_DESC; scanned++) {
        uint32_t d = EM_DESCLIST + s_desc * 0x14u;
        uint16_t own = blecore_em_r16(d + 2u), ptr = blecore_em_r16(d + 0x12u);
        if ((own & 0x8000u) || !ptr) { break; }
        uint16_t hdr = blecore_em_r16(d + 4u);
        if (!r->anchor_valid && !(own & 1u)) {   /* E98b: anchor on the first real reception, bit0 = miss marker */
            r->hs = blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16;
            r->fine = blecore_em_r16(d + 0xcu) & 0x3ffu;
            r->anchor_valid = true;
        }
        uint8_t len = (uint8_t)(hdr >> 8);   /* up to 255 with a MIC */
#ifdef BLECORE_TRACE
        if (r->n < 4u) { r->dbg[r->n][0] = hdr; r->dbg[r->n][1] = own; r->dbg[r->n][2] = blecore_em_r16(d + 8u); }
        { uint64_t ts = (uint64_t)(blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16) * 625u + (624u - (blecore_em_r16(d + 0xcu) & 0x3ffu)); if (r->n < 6u) { r->hg[r->n] = r->n ? (uint16_t)((ts - r->last_ts) / 2u) : 0u; } r->last_ts = ts; }
        if (r->n < 6u) { r->ho[r->n] = own; r->hl[r->n] = (uint16_t)((hdr & 0xffu) | (own & 1u ? 0x100u : 0u) | (uint16_t)(len << 9)); }
#endif
        if (conn && (own & 8u)) { MARK_PULSE(); }
        if ((hdr & 0x0fu) == 5u && len == 34u) { r->connect_ind = true; }
        r->hdr_lo = (uint8_t)(hdr & 0xffu); r->len = len; memcpy(r->pdu, em + ptr, len > sizeof r->pdu ? sizeof r->pdu : len);   /* only a CONNECT_IND needs a copy */
#ifdef BLECORE_EVCAP
#ifdef BLECORE_DROP_BADRX
        if (conn && (own & 9u)) { blecore_evcap_rxt(conn, own, hdr, ptr, em, blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16, 0); }   /* miss marker and bad reception: logged too */
#else
        if (conn && (own & 1u)) { blecore_evcap_rxt(conn, own, hdr, ptr, em, blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16, 0); }
#endif
#endif
#ifdef BLECORE_EVCAP
        if (conn && (own & 8u)) { blecore_evcap_badrx(conn, own, hdr, blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16,
#ifdef BLECORE_DROP_BADRX
            1
#else
            0
#endif
            ); }
#endif
        if (conn && blecore_rx_good(own)) {   /* E97: every descriptor that holds a reception. Bit 0 of the status word is the miss marker (E98b): such a descriptor still holds the previous packet of its buffer, which under encryption is a MIC failure (E110: hdr 0x21, 128 octets, run827) */
            /* new iff its SN differs from the previous accepted PDU's: self-heals if a descriptor was ever missed (a mirrored NESN then drops every later PDU, which the core has already acknowledged) */
            uint8_t sn = (r->hdr_lo >> 3) & 1u;
            bool is_new = s_last_sn < 0 || sn != s_last_sn;
            s_last_sn = sn;
            bool mirror_new = blecore_rx_is_new(&s_nesn, r->hdr_lo);
            if (mirror_new != is_new && s_resync_log < 8u) { s_resync_log++; printf("nesn-resync mirror=%d sn-rule=%d len=%u sn=%u nesn=%u ev=%u\n", mirror_new, is_new, len, sn, s_nesn, s_ev); }
#ifdef BLECORE_EVCAP
            blecore_evcap_rx(conn, own, r->hdr_lo, len, blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16, blecore_em_r16(d + 0xcu) & 0x3ffu, (uint8_t)((mirror_new ? 1u : 0u) | (len && mirror_new ? 2u : 0u) | (s_nesn ? 4u : 0u) | (is_new ? 8u : 0u)));
#endif
#ifdef BLECORE_EVCAP
            blecore_evcap_rxt(conn, own, hdr, ptr, em, blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16, mirror_new);
#endif
            is_new = mirror_new;   /* DIAGNOSTIC: the old rule decides again; the print above fires when the SN rule would have disagreed */
            if (!is_new) { s_dups++; }
            bool deliver = len && is_new;
            if (deliver && !conn->enc_rx && (r->hdr_lo & 3u) == 3u && em[ptr] > 0x30u && s_badop_log < 8u) { s_badop_log++; printf("rx-badop: own %04x hdr %04x len %u b0..3 %02x %02x %02x %02x sn %u mirror %u ev %u d %u\n", own, hdr, len, em[ptr], em[ptr + 1u], len > 2u ? em[ptr + 2u] : 0u, len > 3u ? em[ptr + 3u] : 0u, (r->hdr_lo >> 3) & 1u, s_nesn, s_ev, s_desc); }
            if (deliver) {
                blecore_conn_enc_rx_check(conn, r->n);
                if (blecore_conn_rx(conn, em + ptr, r->hdr_lo, len)) { terminated = true;
#ifdef BLECORE_TRACE
                    printf("rx terminate: own %04x hdr %04x len %u\n", own, hdr, len);
#endif
                }
            }
        }
        /* free (E85) */
        blecore_em_w16(d + 0x12u, 0);
        blecore_em_w16(d, blecore_em_r16(d) | 0x8000u);
#ifdef BLECORE_RXSTAT8000   /* E157 idea C: the vendor idle ring reads 0x8000 (E156) */
        blecore_em_w16(d + 2u, 0x8000u);
#else
        blecore_em_w16(d + 2u, 0x9000u);
#endif
        uint32_t e = EM_DESCLIST + s_empty * 0x14u;
        blecore_em_w16(e + 0x12u, ptr);
        blecore_em_w16(e, blecore_em_r16(e) & 0x7fffu);
        s_empty = s_desc; s_desc = (s_desc + 1u) % N_DESC; r->n++;
    }
    blecore_em_publish();
    MARK_LO(MARK_RX);
    return terminated;
}

#endif

/* ---- connection ---- */

static void acl_to_host(uint8_t llid, const uint8_t *pdu, uint8_t len) { hci_ev_acl_rx(llid, pdu, len); }

#ifdef BLECORE_TRACE   /* silicon bench: one record per connection event, dumped by the example (OPENBLE_TRACE=1 at build time) */
unsigned blecore_ctrl_dups(void) { return s_dups; }
bool blecore_pdulog_dump;   /* E134: set by the example at a disconnect; printing the log while the link runs at 7.5 ms drops the link */

/* Bench trace: one record per connection event (tx kind, up to 2 RX descriptors' header word and OWN word). */
#define TRACE_N 64
static struct { uint16_t cev, d[4][3], pend, ring[7]; uint8_t tx, n, anchor, nocp, sd, se; int16_t late; uint8_t endseen; } s_tr[TRACE_N]; static unsigned s_trn;
void blecore_trace_dump(void (*out)(const char *line, void *a), void *a)
{
    { static unsigned pd; char q[420];   /* E134: PDU log. P cev act/queued/sent | ring +0 words | per announced PDU idx:header:notification:counter | rx: hdr (bit 8 = miss) len */
      if (!blecore_pdulog_dump) { pd = blecore_pdulog_n; }
      else if (blecore_pdulog_n - pd > BLECORE_PDULOG_N) { pd = blecore_pdulog_n - BLECORE_PDULOG_N; }
      for (; pd != blecore_pdulog_n; pd++) {
        struct blecore_pdurec *R = &blecore_pdulog[pd % BLECORE_PDULOG_N]; int k = snprintf(q, sizeof q, "P%u %u/%u/%u E%u/%u %04x>%04x/%04x |", R->cev, R->qact, R->qn, R->sent, R->endseen, R->waitus, R->ptr0, R->ptr, R->cs0);
        for (unsigned j = 0; j < TXQ_N; j++) { k += snprintf(q + k, sizeof q - k, " %04x", R->ring[j]); }
        k += snprintf(q + k, sizeof q - k, " |");
        for (unsigned j = 0; j < R->qact && j < 6u; j++) { k += snprintf(q + k, sizeof q - k, " %u:%04x:%d:%d", R->idx[j], R->hdr[j], R->nidx[j] == 0xffffu ? -1 : (int)R->nidx[j], R->ctr[j] == 0xffffu ? -1 : (int)R->ctr[j]); }
        { struct blecore_pdurec *Pv = &blecore_pdulog[(pd - 1u) % BLECORE_PDULOG_N]; k += snprintf(q + k, sizeof q - k, " CS"); for (unsigned w = 0; w < 41u; w++) { if (pd == 0u || R->cs[w] != Pv->cs[w]) { k += snprintf(q + k, sizeof q - k, " %x=%04x", w, R->cs[w]); } } }
        k += snprintf(q + k, sizeof q - k, " | rx");
        for (unsigned j = 0; j < R->nrx && j < 6u; j++) { k += snprintf(q + k, sizeof q - k, " %02x%s/%u/%x/%u", R->rxh[j] & 0xffu, R->rxh[j] & 0x100u ? "m" : "", R->rxh[j] >> 9, R->rxo[j], R->rxg[j]); }
        out(q, a);
      }
      blecore_pdulog_dump = false; }
    static unsigned done; unsigned n = s_trn; char b[128];
    for (unsigned i = n > TRACE_N && done < n - TRACE_N ? n - TRACE_N : done; i < n; i++) {
        typeof(s_tr[0]) *t = &s_tr[i % TRACE_N];
        int k = snprintf(b, sizeof b, "e%u tx%02x n%u a%u c%u sd%u se%u p%03x L%d E%u", t->cev, t->tx, t->n, t->anchor, t->nocp, t->sd, t->se, t->pend, t->late, t->endseen);
        for (unsigned j = 0; j < 2 && j < t->n; j++) { k += snprintf(b + k, sizeof b - k, " %04x/%04x", t->d[j][0], t->d[j][1]); }
        snprintf(b + k, sizeof b - k, " | %04x A %04x %04x %04x B %04x %04x %04x", t->ring[0], t->ring[1], t->ring[2], t->ring[3], t->ring[4], t->ring[5], t->ring[6]);
        out(b, a);
    }
    done = n;
    if (s_conn.mic_len) { int k = snprintf(b, sizeof b, "mic fail hdr %02x len %u ctr %u tail", s_conn.mic_hdr, s_conn.mic_len, (unsigned)s_conn.mic_ctr); for (unsigned j = 0; j < 8; j++) { k += snprintf(b + k, sizeof b - k, " %02x", s_conn.mic_tail[j]); } out(b, a); s_conn.mic_len = 0; }
    if (s_conn.chmap_applied_at) { snprintf(b, sizeof b, "chmap: rx at %u instant %u applied at %u now %u", s_conn.chmap_rx_at, s_conn.chmap_instant, s_conn.chmap_applied_at, s_conn.counter); out(b, a); }
    if (s_conn.r01_len) { int k = snprintf(b, sizeof b, "r01: at %u hdr %02x len %u:", s_conn.r01_at, s_conn.r01_hdr, s_conn.r01_len); for (unsigned j = 0; j < 12; j++) { k += snprintf(b + k, sizeof b - k, " %02x", s_conn.r01_pdu[j]); } out(b, a); }
    { static unsigned pd; if (pd != s_dups) { pd = s_dups; snprintf(b, sizeof b, "dup: repeats dropped %u", s_dups); out(b, a); } }
    static char prev[200]; char l[200]; int k = snprintf(l, sizeof l, "ll rx/tx:");   /* LL control opcode counts, e.g. 08x1 = LL_FEATURE_REQ once */
    for (unsigned o = 0; o < 32; o++) { if (s_conn.op_rx[o]) { k += snprintf(l + k, sizeof l - k, " r%02xx%u", o, s_conn.op_rx[o]); } }
    for (unsigned o = 0; o < 32; o++) { if (s_conn.op_tx[o]) { k += snprintf(l + k, sizeof l - k, " t%02xx%u", o, s_conn.op_tx[o]); } }
    if (strcmp(prev, l)) { strcpy(prev, l); out(l, a); }
}
#endif

/* Move host data (and a local disconnect) into the TX ring while it has room. */
static bool conn_pump(int64_t deadline_us)
{
    bool did = false;
    if (s_local_term) { return false; }
    if (s_disc_req) {   /* the terminate goes out after what is already queued; no new host data meanwhile */
        uint8_t t[2] = { 0x02u /* LL_TERMINATE_IND */, s_disc_reason };
        if (blecore_conn_tx(&s_conn, 3u, t, 2u, false)) { s_local_term = true; s_disc_req = false; did = true; }
        return did;
    }
    while (s_hq_r != s_hq_w && esp_timer_get_time() + BLECORE_PUMP_MIN_US < deadline_us) {   /* the entry is up to 251 octets; the link may take fewer per PDU: send it in pieces, LLID 1 after the first */
        typeof(s_hq[0]) *e = &s_hq[s_hq_r % HCI_ACL_BUFS];
        uint8_t n = (uint8_t)(e->len - s_hq_off); if (n > s_conn.tx_octets) { n = (uint8_t)s_conn.tx_octets; }
        bool last = s_hq_off + n == e->len;
        if (!blecore_conn_tx(&s_conn, s_hq_off ? 1u : e->llid, e->data + s_hq_off, n, last)) { break; }
        if (last) { s_hq_off = 0; s_hq_r++; } else { s_hq_off = (uint8_t)(s_hq_off + n); }
        did = true;
    }
    return did;
}

#ifdef BLECORE_GEN2
#define quiesce(dur, slot) ((void)0)   /* the radio is off between events */
#endif
static void run_conn(const uint8_t peer[6], uint8_t peer_type)
{
#ifdef BLECORE_GEN2
    struct { bool anchor_valid; } rx;
#else
    rx_t rx;
#endif
    unsigned cev = 0, missed = 0; bool cpr_reported = false, heard = false;
    unsigned miss_limit = ll_supervision_events(s_conn.timeout, s_conn.interval);   /* from CONNECT_IND, not a fixed count */
    int reason = -1;                                   /* -1: no Disconnection Complete (Reset) */
    s_mode = MODE_CONN;
#ifndef BLECORE_GEN2   /* the C6 console is a UART: a line here takes longer than the 1.25 ms to the first event */
    printf("cfg: md_policy %d txq_max %u txq_n %u dur_widen %d room_margin %d quota %d\n", BLECORE_MD_POLICY, (unsigned)BLECORE_TXQ_MAX, (unsigned)TXQ_N, BLECORE_DUR_WIDEN, BLECORE_ROOM_MARGIN_US, BLECORE_COMMIT_QUOTA);   /* the build flags this image was made with (every silicon run reports them) */
#endif
    s_conn.fine_probe_target = -1;
    MARK_SETUP();
#ifndef BLECORE_GEN2
    s_nesn = 0; s_last_sn = -1; s_resync_log = 0; s_badop_log = 0; s_ev = 0;
#endif
    s_local_term = false; s_hq_w = s_hq_r = 0; s_hq_off = 0; s_ackq_r = s_ackq_n = 0;
    blecore_conn_acl_rx = acl_to_host;
    for (;;) {
#ifndef BLECORE_GEN2
        blecore_conn_queue_reply(&s_conn);
#endif
        conn_pump(wake_time(esp_timer_get_time()));    /* host traffic goes out on the next event; queued (and encrypted: ~0.5-1 ms at 251 octets, E110) before waiting for it, never between the timer firing and the entry */
#ifdef BLECORE_GEN2
        if (!wait_open()) { break; }
        rx.anchor_valid = blecore_g2_conn_event(&s_conn);
#else
        blecore_conn_late(&s_conn);                    /* a timer set in the past never fires */
        /* #35: the wait runs to the armed entry; the event at an update instant is old interval + WinOffset away, while s_conn.interval already holds the new one */
        blecore_time_t tn0; uint32_t ahead_hs = blecore_time_now(&tn0) ? (s_conn.T - tn0.halfslot) & BLECORE_BASETIME_MASK : 0u;
        if (ahead_hs > 2u * 1600u * 4u) { ahead_hs = 0u; }   /* past or nonsense: the interval bound alone */
        int w = wait_fire((2u * 1250u * s_conn.interval > ahead_hs * 313u ? 2u * 1250u * s_conn.interval : ahead_hs * 313u) + 20000u);
        if (w <= 0) { quiesce(s_conn.dur_us, s_conn.slot); reason = w ? -1 : 0x08; break; }
        if (blecore_conn_late(&s_conn)) { continue; }   /* queueing above ran past the start */
#ifdef BLECORE_TRACE
        blecore_time_t tn; blecore_time_now(&tn);
        int16_t late = (int16_t)(((int32_t)((tn.halfslot - (s_conn.T - 3u)) << 5)) >> 5);   /* half-slots after T-3 */
#endif
        blecore_conn_fire(&s_conn);
#ifdef BLECORE_TRACE
        uint8_t txk = (uint8_t)(s_conn.q_act << 4);
#endif
        int64_t tw0 = esp_timer_get_time();
        uint32_t endseen = wait_end(s_conn.fire_dur + 2000u); (void)endseen;
        s_conn.endseen = !!(endseen & BLECORE_INT_EVTEND); s_conn.waitus = (uint16_t)(esp_timer_get_time() - tw0);
#endif
        uint16_t interval = s_conn.interval;
        if (cev == 0u) {                               /* before any ACL can be delivered; after the first event, never before it (E96b) */
            s_conn_up = true;
            hci_ev_conn_complete(peer, peer_type, s_conn.interval, s_conn.latency, s_conn.timeout, s_conn.sca, s_conn.central);
        }
#ifdef BLECORE_GEN2
        bool terminated = blecore_g2_conn_deliver(&s_conn);
        blecore_g2_conn_end(&s_conn);
#else
        s_ev = cev;
        bool terminated = drain_rx(&rx, &s_conn);
        blecore_conn_end(&s_conn, rx.anchor_valid, rx.hs, rx.fine);   /* E98b: anchor only on a real reception */
#endif
#ifdef BLECORE_TRACE
        { struct blecore_pdurec *R = &blecore_pdulog[(blecore_pdulog_n - 1u) % BLECORE_PDULOG_N]; R->nrx = (uint8_t)rx.n; R->endseen = s_conn.endseen; R->waitus = s_conn.waitus; memcpy(R->rxh, rx.hl, sizeof R->rxh); memcpy(R->rxo, rx.ho, sizeof R->rxo); memcpy(R->rxg, rx.hg, sizeof R->rxg);
          bool idle = !R->qact; for (unsigned j = 0; j < R->nrx && j < 6u; j++) { if (R->rxh[j] >> 9) { idle = false; } }
          struct blecore_pdurec *Q = &blecore_pdulog[(blecore_pdulog_n - 2u) % BLECORE_PDULOG_N];
          bool stuck = blecore_pdulog_n > 1u && !R->sent && Q->qact == R->qact && !memcmp(Q->ring, R->ring, sizeof R->ring) && !memcmp(Q->idx, R->idx, sizeof R->idx) && !memcmp(Q->ctr, R->ctr, sizeof R->ctr) && !memcmp(Q->rxh, R->rxh, sizeof R->rxh) && Q->nrx == R->nrx;
          if (idle || stuck) { blecore_pdulog_n--; } }   /* E134: keep the ring for the burst, not for the idle events and a wedged ring after it */
#endif
        for (unsigned k = 0; k < s_conn.acl_done; k++) { s_ackq[(s_ackq_r + s_ackq_n++) % HCI_ACL_BUFS] = cev; }
#ifdef BLECORE_TRACE
        txk |= s_conn.sent_n;
#endif
        if (rx.anchor_valid) { missed = 0; heard = true; } else { missed++; }
        cev++;
        if (s_conn.upd_applied) {
            s_conn.upd_applied = false; missed = ll_missed_rescale(missed, interval, s_conn.interval); miss_limit = ll_supervision_events(s_conn.timeout, s_conn.interval);
            hci_ev_conn_update(0, s_conn.interval, s_conn.latency, s_conn.timeout);
        }
        if (s_conn.instant_passed && !s_disc_req) { s_conn.instant_passed = false; s_disc_reason = 0x28; s_disc_req = true; }   /* Instant Passed */
        /* A host buffer is free once the peer has acknowledged its last PDU: its packet in a LATER event (it speaks first)
         * carries the NESN for it. A valid packet then (cev is already past this event) is our proxy for the ack.
         * shortcut: NESN itself is not checked; whether the core retransmits a nacked PDU is a silicon question. */
        unsigned nocp = 0;
        while (rx.anchor_valid && s_ackq_n && cev >= s_ackq[s_ackq_r] + 2u) { s_ackq_r = (s_ackq_r + 1u) % HCI_ACL_BUFS; s_ackq_n--; nocp++; }
        if (nocp) { hci_ev_nocp((uint16_t)nocp); }
#ifdef BLECORE_TRACE
        { typeof(s_tr[0]) *t = &s_tr[s_trn++ % TRACE_N]; t->cev = (uint16_t)(cev - 1u); t->late = late; t->endseen = !!(endseen & BLECORE_INT_EVTEND); t->tx = txk; t->n = (uint8_t)rx.n; t->anchor = rx.anchor_valid; t->nocp = (uint8_t)nocp; memcpy(t->d, rx.dbg, sizeof t->d); t->ring[0] = blecore_em_r16(0x45au + 0x1cu); for (unsigned q = 0; q < 3; q++) { t->ring[1 + q] = blecore_em_r16(0x3c00u + 2u * q); t->ring[4 + q] = blecore_em_r16(0x3c0eu + 2u * q); } t->sd = (uint8_t)s_desc; t->se = (uint8_t)s_empty; t->pend = 0; for (unsigned q = 0; q < N_DESC; q++) { if (!(blecore_em_r16(EM_DESCLIST + q * 0x14u + 2u) & 0x8000u)) { t->pend |= (uint16_t)(1u << q); } } }
#endif
        if (s_conn.peer_ver_valid && !s_conn_ver_valid) { s_rv_ver = s_conn.peer_ver; s_rv_comp = s_conn.peer_comp; s_rv_sub = s_conn.peer_sub; s_conn_ver_valid = true; }
        if (s_rv_req) {
            if (!s_conn.version_sent) { static const uint8_t V[6] = { 0x0c, 0x09, 0xe5, 0x02, 0x16, 0x00 }; llq_push(&s_conn.llq, 3u, V, sizeof V); s_conn.version_sent = true; blecore_conn_proc_begin(&s_conn, PROC_VERSION); }
            if (s_conn_ver_valid) { s_rv_req = false; hci_ev_remote_version(s_rv_ver, s_rv_comp, s_rv_sub); }
        }
        if (cev == 1u && g_hci.sug_octets > s_conn.tx_octets) { blecore_conn_request_length(&s_conn, g_hci.sug_octets); }   /* LE Write Suggested Default Data Length: ask at the start of every connection, unless the peer already did (S3 run821: a second LL_LENGTH_REQ went unanswered and the 40 s timeout ended the link) */
        if (s_cu_req) { s_cu_req = false; blecore_conn_request_params(&s_conn, s_cu[0], s_cu[1], s_cu[2], s_cu[3]); }
        if (s_conn.cpr_fail) { hci_ev_conn_update(s_conn.cpr_fail, 0, 0, 0); s_conn.cpr_fail = 0; }
        if (s_conn.cpr_ask && !cpr_reported) {   /* the central proposes new parameters: the host decides if it listens, else we accept */
            memcpy(s_cu, s_conn.cpr_in, sizeof s_cu);
            cpr_reported = hci_ev_cpr_request(s_cu[0], s_cu[1], s_cu[2], s_cu[3]);
            if (!cpr_reported) { blecore_conn_params_reply(&s_conn, true, s_cu[0], s_cu[1], s_cu[2], s_cu[3], 0); }
        }
        if (s_cpr_ans) { s_cpr_ans = false; cpr_reported = false; blecore_conn_params_reply(&s_conn, s_cpr_ok, s_cu[0], s_cu[1], s_cu[2], s_cu[3], s_cpr_reason); }
        if (s_phy_req_tx) { blecore_conn_request_phy(&s_conn, s_phy_req_tx, s_phy_req_rx); s_phy_req_tx = s_phy_req_rx = 0; }
        if (s_conn.phy_event) { s_conn.phy_event = 0; hci_ev_phy_update(0, s_conn.phy_tx, s_conn.phy_rx); }
        if (s_dl_req) { blecore_conn_request_length(&s_conn, s_dl_req); s_dl_req = 0; }
        if (s_conn.len_changed) { s_conn.len_changed = false; hci_ev_data_len_change(s_conn.tx_octets, s_conn.tx_time, s_conn.rx_octets, s_conn.rx_time); }
        if (s_rf_req) { s_rf_req = false; blecore_conn_request_features(&s_conn); }
        if (s_conn.feat_result) {   /* LE Read Remote Features Complete: the peer's set, or why not (Vol 4 Part E 7.7.65.4) */
            static const uint8_t NONE[8];
            uint8_t r = s_conn.feat_result; s_conn.feat_result = 0;
            hci_ev_remote_features(r == 1 ? 0 : r == 2 ? 0x1a /* Unsupported Remote Feature */ : s_conn.feat_err, r == 1 ? s_conn.peer_feat : NONE);
        }
        if (s_ltk_new) { s_ltk_new = false; blecore_conn_ltk(&s_conn, s_ltk_neg ? NULL : s_ltk); }
        if (s_conn.ltk_req) { s_conn.ltk_req = false; hci_ev_ltk_request(s_conn.enc_rand, s_conn.enc_ediv); }
        if (s_enc_start) { s_enc_start = false; blecore_conn_start_enc(&s_conn, s_enc_rand, s_enc_ediv, s_ltk); }
        if (s_conn.enc_event) {
            if (s_conn.enc_event == 2u) { hci_ev_key_refresh(0); } else { hci_ev_encryption(s_conn.enc_err, !s_conn.enc_err); }
            s_conn.enc_event = 0;
        }
        if (s_conn.proc_timeout) { quiesce(s_conn.dur_us, s_conn.slot); reason = 0x22; break; }   /* LL response timeout, 40 s */
        if (terminated) { quiesce(s_conn.dur_us, s_conn.slot); reason = s_conn.term_reason; break; }
        if (s_local_term && !s_conn.q_n) { quiesce(s_conn.dur_us, s_conn.slot); reason = 0x16; break; }
        if (s_reset) { quiesce(s_conn.dur_us, s_conn.slot); break; }
        if (missed >= miss_limit) { quiesce(s_conn.dur_us, s_conn.slot); reason = 0x08; break; }
        if (s_conn.central && !heard && cev >= 6u) { quiesce(s_conn.dur_us, s_conn.slot); reason = 0x3e; break; }   /* Vol 6 Part B 4.5.2: nothing from the peripheral in the first 6 events: Connection Failed to be Established */
    }
    MARK_LO(MARK_EV | MARK_RX); MARK_LONG();
    blecore_conn_acl_rx = NULL;
    s_conn_up = false; s_rv_req = s_conn_ver_valid = s_rf_req = s_ltk_new = s_enc_start = false; s_hq_r = s_hq_w; s_hq_off = 0; s_dl_req = 0; s_cu_req = s_cpr_ans = false; s_phy_req_tx = s_phy_req_rx = 0; s_disc_req = false;
    if (reason >= 0) { hci_ev_disconn_complete((uint8_t)reason); }
    s_mode = MODE_IDLE;
}

#ifdef BLECORE_EVCAP   /* E142: called by the example after a disconnect; never prints while a link runs */
void blecore_evcap_dump_idle(void)
{
    for (int i = 0; i < 100 && s_mode == MODE_CONN; i++) { vTaskDelay(1); }
    if (s_mode != MODE_CONN) { blecore_evcap_dump(); }
}
#endif

/* ---- advertising ---- */
static uint32_t adv_delay(bool high_duty) { uint32_t r = 0; if (!high_duty) { hci_random((uint8_t *)&r, sizeof r); } return blecore_adv_delay_hs(r); }   /* none for high-duty directed */
/* What the host asked to advertise; the address is hci_adv_own_addr's business. */
static blecore_adv_cfg_t adv_cfg(void)
{
    blecore_adv_cfg_t cfg = { .data = g_hci.adv_data, .len = g_hci.adv_len, .interval_hs = g_hci.adv_interval_hs, .sr_data = g_hci.sr_data, .sr_len = g_hci.sr_len,
                              .type = g_hci.adv_type == 4u ? 1u : g_hci.adv_type, .peer_random = g_hci.peer_type == 1u };
    for (unsigned i = 0; i < 6u; i++) { cfg.peer[i] = g_hci.peer_addr[i]; }   /* HCI order = over the air */
    return cfg;
}
/* only ADV_IND and ADV_DIRECT_IND are connectable; a directed event takes its target alone; policy 2 takes accept-list devices alone (Vol 6 Part B 4.3.2, 4.4.2.1) */
static bool may_connect(const blecore_adv_cfg_t *cfg, const uint8_t peer[6], uint8_t ptype)
{
    return !(cfg->type > 1u || (cfg->type == 1u && (ptype != cfg->peer_random || memcmp(peer, cfg->peer, 6))) || ((g_hci.adv_filter & 2u) && !hci_fal_has(ptype, peer)));
}
#ifdef BLECORE_GEN2
static void run_adv(void)
{
    s_mode = MODE_ADV;
    blecore_adv_cfg_t cfg = adv_cfg();
    const bool high_duty = g_hci.adv_type == 1u;
    const int64_t t_start = esp_timer_get_time();
    hci_adv_own_addr((uint32_t)(t_start / 1000000), cfg.addr, &cfg.txadd);
    blecore_g2_adv_program(&cfg);
    while (!stop_wanted()) {
        int64_t next = esp_timer_get_time() + (int64_t)(cfg.interval_hs + adv_delay(high_duty)) * 625 / 2;
        if (high_duty && next - t_start > 1280000) { s_want_adv = false; hci_ev_adv_timeout(); break; }   /* Vol 6 Part B 4.4.3.2: 1.28 s */
        if ((uint32_t)(esp_timer_get_time() / 1000000) >= hci_rpa_expires()) { break; }   /* RPA timeout: ctrl_task re-enters with a fresh address */
        blecore_g2_connind_t ci;
        if (blecore_g2_adv_event(&cfg, &ci)) {
            uint8_t peer[6], ptype = (ci.hdr >> 6) & 1u; memcpy(peer, ci.pdu, 6);
            s_ci.seen++;
            if (may_connect(&cfg, peer, ptype) && blecore_g2_conn_start(&s_conn, &ci)) {
                hci_conn_resolve(ci.pdu, ptype);
                s_want_adv = false; s_ci.started++;    /* HCI: connecting ends advertising */
                run_conn(peer, ptype);
                printf("connind: link ended (seen %u started %u rejected %u)\n", s_ci.seen, s_ci.started, s_ci.rejected);
                return;
            }
            s_ci.rejected++; blecore_g2_adv_program(&cfg);
        }
        for (int64_t t; !stop_wanted() && (t = esp_timer_get_time()) < next; ) { sleep_us(next - t); }
    }
    s_mode = MODE_IDLE;
}
#else
static void run_adv(void)
{
    static const uint32_t W[][2] = { {0x08c,0x00000064}, {0x090,0x00200408}, {0x094,0x00020407}, {0x098,0x0f020407},
                                     {0x09c,0x0a020008}, {0x0e0,0x0190012c}, {0x134,0x00000c00}, {0x138,0x000c0c00},
                                     {0x13c,0x00000c00}, {0x15c,0x8888888f}, {0x160,0x00000000}, {0x170,0x000a0c60} };
    s_mode = MODE_ADV;
    /* E94c/E94d: core values the vendor holds while advertising (the example's default PERIPH_EXTRA 2|4|8) */
    for (unsigned i = 0; i < sizeof W / sizeof W[0]; i++) { blecore_wr(W[i][0], W[i][1]); }
    blecore_adv_cfg_t cfg = adv_cfg();
    const bool high_duty = g_hci.adv_type == 1u;
    const int64_t t_start = esp_timer_get_time();
    hci_adv_own_addr((uint32_t)(esp_timer_get_time() / 1000000), cfg.addr, &cfg.txadd);   /* privacy: own RPA, regenerated below when its timeout runs out */
#ifdef BLECORE_TRACE
    printf("adv from %02x:%02x:%02x:%02x:%02x:%02x txadd %d\n", cfg.addr[0], cfg.addr[1], cfg.addr[2], cfg.addr[3], cfg.addr[4], cfg.addr[5], cfg.txadd);
#endif
    blecore_adv_program(&cfg);
    uint32_t fire = blecore_adv_arm(cfg.interval_hs);
    unsigned slot = 0; rx_t rx;
    while (!stop_wanted()) {
        if (high_duty && esp_timer_get_time() - t_start > 1280000) { s_want_adv = false; hci_ev_adv_timeout(); break; }   /* Vol 6 Part B 4.4.3.2: 1.28 s */
        if ((uint32_t)(esp_timer_get_time() / 1000000) >= hci_rpa_expires()) { break; }   /* RPA timeout: leave, ctrl_task re-enters with a fresh address */
        int w = wait_fire(cfg.interval_hs * 313u * 2u + 20000u);
        if (w < 0) { break; }
        blecore_time_t now; blecore_time_now(&now);
        if (w == 0 || ((fire + 1u - now.halfslot) & BLECORE_BASETIME_MASK) > BLECORE_BASETIME_MASK / 2u) {
            /* late (this task was held up): the entry would start at fire + 3. One programmed in the past never runs and blocks every
             * later one, and a timer set in the past never fires. Skip to the next interval. */
            fire = blecore_adv_end(now.halfslot, cfg.interval_hs + adv_delay(high_duty));
            continue;
        }
        slot = blecore_adv_fire(fire);
        int64_t te0 = esp_timer_get_time();
        uint32_t es = wait_end(20000);
        int64_t te_us = esp_timer_get_time() - te0;
        drain_rx(&rx, NULL);
        if (rx.connect_ind) {
            s_ci.seen++;
            uint8_t peer[6], ptype = (rx.hdr_lo & 0x40u) ? 1u : 0u;   /* TxAdd of the CONNECT_IND = initiator address type */
            memcpy(peer, rx.pdu, 6);
            if (!may_connect(&cfg, peer, ptype)) {
                s_ci.rejected++;
                printf("connind: rejected (seen %u started %u rejected %u late %u)\n", s_ci.seen, s_ci.started, s_ci.rejected, s_ci.late);
                fire = blecore_adv_end(fire, cfg.interval_hs + adv_delay(high_duty));
                continue;
            }
            hci_conn_resolve(rx.pdu, ptype);
            blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);   /* the adv event's end, without re-arming */
            blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
            if (blecore_conn_start(&s_conn, rx.pdu, rx.hdr_lo, rx.hs, rx.fine, slot)) {
                s_want_adv = false;                    /* HCI: connecting ends advertising */
                s_ci.started++;
                run_conn(peer, ptype);
                printf("connind: link ended (seen %u started %u rejected %u late %u, rf on %llu ms)\n", s_ci.seen, s_ci.started, s_ci.rejected, s_ci.late, (unsigned long long)(blecore_phy_rf_on_us() / 1000u));
                return;
            }
            s_ci.late++;
            printf("adv-late: wait_end %lld us evtend_seen %d raw=%08x\n", (long long)te_us, !!(es & BLECORE_INT_EVTEND), (unsigned)blecore_rd(BLECORE_O_INTRAWSTAT));
            fire = blecore_adv_arm(cfg.interval_hs);   /* too late to arm (E103): keep advertising */
            continue;
        }
        fire = blecore_adv_end(fire, cfg.interval_hs + adv_delay(high_duty));
    }
    quiesce(2000, slot);
    s_mode = MODE_IDLE;
}

/* ---- scanning ---- */
static void on_report(const blecore_scan_report_t *r, void *arg)
{
    (void)arg;
    static const int8_t EVT[8] = { 0 /* ADV_IND */, 1 /* ADV_DIRECT_IND */, 3 /* ADV_NONCONN_IND */, -1, 4 /* SCAN_RSP */, -1, 2 /* ADV_SCAN_IND */, -1 };
    if (r->pdu_type < 8 && EVT[r->pdu_type] >= 0) { hci_ev_adv_report((uint8_t)EVT[r->pdu_type], r->txadd, r->addr, r->data, r->len, r->rssi); }
}

static void run_scan(void)
{
    s_mode = MODE_SCAN;
    blecore_scan_cfg_t cfg = { .window_us = g_hci.scan_window_us, .interval_hs = g_hci.scan_interval_hs, .active = g_hci.scan_active };
    memcpy(cfg.addr, g_hci.addr, 6);
    blecore_scan_program(&cfg);
    uint32_t fire = blecore_scan_arm(8);
    unsigned slot = 0;
    while (!stop_wanted()) {
        int w = wait_fire(200000);
        if (w < 0) { break; }
        if (w == 0) { s_want_scan = false; break; }
        slot = blecore_scan_fire(fire);
        int64_t tw = esp_timer_get_time();
        for (;;) {
            uint32_t p = blecore_scan_pending();
            if (p & 0x004u) { blecore_scan_rx(on_report, NULL); }
            if (p & 0x020u) { break; }
            if (esp_timer_get_time() - tw > (int64_t)cfg.window_us + 40000) { break; }
            if (!p) { sleep_us(250); }                 /* block, but wake often enough that the 9-buffer ring cannot fill between drains */
        }
        fire = blecore_scan_end(fire);
    }
    quiesce((uint16_t)cfg.window_us, slot);
    s_mode = MODE_IDLE;
}

/* ---- initiating (central): the scanner's E124 image, then the connection from CS0 (E165) ---- */
static uint32_t s_adv_hs; static uint16_t s_adv_fine; static uint8_t s_adv_len;
static int64_t s_seen_us;   /* a bonded peer: when the scan below found it; 0 = not yet */
static void on_init_report(const blecore_scan_report_t *r, void *arg)
{
    blecore_scan_cfg_t *cfg = arg;
    if (!cfg->initiate) {   /* looking for a bonded peer: by its identity address, or a private address made with its key */
        uint8_t le[6]; for (unsigned i = 0; i < 6u; i++) { le[i] = r->addr[5u - i]; }
        if (r->pdu_type == 0 && !s_seen_us && ((r->txadd == (s_init_ptype == 1u) && !memcmp(le, s_init_peer, 6)) || (r->txadd && hci_peer_rpa_of(le, s_init_ptype, s_init_peer)))) {
            memcpy(cfg->peer, r->addr, 6); cfg->peer_random = r->txadd; s_seen_us = esp_timer_get_time();
        }
        return;
    }
    if (r->pdu_type == 0 && !memcmp(r->addr, cfg->peer, 6)) { s_adv_hs = blecore_scan_rx_hs; s_adv_fine = blecore_scan_rx_fine; s_adv_len = (uint8_t)(blecore_scan_rx_hdr >> 8); }   /* the last ADV_IND from the peer: the one the core answered */
}

static void init_program(const blecore_scan_cfg_t *cfg)
{
    blecore_scan_program(cfg);
    if (cfg->initiate) {   /* E86: core values the vendor holds while initiating that core.c does not write; +0x2c4/+0x2c8 are not: they mark the LLData page invalid on our mapping (E164) */
        static const uint32_t W[][2] = { {0x084,0x00640064}, {0x088,0x00640064}, {0x08c,0x00000064}, {0x090,0x00200408}, {0x094,0x00020407},
                                         {0x098,0x0f020407}, {0x09c,0x0a020008}, {0x0e0,0x0190012c}, {0x134,0x00000c00}, {0x138,0x000c0c00},
                                         {0x13c,0x00000c00}, {0x170,0x000a0c60}, {0x174,0x00000c60},
                                         {0x078,0x0cc10100}, {0x2cc,0x04040404}, {0x2d4,0x000000ff}, {0x2d8,0x0000801e} };
        for (unsigned i = 0; i < sizeof W / sizeof W[0]; i++) { blecore_wr(W[i][0], W[i][1]); }
    }
}

static void run_init(void)
{
    s_mode = MODE_INIT;
    blecore_scan_cfg_t cfg = { .window_us = 11250, .interval_hs = 32, .initiate = true, .peer_random = s_init_ptype == 1u };   /* the window E165 connected with */
    /* The core only answers the exact address it is given (E221). A bonded peer may advertise from a private one: scan for it first (Vol 6 Part B 6.4). */
    const bool bonded = hci_peer_has_irk(s_init_ptype, s_init_peer);
    if (bonded) { cfg.initiate = false; s_seen_us = 0; }
    memcpy(cfg.addr, g_hci.addr, 6);
    for (unsigned i = 0; i < 6u; i++) { cfg.peer[i] = s_init_peer[5u - i]; }
    /* LLData (Vol 6 Part B 2.3.3.1): AA, CRCInit, WinSize 2, WinOffset 0 (the core writes the on-air value, E165), Interval, Latency, Timeout, all 37 channels, Hop 5..16, SCA 0 */
    uint8_t *ll = cfg.lldata; uint32_t aa;
    do { hci_random((uint8_t *)&aa, sizeof aa); } while (!ll_aa_valid(aa));
    hci_random(ll + 4, 3); hci_random(ll + 21, 1);
    ll[0] = (uint8_t)aa; ll[1] = (uint8_t)(aa >> 8); ll[2] = (uint8_t)(aa >> 16); ll[3] = (uint8_t)(aa >> 24);
    ll[7] = 2; ll[8] = ll[9] = 0;
    ll[10] = (uint8_t)s_init_p[0]; ll[11] = (uint8_t)(s_init_p[0] >> 8); ll[12] = (uint8_t)s_init_p[1]; ll[13] = (uint8_t)(s_init_p[1] >> 8);
    ll[14] = (uint8_t)s_init_p[2]; ll[15] = (uint8_t)(s_init_p[2] >> 8);
    ll[16] = ll[17] = ll[18] = ll[19] = 0xff; ll[20] = 0x1f; ll[21] = (uint8_t)(5u + ll[21] % 12u);
    init_program(&cfg);
    uint32_t fire = blecore_scan_arm(8);
    unsigned slot = 0;
    while (!stop_wanted()) {
        if (wait_fire(200000) <= 0) { break; }
        s_adv_len = 0; slot = blecore_scan_fire(fire);
        int64_t tw = esp_timer_get_time(); bool ci = false;
        for (;;) {
            uint32_t p = blecore_scan_pending();
            if (p & 0x004u) { blecore_scan_rx(on_init_report, &cfg); }
            if (p & 0x020u) { ci = cfg.initiate && (blecore_em_r16(0x1400u) & 0x8000u); if (ci) { blecore_scan_rx(on_init_report, &cfg); } break; }   /* E165: the window ended with the CONNECT_IND descriptor sent */
            if (esp_timer_get_time() - tw > (int64_t)cfg.window_us + 40000) { break; }
            if (!p) { sleep_us(100); }
        }
        if (ci) {
            if (s_adv_len && blecore_conn_start_central(&s_conn, ll, s_adv_hs, s_adv_fine, s_adv_len)) {
                s_want_init = false;
                blecore_scan_ring(&s_desc, &s_empty);
                uint8_t peer[6]; for (unsigned i = 0; i < 6u; i++) { peer[i] = cfg.peer[5u - i]; }
                run_conn(peer, cfg.peer_random);
                return;
            }
            printf("init-late\n");
            init_program(&cfg);   /* too late to arm the first anchor: initiate again */
        }
        if (bonded && !cfg.initiate && s_seen_us) { cfg.initiate = true; init_program(&cfg); }
        else if (bonded && cfg.initiate && esp_timer_get_time() - s_seen_us > 12000000) { cfg.initiate = false; s_seen_us = 0; init_program(&cfg); }   /* no answer for longer than the longest advertising interval: its address may have changed */
        fire = blecore_scan_end(fire);
    }
    quiesce((uint16_t)cfg.window_us, slot);
    s_mode = MODE_IDLE;
}
#endif

static void ctrl_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (s_reset) {
            s_want_adv = s_want_scan = s_want_init = s_disc_req = false; s_hq_r = s_hq_w; s_hq_off = 0;
            s_reset = false;
        }
        if (s_want_adv) { run_adv(); }
#ifndef BLECORE_GEN2
        else if (s_want_scan) { run_scan(); }
        else if (s_want_init) { run_init(); }
#endif
        else { vTaskDelay(1); }
    }
}

/* RF-on time of the Bluetooth modem in microseconds, from the published phy_query_used_time().
 * Needs CONFIG_ESP_PHY_RECORD_USED_TIME=y; returns 0 without it. */
uint64_t blecore_phy_rf_on_us(void)
{
#if CONFIG_ESP_PHY_RECORD_USED_TIME
    uint64_t t = 0; return phy_query_used_time(&t, PHY_MODEM_BT) == ESP_OK ? t : 0;
#else
    return 0;
#endif
}

esp_err_t blecore_hci_init(const uint8_t public_addr[6])
{
    memcpy(g_hci.addr, public_addr, 6);
#ifdef BLECORE_GEN2
    esp_err_t e = blecore_g2_init(); if (e != ESP_OK) { return e; }
#else
    esp_err_t e = blecore_bringup(); if (e != ESP_OK) { return e; }
    e = blecore_em_init(); if (e != ESP_OK) { return e; }
    blecore_em_map(true);
    esp_phy_enable(PHY_MODEM_BT);
#endif
    printf("blecore: libphy %s\n", get_phy_version_str());   /* published: esp_phy_init.h; every measurement should name the PHY library it used */
#ifndef BLECORE_GEN2
    blecore_core_init();
#ifdef BLECORE_HCI_NULL_MAP
    blecore_em_map(false);                            /* null arm, as examples/scan: the core cannot reach the packet memory */
#endif
#endif
    const esp_timer_create_args_t ta = { .callback = wake_cb, .name = "blecore_wake" };
    if (esp_timer_create(&ta, &s_wake) != ESP_OK) { return ESP_ERR_NO_MEM; }
    return xTaskCreate(ctrl_task, "blecore_ctrl", 4096, NULL, BLECORE_CTRL_PRIO, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
