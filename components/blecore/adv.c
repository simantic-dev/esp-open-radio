/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* L4/L5: legacy advertising as code. See blecore_adv.h. */
#include <string.h>
#include "blecore.h"
#include "blecore_adv.h"
#include "blecore_regs.h"
#include "esp_timer.h"

#define EM_TXDESC   0x1400u   /* TX descriptor (E56/E67) */
#define EM_TXDESC2  0x140Eu   /* its chained second descriptor */
#define EM_PAYLOAD  0x2400u   /* AdvData; the core prepends AdvA from the control structure */
#define EM_SRPAY    0x2440u   /* ScanRspData */
#define EM_DESCLIST 0x1000u   /* the HCI-reset-time descriptor list, stride 0x14 (E67) */

static unsigned s_slot;

/* Exchange-table entry template, silicon (E67): bytes 2..5 carry the start
 * time (27-bit half-slot), the rest is the ADV_IND event descriptor. */
static const uint8_t ET_TEMPLATE[16] = { 0x02, 0x28, 0, 0, 0, 0, 0x70, 0x02, 0x00, 0x02, 0xf7, 0x0a, 0x00, 0x0c, 0x00, 0x0f };
/* E104: the fine time (0..624, counting down) of the advertising timer fire and of the entry; the vendor's is
 * 0x270 = 624 (the start of the half-slot). A probe may move it so that a central's CONNECT_IND, which is
 * T_IFS-locked to our ADV_IND, arrives at a different fine phase on each event. */
static uint16_t s_fine = 0x270u;
void blecore_adv_set_fine(uint16_t fine) { s_fine = fine; }

/* Control structure 0 as the vendor leaves it at Adv Enable (E67): own
 * address at +6, access address d6be898e at +0xc, CRC init 555555 at +0x10,
 * TX descriptor pointer at +0x1c, channel map 37/38/39 at +0x26. */
static const uint8_t CS_TEMPLATE[0x34] = {
    0x04, 0x04, 0x00, 0x08, 0x00, 0x00, 0,0,0,0,0,0, 0xd6, 0xbe, 0x89, 0x8e,
    0x55, 0x55, 0x55, 0x00, 0x00, 0x00, 0x27, 0x80, 0x0b, 0x00, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00 };

esp_err_t blecore_adv_program(const blecore_adv_cfg_t *cfg)
{
    if (!cfg || cfg->len > 31u || cfg->sr_len > 31u) { return ESP_ERR_INVALID_ARG; }
    uint8_t *em = blecore_em_ptr(0);
    if (!em) { return ESP_ERR_INVALID_STATE; }
    /* exchange table: every slot idle (0x18), as the vendor's HCI reset leaves it */
    for (unsigned s = 0; s < 16u; s++) { em[BLECORE_EM_ET + s * 16u] = 0x18; em[BLECORE_EM_ET + s * 16u + 1] = 0x00; }
    /* control structures: index word in each of the 12 (stride 0x5a), CS0 built */
    for (unsigned n = 0; n < 12u; n++) { blecore_em_w16(BLECORE_EM_CS + n * 0x5au + 2u, (uint16_t)n); }
    memcpy(em + BLECORE_EM_CS, CS_TEMPLATE, sizeof CS_TEMPLATE);
#ifndef BLECORE_ADV_NO_CHTAB
    for (unsigned i = 0; i < 40u; i++) { em[BLECORE_EM_CHANNEL + i] = (uint8_t)(2u * i); }   /* E86 channel table; all zero sent on channel 37 only (sniffer, E87) */
#endif
    for (unsigned i = 0; i < 6u; i++) { em[BLECORE_EM_CS + 6u + i] = cfg->addr[5u - i]; }   /* little-endian on air */
    if (cfg->txadd) { blecore_em_w16(BLECORE_EM_CS + 2u, (uint16_t)(blecore_em_r16(BLECORE_EM_CS + 2u) | 0x0080u)); }   /* E112: CS0 +0x02 bit 7 is TxAdd (the descriptor's header bit 6 is not) */
    /* the descriptor list the vendor's HCI reset builds (E67): 10 x { next, .., 0x8000 } -- built ONCE, like
     * the HCI reset that owns it. E103 measured that rebuilding it when advertising resumes after a
     * connection orphans the hardware's chain: its pointer is still part-way round the ring, the rebuilt
     * end (descriptor 9, no buffer) is reached after a few receptions, and nothing is received again. */
    static bool ring_built;
    if (!ring_built) {
        static const uint16_t NEXT[10] = { 0x1014, 0x1028, 0x103c, 0x1050, 0x1064, 0x1078, 0x108c, 0x10a0, 0x10b4, 0x1000 };
        static const uint16_t TAG[10]  = { 0x7805, 0x7c05, 0x8005, 0x8405, 0x8805, 0x8c05, 0x9005, 0x9405, 0x9805, 0x0000 };
        for (unsigned k = 0; k < 10u; k++) {
            uint32_t d = EM_DESCLIST + k * 0x14u;
            blecore_em_w16(d, k == 9u ? 0x9000u : NEXT[k]); blecore_em_w16(d + 2u, 0x8000u); blecore_em_w16(d + 0x12u, TAG[k]);
        }
        blecore_em_w16(EM_DESCLIST + 9u * 0x14u + 0x12u, 0x0000u);
        ring_built = true;
    }
    /* TX descriptor: next = second descriptor, header = (6 + len) << 8 | type | 0x20, data pointer. The second descriptor is the SCAN_RSP
     * (type 4, AdvA only until it has data). The 0x20 bit is ChSel: only ADV_IND and ADV_DIRECT_IND carry it. */
    static const uint8_t HDR[4] = { 0x20, 0x21, 0x06, 0x02 };   /* ADV_IND, ADV_DIRECT_IND (ChSel set), ADV_SCAN_IND, ADV_NONCONN_IND */
    uint8_t t = cfg->type & 3u, plen = (uint8_t)(t == 1u ? 12u : 6u + cfg->len);
    uint16_t hdr = (uint16_t)(HDR[t] | (t == 1u && cfg->peer_random ? 0x80u : 0u) | ((uint16_t)plen << 8));
    blecore_em_w16(EM_TXDESC, EM_TXDESC2);
    blecore_em_w16(EM_TXDESC + 2u, hdr);
    blecore_em_w16(EM_TXDESC + 4u, EM_PAYLOAD);
    blecore_em_w16(EM_TXDESC + 0xau, 0x0d00u);
    blecore_em_w16(EM_TXDESC2, EM_TXDESC); blecore_em_w16(EM_TXDESC2 + 2u, (uint16_t)(0x0004u | ((6u + cfg->sr_len) << 8))); blecore_em_w16(EM_TXDESC2 + 4u, EM_SRPAY);
    blecore_em_w16(EM_TXDESC2 + 0xau, 0x0d00u);
    memset(em + EM_PAYLOAD, 0, 32u);
    if (t == 1u) { memcpy(em + EM_PAYLOAD, cfg->peer, 6); } else { memcpy(em + EM_PAYLOAD, cfg->data, cfg->len); }
    memset(em + EM_SRPAY, 0, 32u); if (cfg->sr_len) { memcpy(em + EM_SRPAY, cfg->sr_data, cfg->sr_len); }
    blecore_em_publish();
    s_slot = blecore_rd(BLECORE_O_EVTPROG) & 0x0fu;
    return ESP_OK;
}

static uint32_t now_hs(void)
{
    blecore_time_t t; if (!blecore_time_now(&t)) { return 0; } return t.halfslot;
}

uint32_t blecore_adv_arm(uint32_t delay_hs)
{
    uint32_t fire = (now_hs() + delay_hs) & BLECORE_BASETIME_MASK;
    blecore_wr(BLECORE_O_EVTNEXT, fire);
    blecore_wr(BLECORE_O_EVTNEXTCFG, s_fine);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | BLECORE_INT_EVT);
    return fire;
}

bool blecore_adv_wait_fire(uint32_t timeout_us)
{
    int64_t t0 = esp_timer_get_time();
    while (!(blecore_rd(BLECORE_O_INTRAWSTAT) & BLECORE_INT_EVT)) { if (esp_timer_get_time() - t0 > timeout_us) { return false; } }
    return true;
}

static unsigned fire_entry(uint32_t fire_hs, uint16_t cs_word)
{
    /* the vendor's timer-fire handler, in its order (E54 stores, E68 loads) */
    (void)blecore_rd(BLECORE_O_INTSTAT);
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT | BLECORE_INT_EVTEND);   /* a leftover event end would be read as this event's, and every later one would be an interval late (E237) */
    uint32_t cntl = blecore_rd(BLECORE_O_INTCNTL) & ~BLECORE_INT_EVT;
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    (void)now_hs();
    for (int k = 0; k < 3; k++) { blecore_wr(BLECORE_O_PREFETCH, 0x0du); (void)blecore_rd(BLECORE_O_PREFETCH); }
    blecore_wr(BLECORE_O_PREFETCH, 0x4000000du);
    /* the next slot's entry: word 0 (the status byte 0x02) last */
    s_slot = (s_slot + 1u) & 0x0fu;
    uint32_t T = (fire_hs + 3u) & BLECORE_BASETIME_MASK, off = BLECORE_EM_ET + s_slot * 16u;
    blecore_em_w16(off + 2u, (uint16_t)(T & 0xffffu));
    blecore_em_w16(off + 4u, (uint16_t)((T >> 16) & 0x0fffu));
    for (unsigned k = 6; k < 16u; k += 2u) { blecore_em_w16(off + k, (uint16_t)(ET_TEMPLATE[k] | ((uint16_t)ET_TEMPLATE[k + 1] << 8))); }
    blecore_em_w16(off + 6u, s_fine);   /* E104: the entry's fine time, same as the timer's */
    blecore_em_w16(off + 8u, cs_word);   /* the control structure the entry runs: CS0 = 0x200 (E67) */
    blecore_em_w16(off, (uint16_t)(ET_TEMPLATE[0] | ((uint16_t)ET_TEMPLATE[1] << 8)));
    blecore_em_publish();
    (void)now_hs();
    blecore_wr(BLECORE_O_EVTPROG, s_slot | 0x80000000u);
    (void)now_hs();
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    return s_slot;
}

unsigned blecore_adv_fire(uint32_t fire_hs) { return fire_entry(fire_hs, (uint16_t)(BLECORE_EM_CS / 2u)); }

uint32_t blecore_adv_end(uint32_t prev_fire_hs, uint32_t interval_hs)
{
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
    uint32_t fire = (prev_fire_hs + interval_hs) & BLECORE_BASETIME_MASK;
    blecore_wr(BLECORE_O_EVTNEXT, fire);
    blecore_wr(BLECORE_O_EVTNEXTCFG, s_fine);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | BLECORE_INT_EVT);
    return fire;
}

uint8_t blecore_adv_last_status(void)
{
    const uint8_t *em = blecore_em_ptr(BLECORE_EM_ET + s_slot * 16u);
    return em ? em[0] : 0xffu;
}
