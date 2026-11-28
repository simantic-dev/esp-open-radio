/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Host-side test of blecore_priv.h with a real AES-128 (the other host tests fake it). */
#include <assert.h>
#include <stdio.h>
#include "blecore_priv.h"

static uint8_t sbox[256];
static uint8_t xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x >> 7) * 0x1b)); }
static void sbox_init(void)
{
    uint8_t p = 1, q = 1;
    do {   /* multiplicative inverse by walking the field, then the affine transform */
        p = (uint8_t)(p ^ (p << 1) ^ ((p & 0x80) ? 0x1b : 0)); q ^= (uint8_t)(q << 1); q ^= (uint8_t)(q << 2); q ^= (uint8_t)(q << 4); if (q & 0x80) { q ^= 0x09; }
        uint8_t x = (uint8_t)(q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4)); sbox[p] = (uint8_t)(x ^ 0x63);
    } while (p != 1);
    sbox[0] = 0x63;
}
void hci_aes128_ecb(const uint8_t key[16], const uint8_t in[16], uint8_t out[16])
{
    uint8_t rk[176], s[16], rc = 1; memcpy(rk, key, 16);
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4]; memcpy(t, rk + i - 4, 4);
        if (i % 16 == 0) { uint8_t u = t[0]; t[0] = (uint8_t)(sbox[t[1]] ^ rc); t[1] = sbox[t[2]]; t[2] = sbox[t[3]]; t[3] = sbox[u]; rc = xt(rc); }
        for (int j = 0; j < 4; j++) { rk[i + j] = (uint8_t)(rk[i - 16 + j] ^ t[j]); }
    }
    for (int i = 0; i < 16; i++) { s[i] = (uint8_t)(in[i] ^ rk[i]); }
    for (int r = 1; r <= 10; r++) {
        uint8_t t[16]; for (int i = 0; i < 16; i++) { t[i] = sbox[s[i]]; }
        for (int c = 0; c < 4; c++) for (int k = 0; k < 4; k++) { s[c * 4 + k] = t[((c + k) % 4) * 4 + k]; }   /* ShiftRows */
        if (r < 10) { for (int c = 0; c < 4; c++) { uint8_t *a = s + c * 4, a0 = a[0], x = (uint8_t)(a[0] ^ a[1] ^ a[2] ^ a[3]);
            a[0] ^= (uint8_t)(x ^ xt((uint8_t)(a0 ^ a[1]))); a[1] ^= (uint8_t)(x ^ xt((uint8_t)(a[1] ^ a[2]))); a[2] ^= (uint8_t)(x ^ xt((uint8_t)(a[2] ^ a[3]))); a[3] ^= (uint8_t)(x ^ xt((uint8_t)(a[3] ^ a0))); } }
        for (int i = 0; i < 16; i++) { s[i] ^= rk[r * 16 + i]; }
    }
    memcpy(out, s, 16);
}
static unsigned rnd_n;
void hci_random(uint8_t *out, size_t n) { for (size_t i = 0; i < n; i++) { out[i] = (uint8_t)(0x17 * ++rnd_n + 3); } }

int main(void)
{
    sbox_init();
    /* AES known answer (FIPS-197 C.1) so the sample data below tests ah(), not the test's own AES */
    uint8_t k[16], pt[16], ct[16]; for (int i = 0; i < 16; i++) { k[i] = (uint8_t)i; pt[i] = (uint8_t)(i * 0x11); }
    hci_aes128_ecb(k, pt, ct); assert(ct[0] == 0x69 && ct[1] == 0xc4 && ct[15] == 0x5a);
    /* Core spec Vol 3 Part H D.7: IRK ec0234a3 57c8ad05 341010a6 0a397d9b, prand 708194 -> hash 0dfbaa */
    uint8_t irk_be[16] = { 0xec,0x02,0x34,0xa3,0x57,0xc8,0xad,0x05,0x34,0x10,0x10,0xa6,0x0a,0x39,0x7d,0x9b }, irk[16];
    for (int i = 0; i < 16; i++) { irk[i] = irk_be[15 - i]; }
    uint8_t pr[3] = { 0x70, 0x81, 0x94 }, h[3]; priv_ah(irk, pr, h); assert(h[0] == 0x0d && h[1] == 0xfb && h[2] == 0xaa);
    /* generated RPAs resolve with their IRK and with no other */
    uint8_t rpa[6], other[16]; memset(other, 0x5a, 16);
    for (int i = 0; i < 20; i++) { priv_rpa_generate(irk, rpa); assert(priv_is_rpa(rpa) && priv_rpa_resolve(irk, rpa) && !priv_rpa_resolve(other, rpa)); }
    /* the list: add, duplicate, full, find, resolve an over-the-air order address */
    static priv_rl_t l; uint8_t id[6] = { 1, 2, 3, 4, 5, 6 };
    assert(priv_rl_add(&l, 0, id, irk, other) == 0 && priv_rl_add(&l, 0, id, irk, other) == 0x12 && priv_rl_find(&l, 0, id) == 0 && priv_rl_find(&l, 1, id) == -1);
    uint8_t ota[6]; for (int i = 0; i < 6; i++) { ota[i] = rpa[5 - i]; }
    assert(priv_rl_resolve(&l, ota) == -1);                          /* resolution is off */
    l.enabled = true; assert(priv_rl_resolve(&l, ota) == 0 && !memcmp(l.e[0].peer_rpa, rpa, 6));
    uint8_t stranger[6] = { 1, 2, 3, 4, 5, 6 }; assert(priv_rl_resolve(&l, stranger) == -1);   /* not an RPA at all */
    for (uint8_t i = 1; i < PRIV_RL_N; i++) { id[0] = (uint8_t)(i + 10); assert(priv_rl_add(&l, 0, id, irk, other) == 0); }
    id[0] = 99; assert(priv_rl_add(&l, 0, id, irk, other) == 0x07);
    puts("priv host tests passed"); return 0;
}
