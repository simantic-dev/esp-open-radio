/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Stand-ins with wpa_supplicant's prototypes: deterministic and key-dependent, NOT cryptography. For test_sta.c only. */
#pragma once
#include <stdlib.h>
#include <string.h>
#include "wpa.h"

static void mix(const uint8_t *k, size_t kn, const uint8_t *d, size_t n, uint8_t *o, size_t on)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < kn; i++) h = (h ^ k[i]) * 16777619u;
    for (size_t i = 0; i < n; i++) h = (h ^ d[i]) * 16777619u;
    for (size_t i = 0; i < on; i++) { h = (h ^ i) * 16777619u; o[i] = h >> 24; }
}
void wpa_random(uint8_t *p, size_t n) { memset(p, 0x3c, n); }
int pbkdf2_sha1(const char *p, const uint8_t *s, size_t n, int it, uint8_t *o, size_t on) { (void)it; mix((const uint8_t *)p, strlen(p), s, n, o, on); return 0; }
int sha1_prf(const uint8_t *k, size_t kn, const char *l, const uint8_t *d, size_t n, uint8_t *o, size_t on) { (void)l; mix(k, kn, d, n, o, on); return 0; }
int hmac_sha1(const uint8_t *k, size_t kn, const uint8_t *d, size_t n, uint8_t *o) { mix(k, kn, d, n, o, 20); return 0; }
int aes_unwrap(const uint8_t *k, size_t kn, int n, const uint8_t *c, uint8_t *p) { (void)k; (void)kn; memcpy(p, c + 8, 8 * n); return 0; }
/* like ESP-IDF's: the body is read 8 bytes after the header, and len does not count those 8 */
uint8_t *ccmp_encrypt(const uint8_t *tk, uint8_t *f, size_t len, size_t h, uint8_t *pn, int id, size_t *out)
{
    uint8_t *o = malloc(len + 16); memcpy(o, f, h);
    uint8_t c[8] = { pn[5], pn[4], 0, 0x20 | id << 6, pn[3], pn[2], pn[1], pn[0] };
    memcpy(o + h, c, 8); memcpy(o + h + 8, f + h + 8, len - h); mix(tk, 16, f + h + 8, len - h, o + len + 8, 8); *out = len + 16; return o;
}
uint8_t *ccmp_decrypt(const uint8_t *tk, const uint8_t *hdr, const uint8_t *d, size_t n, size_t *out, bool x)
{
    uint8_t t[8]; (void)hdr; (void)x; mix(tk, 16, d + 8, n - 16, t, 8);
    if (memcmp(t, d + n - 8, 8)) return NULL;
    uint8_t *o = malloc(n); memcpy(o, d + 8, n - 16); *out = n - 16; return o;
}
