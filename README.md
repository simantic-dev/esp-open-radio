# esp32-open-ble

An open-source Bluetooth LE controller for the **ESP32-C3**.

The goal is to replace Espressif's closed `libbtdm_app.a` and the ROM-resident
RW-BLE link layer with auditable code that drives the BLE core hardware
directly — no proprietary link layer running.

**Status: pre-alpha. Nothing works yet.** This repository is private while the
first milestones are proven out.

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

## Hardware being targeted

The C3's BLE controller hardware is absent from the ESP32-C3 TRM. Espressif
documents the shared Wi-Fi/BT blocks but not this one, so there is no vendor
specification to implement against.

We build our own, by measurement: write a register on a real board, observe what
the hardware does, write it down. `docs/measured-behaviour.md` is that record and
is the only specification this project implements from. It starts empty and
grows one experiment at a time.

## Milestones

| # | Milestone | Gate |
|---|---|---|
| M0 | Repo skeleton, builds, links nothing proprietary | `idf.py build` succeeds |
| **M1** | **One `ADV_IND` on air, no vendor link layer** | **Sniffer captures one well-formed ADV_IND** |
| M2 | Periodic advertising, self-scheduled | A phone sees the device |
| M3 | Scanning | Finds a known peripheral |
| M4 | Connection establishment, both roles | Sustained connection to a commercial peer |
| M5 | LLCP, data channel, encryption | Encrypted GATT round trip |
| M6 | HCI transport | Unmodified NimBLE host runs on it |

## License

Apache-2.0. See `LICENSE`.

## Regulatory notice

This software can drive a radio transmitter directly. It makes no attempt to
enforce regional duty-cycle, channel or power limits. Operating it is your
responsibility, and hardware running it is not certified by anyone.
