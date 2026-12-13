/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* blecore as an H4 packet pipe for a Rust host (bt-hci `Transport`, src/lib.rs). Public blecore_hci.h API only.
 * Packets in both directions are complete H4 packets with the indicator byte. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

/* blecore_hci_init + route events and ACL data into the receive queue. Call once, before the host starts. */
esp_err_t blecore_bthci_init(const uint8_t public_addr[6]);
/* Copy the oldest controller-to-host packet into buf; returns its length, 0 if none is queued, or
 * -(length) if buf is too small (the packet is dropped). */
int blecore_bthci_read(uint8_t *buf, size_t max);
/* Hand one host-to-controller packet (0x01 command or 0x02 ACL) to blecore. Returns 0, or the HCI status
 * blecore_hci_acl gave (0x0c: its TX buffer is busy, try again later). */
uint8_t blecore_bthci_write(const uint8_t *pkt, size_t len);
/* Block the calling task until a packet is queued or `ticks` FreeRTOS ticks pass. */
void blecore_bthci_wait(uint32_t ticks);
/* Interrupt-safe critical section for the Rust `critical-section` implementation. */
void blecore_bthci_cs_enter(void);
void blecore_bthci_cs_exit(void);
