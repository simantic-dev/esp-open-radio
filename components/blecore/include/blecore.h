/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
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

/* ---- L1: Exchange Memory ----
 *
 * EM is not SRAM the core owns; on the C3 it is a window onto ordinary DRAM,
 * translated by a 56-entry table that FIRMWARE must build. See em.c.
 */
#define BLECORE_EM_PAGE    1024u
#define BLECORE_EM_PAGES   56u                                   /* MEASURED */
#define BLECORE_EM_BYTES   (BLECORE_EM_PAGES * BLECORE_EM_PAGE)

/* Known structure offsets, measured out of the vendor while advertising. */
#define BLECORE_EM_ET      0x0000u   /* exchange table, 16 bytes per slot */
#define BLECORE_EM_CHANNEL 0x0100u   /* 40 channel indices, stored as i*2  */
#define BLECORE_EM_CS      0x0400u   /* control structures, stride 0x5a    */

/* Allocate the backing DRAM and program the mapping table. */
esp_err_t blecore_em_init(void);

/* Program or blank every entry. Blanking is the standard falsifier: with the
 * table dark the core cannot reach our memory at all. */
void blecore_em_map(bool on);

/* CPU-side access. These reach the DRAM directly and do NOT go through the
 * translation -- only the core does that. */
uint8_t *blecore_em_ptr(uint32_t off);
void     blecore_em_w16(uint32_t off, uint16_t v);
uint16_t blecore_em_r16(uint32_t off);

/* Publish EM writes before touching a core register. `volatile` orders the
 * compiler, not the bus: EM writes go to DRAM and register writes go to the
 * peripheral bus, with no ordering between them unless asked. Call after
 * building anything in EM and before ringing anything. */
void blecore_em_publish(void);

/* Checks the encoder against two entries measured out of a working controller,
 * and that every mapping register is writable. Read em.c for what this
 * deliberately does not claim. */
bool blecore_em_selftest(void);

/* ---- L4: the core registers an event needs (core.c, MEASURED E70) ----
 * Call after blecore_bringup(), blecore_em_init(), blecore_em_map(true) and
 * esp_phy_enable(PHY_MODEM_BT); then blecore_adv_* (blecore_adv.h). */
void blecore_core_init(void);
