# esp32-open-ble

An open-source Bluetooth LE controller for the **ESP32-C3**.

The goal is to replace Espressif's closed `libbtdm_app.a` and the ROM-resident
RW-BLE link layer with auditable code that drives the BLE core hardware
directly — no proprietary link layer running.

**Status (2026-09-18): M1, M3 and the peripheral half of M4 reached: the open controller answers `ATT_EXCHANGE_MTU_REQ` (server MTU 23) and every other ATT request with `ATT_ERROR_RSP` (Attribute Not Found), so the Mac's own ATT timeout no longer ends the link -- a connection now lasts as long as the Mac wants it (measured 2011 events for a 60 s hold, 3011 for 90 s, vs. 1005 before this, E102); LL_VERSION_IND and LL_FEATURE_RSP are also answered. No GATT attribute table exists yet. Against a second controller -- Zephyr's central on an nRF52840 DK, which connects with WinOffset 0 -- the peripheral connected on 6 of 6 attempts and re-entered advertising cleanly after each link (E103).**
`examples/advertise` advertises ADV_IND on all three channels and
`examples/scan` finds a known peripheral, both through the controller's own
HCI-shaped API with no vendor controller linked, checked against the nRF
sniffer and a vendor-controller snapshot (`docs/measured-behaviour.md`
E69/E73, E85/E86, E87). The link layer that runs is `components/blecore`.
M2's gate (a phone sees the device) has not been tried. For M4 the vendor
controller's connection as a peripheral is measured on air and in exchange
memory (E88-E92): control structure, exchange-table entries, per-event
program. The connection code and the emulator-side model are not there yet.
**Provenance.** The implementation rests on our own silicon measurements, each
recorded with its experiment in `docs/measured-behaviour.md`, and on public
documentation. Vendor libraries that still run (PHY/RF calibration) are
called only through their published APIs (see `CONTRIBUTING.md`).

## Scope

ESP32-C3 only. Not the classic ESP32 (different, dual-mode BTDM core), not
C6/S3/H2 (same RW-BLE lineage, but finishing one part is the whole strategy).

### What "open" means here, precisely

**Open: the link layer.** Scheduling, advertising, scanning, connections, the
ARQ machine, LLCP. None of the vendor's link-layer code runs — not the part in
`libbtdm_app.a`, not the part resident in the chip's mask ROM.

**Not open, for now: PHY and RF bring-up.** The radio does not transmit until
its analog front end has been calibrated — VCO and PLL setup, DC-offset and
peak-detector trim, TX power tables, temperature compensation. That lives in
Espressif's `libphy.a` / `libbtbb.a`, none of it is in the register map this
project works from, and opening it is an analog-calibration problem needing RF
instrumentation rather than a digital-register one. We call `esp_phy_enable()`
and say so.

This is the same boundary the esp32-open-mac Wi-Fi project holds, for the same
reason. Calling a vendor blob's published API is not a clean-room violation
(see `CONTRIBUTING.md`); reading its code would be.

**Also present, unavoidably: the boot ROM.** The chip boots itself and IDF calls
ROM utility routines (flash, printf, delay) at runtime. That is silicon doing
its job, not a dependency this project could remove.

## Understanding the hardware

**New to Bluetooth silicon? Start with [`docs/architecture.md`](docs/architecture.md).**
It explains which half of the Bluetooth stack this project replaces, how the
C3's radio hardware actually works (it is an *event engine*, not a packet
interface), how the code is layered, and where each piece of our knowledge comes
from. It assumes no prior Bluetooth experience.

## Hardware being targeted

The C3's BLE controller hardware is absent from the ESP32-C3 TRM. Espressif
documents the shared Wi-Fi/BT blocks but not this one, so there is no vendor
specification to implement against.

We build our own, by measurement: write a register on a real board, observe what
the hardware does, write it down. `docs/measured-behaviour.md` is that record and
is the only specification this project implements from. It starts empty and
grows one experiment at a time.

## Building

```
. ~/.espressif/tools/activate_idf_v5.4.4.sh   # or your own IDF v5.4+ setup
idf.py set-target esp32c3
idf.py build
```

`tools/verify_no_bt_link.sh build/openble.map` checks the resulting map file
for any object actually pulled in from Espressif's `libbtdm_app.a`/`libbt.a`/
`libbtbb.a` or a reachable `esp_bt_controller_*` entry point — map-file
inspection only, never the library contents. `tools/sim_smoke_test.sh` builds,
runs that check, and boots the result under `sim` (the simulator) as a pre-flight before
flashing real hardware.

`components/regprobe/` is a register-probe harness: it reads a small,
easy-to-edit list of addresses (`components/regprobe/probe_list.c`) at boot
and prints each one in the format documented in
`docs/probe-output-format.md`. A read from an unmapped address is survived —
the reboot it causes is treated as an expected outcome and the harness
resumes past it — so a bad guess at an address costs one reboot, not the run.

## Milestones

| # | Milestone | Gate |
|---|---|---|
| M0 | Repo skeleton, builds, links nothing proprietary | `idf.py build` succeeds |
| **M1** | **One `ADV_IND` on air, no vendor link layer** | **Sniffer captures one well-formed ADV_IND** (reached) |
| M2 | Periodic advertising, self-scheduled | A phone sees the device (three channels on the sniffer; phone not tried) |
| **M3** | **Scanning** | **Finds a known peripheral** (reached) |
| M4 | Connection establishment, both roles | Sustained connection to a commercial peer (peripheral: connection with a Mac now lasting as long as the Mac keeps it open -- 2011 events measured for a 60 s hold, 3011 for 90 s, vs. 1005 before ATT was answered -- LL_VERSION_IND, LL_FEATURE_RSP, `ATT_EXCHANGE_MTU_REQ` and every other ATT request (`ATT_ERROR_RSP`, Attribute Not Found, no attribute table yet) answered, E102; also connects to a Zephyr central on an nRF52840 DK with WinOffset 0, 6/6 attempts, and accepts the next connection after a link ends, E103; central not started); the peripheral applies `LL_CHANNEL_MAP_IND` at its instant (E100) and an entry with fine time 624 never starts (E101b; the natural event-2 stalls at fine 3/63/616 did not recur in 200 DK connections sweeping the fine 8..622, E104, nor in 16 Mac connections with the per-event probes buffered, E107); CS1 +0x1a is the RX window in 2 us units from the entry start (E105); over 40 s links the Mac uses only LL_VERSION_IND, LL_FEATURE_REQ, LL_CHANNEL_MAP_IND (up to 15 per link, all applied) and LL_TERMINATE_IND, all answered (E108) |
| M5 | LLCP, data channel, encryption | Encrypted GATT round trip |
| M6 | HCI transport | Unmodified NimBLE host runs on it |

## License

Apache-2.0. See `LICENSE`.

## Regulatory notice

This software can drive a radio transmitter directly. It makes no attempt to
enforce regional duty-cycle, channel or power limits. Operating it is your
responsibility, and hardware running it is not certified by anyone.
