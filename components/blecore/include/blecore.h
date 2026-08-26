/* L0: bring the RW-BLE core out of reset and prove it responds.
 *
 * No vendor Bluetooth stack is linked or called. Everything here is public
 * ESP-IDF (power domain, peripheral clocks, PHY) plus the core's own VERSION
 * register. See docs/architecture.md for where this layer sits.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

/* The core identifies itself here. Measured on our board; see
 * docs/measured-behaviour.md. RW-BLE v9: TYP=0x09 REL=0x00 UPG=0x1b BUILD=0x00 */
#define BLECORE_VERSION_EXPECTED 0x09001b00u

/* Power, clock and PHY, in that order, then verify VERSION.
 *
 * ESP_ERR_INVALID_STATE  CPU is not running from PLL (TRM 6.2.4.3)
 * ESP_ERR_NOT_FOUND      core stayed silent: VERSION read back zero
 * ESP_ERR_INVALID_RESPONSE  VERSION responded but not with a plausible word
 */
esp_err_t blecore_bringup(void);

/* Raw VERSION word. Reads zero while the core is unclocked, which is the
 * normal state before blecore_bringup(). */
uint32_t blecore_version(void);

/* Decoded VERSION fields, for logging. */
typedef struct {
    uint8_t typ;    /* core type   */
    uint8_t rel;    /* major release */
    uint8_t upg;    /* upgrade     */
    uint8_t build;  /* build       */
} blecore_version_t;

blecore_version_t blecore_version_decode(uint32_t raw);

/* A coherent sample of the core's timebase. Both counters are latched together
 * by one capture handshake; reading them without it returns zero. */
typedef struct {
    uint32_t halfslot;   /* 27-bit, ticks every 312.5 us               */
    uint16_t fine;       /* 0.5 us units, counts DOWN from 624 to 0    */
} blecore_time_t;

bool blecore_time_now(blecore_time_t *t);
uint32_t blecore_time_elapsed_us(const blecore_time_t *a, const blecore_time_t *b);
