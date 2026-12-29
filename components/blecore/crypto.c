/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Randomness and AES-128 for LE_Rand / LE_Encrypt. Public ESP-IDF APIs only. */
#include "esp_random.h"
#if __has_include("mbedtls/aes.h")
#include "mbedtls/aes.h"
#include "mbedtls/ccm.h"
#else   /* ESP-IDF 6 (Mbed TLS 4): the same functions, moved */
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include "mbedtls/private/aes.h"
#include "mbedtls/private/ccm.h"
#endif
#include "esp_timer.h"
#include "hci_priv.h"

/* The C3 RNG is a true random source only while the RF subsystem is on (TRM, Random Number Generator);
 * blecore_hci_init has the PHY enabled before any command is served. */
void hci_random(uint8_t *out, size_t n) { esp_fill_random(out, n); }

void hci_aes128_ecb(const uint8_t key[16], const uint8_t in[16], uint8_t out[16])
{
    mbedtls_aes_context c; mbedtls_aes_init(&c);
    mbedtls_aes_setkey_enc(&c, key, 128);
    mbedtls_aes_crypt_ecb(&c, MBEDTLS_AES_ENCRYPT, in, out);
    mbedtls_aes_free(&c);
}

/* Bench: worst and total time of the CCM calls, us (the data path is software; docs/silicon-test-plan.md reports it). */
volatile uint32_t blecore_ccm_us_max, blecore_ccm_us_sum, blecore_ccm_calls;

bool hci_ccm_crypt(bool enc, const uint8_t key[16], const uint8_t nonce[13], uint8_t aad, const uint8_t *in, size_t n, uint8_t *out, uint8_t *mic)
{
    mbedtls_ccm_context c; mbedtls_ccm_init(&c);
    int64_t t0 = esp_timer_get_time();
    bool ok = mbedtls_ccm_setkey(&c, MBEDTLS_CIPHER_ID_AES, key, 128) == 0 &&
              (enc ? mbedtls_ccm_encrypt_and_tag(&c, n, nonce, 13, &aad, 1, in, out, mic, 4)
                   : mbedtls_ccm_auth_decrypt(&c, n, nonce, 13, &aad, 1, in, out, mic, 4)) == 0;
    uint32_t us = (uint32_t)(esp_timer_get_time() - t0); if (us > blecore_ccm_us_max) { blecore_ccm_us_max = us; }
    blecore_ccm_us_sum += us; blecore_ccm_calls++;
    mbedtls_ccm_free(&c);
    return ok;
}
