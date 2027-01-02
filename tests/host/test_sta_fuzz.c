/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Random and mutated frames into sta_rx() in every state, with a fixed seed.
 * Frames are heap-allocated at their exact length so the address sanitizer
 * catches a read past the end; run.sh builds this with ASan and UBSan. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sta.h"
#include "wpa_crypto_fake.h"

void sta_tx(const uint8_t *f, size_t n) { (void)f; assert(n <= STA_FRAME_MAX + 16); }

#define ME 0x02, 0, 0, 0, 0, 1
#define AP 0x02, 0, 0, 0, 0, 9
#define ALL 255, 255, 255, 255, 255, 255
static const uint8_t me[6] = { ME }, ap[6] = { AP };

/* xorshift32: the same frames on every run and every machine. */
static uint32_t rng_state = 0x5eed157u;
static uint32_t rnd(void)
{
    uint32_t x = rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return rng_state = x;
}

/* Valid frames to mutate: beacon (open and WPA2), authentication,
 * association, data, QoS data and an EAPOL-Key message 1. */
static const uint8_t beacon[] = { 0x80, 0, 0, 0, ALL, AP, AP, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0, 1, 0, 0, 2, 'a', 'b' };
static const uint8_t wbeacon[] = { 0x80, 0, 0, 0, ALL, AP, AP, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0, 0x11, 0, 0, 2, 'a', 'b',
    0x30, 20, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 2, 0, 0 };
static const uint8_t auth[] = { 0xb0, 0, 0, 0, ME, AP, AP, 0x10, 0, 0, 0, 2, 0, 0, 0 };
static const uint8_t assoc[] = { 0x10, 0, 0, 0, ME, AP, AP, 0x20, 0, 1, 0, 0, 0, 1, 0xc0 };
static const uint8_t data[] = { 0x08, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x30, 0,
    0xaa, 0xaa, 3, 0, 0, 0, 8, 0, 'h', 'i' };
static const uint8_t qos[] = { 0x88, 2, 0, 0, ME, AP, 2, 0, 0, 0, 0, 5, 0x40, 0, 0, 0,
    0xaa, 0xaa, 3, 0, 0, 0, 8, 0, 'h', 'i' };
static uint8_t eapol[24 + 8 + 99];
struct seed { const uint8_t *f; size_t n; };
static const struct seed seeds[] = {
    { beacon, sizeof beacon }, { wbeacon, sizeof wbeacon }, { auth, sizeof auth },
    { assoc, sizeof assoc }, { data, sizeof data }, { qos, sizeof qos },
    { eapol, sizeof eapol },
};

/* Put the station in the wanted state the way the access point would. */
static void enter_state(struct sta *s, enum sta_state want, int secure)
{
    static uint8_t eth[STA_FRAME_MAX];
    sta_init(s, me, "ab", secure ? "password" : NULL);
    if (want == STA_SCAN) return;
    const uint8_t *b = secure ? wbeacon : beacon;
    sta_rx(s, b, secure ? sizeof wbeacon : sizeof beacon, eth);
    assert(s->state == STA_AUTH);
    if (want == STA_AUTH) return;
    sta_rx(s, auth, sizeof auth, eth);
    assert(s->state == STA_ASSOC);
    if (want == STA_ASSOC) return;
    sta_rx(s, assoc, sizeof assoc, eth);
    assert(s->state == (secure ? STA_KEYS : STA_UP));
    if (want == STA_KEYS) { assert(secure); return; }
    if (secure) s->state = STA_UP;   /* the handshake itself is test_sta.c's */
    assert(s->state == STA_UP);
    (void)ap;
}

static void feed(struct sta *s, const uint8_t *f, size_t n)
{
    uint8_t *exact = malloc(n ? n : 1), *eth = malloc(STA_FRAME_MAX);
    assert(exact && eth);
    memcpy(exact, f, n);
    size_t out = sta_rx(s, exact, n, eth);
    assert(out <= STA_FRAME_MAX);
    assert(s->state >= STA_SCAN && s->state <= STA_UP);
    free(exact); free(eth);
}

int main(void)
{
    /* An EAPOL-Key message 1 in a data frame from the access point. */
    memcpy(eapol, data, 24);
    uint8_t *b = eapol + 24;
    memcpy(b, "\xaa\xaa\x03\0\0\0\x88\x8e", 8);
    b[8] = 2; b[9] = 3; b[11] = 95; b[12] = 2; b[13] = 0; b[14] = 0x8a; b[24] = 1;
    memset(b + 25, 7, 32);

    enum { ROUNDS = 20000 };
    for (int secure = 0; secure <= 1; secure++) {
        for (enum sta_state want = STA_SCAN; want <= STA_UP; want++) {
            if (want == STA_KEYS && !secure) continue;
            for (int i = 0; i < ROUNDS; i++) {
                struct sta s;
                enter_state(&s, want, secure);
                uint8_t f[1200];
                size_t n;
                if (rnd() % 4 == 0) {                    /* wholly random */
                    n = rnd() % 300;
                    for (size_t k = 0; k < n; k++) f[k] = rnd();
                } else {                                 /* a seed, mutated */
                    const struct seed *seed = &seeds[rnd() % (sizeof seeds / sizeof seeds[0])];
                    n = seed->n;
                    memcpy(f, seed->f, n);
                    for (int m = 1 + rnd() % 8; m > 0; m--) {
                        switch (rnd() % 4) {
                        case 0: if (n) f[rnd() % n] = rnd(); break;
                        case 1: if (n) f[rnd() % n] ^= 1u << (rnd() % 8); break;
                        case 2: n = n ? rnd() % (n + 1) : 0; break;          /* cut short */
                        default:                                              /* grow */
                            if (n < sizeof f) f[n++] = rnd();
                            break;
                        }
                    }
                }
                feed(&s, f, n);
                /* A second frame into whatever state the first one left. */
                feed(&s, f, n ? rnd() % (n + 1) : 0);
            }
        }
    }
    printf("sta fuzz: all passed\n");
}
