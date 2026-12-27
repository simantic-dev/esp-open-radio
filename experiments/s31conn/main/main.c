/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* ESP32-S31: a peripheral that holds a connection, from our own writes to the Bluetooth MAC block (E235). No Bluetooth controller library:
 * only the vendor PHY (esp_phy_enable) and esp_btbb_enable(). The register sequence is E234's (fw/poke command c); added here are the
 * link-layer control procedures a central starts, retransmission, and a GATT server of two services, enough for a stock central to
 * discover, read and write. LE 1M, 27-octet PDUs, one packet each way per event, no encryption, no latency.
 * An experiment, not a controller: polled with interrupts off on the second core.
 * GATT: service fff0, characteristic fff1 (read, write): 4 octets connection events so far, 4 octets last written. */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_attr.h"
#include "esp_phy_init.h"
#include "esp_private/esp_modem_clock.h"
#include "esp_cpu.h"
#include "esp_random.h"
#include "esp_rom_sys.h"
#include "private/esp_coexist_internal.h"

#define RD(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define BM(o) RD(0x20101000u + (o))
#define RST   0x20109c10u
enum { START_TX = 0x400, START_RX = 0x404, STOP = 0x410, E_ADDR = 0x434, E_END = 0x43c, E_OFF = 0x450, E_CRCOK = 0x470, CHAIN = 0x4b0,
       FREQ = 0x508, WHITEN = 0x554, TXPTR = 0x830, RXPTR = 0x834 };   /* E234 */
#define LOW(p) (((uint32_t)(uintptr_t)(p) & 0x3fffff) >> 2)

#define QN 8
typedef struct { uint8_t b[32]; } pdu_t;   /* header, length, up to 27 octets */
static DRAM_ATTR pdu_t q[QN] __attribute__((aligned(16))), empty __attribute__((aligned(16))), advp[2] __attribute__((aligned(16)));
static DRAM_ATTR uint8_t rx[272] __attribute__((aligned(16)));
static uint32_t qh, qt, us;
static uint8_t *cur;   /* the PDU sent and not acknowledged, an empty one too: it is repeated until it is (4.5.9) */

static struct {
    uint8_t map[5], used[37], nused, hop, unmapped, nesn, sn, end, versent, op[16], nop, up_win, chans;
    uint16_t ev, interval, timeout, up_at, up_off, up_int, up_to, map_at; uint8_t newmap[5]; bool up, mapup;
    uint32_t seen, good, badcrc, missed, resent, rxnew, ctrl, att, updates, maps, maxmiss;
} c;
static uint32_t s_written, s_events;

static IRAM_ATTR int until(uint32_t off, uint32_t lim_us)
{
    uint32_t t0 = esp_cpu_get_cycle_count(), lim = lim_us * us;
    while (!BM(off)) if (esp_cpu_get_cycle_count() - t0 > lim) return 0;
    return 1;
}
static IRAM_ATTR void clear(void) { BM(E_ADDR) = 0; BM(E_END) = 0; BM(E_OFF) = 0; BM(E_CRCOK) = 0; }
static uint16_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }

static void push(uint8_t llid, const uint8_t *p, uint8_t n)
{
    if (qt - qh >= QN || n > 27) return;
    pdu_t *d = &q[qt % QN]; d->b[0] = llid; d->b[1] = n; memcpy(d->b + 2, p, n); qt++;
}
#define LL(...) do { const uint8_t p_[] = { __VA_ARGS__ }; push(3, p_, sizeof p_); } while (0)
static void att(const uint8_t *p, uint8_t n) { uint8_t b[27] = { n, 0, 4, 0 }; memcpy(b + 4, p, n); push(2, b, n + 4); }
#define ATT(...) do { const uint8_t p_[] = { __VA_ARGS__ }; att(p_, sizeof p_); } while (0)

static void set_map(const uint8_t m[5]) { memcpy(c.map, m, 5); c.nused = 0; for (int k = 0; k < 37; k++) if (m[k / 8] >> (k % 8) & 1) c.used[c.nused++] = k; }

/* Core specification Vol 6 Part B 2.4.2 and 5.1. What we do not have is answered LL_UNKNOWN_RSP, as 5.1 allows for a feature not claimed. */
static void ll_control(const uint8_t *p, uint8_t n)
{
    c.ctrl++; if (c.nop < sizeof c.op) c.op[c.nop++] = p[0];
    switch (p[0]) {
    case 0x00: if (n < 12) return; c.up = true; c.up_win = p[1]; c.up_off = le16(p + 2); c.up_int = le16(p + 4); c.up_to = le16(p + 8); c.up_at = le16(p + 10); return;
    case 0x01: if (n < 8) return; c.mapup = true; memcpy(c.newmap, p + 1, 5); c.map_at = le16(p + 6); return;
    case 0x02: c.end = p[1]; return;
    case 0x08: LL(0x09, 0x10, 0, 0, 0, 0, 0, 0, 0); return;   /* LL_FEATURE_RSP: LE Ping */
    case 0x0c: if (!c.versent) { c.versent = 1; LL(0x0c, 0x09, 0xff, 0xff, 0x01, 0x00); } return;
    case 0x12: LL(0x13); return;
    case 0x03: LL(0x0d, 0x1a); return;                        /* LL_ENC_REQ: LL_REJECT_IND, unsupported remote feature */
    case 0x07: case 0x09: case 0x0d: case 0x11: case 0x13: return;
    default: LL(0x07, p[0]);
    }
}

static const struct { uint16_t type; uint8_t len, v[7]; } db[] = {   /* handle = index + 1 */
    { 0x2800, 2, { 0x00, 0x18 } }, { 0x2803, 5, { 0x02, 3, 0, 0x00, 0x2a } }, { 0x2a00, 7, { 'S', '3', '1', 'G', 'A', 'T', 'T' } },
    { 0x2800, 2, { 0xf0, 0xff } }, { 0x2803, 5, { 0x0a, 6, 0, 0xf1, 0xff } }, { 0xfff1, 0, { 0 } } };
#define NDB ((int)(sizeof db / sizeof db[0]))
static uint8_t val(int h, uint8_t *o)
{
    if (h == 6) { memcpy(o, &s_events, 4); memcpy(o + 4, &s_written, 4); return 8; }
    memcpy(o, db[h - 1].v, db[h - 1].len); return db[h - 1].len;
}
static int group_end(int h) { while (h < NDB && db[h].type != 0x2800) h++; return h; }
static void att_rx(const uint8_t *p, uint8_t n)   /* Core specification Vol 3 Part F, MTU 23 */
{
    c.att++; uint8_t o[23], v[8], op = p[0]; int k = 2; uint16_t a = n >= 3 ? le16(p + 1) : 0, z = n >= 5 ? le16(p + 3) : 0;
    uint8_t err = 0x0a;
    switch (op) {
    case 0x02: ATT(0x03, 23, 0); return;
    case 0x04:   /* Find Information */
        o[0] = 0x05; o[1] = 1;
        for (int h = a ? a : 1; h <= NDB && h <= z && k + 4 <= 23; h++, k += 4) { o[k] = h; o[k + 1] = 0; o[k + 2] = db[h - 1].type; o[k + 3] = db[h - 1].type >> 8; }
        break;
    case 0x06:   /* Find By Type Value: primary service by UUID */
        o[0] = 0x07; k = 1;
        for (int h = a ? a : 1; n == 9 && h <= NDB && h <= z; h++)
            if (db[h - 1].type == le16(p + 5) && db[h - 1].len == 2 && !memcmp(db[h - 1].v, p + 7, 2)) { o[k] = h; o[k + 1] = 0; o[k + 2] = group_end(h); o[k + 3] = 0; k += 4; }
        if (k == 1) k = 2;
        else { att(o, k); return; }
        break;
    case 0x08: case 0x10:   /* Read By Type, Read By Group Type */
        o[0] = op + 1; o[1] = 0;
        for (int h = a ? a : 1; n == 7 && h <= NDB && h <= z; h++) {
            if (db[h - 1].type != le16(p + 5)) continue;
            uint8_t l = val(h, v), e = l + (op == 0x10 ? 4 : 2);
            if ((o[1] && o[1] != e) || k + e > 23) break;
            o[1] = e; o[k++] = h; o[k++] = 0; if (op == 0x10) { o[k++] = group_end(h); o[k++] = 0; }
            memcpy(o + k, v, l); k += l;
        }
        break;
    case 0x0a: case 0x0c:   /* Read, Read Blob */
        if (a < 1 || a > NDB) { err = 0x01; break; }
        { uint8_t l = val(a, v), off = op == 0x0c ? z : 0; if (off > l) { err = 0x07; break; } o[0] = op + 1; memcpy(o + 1, v + off, l - off); att(o, 1 + l - off); return; }
    case 0x12: case 0x52:   /* Write Request, Write Command */
        if (a == 6 && n == 7) { memcpy(&s_written, p + 3, 4); if (op == 0x12) ATT(0x13); return; }
        if (op == 0x52) return;
        err = a == 6 ? 0x0d : 0x03; break;
    case 0x1e: return;
    default: if (op & 0x40) return; err = 0x06;
    }
    if (k > 2) att(o, k); else ATT(0x01, op, a, a >> 8, err);
}

static void data_rx(void)
{
    uint8_t n = rx[1], *p = rx + 2;
    if (!n) return;
    if ((rx[0] & 3) == 3) ll_control(p, n);
    else if ((rx[0] & 3) == 2 && n >= 5 && le16(p) == n - 4) {
        if (le16(p + 2) == 4) att_rx(p + 4, n - 4);
        else if (le16(p + 2) == 6 && p[4] == 1) { const uint8_t f[] = { 2, 0, 6, 0, 0x05, 0x05 }; push(2, f, sizeof f); }   /* SMP: pairing not supported */
    }
}

/* E234: our advertisement, then a receive; true with the CONNECT_IND in rx and t = the cycle count at its end */
static IRAM_ATTR bool adv_one(int ch, uint32_t *t)
{
    static const DRAM_ATTR uint8_t freq[3] = { 0, 24, 78 }; bool got = false;
    BM(FREQ) = freq[ch]; BM(WHITEN) = 0x40 | (37 + ch); BM(TXPTR) = LOW(advp); clear(); rx[0] = 0;
    BM(CHAIN) = 0xb; BM(START_TX) = 1;
    if (until(E_END, 2000) && until(E_OFF, 200)) {
        BM(E_ADDR) = 0; BM(E_END) = 0; BM(CHAIN) = 3;
        got = until(E_END, 900) && BM(E_CRCOK) && (rx[0] & 0xf) == 5 && rx[1] == 34; *t = esp_cpu_get_cycle_count();
        for (int k = 0; got && k < 6; k++) got = rx[8 + k] == advp[0].b[2 + k];
    }
    BM(CHAIN) = 1; BM(STOP) = 1; esp_rom_delay_us(20); return got;
}

/* one connection event; true if the central was heard, *anchor = the cycle count at its address event */
static IRAM_ATTR bool event(uint32_t k, uint32_t at, uint32_t open, uint32_t *anchor, bool *fresh)
{
    bool heard = false; *fresh = false;
    BM(FREQ) = k < 11 ? 2 + 2 * k : 4 + 2 * k; BM(WHITEN) = 0x40 | k; BM(TXPTR) = LOW(&empty);
    clear(); rx[0] = 0; BM(CHAIN) = 7;
    while ((int32_t)(esp_cpu_get_cycle_count() - at) < 0) ;
    BM(START_RX) = 1;
    if (until(E_ADDR, open)) {
        *anchor = esp_cpu_get_cycle_count(); heard = true;
        bool ok = until(E_END, 2500) && BM(E_CRCOK);
        if (ok) {   /* 4.5.9; a new packet is taken only if there is room for its answer */
            if (cur && (rx[0] >> 2 & 1) != c.sn) { c.sn ^= 1; if (cur != empty.b) qh++; cur = NULL; }
            else if (cur) c.resent++;
            if ((rx[0] >> 3 & 1) == c.nesn && (qt - qh) < QN - 1) { c.nesn ^= 1; *fresh = true; }
            c.good++;
        } else c.badcrc++;
        if (!cur) cur = qh != qt ? q[qh % QN].b : empty.b;
        cur[0] = (cur[0] & 3) | c.nesn << 2 | c.sn << 3;
        BM(TXPTR) = LOW(cur); BM(CHAIN) = 3; BM(E_END) = 0; until(E_END, 1000);
    }
    BM(CHAIN) = 1; BM(STOP) = 1; return heard;
}

static void link_run(uint32_t t)
{
    const uint8_t *ll = rx + 14; memset(&c, 0, sizeof c); qh = qt = 0; cur = NULL; s_events = 0;
    uint32_t aa = ll[0] | ll[1] << 8 | ll[2] << 16 | (uint32_t)ll[3] << 24, win = ll[7], off = le16(ll + 8);
    c.interval = le16(ll + 10); c.timeout = le16(ll + 14); c.hop = ll[21] & 0x1f; set_map(ll + 16);
    BM(0x51c) = aa << 8; BM(0x524) = aa >> 24; BM(0x53c) = ll[4] | ll[5] << 8 | ll[6] << 16;
    uint32_t next = t + (1250 + off * 1250 - 400) * us, open = win * 1250 + 800, miss = 0, i0 = c.interval, first = 1;
    uint8_t why = 0;
    while (!why && c.nused) {
        if (c.mapup && c.map_at == c.ev) { set_map(c.newmap); c.mapup = false; c.maps++; }
        if (c.up && c.up_at == c.ev) { next += c.up_off * 1250 * us; open = c.up_win * 1250 + 800; c.interval = c.up_int; c.timeout = c.up_to; c.up = false; c.updates++; }
        c.unmapped = (c.unmapped + c.hop) % 37;
        uint32_t k = c.map[c.unmapped / 8] >> (c.unmapped % 8) & 1 ? c.unmapped : c.used[c.unmapped % c.nused], anchor = 0; bool fresh;
        while ((int32_t)(next - esp_cpu_get_cycle_count()) > (int32_t)(3000 * us)) vTaskDelay(1);
        portDISABLE_INTERRUPTS(); bool heard = event(k, next, open, &anchor, &fresh); portENABLE_INTERRUPTS();
        s_events++; c.ev++;
        if (heard) { c.seen++; miss = 0; first = 0; next = anchor + (c.interval * 1250 - 440) * us; open = 800; }
        else { c.missed++; if (++miss > c.maxmiss) c.maxmiss = miss; next += c.interval * 1250 * us; if (first ? miss >= 6 : miss * c.interval * 5 / 4 > c.timeout * 10u) why = first ? 0x3e : 0x08; }
        if (fresh) { c.rxnew++; data_rx(); }
        if (c.end) why = c.end;
    }
    BM(0x51c) = 0x89bed600; BM(0x524) = 0x8e; BM(0x53c) = 0x555555;
    printf("LINK end reason %02x: events %lu heard %lu good %lu badcrc %lu missed %lu (longest run %lu) resent %lu; new %lu control %lu att %lu; interval %lu->%u timeout %u updates %lu maps %lu channels %u; opcodes",
           why, s_events, c.seen, c.good, c.badcrc, c.missed, c.maxmiss, c.resent, c.rxnew, c.ctrl, c.att, i0, c.interval, c.timeout, c.updates, c.maps, c.nused);
    for (int i = 0; i < c.nop; i++) printf(" %02x", c.op[i]);
    printf("\n");
}

static void radio(void *arg)
{
    static const uint8_t adv[] = { 0x40, 17, 0x02, 0xad, 0x31, 0xee, 0xff, 0xc0, 2, 0x01, 0x06, 8, 0x09, 'S', '3', '1', 'C', 'O', 'N', 'N' };
    memcpy(advp, adv, sizeof adv); advp[0].b[1] = sizeof adv - 2; empty.b[0] = 1; us = esp_rom_get_cpu_ticks_per_us();
    printf("S31CONN advertising, cpu %lu MHz\n", us);
    for (;;) {
        for (int ch = 0; ch < 3; ch++) {
            uint32_t t; portDISABLE_INTERRUPTS(); bool got = adv_one(ch, &t); portENABLE_INTERRUPTS();
            if (got) { link_run(t); break; }
        }
        vTaskDelay(pdMS_TO_TICKS(30 + esp_random() % 10));
    }
}

void app_main(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); nvs_flash_init(); }
    modem_clock_module_enable(PERIPH_BT_MODULE);
    RD(RST) = 0xfu << 15; RD(RST) = 0;   /* MAC and baseband at their defaults */
    esp_phy_enable(PHY_MODEM_BT); esp_btbb_enable();
    BM(0x074) = (uint32_t)(uintptr_t)q & 0xffc00000; BM(RXPTR) = LOW(rx);
    BM(0x51c) = 0x89bed600; BM(0x524) = 0x8e; BM(0x518) = 0x020300ff; BM(0x50c) = 0xf; BM(0x530) = 1;
    xTaskCreatePinnedToCore(radio, "radio", 8192, NULL, 20, NULL, 1);
}
