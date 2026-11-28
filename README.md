# esp-open-radio

**An open Bluetooth LE controller for ESP chips. ESP32-C3 first.**

Espressif's BLE controller is a closed binary. This replaces it with open code that drives the radio registers
directly, under the stock NimBLE host.

> **Experimental.** Works as a BLE peripheral on one board. Not a drop-in replacement yet.

| Works | Peripheral on the ESP32-C3: advertising, connections, pairing and encryption, with an S3, a Mac and an iPhone |
|---|---|
| Known bugs | Link loss during connection updates, failed reconnects, MIC failures under packet loss (simulation) |
| Not yet | 2M/Coded PHY, extended advertising, multiple links, central behind HCI, power figures, open PHY |

Full status and measurements: [`docs/status.md`](docs/status.md).

## Try it

ESP32-C3 devkit, ESP-IDF v5.4:

```sh
cd examples/nimble-peripheral
idf.py set-target esp32c3 build flash monitor
```

It advertises as `OPENBLE-NIMBLE`. Connect with nRF Connect or a phone.

## Contribute

Pick a known bug, fix it, and delete its line from `KNOWN` in `tools/sim_faults.py`. CI runs the firmware in a
simulator with packet loss, corruption and clock drift and shows whether the bug is gone.
Or run it on your hardware and file a `measurement-report` issue.

Read [`CONTRIBUTING.md`](CONTRIBUTING.md) first: no code or binaries derived from Espressif's.

Apache-2.0.
