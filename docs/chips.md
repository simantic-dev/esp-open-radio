# Chips and how much work transfers

> **Newer than this table:** the ESP32-C6, C5 and S31 have since been measured at register level, and the C6
> advertises from our own writes (E230). See [`provenance-gen2.md`](provenance-gen2.md) and sections 6 to 8 of
> [`open-phy-register-map.md`](open-phy-register-map.md). The rows below still read as of 2026-11-26.

Status as of 2026-11-26. **The ESP32-C3 and, as of E169, the ESP32-S3 (rev v0.2) have been run;** every other row is a hypothesis, built from two public sources, neither of which looks at the Bluetooth
core itself:

- **Capabilities** are what ESP-IDF v6.1 declares in each chip's `soc_caps.h`.
- **Controller family** is how ESP-IDF packages each chip's Bluetooth library
  (`components/bt/controller`: library names and linker scripts). Chips that ship the
  same library share a controller *implementation*; that suggests, but does not prove,
  that they share the same hardware core.

A row becomes fact only when someone reads the chip's core VERSION and runs the
bring-up and bench on it, and the result is an E-entry in `measured-behaviour.md`.

| Chip | Bluetooth (IDF caps) | IDF controller family | Core vs the C3 | Our status | What should transfer |
|---|---|---|---|---|---|
| ESP32-C3 | BLE 5 | `libbtdm_app` (shared C3/S3 family dir), `linker_rw_bt_controller` | the reference | measured: v0.4, core `0x09001b00` | n/a |
| ESP32-S3 | BLE 5 | the same family dir as the C3, `libbtdm_app` | **same core address, VERSION `0x09001b00`, EM mapping registers and event engine as the C3 on rev v0.2 (E162, E169)**; measured: advertising, peripheral and central role run on our controller, both directions against the C3 (E169) | **measured on rev v0.2 (E169):** advertise, NimBLE peripheral, central; 6 + 12 runs double-sided, link held | the link layer, HCI, crypto and tools ran unchanged; the one difference found is that the S3 headers have no BT low-power clock registers (that step is C3-only). Not measured: S3 low-power clock, interrupts (the controller does not use them), encryption, other intervals, phones; R2 violations on data channel 17 with the S3 as slave (E169) |
| ESP32 (original) | BLE 4.2 + Classic | `libbtdm_app`, own dir, `linker_rw_bt_controller` | BLE side may be RivieraWaves-derived; Classic is a separate block; **unmeasured** | none | the BLE side possibly; Classic would be its own project |
| ESP32-C2, C5, C6, H2, H4 | BLE 5 | `libble_app`, a different controller generation (`linker_esp_ble_controller`, C2 has its own script) | **different generation, unmeasured**; do not assume the C3's registers | none | the method, tools, HCI layer, host glue, spec checker; not the register code |
| ESP32-S31 | BLE 5 + Classic | `libble_app` + `libbredr_app` + `libbtdm_common` (dual-mode architecture) | newer generation, **unmeasured**; probably not the C3's core | **next validation target** | the method, tools, HCI layer; a fresh measurement campaign |
| ESP32-C61, H21 | BLE 5 | not checked (no separate library directory in IDF v6.1) | unknown | none | unknown |
| ESP32-P4, S2 | none | none | no Bluetooth radio | n/a | n/a |

## What "transfer" means here

Three layers, in decreasing order of reuse:

1. **Reusable as is:** the measurement method, `tools/spec_check.py`, the sniffer
   scripts, the bench centrals, the host tests, the HCI command surface in `hci.c`, the
   NimBLE transport glue, software AES-CCM, and the simulator workflow.
2. **Reusable if the core matches:** the link layer itself (advertising, scanning,
   connection events, the retransmit machine, LL procedures, channel selection). It
   drives a specific core's event engine, so it only transfers to a chip whose core
   behaves the same. The C3 findings that came from silicon (the parity word, the
   bit-3 receptions) are core behaviour and could differ even on a "same family" chip.
3. **Per chip:** register map and exchange-memory layout (`blecore_regs.h`, `em.c`),
   bring-up (`bringup.c`: clocks, power domains, interrupt wiring), PHY handling, and any
   core quirk found on that silicon.

Today these layers are not separated in the source: `ctrl.c` and `conn.c` mix link-layer
logic with C3 register access. The first second chip will force a split; see
[`porting.md`](porting.md). Until then we do not pre-build an abstraction.
