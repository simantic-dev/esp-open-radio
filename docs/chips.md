# Chips and how much work transfers

Status as of 2026-12-28. **The controller has run on the ESP32-C3 and the ESP32-S3 (rev v0.2, E169), and as a peripheral on the ESP32-C5 and C6 (E260). The S31 is measured at register level and has no controller yet.** The original ESP32, C2, H2, H4, C61 and H21 are **not planned**; their rows are kept as notes for anyone who takes one on. Every other row is a hypothesis, built from two public sources, neither of which looks at the Bluetooth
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
| ESP32-C5 | BLE 5 | `libble_app`, a different controller generation (`linker_esp_ble_controller`) | **different core, measured:** baseband at `0x600A2000`, MAC at `0x600A1000`, timer at `0x600A8400` (E212 to E215) | **peripheral on our controller (`gen2.c`, E260);** measured before it: advertising, receiving, scannable advertising and the radio side of a connection from our own register writes (E216 to E220); reference in [section 7](open-phy-register-map.md#7-esp32-c5) | the method, tools, HCI layer, host glue, spec checker; not the register code |
| ESP32-C6 | BLE 5 | `libble_app` | **different core, the C5's family:** register block mapped and compared with the C5 ([section 6](open-phy-register-map.md#6-esp32-c6)) | **peripheral on our controller (`gen2.c`, E260);** measured before it: advertising firmware in `experiments/c6adv` | as the C5 |
| ESP32-C2, H2, H4 | BLE 5 | `libble_app` (C2 has its own linker script) | **different generation, unmeasured** | none | as the C5, once measured |
| ESP32-S31 | BLE 5 + Classic | `libble_app` + `libbredr_app` + `libbtdm_common` (dual-mode architecture) | **the C5's family, some words moved: register blocks mapped, link-layer core at `0x20101000` (E234)** ([section 8](open-phy-register-map.md#8-esp32-s31)) | **measured, no controller:** a connection held 5 minutes by an experiment (E235) | the method, tools, HCI layer; the C5's driver if the core proves the same |
| ESP32-C61, H21 | BLE 5 | not checked (no separate library directory in IDF v6.1) | unknown | none | unknown |
| ESP32-P4, S2 | none | none | no Bluetooth radio | n/a | n/a |

The C5 and C6 share a second radio layer, `components/blecore/gen2.c`: advertising and one connection as a peripheral, measured on both boards
(E251, E253). Neither links `libbtbb`; both still use the vendor PHY library.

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
