/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Central role, stage 2. See blecore_master.h and docs/measured-behaviour.md E165. */
#include <string.h>
#include "blecore.h"
#include "blecore_master.h"
#include "blecore_scan.h"
#include "blecore_regs.h"
#include "esp_timer.h"

#define CS0       BLECORE_EM_CS
#define EM_TXD_A  0x1400u    /* the CONNECT_IND descriptor becomes the first of two empty TX descriptors (E124 run 1010, E165) */
#define EM_TXD_B  0x140eu
#define EM_TXBUF  0x3000u    /* the peripheral's TX buffer pool (conn.c) is unused here */
#define HS_WRAP   ((uint64_t)1 << 27)
#define HALFUS(hs, fine) ((uint64_t)(hs) * 625u + (624u - (fine)))

static void reply(blecore_master_t *m, const uint8_t *p, uint8_t len)
{
    if (m->pend_len) { return; }   /* ponytail: one reply at a time; the peer's procedures are serial */
    memcpy(m->pend, p, len); m->pend_len = len;
}

static void cb_rx(const blecore_scan_report_t *r, void *arg)
{
    blecore_master_t *m = arg; m->rx_pdus++;
    if (!m->first_hdr) { m->first_hdr = blecore_scan_rx_hdr; m->first_chan = r->channel; }
    uint16_t hdr = blecore_scan_rx_hdr; uint8_t len = (uint8_t)(hdr >> 8);
    /* the scan drain splits the payload into addr (octets 0-5, reversed) and data */
    uint8_t op = len ? r->addr[5] : 0;
    if ((hdr & 3u) != 3u || !len) { return; }
    if (op == 0x0cu) {   /* LL_VERSION_IND: answer once with ours (Vol 6 Part B 5.1.5) */
        static const uint8_t v[6] = { 0x0c, 0x09, 0xff, 0xff, 0x00, 0x00 };   /* BT 5.0, company 0xffff (unassigned), subversion 0 */
        if (!m->ver_sent) { m->ver_sent = true; reply(m, v, sizeof v); }
    } else if (op == 0x0eu || op == 0x08u) {   /* LL_PERIPHERAL_FEATURE_REQ / LL_FEATURE_REQ: LL_FEATURE_RSP, no optional feature (we implement none of them) */
        static const uint8_t f[9] = { 0x09 };
        reply(m, f, sizeof f);
    }
}

static void arm(const blecore_master_t *m)
{
    blecore_wr(BLECORE_O_EVTNEXT, (m->T - 3u) & BLECORE_BASETIME_MASK);   /* the entry sits 3 half-slots after the timer, as every connection entry (E95) */
    blecore_wr(BLECORE_O_EVTNEXTCFG, 0x270u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | BLECORE_INT_EVT);
}

bool blecore_master_start(blecore_master_t *m, const uint8_t ll[22], uint32_t adv_rx_hs, uint16_t adv_rx_fine, uint8_t adv_len)
{
    memset(m, 0, sizeof *m); memcpy(m->lldata, ll, 22);
    m->win_off = blecore_em_r16(CS0 + 0x44u);   /* E165: what the core put on the air */
    uint8_t winsize = ll[7]; m->interval = (uint16_t)(ll[10] | ll[11] << 8);
    uint16_t twoint = (uint16_t)(2u * m->interval - 4u);
    /* the connected CS0 image the vendor writes right after the CONNECT_IND (E124, E165); the rest of CS0 is the initiating image's */
    blecore_em_w16(CS0 + 0x00u, 0x0002u); blecore_em_w16(CS0 + 0x04u, 0x1100u);
    blecore_em_w16(CS0 + 0x0cu, (uint16_t)(ll[0] | ll[1] << 8)); blecore_em_w16(CS0 + 0x0eu, (uint16_t)(ll[2] | ll[3] << 8));
    blecore_em_w16(CS0 + 0x10u, (uint16_t)(ll[4] | ll[5] << 8)); blecore_em_w16(CS0 + 0x12u, ll[6]);
    blecore_em_w16(CS0 + 0x16u, 0xca00u); blecore_em_w16(CS0 + 0x1au, 0x001eu);
    blecore_em_w16(CS0 + 0x1eu, twoint); blecore_em_w16(CS0 + 0x20u, twoint);
    blecore_em_w16(CS0 + 0x22u, (uint16_t)(ll[16] | ll[17] << 8)); blecore_em_w16(CS0 + 0x24u, (uint16_t)(ll[18] | ll[19] << 8));
    blecore_em_w16(CS0 + 0x26u, (uint16_t)(ll[20] | (ll[21] & 0x1fu) << 8)); blecore_em_w16(CS0 + 0x28u, 0x00fbu);
    blecore_em_w16(CS0 + 0x56u, 0x0101u);
    blecore_em_w16(EM_TXD_A, 0x8000u | EM_TXD_B); blecore_em_w16(EM_TXD_A + 2u, 0); blecore_em_w16(EM_TXD_A + 4u, 0);
    blecore_em_w16(EM_TXD_B, 0x8000u | EM_TXD_A); blecore_em_w16(EM_TXD_B + 2u, 0); blecore_em_w16(EM_TXD_B + 4u, 0);
    blecore_em_publish();
    /* The first anchor: the transmit window opens 1.25 ms + WinOffset x 1.25 ms after the CONNECT_IND ends and lasts WinSize x 1.25 ms
     * (Vol 6 Part B 4.5.3). The CONNECT_IND ends adv_rx + the rest of the ADV_IND + T_IFS 150 us + the CONNECT_IND (access address 40 us,
     * header+payload+CRC 312 us). MODELED SIMPLIFICATION: we transmit in the middle of the window (rounded up to a half-slot); the vendor
     * transmitted 2.0 ms into a 2.5 ms window (E165), any point of the window is allowed. */
    uint64_t t = HALFUS(adv_rx_hs, adv_rx_fine) + 2u * (8u * (2u + adv_len + 3u) + 150u + 40u + 312u);
    t += 2u * 1250u * (1u + m->win_off) + 1250u * winsize;
    m->T = (uint32_t)(((t + 624u) / 625u) & BLECORE_BASETIME_MASK);
    blecore_time_t now; if (!blecore_time_now(&now)) { return false; }
    uint32_t lead = (m->T - 3u - now.halfslot) & BLECORE_BASETIME_MASK;
    if (lead > (1u << 20) || lead < 2u) { return false; }
    m->slot = blecore_rd(BLECORE_O_EVTPROG) & 0x0fu;
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
    arm(m);
    return true;
}

static bool wait_raw(uint32_t bit, int64_t us)
{
    int64_t t0 = esp_timer_get_time();
    while (!(blecore_rd(BLECORE_O_INTRAWSTAT) & bit)) { if (esp_timer_get_time() - t0 > us) { return false; } }
    return true;
}

static void fire(blecore_master_t *m)
{
    (void)blecore_rd(BLECORE_O_INTSTAT);
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT);
    uint32_t cntl = blecore_rd(BLECORE_O_INTCNTL) & ~BLECORE_INT_EVT;
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    blecore_em_w16(CS0 + 0x50u, m->counter);
    blecore_em_w16(CS0 + 0x00u, m->txq ? 0x0602u : 0x0002u);
    m->slot = (m->slot + 1u) & 0x0fu;
    uint32_t off = BLECORE_EM_ET + m->slot * 16u;
    blecore_em_w16(off + 2u, (uint16_t)(m->T & 0xffffu)); blecore_em_w16(off + 4u, (uint16_t)((m->T >> 16) & 0x07ffu));
    blecore_em_w16(off + 6u, 0x0270u); blecore_em_w16(off + 8u, (uint16_t)(CS0 / 2u));
    blecore_em_w16(off + 0xau, 0x04e2u);   /* E165: the vendor's value for every event of an empty-PDU link; what it carries is not known */
    blecore_em_w16(off + 0xcu, 0); blecore_em_w16(off + 0xeu, 0x0f00u);
    blecore_em_w16(off, m->counter == 0 ? 0xf802u : 0x7002u);
    blecore_em_publish();
    blecore_wr(BLECORE_O_EVTPROG, m->slot | 0x80000000u);
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
}

void blecore_master_run(blecore_master_t *m, unsigned events, uint8_t reason)
{
    uint8_t *em = blecore_em_ptr(0);
    unsigned timeout_events = ((unsigned)(m->lldata[14] | m->lldata[15] << 8) + m->interval - 1u) / m->interval;
    for (unsigned n = 0; n < events + (reason != 0xffu ? 4u : 0u); n++) {
        if (n == events && reason != 0xffu) {   /* LL_TERMINATE_IND goes in the next free descriptor; a reply still waiting is dropped */
            m->pend[0] = 0x02u; m->pend[1] = reason; m->pend_len = 2; m->term = true;
        }
        if (!m->txq && m->pend_len) {   /* announce one PDU in the TX ring head (E93 steps 1-4; descriptors alternate, fresh buffer slot each) */
            uint32_t d = m->tx_b ? EM_TXD_B : EM_TXD_A, nx = m->tx_b ? EM_TXD_A : EM_TXD_B, buf = EM_TXBUF + 0x1bu * (m->tx_n++ & 15u);
            memcpy(em + buf, m->pend, m->pend_len);
            blecore_em_w16(d + 2u, (uint16_t)(m->pend_len << 8 | 3u)); blecore_em_w16(d + 4u, (uint16_t)buf); blecore_em_w16(d, (uint16_t)nx);
            blecore_em_publish(); m->txq = 1; m->pend_len = 0;
        }
        if (!wait_raw(BLECORE_INT_EVT, 1250000ll * m->interval / 1000 + 20000)) { m->lost = true; return; }
        fire(m);
        if (!wait_raw(BLECORE_INT_EVTEND, 20000)) { m->lost = true; return; }
        blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
        blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
        unsigned got = blecore_scan_rx(cb_rx, m);
        m->events++;
        if (got) { m->rx_events++; m->miss_run = 0; } else { if (++m->miss_run > m->miss_max) { m->miss_max = m->miss_run; } }
        if (m->txq && (blecore_em_r16(m->tx_b ? EM_TXD_B : EM_TXD_A) & 0x8000u)) {   /* the hardware marked it sent */
            m->txq = 0; m->tx_b ^= 1u; m->pdus_sent++;
            if (m->term) { m->terminated_sent = true; return; }
        }
        if (m->miss_run >= timeout_events) { m->lost = true; return; }
        m->counter++; m->T = (m->T + 4u * m->interval) & BLECORE_BASETIME_MASK;
        arm(m);
    }
}
