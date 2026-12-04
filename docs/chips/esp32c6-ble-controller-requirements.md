# ESP32-C6 BLE controller: requirements (what differs from the C5 table)

The ESP32-C6 uses the same controller generation as the C5 (`SOC_ESP_NIMBLE_CONTROLLER`, "ESP controller V1"), so
[esp32c5-ble-controller-requirements.md](esp32c5-ble-controller-requirements.md) is its requirement table, with the same
sources and tags, and [esp32c5-success-criteria.md](esp32c5-success-criteria.md) its acceptance bar (read "C6" for "C5").
This file lists only what differs. Tests: `tools/conformance_c5.py --chip esp32c6` (the same 88 rows; row ids keep the
`C5-` prefix), `tools/ll_brute.py --chip esp32c6`, `tools/fault_matrix.py --chip esp32c6`; coverage:
`tools/coverage.py --chip esp32c6`. Stock control images: `tools/reference_images.sh OUT c6`.

[esp-doc] here is ESP-IDF v6.1.1: `ble-qualification.rst`, `ble-feature-support-status.rst`,
`components/soc/esp32c6/include/soc/soc_caps.h`, `components/bt/controller/esp32c6/Kconfig.in`, the example
`sdkconfig.defaults.esp32c6`.

## Differences

| | ESP32-C5 | ESP32-C6 | source |
|---|---|---|---|
| qualified Core version | 6.0, QDID Q331318 | 6.0, **QDID Q335877** (a different listing, same version: VersNr 0x0E stays) | [esp-doc] ble-qualification.rst |
| CTE (AoA/AoD) | `SOC_BLE_CTE_SUPPORTED`, Kconfig default off | **not supported**: `SOC_BLE_CTE_SUPPORTED` is absent, the status table reads "unsupported". FeatureSet bits 17-23 must be clear and LL_CTE_REQ gets LL_UNKNOWN_RSP | [esp-doc] soc_caps.h, feature status; [spec] 4.6, 2.4.2.8 |
| Tx power | -24..+20 dBm in 3 dB steps | **-15**..+20 dBm in 3 dB steps (default +9 on both) | [esp-doc] Kconfig.in `BT_LE_DFT_TX_POWER_LEVEL_*` |
| HCI over UART | `nimble/hci`, `CONFIG_BT_LE_HCI_INTERFACE_USE_UART`, TX 8 / RX 9, 115200 | the same example, keys, pins and baud; C6 adds an optional UHCI (UART with DMA) mode, experimental, default off | [esp-doc] `sdkconfig.defaults.esp32c6`, Kconfig.in `BT_LE_UART_HCI_MODE_CHOICE` |

No difference in the public documents [esp-doc]: PHYs (1M, 2M, Coded: `SOC_BLE_50_SUPPORTED`), DLE, extended and periodic
advertising, PAST and periodic ADI, the experimental default-off options (LE Power Control, Connection Subrating, PAwR),
no ISO and no Channel Sounding, LL Extended Feature Set "developing 2026/12", connections 1..70 (default 3), extended
advertising instances 0..4 (default 1) with up to 1650 octets, declared SCA 0..3000 ppm (default 60), main-XTAL sleep clock.

## Requirement IDs

Rows that replace the C5 row of the same ID for `tools/coverage.py --chip esp32c6`; every other C5 row applies unchanged.

| ID | Spec | Requirement |
|---|---|---|
| R-ID-1 | 2.4.2.13 | LL_VERSION_IND VersNr 0x0E: C6 is qualified to Core 6.0, QDID Q335877 [esp-doc] |
| R-ID-2 | 2.4.2.10 | FeatureSet claims the C5 supported set (bits 0, 5, 8, 11, 14, 24, 25 on air; plus 6, 7, 12, 13, 36 over HCI), none of 17-23 (CTE), 28-31, 42, 45-48, 63, no RFU bit [esp-doc] |
| R-CTE-1 | 5.1.12 | Constant Tone Extension Request procedure: LL_CTE_REQ answered with LL_UNKNOWN_RSP, CTE is unsupported on C6 (feature 18 clear) [spec + esp-doc] |

In the tests this is `CHIPS["esp32c6"]` of `tools/conformance_c5.py`: C5-ID-1 and C5-HCI-11 cite Q335877, C5-FEAT-2 and
C5-HCI-10 also forbid bits 17-23. C5-LL-9 (LL_CTE_REQ) is unchanged: it is conditional on bit 18, which C6 may not set.

## Stock C6 observations

Control: the eight stock images of `docs/reference/stock-idf/esp32c6/` (ESP-IDF v6.1.1, `IDF_VERSION`), built by
`tools/reference_images.sh OUT c6`. Their ELFs, bootloaders and partition tables stay out of the repo (Espressif blob).

**With sim 0.11.1 build `31abed53` (2026-12-03) the tools could not judge any row.** That is a property of this
simulator binary and of how the tools start the image (the app ELF alone), not of the C6 model: the C6 has a BLE radio
in the simulator (two C6 machines on a BLE medium are accepted), the scripted BLE central for the C6 is in an open
simulator pull request (simulator issue 5997), and there the C6 is started from a composed flash image. Seen from
outside this binary:

- The test scenario (DUT plus the scripted peer on a BLE medium) is refused before it runs: `Error: machine 'dut': a
  Wireless.ScriptedBlePeer overlay part is only attached on the ESP32-S3 native path, not on this chip`.
- Started from the app ELF alone (no peer; also the HCI image with the UART host), the image begins at its entry with
  `sp=0x00000000` and the simulator prints `[bus] unhandled write` lines without end (about 10 MB per second). Three
  seconds of virtual time were not reached in 240 s of wall time; the UART console stayed empty.

Open simulator issues on the C6 BLE path: simulator issue 761 (link layer), #5981 (radio), #168 (bring-up). Until a
simulator build runs the scenario, the identity rows (C5-ID-*, C5-FEAT-*, C5-HCI-10/11) state what Espressif documents
for the C6, not what the stock controller was seen to send. The first run that reaches the air must fill this section; a
disagreement between the stock controller and an [esp-doc] row is resolved from the spec and recorded here, not by
editing the row to match.

Control results, sim 0.11.1 build `31abed53`, 2026-12-03, as the tools printed them at commit `eaad10e`:

| suite | image | rows | pass | FAIL | not-reached | skip |
|---|---|---|---|---|---|---|
| conformance_c5 --chip esp32c6 | bleprph, phy_prph, multi_adv, periodic_adv, blecent, hci_uart (each) | 88 | 0 | 0 | 54 | 34 (2 peer, 32 no HCI) |
| ll_brute --quick --chip esp32c6 (periph) | bleprph | 444 | 0 | 19 | 277 | 148 peer |
| ll_brute --quick --chip esp32c6 --role central | blecent | 259 | 0 | 0 | 111 | 148 peer |
| fault_matrix --quick --chip esp32c6 | bleprph | 334 | 0 | 0 | 125 | 179 peer, 30 calibration |

None of these FAIL or not-reached rows is a controller verdict: each comes from a refused scenario (the 19 FAIL are
LL/connect/* cases that read the refusal as silence). The tools now report such a run as `skip (model)` with the
simulator's error line (`model_gap` in `tools/conformance.py`; checked with a stand-in simulator by `tests/host/run.sh`).
The stock images were not rerun after that change; the next control run replaces this table.

No row was judged, so no row is classified "not supported by stock" and none of the differences above is confirmed on
air.
