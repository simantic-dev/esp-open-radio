# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# C side of the bt-hci adapter; the Rust side (Cargo.toml, src/) is a crate the app links as a dependency.
idf_component_register(
    SRCS "blecore_bthci.c"
    INCLUDE_DIRS "include"
    REQUIRES blecore
    PRIV_REQUIRES freertos esp_ringbuf
)
