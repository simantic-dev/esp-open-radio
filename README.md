# esp-open-radio

**An open Bluetooth LE controller for ESP chips.**

Espressif's BLE controller is a closed binary. This replaces it with open code that drives the radio registers
directly, under any standard Bluetooth host stack (NimBLE today).

> **Early and rough. Help wanted.** It works as a BLE peripheral and, for one link, as a central on the ESP32-C3, and runs on the ESP32-S3. It is not a
> drop-in replacement yet. If you have a board, a sniffer or an hour, see [Contribute](#contribute).

| Works | Peripheral on the ESP32-C3: advertising, connections, pairing and encryption, with an S3, a Mac and an iPhone. Central on the ESP32-C3 from a NimBLE host: connect, read, pair and encrypt, against one stock S3 peripheral |
|---|---|
| Known bugs | Links are lost on some connection interval updates (500 ms to 10 ms, #96); the C3 sometimes hangs at boot (#99); the ESP32-S3 failed-connection bug is fixed at 7.5 ms (0 of 16, was 77 of 148) and mostly at 30 ms (45 of 47 short runs connect first time, one dead link unexplained, #94); about 3 in 15 links fail with our controller on both ends; one unexplained MIC failure in 20 board runs (E143). The simulator's MIC failures under packet loss are a simulator gap |
| Not yet | 2M/Coded PHY, extended advertising, multiple links, sleep and power figures, Android and long-run testing, open PHY. Full list: [`docs/status.md`](docs/status.md#not-implemented) |

Full status and measurements: [`docs/status.md`](docs/status.md).

## Two chip families

ESP chips carry one of two Bluetooth LE cores. They are different hardware with different registers, so each family
needs its own radio driver; the layers above it (control procedures, encryption, HCI, host adapters) are shared.

| Family | Espressif library | Chips | What exists here |
|---|---|---|---|
| 1 | `libbtdm_app` | **ESP32-C3**, **ESP32-S3** | **A working controller** on the C3 and S3 (peripheral, and central for one link). |
| 2 | `libble_app` | **ESP32-C5**, **C6**, **S31** | **Register references and radio experiments, no controller yet.** See below. |

Family 2, chip by chip:

| Chip | Measured on a board | Read it |
|---|---|---|
| ESP32-C5 | Advertising, receiving, scannable advertising and the radio side of a connection (200 of 200 events against a Mac), all from our own register writes (E216 to E220) | [`docs/chips/esp32c5.md`](docs/chips/esp32c5.md) |
| ESP32-C6 | Bluetooth register block mapped and compared with the C5; advertising firmware in [`experiments/c6adv`](experiments/c6adv) | [section 6](docs/open-phy-register-map.md#6-esp32-c6) |
| ESP32-S31 | Radio and Bluetooth register blocks mapped; advertising and a held connection from our own register writes in [`experiments/s31conn`](experiments/s31conn) | [section 8](docs/open-phy-register-map.md#8-esp32-s31) |

All five chips are in one register reference, [`docs/open-phy-register-map.md`](docs/open-phy-register-map.md); the PDFs of it and of the C5 reference are on the
[releases page](https://github.com/simantic-dev/esp-open-radio/releases), and `tools/datasheet.sh` builds them.
The next step for family 2 is a radio driver for its core under the existing upper layers, C5 first.

### Not planned

We are not working on these, so that the five chips above get finished:

- **Other chips:** the original ESP32, C2, H2, H4, C61 and H21. P4 and S2 have no Bluetooth radio.
- **Bluetooth Classic** (original ESP32 and S31 only): a separate link layer.
- **Open PHY:** replacing Espressif's `libphy` and its RF calibration. The register reference is published, the replacement is not planned.
- **LE Audio, direction finding and channel sounding.**

If you want to take one on, open an issue and say so.

How each family-2 fact was learned: [`docs/provenance-gen2.md`](docs/provenance-gen2.md). Chip details: [`docs/chips.md`](docs/chips.md).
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

