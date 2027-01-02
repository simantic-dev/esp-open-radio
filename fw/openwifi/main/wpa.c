/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
#include <stdlib.h>
#include <string.h>
#include "wpa.h"

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool wpa_pmk(const char *password, const uint8_t *ssid, size_t len, uint8_t pmk[32])
{
    size_t n = strlen(password);
    if (n == 64) {
        for (size_t i = 0; i < 32; i++) {
            int hi = hex_digit(password[2*i]), lo = hex_digit(password[2*i + 1]);
            if (hi < 0 || lo < 0) return false;
            pmk[i] = (hi << 4) | lo;
        }
        return true;
    }
    if (n < 8 || n > 63) return false;
    for (size_t i = 0; i < n; i++)
        if (password[i] < ' ' || password[i] > '~') return false;
    return pbkdf2_sha1(password, ssid, len, 4096, pmk, 32) == 0;
}

/* EAPOL-Key frame, 12.7.2: offsets from the EAPOL header, and key information bits */
enum { INFO = 5, KEYLEN = 7, REPLAY = 9, NONCE = 17, RSC = 65, MIC = 81, DLEN = 97, DATA = 99 };
enum { VER = 2, PAIRWISE = 8, INSTALL = 0x40, ACK = 0x80, HAS_MIC = 0x100, SECURE = 0x200, ERR = 0x400, REQUEST = 0x800, ENCRYPTED = 0x1000 };

const uint8_t WPA_RSNE[22] = { 0x30, 20, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 2, 0, 0 };

static bool offers(const uint8_t **p, const uint8_t *end, uint8_t type)      /* a counted list of suites */
{
    if (end - *p < 2) return false;
    size_t n = (*p)[0] | (*p)[1] << 8; bool ok = false;
    *p += 2;
    if (n > (size_t)(end - *p) / 4) return false;
    for (; n; n--, *p += 4) ok |= !memcmp(*p, "\0\x0f\xac", 3) && (*p)[3] == type;
    return ok;
}

bool wpa_rsne_ok(const uint8_t *e, size_t len)
{
    const uint8_t *p = e + 8, *end = e + len;
    if (len < 8 || memcmp(e + 2, "\1\0\0\x0f\xac\4", 6)) return false;       /* version 1, group cipher CCMP */
    return offers(&p, end, 4) && offers(&p, end, 2) && (end - p < 1 || !(p[0] & 0x40));   /* bit 6: requires protected management frames */
}

void wpa_reset(struct wpa *w)
{
    uint8_t pmk[32]; memcpy(pmk, w->pmk, 32); memset(w, 0, sizeof *w); memcpy(w->pmk, pmk, 32);
}

static void derive(struct wpa *w, const uint8_t *aa, const uint8_t *spa)     /* 12.7.1.3 */
{
    uint8_t d[76]; int a = memcmp(aa, spa, 6) < 0, n = memcmp(w->anonce, w->snonce, 32) < 0;
    memcpy(d, a ? aa : spa, 6); memcpy(d + 6, a ? spa : aa, 6);
    memcpy(d + 12, n ? w->anonce : w->snonce, 32); memcpy(d + 44, n ? w->snonce : w->anonce, 32);
    sha1_prf(w->pmk, 32, "Pairwise key expansion", d, sizeof d, w->next_ptk, 48);
    w->have_next = true;
}

static bool mic(const uint8_t *kck, const uint8_t *e, size_t len, uint8_t out[16])
{
    uint8_t c[EAPOL_MAX], h[20];
    if (len > sizeof c) return false;
    memcpy(c, e, len); memset(c + MIC, 0, 16);
    if (hmac_sha1(kck, 16, c, len, h)) return false;
    memcpy(out, h, 16); return true;
}

static size_t build(const uint8_t *kck, const uint8_t *replay, int info, const uint8_t *nonce, const uint8_t *data, size_t dlen, uint8_t *o)
{
    size_t len = DATA + dlen;
    memset(o, 0, len);
    o[0] = 1; o[1] = 3; o[2] = (len - 4) >> 8; o[3] = len - 4; o[4] = 2; o[INFO] = info >> 8; o[INFO + 1] = info;
    memcpy(o + REPLAY, replay, 8);
    if (nonce) memcpy(o + NONCE, nonce, 32);
    o[DLEN] = dlen >> 8; o[DLEN + 1] = dlen;
    if (dlen) memcpy(o + DATA, data, dlen);
    return !(info & HAS_MIC) || mic(kck, o, len, o + MIC) ? len : 0;
}

static size_t answer(const uint8_t *kck, const uint8_t *e, int info, const uint8_t *nonce, const uint8_t *data, size_t dlen, uint8_t *o)
{
    return build(kck, e + REPLAY, info, nonce, data, dlen, o);
}

static bool mic_ok(const uint8_t *kck, const uint8_t *e, size_t len)
{
    uint8_t m[16], diff = 0;
    if (!mic(kck, e, len, m)) return false;
    for (int i = 0; i < 16; i++) diff |= m[i] ^ e[MIC + i];
    return !diff;
}

/* length of a whole EAPOL-Key frame of the RSN kind, or 0 */
static size_t whole(const uint8_t *e, size_t len)
{
    if (len < DATA || e[1] != 3 || e[4] != 2) return 0;
    size_t body = 4 + (e[2] << 8 | e[3]), dlen = e[DLEN] << 8 | e[DLEN + 1];
    return body > len || body > EAPOL_MAX || body < DATA || dlen > body - DATA ? 0 : body;
}

/* Key data of message 3 or of a group message: the group key, and the RSN element when wanted. False if either is missing or wrong. */
static bool key_data(struct wpa *w, const uint8_t *d, size_t n, bool want_rsne)
{
    const uint8_t *gtk = NULL; bool rsne = !want_rsne; uint8_t id = 0;
    for (size_t p = 0; p + 2 <= n && p + 2 + d[p + 1] <= n && d[p + 1]; p += 2 + d[p + 1]) {
        if (d[p] == 0x30 && want_rsne) rsne |= d[p + 1] + 2 == w->ap_rsne_len && !memcmp(d + p, w->ap_rsne, w->ap_rsne_len);
        if (d[p] == 0xdd && d[p + 1] == 22 && !memcmp(d + p + 2, "\0\x0f\xac\1", 4)) { gtk = d + p + 8; id = d[p + 6] & 3; }
    }
    if (!gtk || !rsne) return false;
    /* the key we already have must not restart its replay counter */
    if (id != w->gtk_id || memcmp(gtk, w->gtk, 16)) { memcpy(w->gtk, gtk, 16); w->gtk_id = id; memset(w->rx_pn[16], 0, 6); }
    return true;
}

size_t wpa_eapol(struct wpa *w, const uint8_t aa[6], const uint8_t spa[6], const uint8_t *e, size_t len, uint8_t *out)
{
    size_t body = whole(e, len);
    if (!body) return 0;
    size_t dlen = e[DLEN] << 8 | e[DLEN + 1];
    int info = e[INFO] << 8 | e[INFO + 1];
    if ((info & 7) != VER || !(info & ACK) || (info & (ERR | REQUEST))) return 0;

    if ((info & (PAIRWISE | HAS_MIC)) == PAIRWISE) {                          /* message 1 */
        if (!w->have_next || memcmp(w->anonce, e + NONCE, 32)) {
            memcpy(w->anonce, e + NONCE, 32); wpa_random(w->snonce, 32); derive(w, aa, spa);
        }
        return answer(w->next_ptk, e, VER | PAIRWISE | HAS_MIC, w->snonce, WPA_RSNE, sizeof WPA_RSNE, out);
    }
    const uint8_t *ptk = (info & PAIRWISE) && w->have_next ? w->next_ptk : w->ptk;
    uint8_t plain[EAPOL_MAX];
    if (!(info & HAS_MIC) || !(info & SECURE) || !(info & ENCRYPTED) || (!w->up && !w->have_next)) return 0;
    if (!mic_ok(ptk, e, body) || memcmp(e + REPLAY, w->replay, 8) <= 0) return 0;
    if (dlen < 24 || dlen % 8 || aes_unwrap(ptk + 16, 16, dlen / 8 - 1, e + DATA, plain)) return 0;
    if (info & PAIRWISE) {                                                    /* message 3 */
        if (!(info & INSTALL) || memcmp(w->anonce, e + NONCE, 32) || !key_data(w, plain, dlen - 8, true)) return 0;
        memcpy(w->replay, e + REPLAY, 8);
        size_t n = answer(ptk, e, VER | PAIRWISE | HAS_MIC | SECURE, NULL, NULL, 0, out);
        w->install = !w->up || memcmp(w->ptk, ptk, 48);                       /* never the same key twice: counters stay */
        return n;
    }
    if (!w->up || !key_data(w, plain, dlen - 8, false)) return 0;             /* group message 1 */
    memcpy(w->replay, e + REPLAY, 8);
    return answer(w->ptk, e, VER | HAS_MIC | SECURE, NULL, NULL, 0, out);
}

/* shortcut: the old key is gone after this, so a lost message 4 of a key change ends the link; keep both keys if boards show it */
void wpa_install(struct wpa *w)
{
    memcpy(w->ptk, w->next_ptk, 48); memset(w->tx_pn, 0, 6); memset(w->rx_pn, 0, 16 * 6);
    w->up = true; w->install = false;
}

size_t wpa_ap_message(struct wpa *w, int step, const struct wpa *group, uint8_t *out)
{
    uint8_t kd[48] = { 0 }, wrapped[56]; size_t n;
    for (int i = 7; i >= 0 && !++w->replay[i]; i--) ;
    if (step == 1) { n = build(NULL, w->replay, VER | PAIRWISE | ACK, w->anonce, NULL, 0, out); out[KEYLEN + 1] = 16; return n; }
    memcpy(kd, WPA_RSNE, 22); memcpy(kd + 22, "\xdd\x16\0\x0f\xac\1", 6); kd[28] = group->gtk_id; memcpy(kd + 30, group->gtk, 16); kd[46] = 0xdd;   /* and one byte of padding */
    if (aes_wrap(w->next_ptk + 16, 16, 6, kd, wrapped)) return 0;
    n = build(w->next_ptk, w->replay, VER | PAIRWISE | INSTALL | ACK | HAS_MIC | SECURE | ENCRYPTED, w->anonce, wrapped, sizeof wrapped, out);
    out[KEYLEN + 1] = 16;
    for (int i = 0; i < 6; i++) out[RSC + i] = group->tx_pn[5 - i];           /* the last group packet number used */
    return n && mic(w->next_ptk, out, n, out + MIC) ? n : 0;                  /* again: it covers the two fields above */
}

bool wpa_ap_check(struct wpa *w, int step, const uint8_t aa[6], const uint8_t spa[6], const uint8_t *e, size_t len)
{
    size_t body = whole(e, len); int want = VER | PAIRWISE | HAS_MIC | (step == 2 ? SECURE : 0);
    if (!body || (e[INFO] << 8 | e[INFO + 1]) != want || memcmp(e + REPLAY, w->replay, 8)) return false;
    if (step == 1) {                                                          /* message 2: the station's nonce, and the RSN element it associated with */
        size_t dlen = e[DLEN] << 8 | e[DLEN + 1];
        memcpy(w->snonce, e + NONCE, 32); derive(w, aa, spa);
        return mic_ok(w->next_ptk, e, body) && dlen >= w->ap_rsne_len && !memcmp(e + DATA, w->ap_rsne, w->ap_rsne_len);
    }
    if (!mic_ok(w->next_ptk, e, body)) return false;
    wpa_install(w); return true;
}

size_t wpa_encrypt(struct wpa *w, const uint8_t *f, size_t len, size_t hdr, uint8_t *out)
{
    static uint8_t gap[STA_FRAME_MAX];                    /* ESP-IDF's ccmp_encrypt reads the body 8 bytes after the header; len leaves those out */
    size_t n = 0;
    if (len < hdr || len + 8 > sizeof gap) return 0;
    memcpy(gap, f, hdr); memcpy(gap + hdr + 8, f + hdr, len - hdr);
    for (int i = 5; i >= 0 && !++w->tx_pn[i]; i--) ;
    uint8_t *c = ccmp_encrypt(f[4] & 1 ? w->gtk : w->ptk + 32, gap, len, hdr, w->tx_pn, f[4] & 1 ? w->gtk_id : 0, &n);
    if (!c) return 0;
    memcpy(out, c, n); free(c); return n;
}

size_t wpa_decrypt(struct wpa *w, const uint8_t *f, size_t len, size_t hdr, uint8_t *out)
{
    if (len < hdr + 16) return 0;
    const uint8_t *c = f + hdr; bool group = f[4] & 1; size_t n = 0;
    uint8_t pn[6] = { c[7], c[6], c[5], c[4], c[1], c[0] }, *last = w->rx_pn[group ? 16 : (f[0] & 0x80) ? f[24] & 15 : 0];
    if (!(c[3] & 0x20) || (c[3] >> 6) != (group ? w->gtk_id : 0) || memcmp(pn, last, 6) <= 0) return 0;
    uint8_t *p = ccmp_decrypt(group ? w->gtk : w->ptk + 32, f, c, len - hdr, &n, false);
    if (!p) return 0;
    memcpy(last, pn, 6); memcpy(out, p, n); free(p); return n;
}
