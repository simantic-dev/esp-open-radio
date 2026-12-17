# Status in detail

The short version is in the README. Every claim cites an entry in [`measured-behaviour.md`](measured-behaviour.md).

## Measured

Measured on **one silicon revision (ESP32-C3 v0.4, BLE core VERSION
0x09001b00)**, against **one stock NimBLE central** (an ESP32-S3 running
`tools/bench-central`) and an nRF52840 sniffer. **One iPhone has been tried (E160); Android has not.**
Every claim below cites an entry in [`measured-behaviour.md`](measured-behaviour.md).

| Area | State | Evidence |
|---|---|---|
| Advertising (ADV_IND, SCAN_IND + scan response, NONCONN, DIRECT high/low duty) | works | E131, E69/E73 |
| Scanning, passive and active, accept-list filter | works | E122-E123 |
| Peripheral connection, stock NimBLE host on top, Mac discovers and reads GATT | 10/10 | E135 |
| LL procedures: CSA#2, connection update, channel map, feature/version, DLE 251, LL_PING | works | E100, E109-E113 |
| Encryption (AES-CCM in software), LE Secure Connections, bonded reconnect with privacy | works | E109, E112, E132 |
| Connection interval 7.5, 15, 30, 50 ms, with and without encryption | 10 runs per cell, about two minutes each, 0 link ends with the default build; 1 of the 80 runs (7.5 ms, encrypted) never carried data. The fix behind this is a workaround whose cause we do not understand | E158, E159 |
| Advertising restart after a disconnect | worked after each of the 8 recorded phone disconnects (3 + 3 on our test image, 2 on `blehr`) | E160, E161 |
| Long runs (30 min+), bonded reconnect cycles | **not tested** | |
| Duplicate-PDU bug (same data sent under two SNs) | fixed by `OPENBLE_KEEP_PARITY` (now default on): 0 of 20 runs with a duplicate, was 6 of 20 | E143 |
| Central role (link layer only) | initiates and holds an empty-PDU link at 30 ms, 6 of 6 runs C3 to a stock S3 peripheral; also between two of our boards (C3 to S3 6 runs, S3 to C3 12 runs). Since PR #106 (2026-12-15) also from a host on the C3: `LE Create Connection`, data both ways, `LE Start Encryption`; 56 of 56 links connected, read, paired, read encrypted and disconnected against a stock S3 peripheral. Not run in the simulator (no connection event after the CONNECT_IND there), no central-initiated updates. Spec check: R2 violations only on data channel 17 when this S3 is the peripheral (0 of 6211 checks with channel 17 left out of the map), physical cause not established | E164 to E166, E169 |
| 2M and Coded PHY, extended/periodic advertising, multiple links, ISO | not implemented | |
| Phone interop | one iPhone 17 (iOS 26.6): connect, read and reconnect worked, 6 of 6 cycles on our test image (built without the DROP_BADRX_LEN default, repeat pending) and 2 sniffed links on Espressif's `blehr` showing the Heart Rate service; one earlier second-connect failure, cause not established | E160, E161 |
| Bluedroid/VHCI glue | not written; `components/blecore_nimble` is NimBLE-transport-only | |
| PHY / RF calibration | still Espressif's `libphy` | |

Residual spec-check findings remain at every interval (an empty PDU answered
by data at the same SN, "R1", E144); the master accepts it and no data is lost.
Espressif's own controller passed the 7.5 ms encrypted burst 20 of 20 against
the same central (E134), so the cause is in how we drive the core.

### Known limitations

- **Known failures found in simulation, unfixed and not yet tried on silicon
  (E173):** the link dies after a connection update with a non-zero WinOffset;
  reconnecting often fails; encrypted links hit MIC failures under packet loss.
- **TX power is not controlled or measured.** The radio runs at whatever
  Espressif's `libphy` sets, and the HCI command that reports it answers
  0 dBm as a fixed value, not a measurement.
- **Power use is not measured and not optimised.** The RF stays on while the
  controller runs.
- **One connection, one PHY (1M).** From a host: peripheral, and central on the C3 for one link (PR #106). (The central role and the ESP32-S3 were run on the bench as measured in E169, not as supported features: S3 rev v0.2, 6 + 12 runs, empty-PDU links at 30 ms only.)
- **No Wi-Fi alongside Bluetooth.** Nothing here shares the radio with a Wi-Fi
  stack and it has not been tried. Open Wi-Fi is a separate project,
  [esp32-open-mac](https://github.com/esp32-open-mac), which by its own README
  does not run on the C3.
- **No Bluetooth Classic.** The ESP32-C3 has no BR/EDR radio.
- **The ESP32-S3 is only partly run, other chips not at all.** The S3 ran our
  controller on the bench as central and peripheral (E169 to E172); one data
  channel showed violations there with an unexplained cause (E170).
- **Soaks and a second silicon revision have not been run.**

These are tracked as issues and listed under Help wanted.

### How to read the numbers

A "run" is one connection held for about two minutes between the C3 under
test and an ESP32-S3 central (`tools/bench-central`, set with `BENCH_ITVL`,
`BENCH_ENC`, `BENCH_ADV`), watched by an nRF52840 sniffer and judged by
`tools/spec_check.py`. "0 link ends" means the link never dropped in that
time. It does not mean a long soak, a phone, or a second silicon revision.
Each E-entry names the images and settings used.

### Compatibility

Rows are filled in by people who ran it. Report yours with the
`measurement-report` issue template.
The steps to run and the simulator-against-board table are in [`test-matrix.md`](test-matrix.md).

| Central | Board / silicon | Result |
|---|---|---|
| ESP32-S3, NimBLE (`tools/bench-central`) | ESP32-C3 SuperMini, v0.4 | works, see above |
| iPhone 17, iOS 26.6 | ESP32-C3 SuperMini, v0.4 | connects, reads, reconnects; one unexplained failed attempt, see E160 |
| iPhone 17, iOS 26.6 + Espressif `blehr` (Heart Rate) | ESP32-C3 SuperMini, v0.4 | shows the Heart Rate service and live values, see E161 |
| Android | any | not tested |
| BlueZ (Linux) | any | not tested |
| Windows / macOS native | any | macOS discovers and reads GATT (E135) |
| Other C3 boards or silicon revisions | any | not tested |
| ESP32-C2, C6, H2 | any | not tested; not expected to work unchanged |

## Help wanted

These are the open problems, most valuable first. Silicon contributors are
what this project is short of.

1. **The three simulator failures of E173.** Reproduce them on a board, then fix them.
2. **Why the fix works.** Dropping receptions whose RX status has bit 3 set and
   len > 0 (`OPENBLE_DROP_BADRX_LEN`, now the default, E159) took 7.5 ms encrypted
   link ends from 28/85 to 0/85. We do not know *why* those receptions are bad
   (E145, E148). One run at 7.5 ms encrypted was dead from the start (cause not
   investigated). Set `OPENBLE_DROP_BADRX_LEN=0` to turn the fix off.
3. **Central role: the rest (#19).** One link works from a NimBLE host on the C3 with encryption. Open: the simulator cannot run it, other peripherals and phones are untested, and connection updates, channel map updates, several links and the accept list are not built.
4. **Phone interop.** One iPhone has been tried (E160): it works, with one unexplained failed attempt. Android and other iPhones are untested. Reports welcome.
5. **Bluedroid VHCI glue.** `components/blecore_nimble` only speaks NimBLE's transport API.
6. **2M and Coded PHY, extended and periodic advertising.**
7. **The unexplained 114 us reply.** After an empty master PDU Espressif's
   controller answers at about 114 us in roughly half the exchanges instead of
   150 (E138, E156); ours always answers at 150. We do not know which register
   or field produces it.
8. **A different silicon revision, or a second board.** Everything here is one board.

See [`good-first-issues.md`](good-first-issues.md) for smaller items,
and `CONTRIBUTING.md` for where the code comes from.

## What open means

**Open:** the link layer: scheduling, advertising, scanning, connections, the
ARQ machine, LLCP. None of Espressif's link-layer code runs.

**Not open:** PHY and RF bring-up (the controller logs the `libphy` version at start-up and can report the modem's RF-on time through the published API; applications must call `nvs_flash_init()` first so calibration is stored). The radio does not transmit until its analog
front end is calibrated (VCO/PLL, DC-offset trim, TX power tables, temperature
compensation). That lives in Espressif's `libphy`, and we call
`esp_phy_enable()`. Calling a vendor library's published API copies none
of its code. The boot ROM also still runs.

The BLE core's registers are not in the ESP32-C3 TRM. The specification this
project implements is therefore [`measured-behaviour.md`](measured-behaviour.md),
a record of experiments on real boards, plus the publicly documented
RW-BLE register map (`docs/rw-ble-public-map.md`).

## How simulation fits in

The firmware also runs unchanged on a simulator, which makes the project
testable without a bench and lets us look inside the chip. Silicon is the
authority; the simulator is how we keep what silicon taught us.

1. A person measures something on a board and writes an E-entry.
2. If the simulator disagrees, that is filed as a model gap and fixed in the
   chip model, never patched around in the firmware.
3. The behaviour then becomes a permanent regression: the same firmware, run in
   the simulator on ideal and lossy links, judged by the same `spec_check.py`.

So contributors get a loop that works without hardware (host tests, then the
simulator where available), and every silicon finding makes the loop stronger.

### The Simantic simulator
The firmware also runs on the Simantic simulator, which can show
every register and inject lossy links (`tools/sim_regress.sh`,
`tools/sim_smoke_test.sh`, `tools/sim_central.sh` for our central, `tools/sim_frames_to_capture.py` feeds its air to
`spec_check.py`). It is a showcase and a maintenance aid, never a requirement.
Simulator results are not evidence in `measured-behaviour.md` (E141 is
labelled accordingly).

Today the simulator's C3 model does not reproduce two silicon behaviours: the
hardware rewriting the SN/NESN word (E143) and the 7.5 ms encrypted failure.
Those are model gaps, and closing them is the plan: each silicon finding that
the simulator misses becomes a model fix and then a permanent regression.

## Maintenance and CI

- **Host tests:** `tests/host/run.sh`. They need no simulator and no board.
- **Simulator fault cases:** `tools/sim_faults.py`, run by the same workflow.
  Known bugs are reported and anything new fails; a fix removes its bug from the
  list (`CONTRIBUTING.md`). It needs a simulator account, so a pull request from
  a fork gets it only after maintainer review.
- **Maintainer gate:** `tools/sim_regress.sh` and impairment sweeps, run locally
  before a release.
- **Hardware matrix:** 7.5, 15, 30 and 50 ms, with and without encryption, run
  on the bench before a tagged release. Contributor measurement reports
  (the `measurement-report` issue template) count as evidence.
- The workflow in `.github/workflows/ci.yml` has not yet run on GitHub.

## Layout

`components/blecore` controller, `components/blecore_nimble` NimBLE glue,
`examples/` bring-up programs (advertise, scan, peripheral), the NimBLE test
image `nimble-peripheral`, and stock NimBLE applications such as `blehr`
(Espressif's Heart Rate sensor, E161), `tools/` bench,
sniffer and analysis scripts, `fw/` single-purpose experiment firmwares (each is
referenced from an E-entry), `tests/host` host unit tests, `docs/` knowledge.

## Related work

Other people have studied Espressif's controller, and we credit them:
the ESP32 Bluetooth reverse-engineering notes by Tarlogic (original ESP32,
not the C3), the WOOT'23 paper by Cayre et al. on ESP32 Bluetooth, and
[esp32-open-mac](https://github.com/esp32-open-mac) for Wi-Fi. The Bluetooth controller does not
rely on their code or documentation, and we are not affiliated with them; this project's evidence is
our own captures and measurements (`CONTRIBUTING.md`). The one exception is the Wi-Fi register
exploration in `docs/open-phy-register-map.md`, which took esp32-open-mac's published register names
for the original ESP32 as claims to test, and lists a function only where our own board showed it.
As far as we know there is no other open link layer for the C3's RW-BLE core, but we have not proven
that none exists. Apache NimBLE's own controller targets Nordic chips only.

## Pin the board you are testing

Tools that look for "the device under test" match the Espressif prefix
`14:63:93` by default, which also matches any other Espressif board in the
room. To pin one device pass its address:

- `tools/sniff_follow.py PORT ADDR SECS OUT.jsonl` takes the address as an argument.
- `tools/trace/e57_bisect.py`: `OPENBLE_ADDR=aa:bb:cc:dd:ee:ff` (default `14:63:93:`).
- `experiments/e57` (advertised address) and `experiments/e69` (receiver filter): build with
  `EXTRA_CFLAGS=-DOPENBLE_ADDR=0xAA,0xBB,0xCC,0xDD,0xEE,0xFF`. Without it `experiments/e57`
  advertises `14:63:93:00:00:01` and `experiments/e69` matches the `14:63:93` prefix.
- `tools/bench-extscan` logs devices with the `14:63:93` prefix.

