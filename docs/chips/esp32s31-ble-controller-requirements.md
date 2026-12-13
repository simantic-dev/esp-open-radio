# ESP32-S31 BLE controller: requirements (what differs from the C5 table)

The ESP32-S31 sets `SOC_ESP_NIMBLE_CONTROLLER` like the C5, so
[esp32c5-ble-controller-requirements.md](esp32c5-ble-controller-requirements.md) is its requirement table, with the same
sources and tags, and [esp32c5-success-criteria.md](esp32c5-success-criteria.md) its acceptance bar (read "S31" for "C5").
This file lists only what differs. Tests: `tools/conformance_c5.py --chip esp32s31` (the same 88 rows; row ids keep the
`C5-` prefix), `tools/ll_brute.py --chip esp32s31`, `tools/fault_matrix.py --chip esp32s31`; coverage:
`tools/coverage.py --chip esp32s31`.

[esp-doc] here is ESP-IDF v6.1.1: `ble-qualification.rst`, `ble-feature-support-status.rst`,
`components/soc/esp32s31/include/soc/soc_caps.h`, `components/bt/controller/esp32s31/Kconfig.in` and the
`components/bt/porting_btdm/` Kconfig files it sources, the example `sdkconfig.defaults.esp32s31`. **[silicon]** is the
stock controller measured on an S31 board (S31-E5, S31-E13 in
[ble-core-6.0-controller-requirements.md](ble-core-6.0-controller-requirements.md), Parts 1 and 2); the C5 has no such data.

## Differences

| | ESP32-C5 | ESP32-S31 | source |
|---|---|---|---|
| controller port | BLE only, `controller/esp32c5/Kconfig.in` | **dual-mode architecture**: the S31 Kconfig sources `porting_btdm` (`BT_DUAL_MODE_ARCH`; mode BLE only, BR/EDR only or dual, `BTDM_CTRL_MODE_*`); `SOC_BT_CLASSIC_SUPPORTED`. These requirements cover the LE controller only | [esp-doc] Kconfig.in, soc_caps.h |
| qualified Core version | 6.0, QDID Q331318 | **not in the qualification table**. The stock controller reports LL and HCI version 0x0E, CompId 0x02E5, so VersNr 0x0E stays the expected value | [esp-doc] ble-qualification.rst; [silicon] S31-E5, S31-E13 |
| ISO (CIS/BIS), ISOAL | not supported | **experimental**: `SOC_BLE_ISO_SUPPORTED`, `SOC_BLE_AUDIO_SUPPORTED`; Kconfig `BT_LE_ISO_SUPPORT` default off. Stock claims bits 28-31 on air and reports ISO buffer length 0. Bits 28-31 and 45 are not judged; no ISO rows yet | [esp-doc] soc_caps.h, feature status, porting_btdm Kconfig; [silicon] S31-E5, S31-E13 |
| CTE (AoA/AoD) | `SOC_BLE_CTE_SUPPORTED`, Kconfig default off | the same caps and default; stock claims bits 17-23 on air, so the conditional row C5-LL-9 expects LL_CTE_RSP or LL_REJECT_EXT_IND from it | [esp-doc]; [silicon] S31-E5 |
| HCI over UART | `CONFIG_BT_LE_HCI_INTERFACE_USE_UART`, `BT_LE_HCI_UART_*` | the same `nimble/hci` example with **`CONFIG_BT_CTRL_HCI_INTERFACE_USE_UART`, `BT_CTRL_HCI_UART_*`**: TX 8 / RX 9, 115200 in the example (Kconfig defaults TX 19 / RX 10, 921600), flow control default off; optional UHCI (DMA) mode | [esp-doc] `sdkconfig.defaults.esp32s31`, porting_btdm/transport/Kconfig.in |
| declared sleep clock accuracy | `BT_LE_LL_SCA` 0..3000 ppm, default 60 | 0..**500** ppm, default 60 | [esp-doc] Kconfig.in |
| sleep clock source | `BT_LE_LP_CLK_SRC_*`, main XTAL default | `BT_CTRL_LP_CLK_SRC_*` under `BT_CTRL_SLEEP_ENABLE` (default off), main XTAL default | [esp-doc] porting_btdm/Kconfig.in |
| Tx power | -24..+20 dBm in 3 dB steps | **-15**..+20 dBm in 3 dB steps (default +9); LE Read Transmit Power returned -15 / +20 | [esp-doc] Kconfig.in; [silicon] S31-E13 |
| stock FeatureSet on air | not observed | 0x00001b90f7ff79ff: bits 0-8, 11-14, 16-26, 28-31, 36, 39, 40, 41 (host-set), 43, 44. It meets C5-FEAT-1, C5-FEAT-2 and C5-FEAT-3 as written for S31 | [silicon] S31-E5 |

No difference in the public documents [esp-doc]: PHYs (1M, 2M, Coded: `SOC_BLE_50_SUPPORTED`), DLE, extended and periodic
advertising, PAST and periodic ADI, the experimental default-off options (LE Power Control, Connection Subrating, PAwR),
no Channel Sounding, LL Extended Feature Set "developing 2026/12" ([silicon] S31-E13: LE Read All Local Supported Features
returns 0x01, as C5-HCI-9 expects), connections 1..70 (default 3), extended advertising instances 0..4 (default 1) with up
to 1650 octets.

## Requirement IDs

Rows that replace the C5 row of the same ID for `tools/coverage.py --chip esp32s31`; every other C5 row applies unchanged.

| ID | Spec | Requirement |
|---|---|---|
| R-ID-1 | 2.4.2.13 | LL_VERSION_IND VersNr 0x0E: the S31 is not in Espressif's qualification table; its stock controller sends 0x0E [silicon: S31-E5] |
| R-ID-2 | 2.4.2.10 | FeatureSet claims the C5 supported set (bits 0, 5, 8, 11, 14, 24, 25 on air; plus 6, 7, 12, 13, 36 over HCI), none of 42, 46-48, 63, no RFU bit; ISO and ISOAL bits 28-31, 45 are experimental and not judged [esp-doc; silicon: S31-E5 agrees] |

In the tests this is `CHIPS["esp32s31"]` of `tools/conformance_c5.py`: C5-ID-1 and C5-HCI-11 cite the silicon runs,
C5-FEAT-2 and C5-HCI-10 leave bits 28-31 and 45 unjudged.

## Stock S31 observations

On silicon the stock controller is already recorded (S31-E5, S31-E13 in `ble-core-6.0-controller-requirements.md`); the
Differences table above takes its identity values from there.

**On sim 0.11.1 (build `31abed53`, 2026-12-03): no row reaches the air.** One run of the stock `nimble/bleprph`
(ESP-IDF v6.1.1, target `esp32s31`, example defaults), seen from outside the simulator:

- The test scenario (DUT plus the scripted peer on a BLE medium) is refused before it runs: `machine 'dut': a
  Wireless.ScriptedBlePeer overlay part is only attached on the ESP32-S3 native path, not on this chip`.
- Two S31 machines on a BLE medium, no peer: refused, `machine 'dut' is on a medium, but the ESP32-S31 platform has no
  radio yet`.
- Alone, the image does not boot: `warning: ESP32-S31's model is incomplete`, the app ELF starts at its entry with
  `sp=0x00000000`, one `[bus] unhandled read` line, then nothing. Three seconds of virtual time were not reached in 15 s
  of wall time; the UART console stayed empty.

`conformance_c5.py --chip esp32s31` on that image, as printed at commit `eaad10e`: 54 not-reached, 2 skip (peer),
32 skip (no HCI) of 88 rows; 0 pass, 0 FAIL. The tools now report a refused scenario as `skip (model)` with the
simulator's error line; the image was not rerun after that change. Every row is a simulator gap (simulator issue 5361: no output from v6.1.1 images; #5377: S31 BLE modem), none a
controller verdict. ll_brute and
fault_matrix were not run on the S31: they use the same scenario and are refused the same way.
