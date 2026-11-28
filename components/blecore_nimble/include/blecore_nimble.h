/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* NimBLE host <-> blecore: the controller side of NimBLE's transport API
 * (nimble/transport_impl.h). Build the app with CONFIG_BT_ENABLED,
 * CONFIG_BT_NIMBLE_ENABLED and CONFIG_BT_CONTROLLER_DISABLED (host only): then
 * no vendor controller is compiled or linked, and these functions are what the
 * host calls instead. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

/* Bring up the controller (blecore_hci_init) and route its events and ACL data
 * to the host. Call before nimble_port_init(). */
esp_err_t blecore_nimble_init(const uint8_t public_addr[6]);

/* Transport counters, for bench runs: packets the host side could not take (event/ACL pool empty) and ACL
 * the controller refused. Non-zero means HCI traffic was lost between the two. */
extern volatile unsigned blecore_nimble_evt_drop, blecore_nimble_acl_rx_drop, blecore_nimble_acl_tx_rej;
/* Bench: called for every event the controller hands the host (H4 packet), from the controller task: keep it short. */
extern void (*blecore_nimble_evt_log)(const uint8_t *pkt, size_t len);
