/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* fw/openwifi/main/sta.c against frames written out by hand from IEEE 802.11-2020. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sta.h"
#include "wpa_crypto_fake.h"

static uint8_t sent[STA_FRAME_MAX]; static size_t sent_len; static int count;
void sta_tx(const uint8_t *f, size_t n) { memcpy(sent, f, n); sent_len = n; count++; }
static char list[200];
void sta_found(const uint8_t *ssid, size_t n, const uint8_t bssid[6], int channel, const char *security)
{
    snprintf(list + strlen(list), sizeof list - strlen(list), "%.*s/%d/%d/%s ", (int)n, (const char *)ssid, bssid[5], channel, security);
}

#define ME 0x02, 0, 0, 0, 0, 1
#define AP 0x02, 0, 0, 0, 0, 9
#define ALL 255, 255, 255, 255, 255, 255
#define BODY 0xaa, 0xaa, 3, 0, 0, 0, 8, 0, 'h', 'i'
static const uint8_t me[6] = { ME };
static struct sta s; static uint8_t eth[STA_FRAME_MAX];
#define RX(...) (sta_rx(&s, (const uint8_t[]){ __VA_ARGS__ }, sizeof((const uint8_t[]){ __VA_ARGS__ }), eth))
#define BEACON(cap, len) RX(0x80, 0, 0, 0, ALL, AP, AP, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0, cap, 0, 0, len, 'a', 'b')

static void join(void)
{
    sta_init(&s, me, "ab", NULL); BEACON(1, 2); assert(s.state == STA_AUTH);
    RX(0xb0, 0, 0, 0, ME, AP, AP, 0x10, 0, 0, 0, 2, 0, 0, 0); assert(s.state == STA_ASSOC);
    RX(0x10, 0, 0, 0, ME, AP, AP, 0x20, 0, 1, 0, 0, 0, 1, 0xc0); assert(s.state == STA_UP && s.aid == 1);
}

/* ---- WPA2: the handshake logic with stand-in cryptography (stub/wpa_crypto_fake.h); the real functions run on the simulator ---- */
static const uint8_t ap[6] = { AP };
static uint8_t ap_ptk[48], anonce[32], last_answer[600]; static size_t last_len;
static size_t seq_no;

static void from_ap_data(const uint8_t *body, size_t n, int fc1, const uint8_t *tk, uint8_t pn, int group, int key_id)
{
    uint8_t f[STA_FRAME_MAX] = { 0x08, 2 | fc1 }; static const uint8_t all[6] = { ALL };
    memcpy(f + 4, group ? all : me, 6); memcpy(f + 10, ap, 6); memcpy(f + 16, ap, 6); seq_no++; f[22] = seq_no << 4; f[23] = seq_no >> 4;
    if (!tk) { memcpy(f + 24, body, n); last_len = sta_rx(&s, f, 24 + n, eth); return; }
    uint8_t p[6] = { 0, 0, 0, 0, 0, pn }; memcpy(f + 32, body, n);
    size_t en; uint8_t *c = ccmp_encrypt(tk, f, 24 + n, 24, p, key_id, &en); last_len = sta_rx(&s, c, en, eth); free(c);
}

/* an EAPOL-Key frame of the access point, in the clear unless tk is given */
static void key_frame(int info, uint8_t replay, const uint8_t *data, size_t dlen, const uint8_t *kck, const uint8_t *tk, uint8_t pn)
{
    uint8_t b[400] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e }, *e = b + 8, h[20];
    e[0] = 2; e[1] = 3; e[2] = (95 + dlen) >> 8; e[3] = 95 + dlen; e[4] = 2; e[5] = info >> 8; e[6] = info; e[16] = replay;
    memcpy(e + 17, anonce, 32); e[98] = dlen; if (dlen) memcpy(e + 99, data, dlen);
    if (kck) { hmac_sha1(kck, 16, e, 99 + dlen, h); memcpy(e + 81, h, 16); }
    from_ap_data(b, 8 + 99 + dlen, tk ? 0x40 : 0, tk, pn, 0, 0);
}

static size_t wrap(uint8_t *out, const uint8_t *rsne, size_t rn, uint8_t id, uint8_t gtk)     /* message 3 key data, as the fake aes_unwrap reads it */
{
    size_t n = 8; memset(out, 0, 8);
    if (rn) { memcpy(out + n, rsne, rn); n += rn; }
    memcpy(out + n, "\xdd\x16\0\x0f\xac\1", 6); out[n + 6] = id; out[n + 7] = 0; memset(out + n + 8, gtk, 16); n += 24;
    if (n % 8) { out[n] = 0xdd; memset(out + n + 1, 0, 7); n += 8 - n % 8; }
    return n;
}

static int answered(void) { int c = count; count = 0; return c; }

static void wpa_tests(void)
{
    uint8_t kd[128], b[64] = { BODY }; size_t n;
#define WBEACON(...) RX(0x80, 0, 0, 0, ALL, AP, AP, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0, 0x11, 0, 0, 2, 'a', 'b', __VA_ARGS__)
#define RSNE(cipher, akm, caps) 0x30, 20, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, cipher, 1, 0, 0, 0x0f, 0xac, akm, caps, 0
    const uint8_t rsne[] = { RSNE(4, 2, 0) };
    sta_init(&s, me, "ab", "password");
    BEACON(1, 2); assert(s.state == STA_SCAN);                       /* an open network of the same name is not joined */
    WBEACON(RSNE(2, 2, 0)); WBEACON(RSNE(4, 8, 0)); WBEACON(RSNE(4, 2, 0x40)); assert(s.state == STA_SCAN);   /* TKIP; SAE only; protected management frames required */
    WBEACON(0x30, 8, 1, 0, 0, 0x0f, 0xac, 4, 255, 255); assert(s.state == STA_SCAN);                /* a suite count past the end */
    WBEACON(RSNE(4, 2, 0)); assert(s.state == STA_AUTH);
    RX(0xb0, 0, 0, 0, ME, AP, AP, 0x10, 0, 0, 0, 2, 0, 0, 0);
    sta_tick(&s, 1000); assert(!memcmp(sent + sent_len - 22, rsne, 22) && sent[24] == 0x11);        /* association request carries the RSN element */
    RX(0x10, 0, 0, 0, ME, AP, AP, 0x20, 0, 0x11, 0, 0, 0, 1, 0xc0); assert(s.state == STA_KEYS);

    memset(anonce, 7, 32); answered();
    key_frame(0x8a, 1, NULL, 0, NULL, NULL, 0); assert(answered() == 1);                            /* message 1 -> 2 */
    memcpy(last_answer, sent, sent_len);
    uint8_t *e = last_answer + 32, h[20], m[16]; memcpy(ap_ptk, s.wpa.next_ptk, 48);
    assert(sent[1] == 0x01 && e[5] == 1 && e[6] == 0x0a && e[16] == 1 && e[98] == 22 && !memcmp(e + 99, rsne, 22));
    memcpy(m, e + 81, 16); memset(e + 81, 0, 16); hmac_sha1(ap_ptk, 16, e, 99 + 22, h); assert(!memcmp(m, h, 16));
    n = wrap(kd, rsne, 22, 1, 0x55);
    key_frame(0x13ca, 2, kd, n, anonce, NULL, 0); assert(!answered() && s.state == STA_KEYS);       /* wrong MIC */
    uint8_t other[22]; memcpy(other, rsne, 22); other[20] = 0x80; size_t on = wrap(kd, other, 22, 1, 0x55);
    key_frame(0x13ca, 2, kd, on, ap_ptk, NULL, 0); assert(!answered() && s.state == STA_KEYS);      /* RSN element is not the beacon's */
    n = wrap(kd, rsne, 22, 1, 0x55);
    key_frame(0x13ca, 2, kd, n, ap_ptk, NULL, 0); assert(answered() == 1 && s.state == STA_UP);     /* message 3 -> 4, in the clear */
    assert(sent[1] == 0x01 && sent[32 + 5] == 3 && sent[32 + 6] == 0x0a && !memcmp(s.wpa.gtk, "\x55\x55", 2));

    static const uint8_t out[] = { 2, 0, 0, 0, 0, 5, ME, 8, 0, 'h', 'i' };
    assert(!sta_send_eth(&s, out, sizeof out) && sent[1] == 0x41 && sent[24] == 1 && !memcmp(sent + 32, b, 10)); answered();     /* protected, packet number 1 */
    from_ap_data(b, 10, 0x40, ap_ptk + 32, 5, 0, 0); assert(last_len == 16);
    from_ap_data(b, 10, 0x40, ap_ptk + 32, 5, 0, 0); assert(!last_len);                             /* packet number repeated */
    from_ap_data(b, 10, 0x40, anonce, 6, 0, 0); assert(!last_len);                                  /* wrong key */
    from_ap_data(b, 10, 0, NULL, 0, 0, 0); assert(!last_len);                                       /* in the clear */
    from_ap_data(b, 10, 0x40, s.wpa.gtk, 1, 1, 1); assert(last_len == 16);                          /* group */
    from_ap_data(b, 10, 0x40, s.wpa.gtk, 2, 1, 2); assert(!last_len);                               /* unknown key identifier */

    key_frame(0x13ca, 3, kd, n, ap_ptk, NULL, 0); assert(answered() == 1);                          /* message 3 repeated: answered, ... */
    assert(!sta_send_eth(&s, out, sizeof out) && sent[24] == 2); answered();                        /* ... and no counter restarts */
    from_ap_data(b, 10, 0x40, ap_ptk + 32, 5, 0, 0); assert(!last_len);
    from_ap_data(b, 10, 0x40, s.wpa.gtk, 1, 1, 1); assert(!last_len);
    key_frame(0x13ca, 3, kd, n, ap_ptk, NULL, 0); assert(!answered());                              /* replay counter not above the last */
    n = wrap(kd, NULL, 0, 2, 0x66);
    key_frame(0x1382, 4, kd, n, ap_ptk, ap_ptk + 32, 9); assert(answered() == 1 && sent[1] == 0x41 && s.wpa.gtk[0] == 0x66 && s.wpa.gtk_id == 2);   /* group key change */

    /* the access point changes the pairwise key (12.7.6): messages 1 to 4 go under the old one, data after message 4 under the new one */
    uint8_t old[48]; memcpy(old, ap_ptk, 48); memset(anonce, 8, 32);
    key_frame(0x8a, 5, NULL, 0, NULL, old + 32, 10); assert(answered() == 1 && sent[1] == 0x41);
    memcpy(ap_ptk, s.wpa.next_ptk, 48); assert(memcmp(old, ap_ptk, 48) && !memcmp(s.wpa.ptk, old, 48));
    n = wrap(kd, rsne, 22, 1, 0x77);
    key_frame(0x13ca, 6, kd, n, ap_ptk, old + 32, 11); assert(answered() == 1 && sent[1] == 0x41 && s.state == STA_UP);
    size_t pn_len; uint8_t *clear = ccmp_decrypt(old + 32, sent, sent + 24, sent_len - 24, &pn_len, false);
    assert(clear && clear[8 + 5] == 3 && clear[8 + 6] == 0x0a); free(clear);                         /* message 4, readable with the old key */
    assert(!sta_send_eth(&s, out, sizeof out) && sent[24] == 1); answered();                        /* data: new key, counter from 1 */
    clear = ccmp_decrypt(ap_ptk + 32, sent, sent + 24, sent_len - 24, &pn_len, false); assert(clear && pn_len == 10); free(clear);
    from_ap_data(b, 10, 0x40, ap_ptk + 32, 1, 0, 0); assert(last_len == 16);
    from_ap_data(b, 10, 0x40, old + 32, 12, 0, 0); assert(!last_len);

    static uint8_t big[8 + STA_MTU] = { BODY }, big_eth[14 + STA_MTU] = { 2, 0, 0, 0, 0, 5, ME, 8, 0 };     /* 1500-byte packets */
    from_ap_data(big, sizeof big, 0x40, ap_ptk + 32, 2, 0, 0); assert(last_len == 14 + STA_MTU);
    assert(!sta_send_eth(&s, big_eth, sizeof big_eth) && sent_len == 24 + 8 + 8 + STA_MTU + 8); answered();

    for (size_t cut = 0; cut < 107; cut++) from_ap_data(b, cut < 64 ? cut : 64, 0, NULL, 0, 0, 0);
    uint8_t bad[130] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e, 2, 3, 0, 95, 2, 0x13, 0xca }; bad[8 + 97] = 0xff;       /* key data longer than the frame */
    from_ap_data(bad, 107, 0, NULL, 0, 0, 0); assert(!answered());
}

static void passwords(void)
{
    char pw[66];
    memset(pw, 'a', 65); pw[65] = 0;
    assert(!sta_init(&s, me, "ab", pw));
    pw[64] = 0; pw[63] = 'g';
    assert(!sta_init(&s, me, "ab", pw));
    pw[63] = 0;
    assert(sta_init(&s, me, "ab", pw) && s.secure);
    assert(!sta_init(&s, me, "ab", "1234567"));
    assert(!sta_init(&s, me, "ab", "1234567\t"));
    assert(sta_init(&s, me, "ab", "123456 ~") && s.secure);
    assert(sta_init(&s, me, "ab", "000102030405060708090A0b0C0d0E0f101112131415161718191a1B1c1D1e1F"));
    assert(s.secure);
    for (int i = 0; i < 32; i++) assert(s.wpa.pmk[i] == i);
}

int main(void)
{
    passwords();
    sta_init(&s, me, "ab", NULL);
    sta_tick(&s, 1000);
    static const uint8_t probe[] = { 0x40, 0, 0, 0, ALL, ME, ALL, 0, 0, 0, 2, 'a', 'b', 1, 4, 0x82, 0x84, 0x8b, 0x96 };
    assert(sent_len == sizeof probe && !memcmp(sent, probe, sizeof probe));
    sta_tick(&s, 1050); assert(count == 1); sta_tick(&s, 1102); assert(count == 2 && sent[22] == 0x10);
    BEACON(0x11, 2); assert(s.state == STA_SCAN);      /* encrypted network */
    BEACON(1, 1); assert(s.state == STA_SCAN);         /* another name */
    BEACON(1, 200); assert(s.state == STA_SCAN);       /* element longer than the frame */
    BEACON(1, 2); assert(s.state == STA_AUTH);
    sta_tick(&s, 1200);
    static const uint8_t auth[] = { 0xb0, 0, 0, 0, AP, ME, AP, 0x20, 0, 0, 0, 1, 0, 0, 0 };
    assert(sent_len == sizeof auth && !memcmp(sent, auth, sizeof auth));
    RX(0xb0, 0, 0, 0, 2, 0, 0, 0, 0, 2, AP, AP, 0, 0, 0, 0, 2, 0, 0, 0); assert(s.state == STA_AUTH);   /* for someone else */
    RX(0xb0, 0, 0, 0, ME, AP, AP, 0x10, 0, 0, 0, 2, 0, 0, 0); assert(s.state == STA_ASSOC);
    sta_tick(&s, 1300);
    static const uint8_t assoc[] = { 0, 0, 0, 0, AP, ME, AP, 0x30, 0, 1, 0, 10, 0, 0, 2, 'a', 'b', 1, 4, 0x82, 0x84, 0x8b, 0x96 };
    assert(sent_len == sizeof assoc && !memcmp(sent, assoc, sizeof assoc));
    RX(0x10, 0, 0, 0, ME, AP, AP, 0x20, 0, 1, 0, 17, 0, 0, 0); assert(s.state == STA_SCAN && s.status == 17);   /* refused */

    join();
    static const uint8_t in[] = { ME, 2, 0, 0, 0, 0, 5, 8, 0, 'h', 'i' };
    assert(RX(0x08, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x30, 0, BODY) == sizeof in && !memcmp(eth, in, sizeof in));
    assert(!RX(0x08, 0x0a, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x30, 0, BODY));                       /* the same frame repeated */
    assert(RX(0x88, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x40, 0, 0, 0, BODY) == sizeof in);        /* QoS */
    assert(!RX(0x88, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x50, 0, 0x80, 0, BODY));                 /* A-MSDU */
    assert(!RX(0x08, 0x42, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x60, 0, BODY));                       /* encrypted */
    assert(!RX(0x48, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x70, 0));                                /* null */
    assert(!RX(0x08, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x80, 0, 0xaa));                          /* cut short */
    assert(!RX(0x08, 2, 0, 0, ALL, AP, ME, 0x90, 0, BODY));                                      /* our own broadcast coming back */
    static const uint8_t out[] = { 2, 0, 0, 0, 0, 5, ME, 8, 0, 'h', 'i' }, air[] = { 0x08, 1, 0, 0, AP, ME, 2, 0, 0, 0, 0, 5, 0, 0, BODY };
    assert(!sta_send_eth(&s, out, sizeof out) && sent_len == sizeof air && !memcmp(sent, air, sizeof air));
    static uint8_t big[14 + STA_MTU + 1]; assert(sta_send_eth(&s, big, sizeof big) == -1 && !sta_send_eth(&s, big, sizeof big - 1));
    RX(0xc0, 0, 0, 0, ME, AP, AP, 0xa0, 0, 7, 0); assert(s.state == STA_SCAN && s.status == 7 && sta_send_eth(&s, out, sizeof out) == -1);

    sta_init(&s, me, "ab", NULL); BEACON(1, 2);                /* silent access point: back to scanning after ten tries */
    for (int i = 0; i < 12; i++) sta_tick(&s, 5000 + 200 * i);
    assert(s.state == STA_SCAN);

    sta_init(&s, me, "", NULL); sta_tick(&s, 1000);            /* scan only */
    static const uint8_t wildcard[] = { 0x40, 0, 0, 0, ALL, ME, ALL, 0, 0, 0, 0, 1, 4, 0x82, 0x84, 0x8b, 0x96 };
    assert(sent_len == sizeof wildcard && !memcmp(sent, wildcard, sizeof wildcard));
#define NET(b6, cap, ...) RX(0x80, 0, 0, 0, ALL, 2, 0, 0, 0, 0, b6, 2, 0, 0, 0, 0, b6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0, cap, 0, __VA_ARGS__)
    NET(9, 1, 0, 2, 'a', 'b', 3, 1, 6); NET(9, 1, 0, 2, 'a', 'b', 3, 1, 6);
    NET(8, 0x11, 0, 1, 'c', 0x30, 20, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 2, 0, 0);
    NET(7, 0x11, 0, 0); NET(6, 1, 0, 40, 'x'); NET(5, 1, 0, 33, ALL, ALL, ALL, ALL, ALL, 1, 2, 3); NET(4, 0, 0, 1, 'i');   /* WEP or WPA1; a bad length; a name of 33; no access point */
    assert(!strcmp(list, "ab/9/6/open c/8/0/WPA2 /7/0/other ") && s.state == STA_SCAN);

    join();                                                     /* 1500-byte packets on an open network; one byte more is refused */
    static uint8_t f[24 + 8 + STA_MTU] = { 0x08, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x30, 0, BODY };
    assert(sta_rx(&s, f, sizeof f, eth) == 14 + STA_MTU);
    static uint8_t e[14 + STA_MTU + 1] = { 2, 0, 0, 0, 0, 5, ME, 8, 0 };
    assert(!sta_send_eth(&s, e, 14 + STA_MTU) && sent_len == sizeof f && sta_send_eth(&s, e, sizeof e) == -1);
    wpa_tests();
    printf("sta: all passed\n");
}
