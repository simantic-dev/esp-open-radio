/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
#include <string.h>
#include "sta.h"

#define STEP_MS 100      /* between repeats of a request */
#define STEP_TRIES 10    /* then back to scanning */
#define KEYS_TRIES 50
static const uint8_t RATES[] = { 1, 4, 0x82, 0x84, 0x8b, 0x96 };   /* 1, 2, 5.5, 11 Mbit/s: the access point then sends us nothing faster */
static const uint8_t LLC[] = { 0xaa, 0xaa, 3, 0, 0, 0 };            /* RFC 1042 */

/* 24-byte header, 9.2.4: frame control, duration 0, three addresses, sequence number */
static size_t header(struct sta *s, uint8_t *f, uint8_t fc0, uint8_t fc1, const uint8_t *a1, const uint8_t *a3)
{
    f[0] = fc0; f[1] = fc1; f[2] = f[3] = 0;
    memcpy(f + 4, a1, 6); memcpy(f + 10, s->mac, 6); memcpy(f + 16, a3, 6);
    f[22] = s->seq << 4; f[23] = s->seq >> 4; s->seq = (s->seq + 1) & 0xfff;
    return 24;
}

static size_t put(uint8_t *f, size_t n, const void *p, size_t len) { memcpy(f + n, p, len); return n + len; }
static size_t put_ssid(struct sta *s, uint8_t *f, size_t n) { f[n] = 0; f[n + 1] = s->ssid_len; return put(f, n + 2, s->ssid, s->ssid_len); }

static void enter(struct sta *s, enum sta_state st) { s->state = st; s->tries = 0; s->next_ms = 0; }

bool sta_init(struct sta *s, const uint8_t mac[6], const char *ssid, const char *password)
{
    uint8_t pmk[32];
    size_t len = strnlen(ssid, 32);
    if (password && !wpa_pmk(password, (const uint8_t *)ssid, len, pmk)) return false;
    memset(s, 0, sizeof *s); memcpy(s->mac, mac, 6); s->last_rx_seq = 0xffff;
    s->ssid_len = len; memcpy(s->ssid, ssid, s->ssid_len);
    if (password) { s->secure = true; memcpy(s->wpa.pmk, pmk, 32); }
    return true;
}

void sta_tick(struct sta *s, uint32_t now)
{
    static const uint8_t all[6] = { 255, 255, 255, 255, 255, 255 };
    uint8_t f[128]; size_t n = 0;
    if (s->state == STA_UP || (s->next_ms && (int32_t)(now - s->next_ms) < 0)) return;
    if (s->state != STA_SCAN && s->tries++ == (s->state == STA_KEYS ? KEYS_TRIES : STEP_TRIES)) enter(s, STA_SCAN);
    s->next_ms = (now + STEP_MS) | 1;
    if (s->state == STA_KEYS) return;                /* the access point starts the handshake and repeats it */
    if (s->state == STA_SCAN) {                      /* probe request, 9.3.3.9 */
        n = put_ssid(s, f, header(s, f, 0x40, 0, all, all));
    } else if (s->state == STA_AUTH) {               /* authentication, 9.3.3.11: open system, transaction 1, status 0 */
        n = put(f, header(s, f, 0xb0, 0, s->bssid, s->bssid), "\0\0\1\0\0\0", 6);
        sta_tx(f, n); return;
    } else {                                         /* association request, 9.3.3.5: capability ESS, listen interval 10 */
        n = put_ssid(s, f, put(f, header(s, f, 0, 0, s->bssid, s->bssid), s->secure ? "\x11\0\12\0" : "\1\0\12\0", 4));
    }
    n = put(f, n, RATES, sizeof RATES);
    if (s->state == STA_ASSOC && s->secure) n = put(f, n, WPA_RSNE, sizeof WPA_RSNE);
    sta_tx(f, n);
}

static void from_ap(struct sta *s, const uint8_t *f, size_t len)
{
    const uint8_t *b = f + 24; size_t n = len - 24;
    uint8_t sub = f[0] & 0xf0;
    if (sub == 0xb0 && s->state == STA_AUTH && n >= 6 && !b[0] && !b[1] && b[2] == 2 && !b[3]) {
        s->status = b[4] | b[5] << 8; enter(s, s->status ? STA_SCAN : STA_ASSOC);
    } else if (sub == 0x10 && s->state == STA_ASSOC && n >= 6) {
        s->status = b[2] | b[3] << 8; s->aid = (b[4] | b[5] << 8) & 0x3fff; enter(s, s->status ? STA_SCAN : s->secure ? STA_KEYS : STA_UP);
    } else if ((sub == 0xc0 || sub == 0xa0) && s->state != STA_SCAN && n >= 2) {      /* deauthentication, disassociation */
        s->status = b[0] | b[1] << 8; enter(s, STA_SCAN);
    }
}

static void found(struct sta *s, const uint8_t *f, const uint8_t *ssid, const uint8_t *rsne, int channel)
{
    for (int i = 0; i < s->found_n; i++) if (!memcmp(s->found[i], f + 16, 6)) return;
    if (s->found_n == STA_FOUND_MAX) return;
    memcpy(s->found[s->found_n++], f + 16, 6);
    sta_found(ssid + 2, ssid[1], f + 16, channel, !(f[34] & 0x10) ? "open" : rsne && wpa_rsne_ok(rsne, rsne[1] + 2) ? "WPA2" : "other");
}

/* Beacon or probe response: 12 bytes of timestamp, interval, capability, then elements. Join a network with our SSID and the security we want. */
static void scan(struct sta *s, const uint8_t *f, size_t len)
{
    const uint8_t *ssid = NULL, *rsne = NULL; int channel = 0;
    if (len < 36 || !(f[34] & 1)) return;                                    /* ESS */
    for (size_t p = 36; p + 2 <= len && p + 2 + f[p + 1] <= len; p += 2 + f[p + 1]) {
        if (f[p] == 0 && !ssid) ssid = f + p;
        if (f[p] == 0x30 && !rsne) rsne = f + p;
        if (f[p] == 3 && f[p + 1] == 1) channel = f[p + 2];                  /* DS Parameter Set, 9.4.2.4 */
    }
    if (!s->ssid_len) { if (ssid && ssid[1] <= 32) found(s, f, ssid, rsne, channel); return; }
    if (!(f[34] & 0x10) != !s->secure) return;                               /* Privacy as wanted */
    if (!ssid || ssid[1] != s->ssid_len || memcmp(ssid + 2, s->ssid, s->ssid_len)) return;
    if (s->secure) {
        if (!rsne || rsne[1] + 2u > sizeof s->wpa.ap_rsne || !wpa_rsne_ok(rsne, rsne[1] + 2)) return;
        wpa_reset(&s->wpa); s->wpa.ap_rsne_len = rsne[1] + 2; memcpy(s->wpa.ap_rsne, rsne, rsne[1] + 2);
    }
    memcpy(s->bssid, f + 16, 6); enter(s, STA_AUTH);
}

/* Data body: 802.2 header, EtherType, payload */
static int send_body(struct sta *s, const uint8_t *da, const uint8_t *body, size_t len, bool protect)
{
    static uint8_t f[24 + 6 + 2 + STA_MTU], c[sizeof f + 16];     /* CCMP adds 8 bytes in front and 8 behind; callers are serialised */
    size_t n = header(s, f, 0x08, protect ? 0x41 : 0x01, s->bssid, da);                                   /* to the distribution system */
    n = put(f, put(f, n, LLC, 6), body, len);
    if (protect && !(n = wpa_encrypt(&s->wpa, f, n, 24, c))) return -1;
    sta_tx(protect ? c : f, n); return 0;
}

static void eapol(struct sta *s, const uint8_t *body, size_t len, bool sealed)
{
    uint8_t out[2 + EAPOL_MAX] = { 0x88, 0x8e };
    size_t n = wpa_eapol(&s->wpa, s->bssid, s->mac, body, len, out + 2);
    if (n) send_body(s, s->bssid, out, 2 + n, sealed);            /* as it was asked: an access point that repeats message 3 has no keys yet */
    if (s->wpa.install) wpa_install(&s->wpa);                     /* after message 4: until it arrives, the access point has only the old key */
    if (s->state == STA_KEYS && s->wpa.up) enter(s, STA_UP);
}

size_t sta_rx(struct sta *s, const uint8_t *f, size_t len, uint8_t *eth)
{
    if (len < 24 || len > STA_FRAME_MAX || (f[0] & 3)) return 0;
    if (s->state == STA_SCAN) { if (f[0] == 0x80 || f[0] == 0x50) scan(s, f, len); return 0; }
    int ours = !memcmp(f + 4, s->mac, 6), type = f[0] & 0x0c;
    if ((!ours && !(f[4] & 1)) || memcmp(f + 10, s->bssid, 6) || !memcmp(f + 16, s->mac, 6)) return 0;   /* the last: our own broadcast, relayed */
    uint16_t seq = f[22] | f[23] << 8;
    if (ours) { if ((f[1] & 8) && seq == s->last_rx_seq) return 0; s->last_rx_seq = seq; }               /* a repeat, 10.3.2.14 */
    if (type == 0) { from_ap(s, f, len); return 0; }
    /* data from the access point, whole, with a body (subtype bit 2 is "no data") */
    if (type != 8 || (s->state != STA_UP && s->state != STA_KEYS) || (f[1] & 7) != 2 || (f[0] & 0x40) || (f[22] & 0xf)) return 0;
    size_t h = 24, n; const uint8_t *b;
    if (f[0] & 0x80) { h = 26; if (len < h || (f[24] & 0x80)) return 0; }                                /* QoS; an A-MSDU is dropped */
    bool sealed = f[1] & 0x40;
    if (sealed && !s->wpa.up) return 0;                                                                  /* no keys: cannot read it */
    if (sealed) {
        static uint8_t plain[STA_FRAME_MAX];
        if (!(n = wpa_decrypt(&s->wpa, f, len, h, plain))) return 0;
        b = plain;
    } else { b = f + h; n = len - h; }
    if (n < 8 || memcmp(b, LLC, 6)) return 0;
    if (s->secure && b[6] == 0x88 && b[7] == 0x8e) { if (ours) eapol(s, b + 8, n - 8, sealed); return 0; }       /* also in the clear: it carries its own MIC */
    if (s->secure && !sealed) return 0;
    memcpy(eth, f + 4, 6); memcpy(eth + 6, f + 16, 6); memcpy(eth + 12, b + 6, n - 6);
    return 12 + n - 6;
}

int sta_send_eth(struct sta *s, const uint8_t *eth, size_t len)
{
    if (s->state != STA_UP || len < 14 || len > 14 + STA_MTU) return -1;
    return send_body(s, eth, eth + 12, len - 12, s->secure);
}
