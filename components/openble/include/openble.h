/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
// Clean-room BLE link layer for the ESP32-C3.
//
// Intentionally empty until docs/measured-behaviour.md has enough measured
// register behaviour to implement against (see README.md, milestone M1).
// No vendor BT/BLE code — libbtdm_app.a, the ROM RW-BLE link layer, or
// esp_bt_controller_* — is called from here or anywhere reachable from it.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Present so the component participates in the build from day one. Does
// nothing yet.
void openble_init(void);

#ifdef __cplusplus
}
#endif
