# Test matrix

What is tested, where, and what you can test yourself. Three places a test can run:

| Place | What it proves | Needs | Runs in CI |
|---|---|---|---|
| **Host tests** (`tests/host/run.sh`) | our C code does what we meant: HCI parsing, LL control procedures, the connection state machine | a laptop | yes, gate |
| **Simulator** (`tools/sim_faults.py`, `tools/conformance.py`, `tools/fault_matrix.py`, `tools/ll_brute.py`) | the same firmware image against a stock central, on ideal and faulty links (loss, corruption, clock drift, a peer that vanishes) | a simulator account | yes, gate: every row passes or is listed in [`simulator.md`](simulator.md) as not running yet |
| **Boards** (`tools/silicon_conformance.py`, `tools/bench-central`, a sniffer, a phone) | it works on the chip and with a real peer | an ESP32-C3 or S3, ideally a second board or a phone | no, people run it |

Boards are the authority. The simulator is how a result stays true after the person who measured it has gone home.
A simulator pass with no board result behind it is not a claim about the chip.

## Coverage: simulator against boards

Verdicts for our controller as a peripheral under a stock NimBLE host. Board columns are from
`docs/reference/silicon-verdicts/` (each row cites its capture); simulator columns are from the CI run on commit
`395e2af` (sim 0.11.6), artifact `silicon-vs-sim-<chip>`. "n/o" = not observable with the equipment used.

CI installs the latest simulator on every run, so this table is a snapshot: it is refreshed at a release, not at each
simulator release. Between releases the artifact of the latest run on `main` has the current numbers, and its last
line names the simulator version that produced them.

| Requirement | ID | Simulator | C3 board (v0.4) | S3 board (v0.2) |
|---|---|---|---|---|
| Advertising PDUs, interval, channel order, ADV_IND format | ADV-1 to 4 | pass | pass | pass |
| Stops advertising once connected | ADV-5 | pass | pass | pass |
| Answers in the first connection event | CON-1 | pass | pass | **fail** (#94) |
| T_IFS 150 us on every response | CON-2 | pass | pass | pass |
| SN/NESN acknowledgement | CON-3 | pass | **fail** (#95) | **fail** |
| Version and feature exchange | CON-4, 5 | pass | pass | pass |
| Link held, terminate, reconnect | CON-6 to 8 | pass | pass | pass |
| Connection update | CON-9 | pass | **fail** (500 ms to 10 ms, #96) | **fail** (#96) |
| Connection parameters request, data length update | CON-10, 11 | pass | pass | pass |
| Unknown and malformed LL opcodes | CON-12, 13 | pass / no test peer | n/o | n/o |
| CSA#2 channel sequence | CON-14 | pass | pass | pass |
| Non-zero WinOffset in CONNECT_IND | CON-15 | pass | n/o | n/o |
| Channel map update, silent central | CON-16, 17 | pass | pass | pass |
| CSA#1 channel sequence (central forced to ChSel=0) | CON-18 | pass | **fail** (#142) | **fail** |
| Encryption start, encrypted link held | ENC-1, 2 | pass | pass | pass |
| Encrypted link under 5% loss | ENC-3 | pass (fails at 30% loss, known bug) | n/o | n/o |
| Clock drift, 50 and 500 ppm | CLK-1, 2 | pass / no test peer | n/o | n/o |
| Scanner and initiator timing (our central) | SCN-1, INI-1 to 5 | **not reached**: the image is a peripheral. Our central runs in the simulator with `tools/sim_central_link.py` | not run with this tool; see below | not run |
| HCI commands | HCI-1 to 21 | not run (no HCI access); covered by host tests | n/o | n/o |

Totals over every compared row, including register read-backs: C3 55 agree, 12 pass on the board but not in the
simulator, 3 fail only on the board, 4 pass only in the simulator, 23 not observable. S3: 335, 36, 4, 4, 26.
On sim 0.11.3 (commit `c36d2d9`) the same counts were C3 40, 27, 3, 4, 23 and S3 322, 50, 3, 4, 26: ADV-5 and CON-1
failed there, for the stock controller too.

What this says:

- **The simulator is ahead of boards on faults.** Loss, corruption, clock drift and malformed PDUs are easy there and
  hard on a bench. The quick fault matrix on `395e2af`: 111 pass, 8 fail, 11 not reached; link-layer brute force:
  280 pass, 6 fail.
- **Boards are ahead of the simulator on phones.** No phone's link layer runs there: the simulator runs the phone sheet from a host script, the iOS Simulator or the
  Android Emulator, over its scripted central (see below).
- **Three rows fail on boards and pass in the simulator** (CON-3, CON-9, CON-18), and on the S3 a fourth, CON-1 (#94). Those are the most useful places to
  work: either our firmware is wrong in a way the model does not show, or the test is.

## ESP32-C5 link layer

### Which firmware writes the registers?

[The build](../tools/gen2_images.sh) makes two peripherals. Both use a NimBLE host. In `open.bin`,
[our controller](../components/blecore/gen2.c) drives the MAC. The build checks that Espressif's controller
library is absent. In `ctl.bin`, ESP-IDF's `bleprph` example uses Espressif's controller. **Stock** means
that controller, whether the example advertises in extended or legacy mode. We observed the packets and
application logs of the control. The register sequence below comes from our firmware and board probes.

Separately, the simulator's fixture runner collected register coverage on stock examples. This recorded
offsets, read/write direction and whether the simulator handled the access. It did not give us write values
or a programming sequence. No register information from that coverage was used for the Open Radio driver
or register manual. See the [generation 2 provenance record](provenance-gen2.md).

On the C5, our driver enables the modem clock and calls `esp_phy_enable(PHY_MODEM_BT)` for the RF front end.
It writes zero to `BTBB+0x82C` in place of the vendor baseband call. For a [connection event](chips/esp32c5.md#65-connection-event-peripheral),
the MAC base is `0x600A1000`. These are selected writes from `setup()` and `event()` in our driver.

| When | BTMAC offsets | What our driver writes |
|---|---|---|
| Accept the connection | `+0x51C`, `+0x524`, `+0x53C` | Split the access address across the first two words and load CRCInit into the third. |
| Set reply timing | `+0x650[9:0]` | Write 144 on the C5, preserving the other bits. |
| Prepare a reply | `+0x508`, `+0x554`, `+0x830` | Set the channel frequency, whitening seed and low 20 bits of the transmit buffer address. |
| Listen, then reply | `+0x200`, `+0x004` | Write `7` to chain receive to transmit, then `1` to start receiving when the window opens. |
| End of reception | `+0x200` | After processing the packet, write `3` to stop after the reply. |

On a C5 rev v1.0, [E220](reference/e220-c5-probes.txt) used [`fw/poke` command `c`](../fw/poke/main/main.c)
with the vendor PHY **and** baseband enabled. It opened receive 400 µs early and counted 200 good CRCs and
200 replies in each of three runs. The Mac timed out each time because this probe left control PDUs unanswered.
The full driver instead opens receive 300 µs early plus an allowance for clock drift. Its [board test](chips/esp32c5.md#74-link-procedures-with-a-stock-central)
covers pairing, encrypted transfers and reconnecting with a stored key.

### Simulator results, 2026-12-31

These runs used [firmware from 7372ed6](https://github.com/simantic-dev/esp-open-radio/actions/runs/53001360688).
Simulator 0.12.0 rejected nonzero clock error on C5 and C6 before boot. The clock and impairment runs below
used a local build with clock support (`9e5e3587e`). The [CI exceptions](simulator.md) still apply to the released simulator.

| Test | Result |
|---|---|
| [C5 clock sweep](reference/c5-link-sim/clock-matrix.csv), `fault_matrix.py --chip esp32c5 --full --only CLK/` | 13/13 passed. Zero drift and both signs of 50, 250 and 500 ppm, with correct and understated sleep clock accuracy. |
| [C5 and C6 peripherals against a C3 central](reference/c5-link-sim/connections.csv), `sim_faults.py` | 18/18 runs across three seeds. The logs show 54 encrypted, bonded connection cycles, 324 encrypted reads and 108 acknowledged writes. The 3,000 ppm case checks only for crashes. |
| [C5 interruptions, corruption and loss](reference/c5-link-sim/impairments.csv), `sim_faults.py` | 7/7 passed, one seed each. Loss rates were 5% and 30%. |
| [C5 channel maps](reference/c5-link-sim/channel-map.csv), `ll_brute.py --chip esp32c5 --quick --only chmap` on 0.12.0 | 9/9 passed with our peripheral. The default stock control never connected to the scripted central. |

The two-device runs used seeds 1, 101 and 201 for each peripheral. The peripheral and central clock
errors in ppm were (0, 0), (+500, −500) and (+3000, 0), respectively for `baseline`, `ppm-500` and `ppm-3000`.

The [12 C5 link-layer procedures](reference/c5-link-sim/procedure-results.csv) show why the peer matters.
Replaying the CI logs, our controller passed 10/12. It answered the 2M and Coded PHY requests despite
not claiming those features (C5-LL-5 and C5-LL-6). With extended advertising, the stock C5 reached none
of the 12 procedures against the scripted central. The same image connected to an ESP-IDF `blecent` on
a simulated C6 at 0.750 s and completed discovery, a read and a subscription by 2.800 s.

Selecting legacy advertising in ESP-IDF v6.1.1 (`CONFIG_EXAMPLE_EXTENDED_ADV=n` and `CONFIG_BT_NIMBLE_EXT_ADV=n`)
let the scripted central reach all 12 procedures. The stock peripheral also passed 10/12, with different
exceptions (C5-LL-4, receive time for Coded PHY, and C5-LL-11, periodic sync transfer).
With two stock C5 peers in legacy mode, a central running 500 ppm fast completed the read and subscription.
At 50,000 ppm it attempted to connect, the peripheral resumed advertising with reason `0x3E`, and no read
completed. This checks that changing the simulated clock affects the link. It gives no hardware tolerance limit.

### Separate analog readback check

The [C5 power and select probe](../tools/trace/c5_analog.py) wrote bus controls and read analog blocks
`0x63`, `0x6B` and `0x6E` in the ROM loader. The [three board sessions](reference/c5-analog-readback.txt)
provided the expected values for a simulator regression. The same test firmware failed on the clock-only
build and passed on the local build with analog readback (`52e19f239`). Four variable bytes in `0x63`
were checked only for repetition within a sweep. This exercise covered neither analog writes nor RF timing.

## Roles and peers: what has been run on boards

| Our role | Peer | Result | Evidence |
|---|---|---|---|
| Peripheral, C3 | stock NimBLE central on an S3 | works; 10 runs per interval at 7.5 to 50 ms, with and without encryption | E135, E158, E159 |
| Peripheral, C3 | iPhone 17, iOS 26.6 | connect, read, reconnect: 6 of 6; Heart Rate (`blehr`) shows live values; one unexplained failed attempt | E160, E161 |
| Peripheral, C3 | macOS | discovers and reads GATT | E135 |
| Peripheral, S3 | stock central | some links get no response after CONNECT_IND (#94) | E169, E170 |
| Central, C3 | stock NimBLE peripheral on an S3 | 56 of 56: connect, read, pair, read encrypted, disconnect | PR #106 |
| Central, C3 | our peripheral on an S3 | works, including reconnect to a private address (E221); about 3 failed links in 15, not diagnosed | #19 |
| Either | Android, BlueZ, Windows | **not tested** | |
| Either | a second C3 board or silicon revision | **not tested** | |

Not tested anywhere: runs longer than about two minutes, peripheral latency, more than one link, 2M and Coded PHY.

## Phone test sheet

The most useful thing you can do with a board and a phone. Flash `examples/nimble-peripheral` (it advertises as
`OPENBLE-NIMBLE`), keep the serial log (`idf.py monitor | tee run.log`) and use nRF Connect or LightBlue.
A step fails if the log shows `Guru Meditation`, `ASSERT` or `abort`, whatever the phone shows.

| # | Do | Pass when |
|---|---|---|
| P1 | Scan | `OPENBLE-NIMBLE` is listed with a steady RSSI |
| P2 | Connect and wait 30 s | log has `gap: connect status 0`; still connected after 30 s |
| P3 | Read characteristic `6f70656e-626c-6500-0000-000000000002`, 20 times | value `hello from the open controller` every time |
| P4 | Subscribe to notifications on `...0003`, then write a few bytes to it | log has `chr3 write N octets`; the subscription stays up |
| P5 | Disconnect on the phone, reconnect, read. 10 times | log has `gap: disconnect reason 0x213` then `adv_start 0` each time; 10 of 10 reconnect and read |
| P6 | Connect, read, leave idle 2 minutes with the screen on, read again | still connected; second read succeeds |
| P7 | Connect, lock the phone for 5 minutes, unlock, read | still connected, or reconnects without a board reset |
| P8 | Connect, walk out of range until it drops, come back, reconnect | log has `gap: disconnect reason 0x208`, then `adv_start 0`; reconnect works |
| P9 | Connect, turn the phone's Bluetooth off, then on, reconnect | advertising resumes; reconnect works |
| P10 | Pair (Android: the Bond button in nRF Connect), read, disconnect, reconnect, read | log has `gap: enc change status 0` on both connections |
| P11 | Flash `examples/blehr` instead; open the Heart Rate service and subscribe | values update for 2 minutes |
| P13 | Stream: subscribe to `...0003`, then write the five bytes `4E E8 03 14 00` to it (1000 notifications of 20 octets) | the app's log shows 1000 notifications; board log has `notify task done`; still connected |
| P12 | While connected, try to connect from a second phone | the second phone does not see the device (one link only); the first link is unharmed |

P10 on an iPhone: iOS pairs only when a characteristic demands encryption, and this image has none, so it cannot be
run from an iPhone today. That is a gap in the test image, not a result.

Report with the `Hardware test report` issue template (it has these steps as tick boxes): phone model, OS version, app, board and silicon revision
(`esptool.py chip_id` prints it), commit, and pass or fail per step with counts. A failed step with its serial log is
worth more than twelve passes. Results go into the compatibility table in [`status.md`](status.md).

### The sheet without a phone: simulator surfaces

`tools/phone/run.sh SURFACE APP.elf` runs P1 to P6 and P13 against the image in the simulator and applies the sheet's
board-log rules to the image's console. No board, phone or radio. The steps are the same on every surface; what changes is
whose Bluetooth API asks for them.

| Surface | Who drives the image | Needs | Run time |
|---|---|---|---|
| `host` | a plain host script (`tools/phone/host_sheet.py`) | the simulator | under 1 minute |
| `ios` | iOS CoreBluetooth inside the iOS Simulator (`tools/phone/ios_sheet.swift`) | a Mac with Xcode | about 4 minutes (wall-clock paced) |
| `android` | Android's Bluetooth stack in the Android Emulator (`tools/phone/android/Sheet.java`) | the Android SDK and emulator, a JDK, Bumble | about 4 minutes (wall-clock paced) |

On every surface the link layer facing the image is the simulator's scripted central, not a phone's. A pass says the image
serves what that API asks of it and says nothing about a phone's connection parameters or timing. **It does not replace G4
or G5.** P7 to P9 need a physical phone, and P10 needs an encrypted characteristic in the image; on `android` pairing would
also stop at the relay, which carries ATT only.

The runner also applies the board-log rules, among them that the image logged all 10 disconnects of P5. That rule exists
because Android keeps the radio link for about 2 s after an app disconnects and reuses it for a quick reconnect: without a
pause the app counts 10 reconnects and the image sees one connection.

All 7 steps pass everywhere so far (20 of 20 reads, 10 of 10 reconnects, 1000 of 1000 notifications), on simulator 0.11.6
with the CI images of `395e2af`, iOS 27.3 Simulator and Android 15 in emulator 37.3.10:

| Image | `host` | `ios` | `android` |
|---|---|---|---|
| `nimble-peripheral`, ESP32-C3 | pass | pass, 2 of 2 runs | pass |
| `nimble-peripheral`, ESP32-S3 | pass (P6's idle cut to 10 s) | pass, full length, 2 of 2 runs | pass (idle cut to 10 s) |

The same sheet runs over the air against a board with `tools/phone/mac_sheet.py`, from a Mac's own Bluetooth. A Mac is
not a phone, so this does not sign G4 or G5 either. One run so far: ESP32-S3 (revision v0.2) with the CI image of
`a1141c5`, macOS 27.0: all 7 steps pass at full length, 1 of 1 run, and the board logged 11 connects and 11 disconnects.

A first phone has also talked to that board by hand: an iPhone 17 on iOS 26.6 with LightBlue, same image. This was a
look, not the sheet, so it signs nothing in G4: 4 connects and 4 clean disconnects (`0x213`) in the board log, reads of
`...0002` and one write to `...0003` acknowledged, no reset. On the first connect the app listed no services although the
air capture shows discovery completing; the next three connects were fine and the cause is not known. P5's count, P6 to
P9 and P13 were not run.

## Release test

A release is a tagged commit plus a table of what was run on boards **at that commit**. Nothing carries over from an
earlier commit: a row is run again or written `not run`.

**From 1.0, blocking: every row must meet its count, or there is no release.** A 0.x release needs G1 and publishes the rest of the
table as it stands, with `not run` where a row was not run on the tagged commit.

| # | Test | Board | Peer | Must be |
|---|---|---|---|---|
| G1 | CI gates on the tagged commit (host tests, simulator images, simulator fault cases) | none | none | green, with the simulator version of that run written in the release notes |
| G2 | Peripheral, intervals 7.5, 15, 30, 50 ms, each with and without encryption, 10 runs of two minutes per cell | C3 and S3 | stock NimBLE central (`tools/bench-central`) | 0 link ends in 80 runs, per board |
| G3 | Stream: the central asks for 1000 notifications of 244 octets (the `N` command on characteristic `...0003`), once plain and once encrypted, at 7.5 ms and at 30 ms | C3 and S3 | stock NimBLE central (`tools/bench-central`, its `RESULT` line) | 1000 of 1000 in all four runs, link still up after each |
| G4 | Phone sheet P1 to P9 and P13 | C3 and S3 | one iPhone | all pass; P3 20 of 20, P5 10 of 10, P13 1000 of 1000 |
| G5 | Phone sheet P1 to P10 and P13 | C3 and S3 | one Android phone | same |
| G6 | Central: connect, read, pair, read encrypted, disconnect, 50 links | C3 | stock NimBLE peripheral | 50 of 50 |
| G7 | One encrypted link at 7.5 ms held 9 minutes (past the wrap of the 16-bit connection event counter at 65,536 events, 8.2 minutes), a read every 10 s, then a connection update to 30 ms and 10 more reads | C3 and S3 | stock NimBLE central | no drop, 64 of 64 reads, link follows the update |
| G8 | Every serial log from G2 to G7 | | | no `Guru Meditation`, `ASSERT` or `abort` |

The central role (G6) is C3 only: it has not been run from a host on the S3.

Length is counted in connection events, not minutes. Most faults are per event, and a 7.5 ms link gives 8000 events a
minute. Longer runs only add something when they cross a threshold: the event counter wrap (G7), a phone changing the
connection parameters when it locks (P7), private address rotation at 15 minutes, heat. Soaks of an hour or more are
welcome as reports and are not blocking.

**Recorded, not blocking: run, and publish the count whatever it is.**

| # | Test | Board | Peer |
|---|---|---|---|
| N1 | `tools/silicon_conformance.py`, 3 runs | C3, S3 | ESP32-C6 central |
| N2 | Central to our own peripheral, 20 links | C3 | our peripheral on an S3 |
| N3 | Known board failures (#95, #96): still failing, or fixed | C3, S3 | as in each issue |

Rules:

- The release notes carry both tables with, per row: result as a count (`10 of 10`, never "works"), board and silicon
  revision, peer and its software version, and the logs attached to the release.
- A blocking row that fails is fixed, or it is moved to "recorded" in a pull request that says why, before the tag.
  It is never dropped from the table.
- A reported result from someone else's board (the `Hardware test report` issue template) is added to the
  compatibility table in [`status.md`](status.md) with a link to their issue. It does not replace a blocking row.

Today (commit `c36d2d9`): G5 has never been run, G3 and G7 have never been run in this form, and nothing blocking has
been run on the S3 with a phone. G2, G4 and G6 were last run on the C3 on older commits. The S3 rows cannot pass until
#94 (no response after CONNECT_IND on some links) is fixed.

## Running the other tests

| Test | Command | Needs |
|---|---|---|
| Host tests | `tests/host/run.sh` | a C compiler |
| Simulator fault cases (the CI gate) | `tools/sim_faults.py <peripheral.elf> <central.elf>` after `tools/sim_images.sh build/sim` | simulator account, ESP-IDF v5.4.4 |
| Simulator conformance | `tools/conformance.py`, then `tools/coverage.py` for [`test-coverage.md`](test-coverage.md) | same |
| Board conformance | `tools/silicon_conformance.py --dut c3 --dut-port PORT --c6-port PORT` | the board plus an ESP32-C6 as central |
| Board interval matrix | `tools/bench-central` with `BENCH_ITVL`, `BENCH_ENC` | a second board; a sniffer for `tools/spec_check.py` |
| Board checklist, step by step | [`silicon-test-plan.md`](silicon-test-plan.md) | a board, a phone, optionally a sniffer |
