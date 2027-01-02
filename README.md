# esp-open-radio

**Open radio software for ESP32 chips.**

We drive the radio registers directly. Our [Bluetooth LE controller](components/blecore)
works with NimBLE in C and TrouBLE in Rust. Our [Wi-Fi firmware](fw/openwifi)
is experimental and targets the ESP32-C6.

The controller and Wi-Fi firmware still use Espressif's `libphy` for radio
startup and RF calibration. In a separate [Open PHY experiment](#open-phy),
an ESP32-S3 received and verified BLE advertisements without that library.

The [radio register reference](#radio-register-reference) covers five chips. Each chapter links register
fields to experiments you can repeat on a board.

Written by [Ahnaf Shahriar](https://github.com/ShahriarAhnaf) at [Simantic](https://simantic.com).

![On the ESP32-C3 and S3, blecore replaces libbtdm_app between the NimBLE host and the radio. Espressif’s libphy still handles RF calibration.](docs/assets/stack-comparison.svg)

[Launch announcement](https://simantic.com/blog/esp-open-radio-esp32-c3) · [Architecture diagrams](docs/visuals/) · [Eight-page overview (PDF)](docs/visuals/esp-open-radio.pdf)

## What works on hardware

These Bluetooth LE results come from development builds on real boards. The v0.2.0 candidate images
still need a board retest. See the [release test matrix](docs/test-matrix.md#release-test).

| | ESP32-C3 | ESP32-S3 | ESP32-C5 | ESP32-C6 | ESP32-S31 |
|---|---|---|---|---|---|
| Radio registers mapped | yes | yes | yes | yes | yes |
| Advertising from our own code | **yes** | **yes** | **yes** | **yes** | experiment |
| Answers scan requests | **yes** | **yes** | experiment | experiment | experiment |
| Holds a connection | **yes** | **yes**, 30 minutes | **yes**, 51 s | **yes**, 50 s | experiment, 5 minutes |
| NimBLE host, GATT reads | **yes** | **yes** | **yes** | **yes** | no |
| Pairing and encryption | **yes** | **yes** | **yes**, 1 run | **yes**, 1 run | no |
| Works with an iPhone | **yes**, 6 of 6 | connects and reads | not run | not run | no |
| Works with a Mac | **yes**, 10 of 10 | **yes**, 23 of 23 | **yes**, 40 of 40 | **yes**, 10 of 10 | radio and GATT |
| Central role, one link | **yes**, 56 of 56 | link layer only | no | no | no |

**Yes** means the controller in `components/blecore`. **Experiment** means our own register writes put it on air, without the full controller.
Evidence for each: [`docs/status.md`](docs/status.md), [`docs/test-matrix.md`](docs/test-matrix.md) and [`docs/chips.md`](docs/chips.md).

**Known bugs on boards**

- Centrals that use the older channel hopping (CSA#1, before Bluetooth 5) mostly get no answer (#142).
- The S3 fails to start some links: 2 of 47 at 30 ms, was 28% (#94).
- The link is lost on an interval update from 500 ms to 10 ms (#96).
- The C3 sometimes hangs at boot after a warm reset: 3 of 28 (#99).
- With our controller on both ends, about 3 links in 15 fail (#21).
- Seen once each on the C3: new data sent under an old sequence number (#95), and an encryption failure in 20 runs whose cause is unknown (E143).

**Not yet:** 2M and Coded PHY, extended advertising, several links, sleep, Android testing. Full list: [`docs/status.md`](docs/status.md#not-implemented).

Full status and measurements: [`docs/status.md`](docs/status.md).

## Two chip families

ESP chips carry one of two Bluetooth LE cores. They are different hardware with different registers, so each family
needs its own radio driver; the layers above it (control procedures, encryption, HCI, host adapters) are shared.

| Family | Espressif library | Chips | What exists here |
|---|---|---|---|
| 1 | `libbtdm_app` | **ESP32-C3**, **ESP32-S3** | Peripheral on both chips. The C3 also supports a single central link. The S3 central is link layer only. |
| 2 | `libble_app` | **ESP32-C5**, **C6**, **S31** | **C5, C6:** a peripheral that connects, one full test run each. **S31:** registers and experiments, no controller yet. See below. |

Family 2, chip by chip:

| Chip | Measured on a board | Read it |
|---|---|---|
| ESP32-C5 | Advertising, receiving, scannable advertising and the radio side of a connection (200 of 200 events against a Mac), all from our own register writes (E216 to E220). The controller runs a connection as a peripheral (`components/blecore/gen2.c`): one full test run on one board, with pairing, encryption and a reconnect (E260). No central role, one packet per event | [manual](docs/chips/esp32c5.md), [section 7](docs/open-phy-register-map.md#7-esp32-c5) |
| ESP32-C6 | Bluetooth register block mapped and compared with the C5; advertising firmware in [`experiments/c6adv`](experiments/c6adv). The controller runs a connection as a peripheral (`components/blecore/gen2.c`): one full test run on one board, with pairing, encryption and a reconnect (E260). No central role, one packet per event | [manual](docs/chips/esp32c6.md), [section 6](docs/open-phy-register-map.md#6-esp32-c6) |
| ESP32-S31 | Radio and Bluetooth register blocks mapped; advertising and a held connection from our own register writes in [`experiments/s31conn`](experiments/s31conn) | [section 8](docs/open-phy-register-map.md#8-esp32-s31) |

The next step for family 2 is repeated runs on the C5 and C6, then the S31 on the same driver.

## Radio register reference

Read the [v0.2.0 draft](docs/open-phy-register-map.md) or download the
[latest published PDF](https://github.com/simantic-dev/esp-open-radio/releases/latest).
The draft covers the [C3](docs/open-phy-register-map.md#4-esp32-c3), [S3](docs/open-phy-register-map.md#5-esp32-s3),
[C6](docs/open-phy-register-map.md#6-esp32-c6), [C5](docs/open-phy-register-map.md#7-esp32-c5)
and [S31](docs/open-phy-register-map.md#8-esp32-s31).

- **S3 sample capture.** [Sample order and frequency sign](docs/open-phy-register-map.md#557-sample-order-and-frequency-sign)
  and [capture controls](docs/open-phy-register-map.md#5674-capture-samples-and-compute-their-statistics).
- **C6 receive tuning.** [Divider and frequency word](docs/open-phy-register-map.md#6649-receive-divider-and-direct-tuning-e278)
  measurements after vendor PHY startup, with a [RAM capture procedure](fw/README.md#c6-capture-with-the-poke-server)
  and [credits](docs/status.md#related-work).
- **C6 analog registers.** [Receiver and transmit fields](docs/open-phy-register-map.md#6612-every-writable-bit-against-a-running-receiver-and-a-transmitted-tone-e268)
  with the vendor PHY enabled.
- **C5 analog registers.** [Modem-side memory map](docs/open-phy-register-map.md#712-modem-side-memory-map)
  and [power-dependent readback](docs/open-phy-register-map.md#721-readback-after-switching-power).
- **C5 and C6 Bluetooth.** The [C5](docs/chips/esp32c5.md) and [C6](docs/chips/esp32c6.md) manuals cover
  baseband setup and the MAC programming sequences. The [C5 link-layer case](https://github.com/simantic-dev/esp-open-radio/blob/6408fbeb38e8664f4fbe23b2008b3923c3020195/docs/test-matrix.md#esp32-c5-link-layer)
  records the board and simulator checks separately.

Follow the experiment numbers into the [measurement log](docs/measured-behaviour.md) and
[raw results](docs/reference/). To build the PDF, run [`tools/datasheet.sh`](tools/datasheet.sh)
with Pandoc and Chrome installed.

## Project scope

The [experimental C6 Wi-Fi firmware](fw/openwifi/README.md) shares some of this hardware.
With the vendor PHY running, a C5 heard 15 of 15 probe requests sent by a C6 (E264).
The station and access point [simulator results](docs/simulator.md) are tracked separately.

## Open PHY

[Milestone 15](https://github.com/simantic-dev/esp-open-radio/milestone/8) · [Track the experiments in #44](https://github.com/simantic-dev/esp-open-radio/issues/44)

**Our goal is to bring up and calibrate the radio from power-on without
`libphy`.** We want to publish the startup code, calibration routines and
hardware tests for all five chips. Our first end-to-end test will be two
ESP32 boards exchanging BLE data without the radio binary on either board.

**ESP32-S3 receive test.** The S3 [decoded 66 advertisements on channel 39](experiments/phy-link)
from a stock ESP-IDF C3 advertiser. All seven paired runs passed. Three runs
with the advertiser off produced zero matches. The S3 tuned the radio,
sampled I/Q and checked the payload and CRC in software without `libphy`,
`libbtbb` or the vendor Bluetooth controller. This RAM test used a known
packet after a loader reset. Cold power-on and channel hopping remain open.

On the ESP32-C6 we can [tune the receiver directly](docs/open-phy-register-map.md#6649-receive-divider-and-direct-tuning-e278)
after vendor startup. In a [RAM-only test without `libphy`](https://github.com/simantic-dev/esp-open-radio/issues/298)
on one C6, switching the system clock to the PLL let the capture engine fill
its buffer. Every sample was zero. Getting live receiver samples is the next step.

1. **Receive from a cold start.** Bring up the clocks, synthesiser and receive
   path from power-on. Capture live I/Q samples, then decode a known BLE
   advertisement and verify its payload and CRC.
2. **Transmit a calibrated signal.** Send an advertisement that a second radio
   decodes. Measure carrier error, modulation, output power and unwanted emissions
   with independent RF equipment.
3. **Hold a link.** Run our controller at both ends, hop channels and exchange
   data. Repeat across power cycles, boards and temperatures to find where
   calibration needs to adapt.

## Not planned

- **Other chips:** the original ESP32, C2, H2, H4, C61 and H21. P4 and S2 have no Bluetooth radio.
- **Bluetooth Classic** (original ESP32 and S31 only): a separate link layer.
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
| [`components/blecore`](components/blecore) | Bluetooth LE controller |
| [`fw/openwifi`](fw/openwifi) | Experimental ESP32-C6 Wi-Fi station and access point |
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

## Author

Designed, measured and written by **Ahnaf Shahriar** ([@ShahriarAhnaf](https://github.com/ShahriarAhnaf)), Co-founder at [Simantic](https://simantic.com).


To cite this work, use [`CITATION.cff`](CITATION.cff) or GitHub's "Cite this repository" button.

MIT licensed, see [`LICENSE`](LICENSE). `examples/blehr` is Espressif's example and stays Apache-2.0.

