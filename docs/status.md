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
| Long runs | one unencrypted, idle link held 30 minutes, S3 against a Mac; encrypted or busy long links and bonded reconnect cycles **not tested** | E222 |
| Duplicate-PDU bug (same data sent under two SNs) | fixed by `OPENBLE_KEEP_PARITY` (now default on): 0 of 20 runs with a duplicate, was 6 of 20 | E143 |
| Central role (link layer only) | initiates and holds an empty-PDU link at 30 ms, 6 of 6 runs C3 to a stock S3 peripheral; also between two of our boards (C3 to S3 6 runs, S3 to C3 12 runs). Since PR #106 (2026-12-15) also from a host on the C3: `LE Create Connection`, data both ways, `LE Start Encryption`; 56 of 56 links connected, read, paired, read encrypted and disconnected against a stock S3 peripheral. In the simulator CI it also changes the connection parameters and reconnects to a bonded peripheral that uses a private address ([`simulator.md`](simulator.md)); both work on an S3 board, against our C5 and C6 and a stock C6 (E279). Spec check: R2 violations only on data channel 17 when this S3 is the peripheral (0 of 6211 checks with channel 17 left out of the map), physical cause not established | E164 to E166, E169, E279 |
| 2M and Coded PHY, extended/periodic advertising, multiple links, ISO | not implemented | |
| Phone interop | one iPhone 17 (iOS 26.6): connect, read and reconnect worked, 6 of 6 cycles on our test image (built without the DROP_BADRX_LEN default, repeat pending) and 2 sniffed links on Espressif's `blehr` showing the Heart Rate service; one earlier second-connect failure, cause not established | E160, E161 |
| Bluedroid/VHCI glue | not written; `components/blecore_nimble` is NimBLE-transport-only | |
| PHY / RF calibration | still Espressif's `libphy` | |

Residual spec-check findings remain at every interval (an empty PDU answered
by data at the same SN, "R1", E144); the master accepts it and no data is lost.
Espressif's own controller passed the 7.5 ms encrypted burst 20 of 20 against
the same central (E134), so the cause is in how we drive the core.

### Known limitations

- **MIC failures under packet loss in simulation (#30) are a simulator gap.** Each one
  follows a packet our peripheral resent under a new sequence number after a lost
  acknowledgement. Boards lost that duplicate with `OPENBLE_KEEP_PARITY` (E143: 0 of 20
  runs, was 6 of 20), which relies on the hardware rewriting a word the simulator's
  model does not rewrite. One board run in E143 still ended in a MIC failure with the
  cause not established, so a lossy-link run on a board is still wanted.
- **Connections that never start (0x3e): fixed at 7.5 ms, one dead link left at 30 ms (#94).** On an
  ESP32-S3 against an S31 central, 77 of 148 attempts failed before the fix and 0 of 16
  after it (E226, E233); at 30 ms 28% failed before. After it, 45 of 47 short runs connect at the
  first attempt (E236). The S3 refusing every connection after a link has a
  fix (E237) whose final form still needs a board run. Whether the simulator's failures
  under 30% packet loss (#29) are the same fault is not established.
- **Seen on boards and open:** new data sent once under an unacknowledged sequence number
  (C3, #95), and the link lost on a connection update from 500 ms to 10 ms (C3 and S3, #96).
- **The C3 sometimes hangs at boot** inside `esp_phy_enable()` after a warm reset (#99).
- **Fixed in the simulator, never exercised on a board:** a connection update with a
  non-zero WinOffset (#28).
- **Seen once in the simulator, cause unknown:** connects timing out with the two clocks
  500 ppm apart (#40). The case passes today.
- **Our controller on both ends:** about 3 in 15 links fail, not diagnosed (#19).
- **TX power is not controlled or measured.** The radio runs at whatever
  Espressif's `libphy` sets, and the HCI command that reports it answers
  0 dBm as a fixed value, not a measurement.
- **Power use is not measured and not optimised.** The RF stays on while the
  controller runs.
- **One connection, one PHY (1M).** From a host: peripheral, and central on the C3 for one link (PR #106). (The central role and the ESP32-S3 were run on the bench as measured in E169, not as supported features: S3 rev v0.2, 6 + 12 runs, empty-PDU links at 30 ms only.)
- **Wi-Fi coexistence is untested.** [Our C6 Wi-Fi firmware](../fw/openwifi/README.md)
  and the Bluetooth LE controller run separately. E264 tested receive and transmit
  register writes on a C6. E265 and E266 tested station joins in simulation.
  The [simulator suite](simulator.md) also covers access point behaviour.
- **No Bluetooth Classic.** The ESP32-C3 has no BR/EDR radio.
- **The ESP32-S3 is less measured than the C3.** It ran our controller on the bench
  as central and peripheral (E169 to E172) and runs the simulator cases in CI; one data
  channel showed violations with an unexplained cause (E170, #20). The ESP32-C5 and C6
  have experimental peripheral support (E260). The S31 has register experiments only.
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
| ESP32-S31 on the vendor controller, NimBLE (`tools/bench-central`) | ESP32-S3, v0.2 | every stage passes once connected, encryption and private address included; before the #125 fix, 28% of connection attempts at 30 ms and 52% at 7.5 ms fail to establish (E226, #94) |
| Android | any | not tested |
| BlueZ (Linux) | any | not tested |
| Windows / macOS native | any | macOS discovers and reads GATT (E135) |
| MacBook Pro (M5), macOS 26.6.2 | ESP32-S3, v0.2 | 23 of 23 connect-and-read cycles, one link held 30 minutes (E222) |
| Other C3 boards or silicon revisions | any | not tested |
| ESP32-C5 and C6 on `gen2.c`, stock ESP32 central | rev v1.0, v0.2 | one full run each: pairing, encryption, reconnect from a private address (E260). No phone, no run over about 2 minutes |
| ESP32-S31 | any | no controller yet; the C3 build does not run on it |

## Not implemented

| Feature | State | Issue |
|---|---|---|
| 2M and Coded PHY | not implemented | #129, #130 |
| Extended and periodic advertising | not implemented | #131 |
| More than one connection | not implemented | #132 |
| Isochronous channels (LE Audio), direction finding, channel sounding | not planned | |
| Central: channel map updates, accept list | not implemented | #19 |
| HCI: LE Set Host Channel Classification, Read RSSI, LE Read Supported States | answer Unknown HCI Command | #23 to #25 |
| Bluedroid (VHCI) host glue | not written | #136 |
| Sleep between events, RF off when idle | not implemented | #15 to #17 |
| TX power control | fixed at what `libphy` sets | #14 |
| Wi-Fi coexistence | not implemented, not tried | #137 |
| Open PHY (replacing `libphy`) | Active research on ESP32-C6. Direct tuning demonstrated after vendor startup. Cold-start reception is the first milestone. | [Open PHY roadmap](../README.md#open-phy) |
| Bluetooth Classic | not planned | #47 |
| Other chips: original ESP32, C2, H2, H4, C61, H21 | not planned | #46 |
| Central role and scanning on the ESP32-C5 and C6; any controller on the S31 | not started | #133, #42, #43 |

## Help wanted

These are the open problems, most valuable first. People with boards are
what this project is short of.

1. **A second board.** Everything measured is one C3 (v0.4) and one S3 (v0.2). Flash
   `examples/nimble-peripheral`, connect, and file a `measurement-report` issue.
2. **Phones and desktops.** One iPhone works (E160). Android, Linux (BlueZ) and
   Windows are untested.
3. **Long runs.** One idle, unencrypted link was held for 30 minutes (E222). Encrypted links, links carrying data, and anything longer are untested.
4. **A lossy-link run on a board (#30).** Encrypted, with an attenuator or distance,
   to confirm that boards show no MIC failure where the simulator does.
5. **Confirm the simulator findings on boards (#39):** the connection update with a
   non-zero WinOffset (#28) and the 500 ppm connect (#40).
6. **Why the fix works.** Dropping receptions whose RX status has bit 3 set
   (`OPENBLE_DROP_BADRX`, the default; until E282 only those with len > 0) took 7.5 ms encrypted
   link ends from 28/85 to 0/85. We do not know *why* those receptions are bad
   (E145, E148). Set `OPENBLE_DROP_BADRX=0` to turn the fix off.
7. **Central role: the rest (#19).** See "Not implemented"; also the 3 in 15 failed
   links with our controller on both ends.
8. **Small HCI commands (#23, #24, #25).** Good first issues, each with a test.
9. **Features:** 2M PHY and extended advertising first (#41), then Bluedroid glue.
10. **Power (#14 to #17).** Nothing is measured; a power analyser on a board is the start.
11. **The unexplained 114 us reply.** After an empty master PDU Espressif's
    controller answers at about 114 us in roughly half the exchanges instead of
    150 (E138, E156); ours always answers at 150.
12. **The second chip family.** `gen2.c` drives the C5 and C6 as a peripheral. Next:
    repeated runs on boards (#84, #79), then the S31 (#42).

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

### Simulator drift

When the simulator shows a failure that boards do not, the board is right. The failure is
filed against the simulator and listed under `SIM_ISSUE` in `tools/sim_faults.py` with that
reference, so CI reports it without failing. When the simulator is fixed the entry is deleted,
and from then on the same failure is a new failure: that is how a simulator regression is
caught. The other suites follow the same rule with one table, [`simulator.md`](simulator.md): a row passes, or
the table says it does not run yet and why. The running list is issue #105.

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
- **Simulator suites:** conformance, fault matrix, link-layer brute force, central, Wi-Fi. Every row passes or is listed
  in [`simulator.md`](simulator.md) (`tools/sim_split.py`).
- **Maintainer gate:** `tools/sim_regress.sh` and impairment sweeps, run locally
  before a release.
- **Hardware matrix:** 7.5, 15, 30 and 50 ms, with and without encryption, run
  on the bench before a tagged release. Contributor measurement reports
  (the `measurement-report` issue template) count as evidence.
- The workflow in `.github/workflows/ci.yml` runs on every pull request and on `main`.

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
For raw I/Q capture we thank the [ESPARGOS team](https://espargos.net/espsdr/). Their
[ESP-SDR capture notes](https://github.com/ESPARGOS/esp-sdr/blob/main/docs/how-it-works.md)
gave us the S3 and S31 register addresses to test in E223 and E224. ESPARGOS also credits
`h0m3us3r` for the first public S3 demonstration. Our [capture code](../fw/poke/main/main.c)
uses our own measurements of the trigger, memory handover and sample format (E223 to E225,
E227 to E229). It runs without ESP-SDR firmware. We still use Espressif's RF test calls to
bring up the receiver and generate a reference tone. The [C6 RAM experiment](../experiments/c6dump/main/main.c)
uses the S31 date word as a lead and measures the C6 trigger and SRAM selection directly (E272-C6).

For the receive divider we credit [h0m3us3r's eSpDR](https://github.com/h0m3us3r/eSpDR)
for the bit and 5/6 ratio, and [Konrad Beckmann's esp32-multiband-sdr](https://github.com/kbeckmann/esp32-multiband-sdr)
for the C6 harmonic model, crystal reference method and external receive tests.
[Our C6 measurements](measured-behaviour.md#e278----c6-receive-divider-and-direct-tuning-2026-12-31)
confirm the 5/6 slope and direct fractional tuning after vendor startup. We have
not reproduced external sub-GHz or 5 GHz reception.

Jonathan Muller's [NoModem](https://github.com/jonathanmuller/NoModem) uses the S3 capture engine
for cellular radio. Its driver builds on ESPARGOS's ESP-SDR via
[esp-sdr-zephyr](https://github.com/cyber-murmel/esp-sdr-zephyr). We thank the NoModem team for documenting how
their driver switches SRAM banks during capture. Their receive helpers use the opposite field order
to our `g` command (see [sample order and frequency sign](open-phy-register-map.md#557-sample-order-and-frequency-sign)).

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

