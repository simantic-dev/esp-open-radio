/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Advertising and the peripheral side of one connection on the Bluetooth MAC block of the ESP32-C5 and ESP32-C6, from our own register writes.
 * The words and their meaning are measured (docs/chips/esp32c5.md E214 to E220, the C6 in E267); acknowledgement and
 * channel selection are in software here, after the Core specification.
 * shortcut: one packet each way per connection event, interrupts off while it runs, upgrade when throughput matters.
 * shortcut: channel selection algorithm #1 only (we advertise ChSel = 0), upgrade when a peer needs #2. */
#include <string.h>
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_phy_init.h"
#include "esp_private/esp_modem_clock.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "soc/periph_defs.h"
#include "gen2.h"
#include "hci_priv.h"

#define BM(o)   (*(volatile uint32_t *)(0x600a1000u + (o)))
#define BB(o)   (*(volatile uint32_t *)(0x600a2000u + (o)))
#if CONFIG_IDF_TARGET_ESP32C5
#define RST     (*(volatile uint32_t *)0x600a9c10u)   /* MODEM_SYSCON_MODEM_RST_CONF */
#define GAP     144u                                  /* 142 gives 148 us on air (E252) */
#else
#define RST     (*(volatile uint32_t *)0x600a9810u)
#define GAP     142u                                  /* 149 us on air (E252) */
#endif
#define RST_MAC (3u << 15)
#define RST_BB  (3u << 17)

/* commands, events, chain word */
#define TX_START 0x000u
#define RX_START 0x004u
#define RADIO_OFF 0x010u
#define EV_ADDR  0x104u
#define EV_END   0x10cu
#define EV_OFF   0x110u
#define EV_CRCOK 0x130u
#define CHAIN    0x200u
#define CHAIN_ONE      0x1u   /* one packet, nothing after it */
#define CHAIN_LAST     0x3u   /* the packet now starting is the last */
#define CHAIN_THEN_TX  0x7u   /* receive, then send */
#define CHAIN_THEN_RX  0xbu   /* send, then receive */

#define LEAD_US 300u          /* the receiver opens this long before the packet is due, plus the clocks' drift */
#define OWN_PPM 500u          /* our clock, taken as the worst the specification allows, as on the C3 */
#define US_AA   40u           /* preamble and access address at 1M: the address event comes after them */

static uint8_t s_tx[260] __attribute__((aligned(16))), s_rx[260] __attribute__((aligned(16))), s_rsp[40] __attribute__((aligned(16)));

static IRAM_ATTR bool until(uint32_t off, uint32_t us)
{
    uint32_t t0 = esp_cpu_get_cycle_count(), lim = us * esp_rom_get_cpu_ticks_per_us();
    while (!BM(off)) { if (esp_cpu_get_cycle_count() - t0 > lim) { return false; } }
    return true;
}
/* The same; in simulator images (BLECORE_POLL_US, see ctrl.c) with `pause` us between looks, which is how late it may return. */
#ifndef BLECORE_POLL_US
#define BLECORE_POLL_US 0
#endif
static IRAM_ATTR bool until_coarse(uint32_t off, uint32_t us, uint32_t pause)
{
    uint32_t t0 = esp_cpu_get_cycle_count(), lim = us * esp_rom_get_cpu_ticks_per_us();
    while (!BM(off)) { if (esp_cpu_get_cycle_count() - t0 > lim) { return false; } if (BLECORE_POLL_US) { esp_rom_delay_us(pause); } }
    return true;
}
static uint32_t lo20(const void *p) { return (uint32_t)(uintptr_t)p & 0xfffffu; }
static void reset(uint32_t bits) { uint32_t v = RST; RST = v | bits; RST = v; }
static IRAM_ATTR void radio_off(void) { BM(CHAIN) = CHAIN_ONE; BM(RADIO_OFF) = 1; }

static void setup(uint32_t aa, uint32_t crcinit)
{
    reset(RST_MAC);
    BM(0x844) = (uint32_t)(uintptr_t)s_tx & 0xfff00000u;   /* every buffer is in the same megabyte */
    BM(0x834) = lo20(s_rx);
    BM(0x51c) = aa << 8; BM(0x524) = aa >> 24; BM(0x53c) = crcinit;
    BM(0x518) = 0x020300ffu;                               /* whitening on */
    BM(0x50c) = 0xfu;                                      /* output level */
    BM(0x530) = 1u;                                        /* receive on this access address */
    BM(0x650) = (BM(0x650) & ~0x3ffu) | GAP;               /* our answer starts 150 us after the peer's packet; the reset value, 100, is 50 us early (E267, E251) */
}

esp_err_t blecore_g2_init(void)
{
    modem_clock_module_enable(PERIPH_BT_MODULE);
    reset(RST_BB); reset(RST_MAC);                         /* before the PHY library sets the baseband up: after it nothing is heard (E267) */
    esp_phy_enable(PHY_MODEM_BT);
    /* our own writes in place of esp_btbb_enable(): without either, the C5 hears only very strong senders and the C6 neither sends nor receives */
#if CONFIG_IDF_TARGET_ESP32C5
    BB(0x82c) = 0;                                         /* E250, E251 */
#else
    BB(0x008) &= ~(1u << 19);                              /* set, nothing is sent (E253) */
    BB(0x00c) = (BB(0x00c) & ~(0x3fu << 24)) | 0x3eu << 24;   /* nothing is received at any other value (E253) */
    BB(0x050) &= ~(1u << 9);                               /* set, a receive right after a send hears nothing (E253) */
    BB(0x8c8) = 0;                                         /* weak senders (E253) */
#endif
    return ESP_OK;
}

/* ---- advertising ---- */
void blecore_g2_adv_program(const blecore_adv_cfg_t *cfg)
{
    static const uint8_t TYPE[4] = { 0u, 1u, 6u, 2u };     /* ADV_IND, ADV_DIRECT_IND, ADV_SCAN_IND, ADV_NONCONN_IND on the air */
    setup(0x8e89bed6u, 0x555555u);
    uint8_t adva[6]; for (int i = 0; i < 6; i++) { adva[i] = cfg->addr[5 - i]; }
    uint8_t n = cfg->type == 1u ? 6u : cfg->len;
    s_tx[0] = (uint8_t)(TYPE[cfg->type & 3u] | (cfg->txadd ? 0x40u : 0u) | (cfg->type == 1u && cfg->peer_random ? 0x80u : 0u));
    s_tx[1] = (uint8_t)(6u + n);
    memcpy(s_tx + 2, adva, 6); memcpy(s_tx + 8, cfg->type == 1u ? cfg->peer : cfg->data, n);
    s_rsp[0] = (uint8_t)(4u | (cfg->txadd ? 0x40u : 0u)); s_rsp[1] = (uint8_t)(6u + cfg->sr_len);
    memcpy(s_rsp + 2, adva, 6); memcpy(s_rsp + 8, cfg->sr_data, cfg->sr_len);
}

static IRAM_ATTR bool adv_channel(const blecore_adv_cfg_t *cfg, unsigned ch, blecore_g2_connind_t *ci)
{
    static const DRAM_ATTR uint8_t FREQ[3] = { 0, 24, 78 };
    bool got = false;
    BM(0x508) = FREQ[ch]; BM(0x554) = 0x40u | (37u + ch); BM(0x830) = lo20(s_tx);
    BM(EV_ADDR) = 0; BM(EV_END) = 0; BM(EV_OFF) = 0; BM(EV_CRCOK) = 0;
    BM(CHAIN) = cfg->type == 3u ? CHAIN_ONE : CHAIN_THEN_RX;
    BM(TX_START) = 1;
    if (!until_coarse(EV_END, 2000, 5) || cfg->type == 3u || !until(EV_OFF, 200)) { return false; }
    BM(EV_ADDR) = 0; BM(EV_END) = 0;
    /* the response is armed for whatever arrives and taken back unless it is a request to us (E219) */
    BM(0x830) = lo20(s_rsp); BM(CHAIN) = CHAIN_THEN_TX;
    if (until_coarse(EV_ADDR, 400, 5) && until(EV_END, 500)) {
        int64_t end = esp_timer_get_time();
        uint8_t type = s_rx[0] & 0xfu;
        if (BM(EV_CRCOK) && !memcmp(s_rx + 8, s_tx + 2, 6)) {
            if (type == 3u && s_rx[1] == 12u && (cfg->type == 0u || cfg->type == 2u) && (!(g_hci.adv_filter & 1u) || hci_fal_has((s_rx[0] >> 6) & 1u, s_rx + 2))) {
                BM(CHAIN) = CHAIN_LAST; BM(EV_END) = 0; until(EV_END, 1000);
            } else if (type == 5u && s_rx[1] == 34u) {
                radio_off(); got = true;
                ci->hdr = s_rx[0]; memcpy(ci->pdu, s_rx + 2, 34); ci->end_us = end;
            }
        }
    }
    radio_off();
    return got;
}

bool blecore_g2_adv_event(const blecore_adv_cfg_t *cfg, blecore_g2_connind_t *ci)
{
    for (unsigned ch = 0; ch < 3u; ch++) {
        portDISABLE_INTERRUPTS();
        bool got = adv_channel(cfg, ch, ci);
        portENABLE_INTERRUPTS();
        if (got) { return true; }
    }
    return false;
}

/* ---- connection ---- */
static uint8_t s_q[TXQ_N][2 + 255];              /* queued PDUs: length, LLID, payload with its MIC */
static enum { OUT_NONE, OUT_EMPTY, OUT_HEAD } s_out;   /* what the central has not acknowledged yet; it is sent again as it was (Vol 6 Part B 4.5.9) */
static uint8_t  s_sn, s_nesn, s_unmapped;
static bool     s_got, s_new;                    /* of the last event: the central was heard; s_rx holds a new packet */
static int64_t  s_anchor;                        /* start of the central's last packet; before the first, the end of the CONNECT_IND */
static uint32_t s_window;                        /* transmit window of the next event, us */

void blecore_g2_queue(blecore_conn_t *c, const uint8_t *payload, uint8_t len, uint8_t llid, uint8_t kind)
{
    uint8_t idx = (uint8_t)((c->q_head + c->q_n) % TXQ_N), *q = s_q[idx];
    c->q_op[idx] = llid == 3u ? payload[0] : 0u; c->q_kind[idx] = kind; c->q_len[idx] = len;
    if (c->enc_tx && len) {
        uint8_t nonce[13]; ll_ccm_nonce(nonce, c->tx_ctr++, false, c->iv);
        hci_ccm_crypt(true, c->sk, nonce, llid, payload, len, q + 2, q + 2 + len);
        len += 4u;
    } else {
        memcpy(q + 2, payload, len);
    }
    q[0] = len; q[1] = llid;
    c->q_n++;
}

static uint32_t widening(const blecore_conn_t *c)
{
    return LEAD_US + (uint32_t)((uint64_t)((int64_t)c->entry - s_anchor) * (ll_sca_ppm(c->sca) + OWN_PPM) / 1000000u);
}

int64_t blecore_g2_conn_open_us(const blecore_conn_t *c) { return (int64_t)c->entry - widening(c); }

bool blecore_g2_conn_start(blecore_conn_t *c, const blecore_g2_connind_t *ci)
{
    memset(c, 0, sizeof *c);
    c->csa1 = true;
    c->tx_octets = c->rx_octets = 27u; c->tx_time = c->rx_time = 328u; c->phy_tx = c->phy_rx = 1u;
    if (!blecore_conn_parse(c, ci->pdu + 12)) { return false; }
    s_out = OUT_NONE; s_sn = s_nesn = s_unmapped = 0; s_got = s_new = false;
    s_anchor = ci->end_us;
    s_window = 1250u * c->winsize;
    c->entry = (uint64_t)(ci->end_us + 1250 * (1 + (int64_t)c->winoffset));   /* Vol 6 Part B 4.5.3 */
    setup(c->aa, c->crcinit);
    return true;
}

/* The answer to what just arrived: acknowledge it, take our acknowledgement, choose what goes out. Runs between the end of the
 * central's packet and the start of ours, 150 us. */
static IRAM_ATTR void answer(blecore_conn_t *c, bool crc_ok)
{
    if (crc_ok) {
        uint8_t h = s_rx[0];
        if (s_out != OUT_NONE && ((h >> 2) & 1u) != s_sn) {
            s_sn ^= 1u;
            if (s_out == OUT_HEAD) {
                uint8_t i = c->q_head;
                if (c->q_op[i] == 0x05u) { c->enc_rx = true; }                                   /* LL_START_ENC_REQ is there: this packet may already be encrypted */
                else if (c->q_op[i] == 0x0bu) { c->enc_tx = false; c->enc_state = ENC_OFF; }     /* LL_PAUSE_ENC_RSP */
                if (c->q_kind[i] == 2u) { c->acl_done++; }
                c->q_head = (uint8_t)((i + 1u) % TXQ_N); c->q_n--; c->sent_n++;
            }
            s_out = OUT_NONE;
        }
        if (((h >> 3) & 1u) == s_nesn) { s_nesn ^= 1u; s_new = true; }
    }
    if (s_out == OUT_NONE) {
        const uint8_t *q = s_q[c->q_head];
        s_out = c->q_n ? OUT_HEAD : OUT_EMPTY;
        s_tx[0] = c->q_n ? q[1] : 1u; s_tx[1] = c->q_n ? q[0] : 0u;   /* LLID, length; an empty PDU has LLID 1 */
        memcpy(s_tx + 2, q + 2, s_tx[1]);
    }
    s_tx[0] = (uint8_t)((s_tx[0] & 3u) | s_nesn << 2 | s_sn << 3);
}

static IRAM_ATTR void event(blecore_conn_t *c, int64_t open, uint32_t listen, uint32_t k)
{
    BM(0x508) = k < 11u ? 2u + 2u * k : 4u + 2u * k; BM(0x554) = 0x40u | k; BM(0x830) = lo20(s_tx);
    BM(EV_ADDR) = 0; BM(EV_END) = 0; BM(EV_CRCOK) = 0;
    BM(CHAIN) = CHAIN_THEN_TX;
    int64_t left = open - esp_timer_get_time();
    if (BLECORE_POLL_US && left > 20) { esp_rom_delay_us((uint32_t)left - 10u); }   /* the last 10 us on the clock itself */
    while (esp_timer_get_time() < open) { }
    BM(RX_START) = 1;
    if (until_coarse(EV_ADDR, listen, 1)) {
        int64_t t = esp_timer_get_time();
        if (until(EV_END, 2500)) {                         /* 255 octets are 2088 us */
            bool ok = BM(EV_CRCOK) != 0u;
            answer(c, ok);
            BM(CHAIN) = CHAIN_LAST; BM(EV_END) = 0;
            until(EV_END, 400u + 8u * (s_tx[1] + 9u));
            s_got = ok;
            if (ok) { s_anchor = t - US_AA; }
        }
    }
    radio_off();
}

bool blecore_g2_conn_event(blecore_conn_t *c)
{
    c->sent_n = c->acl_done = 0; s_got = s_new = false;
    if (!c->q_n) {                                         /* a control reply goes alone, ahead of host data not yet queued */
        uint8_t llid, len, pdu[LLQ_MAX];
        if (llq_pop(&c->llq, &llid, pdu, &len)) { blecore_g2_queue(c, pdu, len, llid, 0u); }
    }
    if (c->chmap_pending && (c->counter == c->chmap_instant || (uint16_t)(c->chmap_instant - c->counter) >= 32768u)) {
        memcpy(c->chmap, c->pending_chmap, 5); c->chmap_pending = false; c->chmap_applied_at = c->counter;
    }
    uint32_t k = ll_csa1(&s_unmapped, c->hop, c->chmap), wide = widening(c);
    int64_t open = blecore_g2_conn_open_us(c);
    portDISABLE_INTERRUPTS();
    /* too late for this one: the event counts as missed and the schedule goes on */
    if (esp_timer_get_time() < open + LEAD_US / 2) { event(c, open, 2u * wide + s_window + US_AA, k); }
    portENABLE_INTERRUPTS();
    return s_got;
}

bool blecore_g2_conn_deliver(blecore_conn_t *c)
{
    if (s_new && s_rx[1]) { return blecore_conn_rx(c, s_rx + 2, s_rx[0], s_rx[1]); }
    return c->terminated;
}

void blecore_g2_conn_end(blecore_conn_t *c)
{
    if (c->proc_left && --c->proc_left == 0) { c->proc_timeout = true; }
    /* Vol 6 Part B 5.1.1: the event at the instant has a transmit window, WinOffset after the old interval */
    bool upd = c->upd_pending && (uint16_t)(c->counter + 1u) == c->upd_instant;
    c->entry = (uint64_t)(s_got ? s_anchor : (int64_t)c->entry) + 1250u * c->interval + (upd ? 1250u * c->upd_winoffset : 0u);
    if (s_got) { s_window = 0; c->synced = true; }
    if (upd) {
        s_window += 1250u * c->upd_winsize;
        c->interval = c->upd_interval; c->latency = c->upd_latency; c->timeout = c->upd_timeout;
        c->upd_pending = false; c->upd_applied = true; blecore_conn_proc_done(c, PROC_CPR);
    }
    c->counter++;
}
