<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright 2026 The esp-open-radio contributors -->
# Simulator central exerciser

A NimBLE central (ESP32-C3, Espressif's controller, ESP-IDF v5.4.4) that does to one peripheral what real centrals do: scan,
connect, MTU exchange, discovery, reads, writes (with response, without, long), subscriptions, connection parameter, data length
and PHY updates, LE Secure Connections pairing, then bonded reconnects. Every step prints one `EX:` line with its result code
(0 is success; NimBLE `ble_hs` codes; -1 is no answer within the step timeout). A failed step does not stop the run; `EX: done`
ends it.

    idf.py set-target esp32c3 build        # peer and cycles: idf.py menuconfig, "BLE central exerciser"

Run it as the second machine of a two-machine `sim` scenario on a `ble` medium, with `--memory-stats` for the peripheral's stacks.
