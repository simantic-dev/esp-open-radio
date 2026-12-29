/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* WPA2-PSK with CCMP, station side: the 4-way and group key handshakes of IEEE 802.11-2020 clause 12.7. The cryptography is
 * wpa_supplicant's (BSD licence, shipped with ESP-IDF); the prototypes below are its functions. No hardware in here. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EAPOL_MAX 512
extern const uint8_t WPA_RSNE[22];                       /* what we ask for: CCMP, CCMP, PSK */

struct wpa {
    uint8_t pmk[32], ptk[48], next_ptk[48], anonce[32], snonce[32], replay[8];
    uint8_t gtk[16], gtk_id, ap_rsne[64], ap_rsne_len;   /* the RSN element of the beacon, compared with the one of message 3 */
    uint8_t tx_pn[6], rx_pn[17][6];                      /* received: one counter per traffic identifier, 16 for group frames */
    bool have_next, up;
};

void wpa_random(uint8_t *p, size_t n);                   /* provided by the user */
bool wpa_rsne_ok(const uint8_t *e, size_t len);          /* an RSN element, with its two header bytes, that offers CCMP and PSK */
void wpa_reset(struct wpa *w);                           /* at every association; keeps the PMK */
/* One EAPOL frame from the access point aa. Returns the length of the answer in out (EAPOL_MAX bytes), or 0. */
size_t wpa_eapol(struct wpa *w, const uint8_t aa[6], const uint8_t spa[6], const uint8_t *e, size_t len, uint8_t *out);
/* MPDU with hdr bytes of header -> length of the result in out, or 0. Decryption gives the body alone. */
size_t wpa_encrypt(struct wpa *w, const uint8_t *f, size_t len, size_t hdr, uint8_t *out);
size_t wpa_decrypt(struct wpa *w, const uint8_t *f, size_t len, size_t hdr, uint8_t *out);

int pbkdf2_sha1(const char *passphrase, const uint8_t *ssid, size_t ssid_len, int iterations, uint8_t *buf, size_t buflen);
int sha1_prf(const uint8_t *key, size_t key_len, const char *label, const uint8_t *data, size_t data_len, uint8_t *buf, size_t buf_len);
int hmac_sha1(const uint8_t *key, size_t key_len, const uint8_t *data, size_t data_len, uint8_t *mac);
int aes_unwrap(const uint8_t *kek, size_t kek_len, int n, const uint8_t *cipher, uint8_t *plain);
uint8_t *ccmp_encrypt(const uint8_t *tk, uint8_t *frame, size_t len, size_t hdrlen, uint8_t *pn, int keyid, size_t *encrypted_len);
uint8_t *ccmp_decrypt(const uint8_t *tk, const uint8_t *hdr, const uint8_t *data, size_t data_len, size_t *decrypted_len, bool espnow_pkt);
