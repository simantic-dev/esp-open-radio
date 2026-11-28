/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Controller privacy (Core spec Vol 6 Part B 1.3.2, Vol 3 Part H 2.2.2): the resolving list and resolvable private addresses.
 * Pure logic over the AES-128 the caller links (hci_aes128_ecb), header-only so tests/host/run.sh can exercise it.
 * Addresses here are as printed (most significant octet first), IRKs as HCI carries them (least significant octet first). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

void hci_random(uint8_t *out, size_t n);
void hci_aes128_ecb(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);

/* ah(k, r) = e(k, 0...0 || r) mod 2^24 (Vol 3 Part H 2.2.2) */
static inline void priv_ah(const uint8_t irk_le[16], const uint8_t prand[3], uint8_t hash[3])
{
    uint8_t k[16], p[16] = { 0 }, o[16];
    for (int i = 0; i < 16; i++) { k[i] = irk_le[15 - i]; }
    memcpy(p + 13, prand, 3);
    hci_aes128_ecb(k, p, o);
    memcpy(hash, o + 13, 3);
}

/* An RPA is prand (top two bits 01, the rest neither all zero nor all one) followed by hash(prand). */
static inline void priv_rpa_generate(const uint8_t irk_le[16], uint8_t rpa[6])
{
    do {
        hci_random(rpa, 3);
        rpa[0] = (uint8_t)((rpa[0] & 0x3fu) | 0x40u);
    } while (((rpa[0] & 0x3fu) | rpa[1] | rpa[2]) == 0u || ((rpa[0] & 0x3fu) == 0x3fu && rpa[1] == 0xffu && rpa[2] == 0xffu));
    priv_ah(irk_le, rpa, rpa + 3);
}

static inline bool priv_is_rpa(const uint8_t a[6]) { return (a[0] & 0xc0u) == 0x40u; }

static inline bool priv_rpa_resolve(const uint8_t irk_le[16], const uint8_t rpa[6])
{
    uint8_t h[3]; priv_ah(irk_le, rpa, h);
    return !memcmp(h, rpa + 3, 3);
}

#define PRIV_RL_N 8u
typedef struct {
    bool    used;
    uint8_t type;                 /* 0 public, 1 random (static) identity address */
    uint8_t id_le[6];             /* identity address, over-the-air order, as HCI carries it */
    uint8_t peer_irk[16], local_irk[16];
    uint8_t mode;                 /* Set Privacy Mode: 0 network, 1 device */
    uint8_t local_rpa[6], peer_rpa[6];   /* last RPAs used / seen, printed order; zeros if none */
} priv_entry_t;
typedef struct { priv_entry_t e[PRIV_RL_N]; bool enabled; uint16_t timeout_s; } priv_rl_t;

static inline int priv_rl_find(const priv_rl_t *l, uint8_t type, const uint8_t id_le[6])
{
    for (unsigned i = 0; i < PRIV_RL_N; i++) { if (l->e[i].used && l->e[i].type == type && !memcmp(l->e[i].id_le, id_le, 6)) { return (int)i; } }
    return -1;
}
/* 0 ok, 0x07 full, 0x12 already there */
static inline uint8_t priv_rl_add(priv_rl_t *l, uint8_t type, const uint8_t id_le[6], const uint8_t pirk[16], const uint8_t lirk[16])
{
    if (priv_rl_find(l, type, id_le) >= 0) { return 0x12; }
    for (unsigned i = 0; i < PRIV_RL_N; i++) {
        if (!l->e[i].used) {
            memset(&l->e[i], 0, sizeof l->e[i]);
            l->e[i].used = true; l->e[i].type = type; memcpy(l->e[i].id_le, id_le, 6);
            memcpy(l->e[i].peer_irk, pirk, 16); memcpy(l->e[i].local_irk, lirk, 16); return 0;
        }
    }
    return 0x07;
}
/* The entry whose peer IRK resolves `rpa_le` (an over-the-air order address); -1 if none or resolution is off. */
static inline int priv_rl_resolve(priv_rl_t *l, const uint8_t rpa_le[6])
{
    uint8_t p[6]; for (int i = 0; i < 6; i++) { p[i] = rpa_le[5 - i]; }
    if (!l->enabled || !priv_is_rpa(p)) { return -1; }
    for (unsigned i = 0; i < PRIV_RL_N; i++) {
        if (l->e[i].used && priv_rpa_resolve(l->e[i].peer_irk, p)) { memcpy(l->e[i].peer_rpa, p, 6); return (int)i; }
    }
    return -1;
}
static inline bool priv_irk_set(const uint8_t irk[16]) { for (int i = 0; i < 16; i++) { if (irk[i]) { return true; } } return false; }
