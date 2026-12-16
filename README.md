# esp-open-radio

**An open Bluetooth LE controller for ESP chips.**

Espressif's BLE controller is a closed binary. This replaces it with open code that drives the radio registers
directly, under any standard Bluetooth host stack (NimBLE today).

> **Early and rough. Help wanted.** It works as a BLE peripheral and, for one link, as a central on the ESP32-C3, and runs on the ESP32-S3. It is not a
> drop-in replacement yet. If you have a board, a sniffer or an hour, see [Contribute](#contribute).

| Works | Peripheral on the ESP32-C3: advertising, connections, pairing and encryption, with an S3, a Mac and an iPhone. Central on the ESP32-C3 from a NimBLE host: connect, read, pair and encrypt, against one stock S3 peripheral |
|---|---|
| Known bugs | Link loss during connection updates, failed reconnects, MIC failures under packet loss (simulation) |
| Not yet | 2M/Coded PHY, extended advertising, multiple links, the central in the simulator and against phones, power figures, open PHY |

Full status and measurements: [`docs/status.md`](docs/status.md).

## Controller generations

ESP chips carry one of two BLE controller generations. The work goes one generation at a time: open one chip, then
reuse it across that generation's other chips, with the simulator cases guarding every chip that joins.

| Generation | Espressif library | Chips | Classic (BR/EDR) | State |
|---|---|---|---|---|
| 1 | `libbtdm_app` | **ESP32-C3**, ESP32-S3, ESP32 | ESP32 only | C3 working; S3 measured with the same core; ESP32 unmeasured, after the S31 |
| 2 | `libble_app` | **ESP32-S31**, C5, C6, C2, H2 | S31 only (`libbredr_app`) | S31 bring-up started; others follow it |

Classic is a separate link layer, started on the S31 once its BLE works, then the ESP32.

Generations are read from ESP-IDF's library layout. The controller has run on the C3 and the S3; for the C6, C5 and S31 there are register measurements so far ([`docs/provenance-gen2.md`](docs/provenance-gen2.md)). Details: [`docs/chips.md`](docs/chips.md).
Plan: the [milestones](https://github.com/simantic-dev/esp-open-radio/milestones).

## Try it

ESP32-C3 devkit, ESP-IDF v5.4:

```sh
cd examples/nimble-peripheral
idf.py set-target esp32c3 build flash monitor
```

It advertises as `OPENBLE-NIMBLE`. Connect with nRF Connect or a phone.

`examples/trouble-peripheral` is the same on the Rust host [TrouBLE](https://github.com/embassy-rs/trouble), through the bt-hci
adapter in `components/blecore_bthci` (needs stable Rust with `riscv32imc-unknown-none-elf`). It advertises as `TrouBLE`.

## Where things are

| Folder | What it is |
|---|---|
| [`components/blecore`](components/blecore) | **The controller.** This is the product. |
| [`components/blecore_nimble`](components/blecore_nimble), [`components/blecore_bthci`](components/blecore_bthci) | Adapters that put a host stack on top of it |
| [`examples/`](examples) | **Apps to flash.** Start with `nimble-peripheral`. |
| [`docs/`](docs/README.md) | How it works, what works, and the register reference |
| [`tests/`](tests), [`fw/`](fw/README.md) | Host tests, the on-chip self-test and the measurement firmware |
| [`tools/`](tools) | Sniffer, capture, simulator and analysis scripts |
| [`experiments/`](experiments/README.md) | The lab notebook: one-off firmware written to answer one question each. Not the product. |

## Contribute

Everything here is open to work on, and small fixes are welcome.

| You have | Start here |
|---|---|
| No hardware | `tests/host/run.sh` runs the host tests on a laptop. CI runs the firmware in a simulator with packet loss, corruption and clock drift, so a pull request is tested without a board. |
| An ESP32-C3 or ESP32-S3 | Flash `examples/nimble-peripheral`, connect a phone, and file a `measurement-report` issue with what you saw. A second board is the most useful data this project can get. |
| A sniffer or RF test equipment | Captures and RF measurements: we do not have a spectrum analyser in our lab yet. |

Where the work is:

- [`good first issue`](https://github.com/simantic-dev/esp-open-radio/issues?q=is%3Aissue+is%3Aopen+label%3A%22good+first+issue%22): small, self-contained, with a test that shows when it is fixed.
- [`help wanted`](https://github.com/simantic-dev/esp-open-radio/issues?q=is%3Aissue+is%3Aopen+label%3A%22help+wanted%22) and [`bug`](https://github.com/simantic-dev/esp-open-radio/issues?q=is%3Aissue+is%3Aopen+label%3Abug): larger pieces and known bugs.
- [`docs/good-first-issues.md`](docs/good-first-issues.md): things to try that need no issue.
- The [milestones](https://github.com/simantic-dev/esp-open-radio/milestones): the plan, chip by chip.

To fix a known bug, fix it and delete its line from `KNOWN` in `tools/sim_faults.py`; CI shows whether it is gone.
Say on the issue that you are taking it, so two people do not do the same work.

Read [`CONTRIBUTING.md`](CONTRIBUTING.md) first: do not copy Espressif's code or binaries into it.

## Disclosure

No vendor code is copied into this project. The hardware set-up writes were found by tracing Espressif's controller on the chip; [`CONTRIBUTING.md`](CONTRIBUTING.md) says exactly what was done. The goal is PHY and link-layer compliance. Anyone with an ESP32 and a debugger can repeat the measurements and help. If you have a spectrum analyser or other RF test equipment, please contribute: we do not have that in our lab yet.

MIT licensed, see [`LICENSE`](LICENSE). `examples/blehr` is Espressif's example and stays Apache-2.0.

