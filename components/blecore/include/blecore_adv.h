/* L4/L5: legacy advertising (ADV_IND) on the core, as code.
 *
 * Everything in here was measured out of the vendor controller on silicon
 * (docs/measured-behaviour.md E54, E56, E67, E68, E69) and is built by this
 * module, not replayed: the exchange table, the control structure, the TX
 * descriptor, the payload, and the per-event handshake with the core.
 * The core-register bringup that must precede it is E70's business.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    uint8_t  addr[6];        /* public device address, as printed (big-endian) */
    const uint8_t *data;     /* AdvData, up to 31 bytes */
    uint8_t  len;
    uint32_t interval_hs;    /* advertising interval in half-slots (320 = 100 ms) */
} blecore_adv_cfg_t;

/* Build the exchange-memory image for one ADV_IND advertiser (all channels). */
esp_err_t blecore_adv_program(const blecore_adv_cfg_t *cfg);

/* Arm the event timer `delay_hs` half-slots from now. Returns the fire time. */
uint32_t blecore_adv_arm(uint32_t delay_hs);

/* Block until INTRAW bit 11 (the timer) or the timeout. */
bool blecore_adv_wait_fire(uint32_t timeout_us);

/* The vendor's timer-fire handler: ack, write the next slot's entry with
 * start time fire + 3, START it. Returns the slot used. */
unsigned blecore_adv_fire(uint32_t fire_hs);

/* The vendor's event-end handler: ack bit 5, handshake, re-arm for the next
 * event `interval_hs` after the previous fire. Returns the new fire time. */
uint32_t blecore_adv_end(uint32_t prev_fire_hs, uint32_t interval_hs);

/* Status byte of the last slot STARTed: 0x02 written, 0x0a fetched, 0x12 running, 0x1a complete. */
uint8_t blecore_adv_last_status(void);

/* E104 probe: fine time (0..624) used for the next advertising timer fire and entry; default 0x270 (624). */
void blecore_adv_set_fine(uint16_t fine);
