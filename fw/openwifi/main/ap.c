/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
#include <string.h>
#include "ap.h"

static const uint8_t RATES[] = { 1, 4, 0x82, 0x84, 0x8b, 0x96 };    /* 1, 2, 5.5, 11 Mbit/s, all basic */
static const uint8_t LLC[] = { 0xaa, 0xaa, 3, 0, 0, 0 };             /* RFC 1042 */
static const uint8_t ALL[6] = { 255, 255, 255, 255, 255, 255 };
#define KEYS_US 1000000
#define KEYS_TRIES 4
enum { ST_OK = 0, ST_ALGORITHM = 13, ST_SEQUENCE = 14, ST_FULL = 17, ST_RATES = 18, ST_ELEMENT = 40 };       /* status codes, 9.4.1.9 */
enum { RE_NOT_AUTH = 6, RE_NOT_ASSOC = 7, RE_HANDSHAKE = 15 };                                                  /* reason codes, 9.4.1.7 */

static size_t put(uint8_t *f, size_t n, const void *p, size_t len) { memcpy(f + n, p, len); return n + len; }

/* 24-byte header, 9.2.4 */
static size_t header(struct ap *a, uint8_t *f, uint8_t fc0, uint8_t fc1, const uint8_t *to, const uint8_t *a3)
{
    f[0] = fc0; f[1] = fc1; f[2] = f[3] = 0;
    memcpy(f + 4, to, 6); memcpy(f + 10, a->mac, 6); memcpy(f + 16, a3, 6);
    f[22] = a->seq << 4; f[23] = a->seq >> 4; a->seq = (a->seq + 1) & 0xfff;
    return 24;
}

bool ap_init(struct ap *a, const uint8_t mac[6], const char *ssid, const char *password, uint8_t channel)
{
    uint8_t pmk[32];
    size_t len = strnlen(ssid, 32);
    if (password && !wpa_pmk(password, (const uint8_t *)ssid, len, pmk)) return false;
    memset(a, 0, sizeof *a); memcpy(a->mac, mac, 6); a->channel = channel;
    a->ssid_len = len; memcpy(a->ssid, ssid, a->ssid_len);
    if (!password) return true;
    a->secure = true; memcpy(a->group.pmk, pmk, 32);
    wpa_random(a->group.gtk, 16); a->group.gtk_id = 1;
    return true;
}

bool ap_ready(const struct ap *a, int i) { return a->sta[i].joined && !a->sta[i].step; }

/* Beacon (9.3.3.2) and probe response (9.3.3.10) differ in the receiver and the traffic map */
static void announce(struct ap *a, uint8_t fc0, const uint8_t *to, uint64_t now)
{
    uint8_t f[128]; size_t n = header(a, f, fc0, 0, to, a->mac);
    for (int i = 0; i < 8; i++) f[n++] = now >> 8 * i;
    n = put(f, n, a->secure ? "\x64\0\x11\0" : "\x64\0\1\0", 4);         /* every 100 units of 1024 us; capability ESS, Privacy */
    f[n++] = 0; f[n++] = a->ssid_len; n = put(f, n, a->ssid, a->ssid_len);
    n = put(f, n, RATES, sizeof RATES);
    f[n++] = 3; f[n++] = 1; f[n++] = a->channel;
    if (fc0 == 0x80) n = put(f, n, "\5\4\0\1\0\0", 6);               /* TIM: every beacon is a DTIM, nothing is held back */
    if (a->secure) n = put(f, n, WPA_RSNE, sizeof WPA_RSNE);
    ap_tx(f, n);
}

void ap_beacon(struct ap *a, uint64_t now) { announce(a, 0x80, ALL, now); }

static struct ap_sta *find(struct ap *a, const uint8_t *mac)
{
    for (int i = 0; i < AP_STA_MAX; i++) if (a->sta[i].used && !memcmp(a->sta[i].mac, mac, 6)) return &a->sta[i];
    return NULL;
}

static struct ap_sta *place(struct ap *a, const uint8_t *mac, uint64_t now)
{
    struct ap_sta *s = find(a, mac);
    for (int i = 0; !s && i < AP_STA_MAX; i++) if (!a->sta[i].used) s = &a->sta[i];
    for (int i = 0; !s && i < AP_STA_MAX; i++) if (now - a->sta[i].heard_us > AP_IDLE_US) s = &a->sta[i];
    if (s) { memset(s, 0, sizeof *s); memset(s->last_seq, 0xff, sizeof s->last_seq); memcpy(s->mac, mac, 6); s->used = true; s->heard_us = now; }
    return s;
}

/* the element's body length, or -1; *body points at it. False lengths end the search. */
static int element(const uint8_t *f, size_t len, size_t at, uint8_t id, const uint8_t **body)
{
    for (; at + 2 <= len && at + 2 + f[at + 1] <= len; at += 2 + f[at + 1]) if (f[at] == id) { *body = f + at + 2; return f[at + 1]; }
    return -1;
}

static void refuse(struct ap *a, const uint8_t *to, uint8_t fc0, uint8_t reason)     /* deauthentication or disassociation */
{
    uint8_t f[26]; size_t n = header(a, f, fc0, 0, to, a->mac);
    f[n++] = reason; f[n++] = 0; ap_tx(f, n);
}

/* One data frame: 802.2 header, EtherType and payload from body */
static bool send_body(struct ap *a, struct wpa *keys, const uint8_t *to, const uint8_t *from, const uint8_t *body, size_t len)
{
    static uint8_t f[24 + 6 + 2 + STA_MTU], c[sizeof f + 16];         /* callers are serialised */
    size_t n = header(a, f, 0x08, keys ? 0x42 : 2, to, from);         /* from the distribution system: receiver, us, source */
    n = put(f, put(f, n, LLC, 6), body, len);
    if (keys && !(n = wpa_encrypt(keys, f, n, 24, c))) return false;
    ap_tx(keys ? c : f, n); return true;
}

static void handshake(struct ap *a, struct ap_sta *s, uint64_t now)
{
    uint8_t m[2 + EAPOL_MAX] = { 0x88, 0x8e }; size_t n = wpa_ap_message(&s->wpa, s->step, &a->group, m + 2);
    s->next_us = now + KEYS_US;
    if (n) send_body(a, NULL, s->mac, a->mac, m, 2 + n);
}

void ap_tick(struct ap *a, uint64_t now)
{
    for (struct ap_sta *s = a->sta; s < a->sta + AP_STA_MAX; s++) {
        if (!s->joined || !s->step || now < s->next_us) continue;
        if (++s->tries < KEYS_TRIES) { handshake(a, s, now); continue; }
        s->used = s->joined = false; refuse(a, s->mac, 0xc0, RE_HANDSHAKE);          /* a wrong password ends here */
    }
}

static void management(struct ap *a, const uint8_t *f, size_t len, uint64_t now)
{
    const uint8_t *b = f + 24, *from = f + 10, *e; size_t n = len - 24;
    uint8_t sub = f[0] & 0xf0, r[64]; struct ap_sta *s = find(a, from);
    if (sub == 0x40) {                                               /* probe request: for any network, or for ours */
        int l = element(f, len, 24, 0, &e);
        if (!l || (l == a->ssid_len && !memcmp(e, a->ssid, l))) announce(a, 0x50, from, now);
    } else if (sub == 0xb0 && n >= 6) {                              /* authentication, 12.3.3.2: open system, transaction 1 */
        uint16_t alg = b[0] | b[1] << 8, seq = b[2] | b[3] << 8;
        uint8_t st = alg ? ST_ALGORITHM : seq != 1 ? ST_SEQUENCE : place(a, from, now) ? ST_OK : ST_FULL;
        n = put(r, header(a, r, 0xb0, 0, from, a->mac), b, 2); r[n++] = 2; r[n++] = 0; r[n++] = st; r[n++] = 0;
        ap_tx(r, n);
    } else if ((sub == 0x00 && n >= 4) || (sub == 0x20 && n >= 10)) {        /* association and reassociation request, 11.3.5.3 */
        size_t at = sub ? 34 : 28; int l = element(f, len, at, 0, &e);
        if (!s) { refuse(a, from, 0xc0, RE_NOT_AUTH); return; }
        if (l != a->ssid_len || memcmp(e, a->ssid, l)) return;       /* another network's name: not for us */
        uint8_t st = element(f, len, at, 1, &e) < 1 ? ST_RATES : ST_OK; int aid = s - a->sta + 1;
        if (a->secure && !st) {
            l = element(f, len, at, 0x30, &e);
            if (l < 0 || l + 2u > sizeof s->wpa.ap_rsne || !wpa_rsne_ok(e - 2, l + 2)) st = ST_ELEMENT;
            else {
                memcpy(s->wpa.pmk, a->group.pmk, 32); wpa_reset(&s->wpa); wpa_random(s->wpa.anonce, 32);
                s->wpa.ap_rsne_len = l + 2; memcpy(s->wpa.ap_rsne, e - 2, l + 2); s->step = 1; s->tries = 0;
            }
        }
        s->joined = !st;
        n = put(r, header(a, r, sub + 0x10, 0, from, a->mac), a->secure ? "\x11\0" : "\1\0", 2); r[n++] = st; r[n++] = 0; r[n++] = st ? 0 : aid; r[n++] = st ? 0 : 0xc0;
        ap_tx(r, put(r, n, RATES, sizeof RATES));
        if (s->joined && s->step) handshake(a, s, now);
    } else if (s && sub == 0xc0) s->used = s->joined = false;        /* deauthentication */
    else if (s && sub == 0xa0) s->joined = false;                    /* disassociation */
}

size_t ap_rx(struct ap *a, const uint8_t *f, size_t len, uint64_t now, uint8_t *eth)
{
    if (len < 24 || len > STA_FRAME_MAX || (f[0] & 3) || (f[10] & 1) || !memcmp(f + 10, a->mac, 6)) return 0;
    bool ours = !memcmp(f + 4, a->mac, 6); int type = f[0] & 0x0c;
    if (type == 0) {
        if (ours || (f[0] == 0x40 && !memcmp(f + 4, ALL, 6))) {
            struct ap_sta *s = find(a, f + 10); uint16_t seq = f[22] | f[23] << 8;
            if (ours && s) { if ((f[1] & 8) && s->last_seq[16] == seq) return 0; s->last_seq[16] = seq; s->heard_us = now; }
            management(a, f, len, now);
        }
        return 0;
    }
    if (type != 8 || !ours || (f[1] & 3) != 1) return 0;             /* to the distribution system, through us */
    struct ap_sta *s = find(a, f + 10);
    if (!s || !s->joined) { refuse(a, f + 10, s ? 0xa0 : 0xc0, s ? RE_NOT_ASSOC : RE_NOT_AUTH); return 0; }          /* class 3 frame, 11.3.4.1 */
    s->heard_us = now;
    size_t h = 24; int tid = 16;
    if (f[0] & 0x80) { h = 26; if (len < h || (f[24] & 0x80)) return 0; tid = f[24] & 15; }      /* QoS; an A-MSDU is dropped */
    uint16_t seq = f[22] | f[23] << 8;
    if ((f[1] & 8) && seq == s->last_seq[tid]) return 0;             /* a repeat, 10.3.2.14 */
    s->last_seq[tid] = seq;
    if ((f[0] & 0x40) || (f[1] & 4) || (f[22] & 0xf)) return 0;      /* no data, a fragment */
    const uint8_t *b = f + h; size_t n = len - h; bool sealed = f[1] & 0x40;
    static uint8_t plain[STA_FRAME_MAX];
    if (sealed) { if (!s->wpa.up || !(n = wpa_decrypt(&s->wpa, f, len, h, plain))) return 0; b = plain; }
    if (n < 8 || memcmp(b, LLC, 6)) return 0;
    if (a->secure && b[6] == 0x88 && b[7] == 0x8e) {
        if (s->step && wpa_ap_check(&s->wpa, s->step, a->mac, s->mac, b + 8, n - 8)) {
            if (s->step == 1) { s->step = 2; s->tries = 0; handshake(a, s, now); } else s->step = 0;
        }
        return 0;
    }
    if (a->secure && !(sealed && !s->step)) return 0;
    memcpy(eth, f + 16, 6); memcpy(eth + 6, f + 10, 6); memcpy(eth + 12, b + 6, n - 6);
    return 12 + n - 6;
}

int ap_send_eth(struct ap *a, const uint8_t *eth, size_t len)
{
    struct ap_sta *s = find(a, eth); bool group = eth[0] & 1;
    if (len < 14 || len > 14 + STA_MTU || (!group && !(s && s->joined && !s->step))) return -1;
    return send_body(a, !a->secure ? NULL : group ? &a->group : &s->wpa, eth, eth + 6, eth + 12, len - 12) ? 0 : -1;
}
