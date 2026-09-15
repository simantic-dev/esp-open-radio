/* M3: passive legacy scanning as code. See blecore_scan.h. */
#include <string.h>
#include "blecore.h"
#include "blecore_scan.h"
#include "blecore_regs.h"
#include "esp_timer.h"

#define EM_DESCLIST 0x1000u   /* RX descriptors, 10 x 0x14 (E67, E84) */
#define EM_RXBUF    0x7800u   /* nine 0x400 buffers; a descriptor's data pointer is buffer + 5 (E84) */
#define N_DESC      10u
#define N_BUF       9u
#define BLECORE_INT_RX 0x004u /* INTRAW/INTACK bit 2: packet received (E84 gate 6) */

static unsigned s_slot, s_desc;            /* next exchange-table slot; next descriptor the hardware fills */
static unsigned s_empty;                   /* the descriptor holding no buffer, the chain end (desc 9 after HCI reset) */
static uint16_t s_window_us;

/* Exchange-table entry, silicon (E83 gate 2): bytes 2..5 the start time, +0xa the window in us. */
static const uint8_t ET_TEMPLATE[16] = { 0x02, 0x28, 0, 0, 0, 0, 0x70, 0x02, 0x00, 0x02, 0x10, 0x27, 0x00, 0x0c, 0x00, 0x0f };

static uint32_t now_hs(void)
{
    blecore_time_t t; if (!blecore_time_now(&t)) { return 0; } return t.halfslot;
}



esp_err_t blecore_scan_program(const blecore_scan_cfg_t *cfg)
{
    if (!cfg || cfg->window_us > 0xffffu) { return ESP_ERR_INVALID_ARG; }
    uint8_t *em = blecore_em_ptr(0);
    if (!em) { return ESP_ERR_INVALID_STATE; }
    s_window_us = (uint16_t)cfg->window_us;
    for (unsigned s = 0; s < 16u; s++) { em[BLECORE_EM_ET + s * 16u] = 0x18; em[BLECORE_EM_ET + s * 16u + 1] = 0x00; }
    for (unsigned n = 0; n < 12u; n++) { blecore_em_w16(BLECORE_EM_CS + n * 0x5au + 2u, (uint16_t)n); }
    memset(em + BLECORE_EM_CS, 0, 0x5au);
#ifndef BLECORE_SCAN_NO_CHTAB
    for (unsigned i = 0; i < 40u; i++) { em[BLECORE_EM_CHANNEL + i] = (uint8_t)(2u * i); }   /* E86: the vendor's table while scanning, index i holds 2i */
#endif
    /* CS0 in the vendor's order at scan start (E83 gate 1) */
    const uint32_t cs = BLECORE_EM_CS;
    blecore_em_w16(cs + 0x0cu, 0xbed6u); blecore_em_w16(cs + 0x0eu, 0x8e89u);     /* access address d6be898e */
    blecore_em_w16(cs + 0x10u, 0x5555u); blecore_em_w16(cs + 0x12u, 0x0055u);     /* CRC init 555555 */
    blecore_em_w16(cs + 0x46u, 0); blecore_em_w16(cs + 0x14u, 0); blecore_em_w16(cs + 0x16u, 0x8027u);
    blecore_em_w16(cs + 0x28u, 0); blecore_em_w16(cs + 0x2au, 0); blecore_em_w16(cs + 0x02u, 0x0800u);
    for (unsigned i = 0; i < 6u; i++) { em[cs + 6u + i] = cfg->addr[5u - i]; }
    blecore_em_w16(cs + 0x1cu, 0); blecore_em_w16(cs + 0x34u, 0);
    blecore_em_w16(cs + 0x18u, 0); blecore_em_w16(cs + 0x18u, 0x0bu);
    blecore_em_w16(cs + 0x00u, 0x0228u); blecore_em_w16(cs + 0x04u, 0x1000u);
    blecore_em_w16(cs + 0x20u, 0x0010u); blecore_em_w16(cs + 0x1au, 0x8010u);
#ifdef BLECORE_SCAN_CHMAP
    em[cs + 0x26u] = 0xe0u;   /* channel map 37/38/39 (E67 advertising template); the vendor's scan start never writes it */
#endif
    /* the RX descriptor ring as HCI reset leaves it (E67): desc k owns buffer k, desc 9 has none */
    static const uint16_t NEXT[N_DESC] = { 0x1014, 0x1028, 0x103c, 0x1050, 0x1064, 0x1078, 0x108c, 0x10a0, 0x10b4, 0x1000 };
    for (unsigned k = 0; k < N_DESC; k++) {
        uint32_t d = EM_DESCLIST + k * 0x14u;
        memset(em + d, 0, 0x14u);
        blecore_em_w16(d, k == 9u ? 0x9000u : NEXT[k]); blecore_em_w16(d + 2u, 0x8000u);
        blecore_em_w16(d + 0x12u, k < N_BUF ? (uint16_t)(EM_RXBUF + k * 0x400u + 5u) : 0u);
    }
    blecore_em_publish();
    blecore_wr(0x124u, 0x00010001u);                        /* E83 gate 1 */
    blecore_wr(0x364u, blecore_rd(0x364u));                 /* read-modify-write, unchanged (0xc0007900 measured) */
    s_slot = blecore_rd(BLECORE_O_EVTPROG) & 0x0fu; s_desc = 0; s_empty = N_DESC - 1u;
    return ESP_OK;
}

uint32_t blecore_scan_arm(uint32_t delay_hs)
{
    uint32_t fire = (now_hs() + delay_hs) & BLECORE_BASETIME_MASK;
    blecore_wr(BLECORE_O_EVTNEXT, fire);
    blecore_wr(BLECORE_O_EVTNEXTCFG, 0x270u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT); blecore_wr(BLECORE_O_INTACK2, 0x800u);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | BLECORE_INT_EVT);
    return fire;
}

bool blecore_scan_wait_fire(uint32_t timeout_us)
{
    int64_t t0 = esp_timer_get_time();
    while (!(blecore_rd(BLECORE_O_INTRAWSTAT) & BLECORE_INT_EVT)) { if (esp_timer_get_time() - t0 > timeout_us) { return false; } }
    return true;
}

unsigned blecore_scan_fire(uint32_t fire_hs)
{
    /* the ISR half (E84 gate 6), identical to advertising */
    (void)blecore_rd(BLECORE_O_INTSTAT);
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT);
    uint32_t cntl = blecore_rd(BLECORE_O_INTCNTL) & ~BLECORE_INT_EVT;
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    /* the window callback (E83 gate 2): three control-structure fields, then the entry */
    const uint32_t cs = BLECORE_EM_CS;
    blecore_em_w16(cs + 0x14u, 0); blecore_em_w16(cs, 0x0208u); blecore_em_w16(cs, 0x0208u); blecore_em_w16(cs + 0x18u, 0x0bu);
    s_slot = (s_slot + 1u) & 0x0fu;
    uint32_t T = (now_hs() + 2u) & BLECORE_BASETIME_MASK;   /* the vendor starts 2 half-slots after the timer (E83: fire 0x51a, entry 0x51c) */
    uint32_t off = BLECORE_EM_ET + s_slot * 16u;
    blecore_em_w16(off + 2u, (uint16_t)(T & 0xffffu));
    blecore_em_w16(off + 4u, (uint16_t)((T >> 16) & 0x0fffu));
    blecore_em_w16(off + 6u, 0x0270u); blecore_em_w16(off + 0xau, s_window_us);
    blecore_em_w16(off + 0xcu, 0x0c00u); blecore_em_w16(off + 0xeu, 0x0f00u); blecore_em_w16(off + 8u, 0x0200u);
    blecore_em_w16(off, (uint16_t)(ET_TEMPLATE[0] | ((uint16_t)ET_TEMPLATE[1] << 8)));
    blecore_em_publish();
    (void)now_hs();
    blecore_wr(BLECORE_O_EVTPROG, s_slot | 0x80000000u);
    blecore_wr(BLECORE_O_INTCNTL, cntl);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    (void)blecore_rd(BLECORE_O_EVTHANDSHAKE);
    return s_slot;
}

uint32_t blecore_scan_pending(void)
{
    return blecore_rd(BLECORE_O_INTRAWSTAT) & (BLECORE_INT_RX | BLECORE_INT_EVTEND);
}

unsigned blecore_scan_rx(void (*cb)(const blecore_scan_report_t *, void *), void *arg)
{
    (void)blecore_rd(BLECORE_O_INTSTAT);
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_RX);
    unsigned n = 0;
    const uint8_t *em = blecore_em_ptr(0);
    for (unsigned scanned = 0; scanned < N_DESC; scanned++) {
        uint32_t d = EM_DESCLIST + s_desc * 0x14u;
        uint16_t own = blecore_em_r16(d + 2u), ptr = blecore_em_r16(d + 0x12u);
        if ((own & 0x8000u) || !ptr) { break; }                /* not filled yet: the head waits */
        uint16_t hdr = blecore_em_r16(d + 4u), chrssi = blecore_em_r16(d + 6u);
        if (cb) {
            blecore_scan_report_t r;
            r.pdu_type = hdr & 0x0fu; r.txadd = (hdr & 0x40u) != 0; r.channel = (uint8_t)(chrssi >> 8); r.rssi = (int8_t)(chrssi & 0xffu);
            uint8_t len = (uint8_t)(hdr >> 8);
            for (unsigned i = 0; i < 6u; i++) { r.addr[i] = em[ptr + 5u - i]; }
            r.len = len > 6u ? (uint8_t)(len - 6u) : 0; if (r.len > 31u) { r.len = 31u; }
            memcpy(r.data, em + ptr + 6u, r.len);
            cb(&r, arg);
        }
        /* consume and free (E84 gate 7, E85 400200a8/400200ee): no buffer, next | 0x8000 (the new chain end), +2 0x9000 */
        blecore_em_w16(d + 0x12u, 0);
        blecore_em_w16(d, blecore_em_r16(d) | 0x8000u);
        blecore_em_w16(d + 2u, 0x9000u);
        /* the buffer goes to the previous chain end, which the core may now walk past (E85 40020356/40020386:
         * desc 0 got desc 1's buffer; gate 8: desc 9 carries buffers) */
        uint32_t e = EM_DESCLIST + s_empty * 0x14u;
        blecore_em_w16(e + 0x12u, ptr);
        blecore_em_w16(e, blecore_em_r16(e) & 0x7fffu);
        s_empty = s_desc;
        s_desc = (s_desc + 1u) % N_DESC; n++;
    }
    blecore_em_publish();
    for (int k = 0; k < 4; k++) { blecore_wr(BLECORE_O_PREFETCH, k ? 0x40000000u : blecore_rd(BLECORE_O_PREFETCH)); }
    return n;
}

uint32_t blecore_scan_end(uint32_t prev_fire_hs)
{
    (void)prev_fire_hs;
    (void)blecore_rd(BLECORE_O_INTSTAT);
    blecore_wr(BLECORE_O_EVTHANDSHAKE, blecore_rd(BLECORE_O_EVTHANDSHAKE) | 1u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVTEND);
    /* the end-of-frame handler (E84 gate 5) */
    const uint32_t cs = BLECORE_EM_CS;
    (void)blecore_em_r16(cs + 0x18u); (void)blecore_em_r16(EM_DESCLIST);
    blecore_em_w16(cs + 0x04u, 0x1000u);   /* E84 gate 5/6: always 0x1000, also after packets were consumed */ blecore_em_w16(cs + 0x20u, 0x0010u); blecore_em_w16(cs + 0x1au, 0x8010u);
    blecore_em_w16(cs + 0x46u, 0); blecore_em_w16(cs + 0x14u, 0); blecore_em_w16(cs, blecore_em_r16(cs));
    blecore_em_publish();
    uint32_t fire = (now_hs() + 3u) & BLECORE_BASETIME_MASK;
    blecore_wr(BLECORE_O_EVTNEXT, fire);
    blecore_wr(BLECORE_O_EVTNEXTCFG, 0x270u);
    blecore_wr(BLECORE_O_INTACK, BLECORE_INT_EVT);
    blecore_wr(BLECORE_O_INTACK2, 0x800u);
    blecore_wr(BLECORE_O_INTCNTL, blecore_rd(BLECORE_O_INTCNTL) | BLECORE_INT_EVT);
    return fire;
}
