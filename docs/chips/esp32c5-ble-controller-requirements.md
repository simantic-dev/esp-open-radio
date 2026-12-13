# ESP32-C5 BLE controller: requirements

Requirements for an open BLE link-layer controller on the ESP32-C5, written before any C5 firmware exists. The future
firmware author sees this file, [esp32c5-success-criteria.md](esp32c5-success-criteria.md) and the tests, nothing else.

Sources, in order of authority, and the tag each row carries:

- **[spec]** Bluetooth Core 6.0: Vol 6 Part B (Link Layer), Vol 6 Part A (RF), Vol 4 Part E (HCI). Section numbers are
  Vol 6 Part B unless named.
- **[esp-doc]** Espressif public material for C5: ESP-IDF v6.1.1 `docs/en/api-guides/ble/ble-feature-support-status.rst`
  (rendered for C5), `ble-qualification.rst` (C5: Core 6.0, QDID Q331318), `components/soc/esp32c5/include/soc/soc_caps.h`,
  `components/bt/controller/esp32c5/Kconfig.in` (defaults and ranges).
- **[stock]** the stock ESP-IDF v6.1.1 C5 controller binary (`libble_app.a`, in the unmodified examples of
  docs/reference/stock-idf/, C5 rows), observed as a black box on the simulator or by its symbol table. Labelled with the run.
- **[silicon]** measured on silicon. **There is no C5 silicon measurement yet.** docs/measured-behaviour.md is C3 data;
  where a C5 row reuses a C3 figure it is tagged **[assumption: C3-measured]** and is not a pass criterion until a C5
  measurement replaces it.

## How the C5 controller differs from the C3 one

| | ESP32-C3 (this repo's first target) | ESP32-C5 | source |
|---|---|---|---|
| controller family | Espressif "BTDM"/RW-BLE-derived (`lib_esp32c3_family`, `btdm_*`, `r_ld_*`/`r_lld_*` ROM) | Espressif "ESP controller V1", NimBLE-LL-derived (`lib_esp32c5/libble_app.a`, `r_ble_ll_*`, `r_ble_lll_*`, `ble_ll_task`), same family as C6/H2 | [esp-doc] soc_caps.h `SOC_ESP_NIMBLE_CONTROLLER`; [stock] symbol table of bleprph.elf; lib README "derived from mynewt-nimble" |
| qualified Core version | 5.4 (QDID 239440) | **6.0** (QDID Q331318) | [esp-doc] ble-qualification.rst |
| ESP-IDF support | v5.x release | v6.1.1 here (v5.4.x builds C5 only as a preview target) | [esp-doc] example READMEs list ESP32-C5 from v5.5/6.x |
| HCI over UART | `examples/bluetooth/hci/controller_hci_uart_esp32c3_and_esp32s3`, `CONFIG_BT_CTRL_HCI_*` | `examples/bluetooth/nimble/hci`, `CONFIG_BT_LE_HCI_INTERFACE_USE_UART`, TX 8 / RX 9, 115200 | [esp-doc] example sdkconfig.defaults |
| options beyond C3 | none | CTE (AoA/AoD), Connection Subrating, PAwR, LE Power Control: present in silicon caps, default **off** in Kconfig, listed experimental | [esp-doc] soc_caps.h, Kconfig.in, feature status |
| PAST, Periodic ADI | not supported | supported | [esp-doc] feature status (`SOC_ESP_NIMBLE_CONTROLLER`, `SOC_BLE_PERIODIC_ADV_ENH_SUPPORTED`) |
| Channel Classification, randomized adv channel index | no | experimental | [esp-doc] feature status |
| ISO (CIS/BIS), Channel Sounding | no | no (`SOC_BLE_ISO_SUPPORTED` absent; CS unsupported) | [esp-doc] |
| LL Extended Feature Set, Monitoring Advertisers | no | "developing 2026/12" (not in v6.1.1) | [esp-doc] feature status |
| ext adv sets | | Kconfig `BT_LE_MAX_EXT_ADV_INSTANCES` 0..4 (default 1; NimBLE examples set their own), data up to 1650 octets | [esp-doc] Kconfig.in |
| connections | | `BT_LE_MAX_CONNECTIONS` 1..70, default 3 | [esp-doc] Kconfig.in |
| sleep clock | | default main XTAL (`BT_LE_LP_CLK_SRC_MAIN_XTAL`), declared SCA `BT_LE_LL_SCA` default 60 ppm (0..3000) | [esp-doc] Kconfig.in |
| Tx power | | -24..+20 dBm in 3 dB steps (`BT_LE_DFT_TX_POWER_LEVEL_*`) | [esp-doc] Kconfig.in |
| stock LL_VERSION_IND / FeatureSet on air | measured on C3 silicon (docs/measured-behaviour.md) | **not observed yet**: no C5 run reaches the air (below) | [stock] |

## Requirement IDs

One row per spec section, read by `tools/coverage.py --chip c5`. IDs shared with the C3 table
([ble-core-6.0-controller-requirements.md](ble-core-6.0-controller-requirements.md)) mean the same requirement; rows
from R-PHY onwards are new for C5. The tag at the end of each requirement is its source.

| ID | Spec | Requirement |
|---|---|---|
| R-RF-1 | Vol 6 Part A 2 | LE 1M PHY supported [spec] |
| R-RF-2 | Vol 6 Part A 3.1 | GFSK BT=0.5, modulation index 0.45..0.55 [spec] |
| R-RF-3 | Vol 6 Part A 3.3 | centre frequency within +/-150 kHz [spec] |
| R-PKT-1 | 2.1.2 | access address rules: advertising AA 0x8E89BED6, data AA constraints [spec] |
| R-PKT-2 | 3.1.1 | CRC-24 polynomial and CRCInit [spec] |
| R-PKT-3 | 3.2 | data whitening [spec] |
| R-PKT-4 | 2.3.1 | advertising PDU formats [spec] |
| R-PKT-5 | 2.4.2 | LL control PDU formats (opcodes 0x00-0x3F) [spec] |
| R-PKT-6 | 2.4.2.8 | LL_UNKNOWN_RSP to an unsupported opcode [spec] |
| R-PKT-7 | 4.4.3.7 | a scanner receives the advertising event types of Table 4.4 [spec] |
| R-TIM-1 | 4.1.1 | T_IFS 150 us [spec] |
| R-TIM-2 | 4.1.2 | T_MAFS 300 us minimum between auxiliary frames [spec] |
| R-TIM-3 | 4.1.5 | T_MCES 150 us minimum between connection events [spec] |
| R-CLK-1 | 4.2.1 | active clock +/-50 ppm, 2 us jitter [spec] |
| R-CLK-2 | 4.2.2 | sleep clock +/-500 ppm, 16 us jitter [spec] |
| R-CLK-3 | 4.2.4 | window widening [spec] |
| R-CON-1 | 4.5.2 | supervision timeout [spec] |
| R-CON-2 | 4.5.3 | connection setup: transmit window (central) [spec] |
| R-CON-3 | 4.5.4 | connection setup: transmit window placement (WinOffset, WinSize) [spec] |
| R-CON-4 | 4.5.5 | connection setup: peripheral role, first connection event [spec] |
| R-CON-5 | 4.5.9 | acknowledgement and flow control (SN/NESN) [spec] |
| R-CSA-1 | 4.5.8.2 | Channel Selection Algorithm #1 [spec] |
| R-CSA-2 | 4.5.8.3 | Channel Selection Algorithm #2 [spec] |
| R-CSA-3 | 4.6.14 | ChSel set in ADV_IND / ADV_DIRECT_IND / CONNECT_IND when CSA#2 is supported [spec] |
| R-PROC-1 | 5.1.1 | Connection Update procedure [spec] |
| R-PROC-2 | 5.1.2 | Channel Map Update procedure [spec] |
| R-PROC-3 | 5.1.4 | Feature Exchange procedure [spec] |
| R-PROC-4 | 5.1.5 | Version Exchange procedure [spec] |
| R-PROC-5 | 5.1.6 | ACL Termination procedure [spec] |
| R-ENC-1 | 5.1.3 | Encryption procedures (LE Encryption feature) [spec] |
| R-ENC-2 | Vol 6 Part E 1 | LE link-layer security (AES-CCM, MIC) [spec] |
| R-HCI-1 | Vol 4 Part E 4.5 | unsupported command: status 0x01 Unknown HCI Command [spec] |
| R-HCI-2 | Vol 4 Part E 7.3.2 | Reset [spec] |
| R-HCI-3 | Vol 4 Part E 7.3.1 | Set Event Mask [spec] |
| R-HCI-4 | Vol 4 Part E 7.4.1 | Read Local Version Information [spec] |
| R-HCI-5 | Vol 4 Part E 7.4.3 | Read Local Supported Features [spec] |
| R-HCI-6 | Vol 4 Part E 7.4.6 | Read BD_ADDR [spec] |
| R-HCI-7 | Vol 4 Part E 7.8.3 | LE Read Local Supported Features Page 0 [spec] |
| R-HCI-8 | Vol 4 Part E 7.8.27 | LE Read Supported States [spec] |
| R-HCI-9 | Vol 4 Part E 7.8.14 | LE Read Filter Accept List Size [spec] |
| R-HCI-10 | Vol 4 Part E 7.8.15 | LE Clear Filter Accept List [spec] |
| R-HCI-11 | Vol 4 Part E 7.8.16 | LE Add Device To Filter Accept List [spec] |
| R-HCI-12 | Vol 4 Part E 7.8.17 | LE Remove Device From Filter Accept List [spec] |
| R-HCI-13 | Vol 4 Part E 7.8.30 | LE Test End [spec] |
| R-HCI-14 | Vol 4 Part E 7.7.14 | Command Complete event [spec] |
| R-HCI-15 | Vol 4 Part E 7.7.15 | Command Status event [spec] |
| R-HCI-16 | Vol 4 Part E 7.1.6 | Disconnect (C.3) [spec] |
| R-HCI-17 | Vol 4 Part E 7.7.5 | Disconnection Complete event (C.3) [spec] |
| R-HCI-18 | Vol 4 Part E 7.7.65.1 | LE Connection Complete event (C.3) [spec] |
| R-HCI-19 | Vol 4 Part E 7.7.65.3 | LE Connection Update Complete event (C.3) [spec] |
| R-HCI-20 | Vol 4 Part E 7.8.20 | LE Read Channel Map (C.3) [spec] |
| R-HCI-21 | Vol 4 Part E 7.8.21 | LE Read Remote Features Page 0 (C.3) [spec] |
| R-HCI-22 | Vol 4 Part E 7.7.65.4 | LE Read Remote Features Page 0 Complete event (C.3) [spec] |
| R-HCI-23 | Vol 4 Part E 7.7.19 | Number Of Completed Packets event (C.3) [spec] |
| R-HCI-24 | Vol 4 Part E 7.1.23 | Read Remote Version Information (C.3) [spec] |
| R-HCI-25 | Vol 4 Part E 7.7.12 | Read Remote Version Information Complete event (C.3) [spec] |
| R-HCI-26 | Vol 4 Part E 7.5.4 | Read RSSI (C.3) [spec] |
| R-HCI-27 | Vol 4 Part E 7.3.35 | Read Transmit Power Level (C.3) [spec] |
| R-HCI-28 | Vol 4 Part E 7.8.22 | LE Encrypt (C.4) [spec] |
| R-HCI-29 | Vol 4 Part E 7.8.23 | LE Rand (C.4) [spec] |
| R-HCI-30 | Vol 4 Part E 7.7.39 | Encryption Key Refresh Complete event (C.4) [spec] |
| R-ID-1 | 2.4.2.13 | LL_VERSION_IND VersNr 0x0E: C5 is qualified to Core 6.0 [esp-doc] |
| R-ID-2 | 2.4.2.10 | FeatureSet claims the C5 supported set (bits 0, 5, 8, 11, 14, 24, 25 on air; plus 6, 7, 12, 13, 36 over HCI), none of 28-31, 42, 45-48, 63, no RFU bit [esp-doc] |
| R-PHY-1 | 5.1.10 | PHY Update procedure, 2M and Coded (features 8, 11) [spec + esp-doc] |
| R-PHY-2 | 4.5.10 | Data Length Update with Coded-PHY times up to 17040 us [spec] |
| R-PHY-3 | Vol 6 Part A 2 | LE 2M and LE Coded (S=2, S=8) PHYs on air [esp-doc] |
| R-DLE-1 | 5.1.9 | Data Length Update procedure, 251 octets [spec + esp-doc] |
| R-PING-1 | 5.1.8 | LE Ping procedure [spec] |
| R-EXT-1 | 2.3.4 | extended advertising PDUs: common extended header, AuxPtr, ADI, SyncInfo [spec + esp-doc] |
| R-EXT-2 | 4.4.2.4 | auxiliary packet at the AuxPtr channel, offset and PHY [spec] |
| R-PER-1 | 4.4.2.12 | periodic advertising train at the SyncInfo interval [spec + esp-doc] |
| R-PAST-1 | 5.1.13 | Periodic Advertising Sync Transfer procedure (features 24, 25) [esp-doc] |
| R-SCA-1 | 5.1.15 | Sleep Clock Accuracy Update procedure: answered, or LL_UNKNOWN_RSP if feature 26 not claimed [spec] |
| R-PWR-1 | 5.1.17 | Power Control procedure: answered if feature 33 claimed, else LL_UNKNOWN_RSP (default off on C5) [spec + esp-doc] |
| R-CTE-1 | 5.1.12 | Constant Tone Extension Request procedure: as R-PWR-1 for feature 18 (default off on C5) [spec + esp-doc] |
| R-CHC-1 | 5.1.22 | Channel Classification Reporting: as R-PWR-1 for feature 39 (experimental on C5) [spec + esp-doc] |
| R-SUB-1 | 5.1.19 | Connection Subrate procedure: as R-PWR-1 for feature 37 (default off on C5) [spec + esp-doc] |
| R-HCI-31 | Vol 4 Part E 7.4.2 | Read Local Supported Commands [spec] |
| R-HCI-32 | Vol 4 Part E 7.8.46 | LE Read Maximum Data Length (C.8) [spec] |
| R-HCI-33 | Vol 4 Part E 7.8.48 | LE Set Default PHY (C.11) [spec] |
| R-HCI-34 | Vol 4 Part E 7.8.58 | LE Read Number of Supported Advertising Sets (C.17) [spec] |
| R-HCI-35 | Vol 4 Part E 7.8.57 | LE Read Maximum Advertising Data Length (C.17) [spec] |
| R-HCI-36 | Vol 4 Part E 7.8.69 | LE Read Periodic Advertiser List Size (C.21) [spec] |
| R-HCI-37 | Vol 4 Part E 7.8.74 | LE Read Transmit Power (C.17) [spec] |
| R-HCI-38 | Vol 4 Part E 7.8.2 | LE Read Buffer Size (v1; v2 only with ISO, C.47) [spec] |
| R-HCI-39 | Vol 4 Part E 7.8.143 | LE Read All Local Supported Features: unknown command while bit 63 is clear (C.70) [spec + esp-doc] |
| R-SLP-1 | 4.2.2 | sleep clock within the SCA the controller declares (default 60 ppm, main-XTAL source) [esp-doc; assumption: C3-measured timing does not carry over] |

## Optional features on C5 and what the tests expect

Bits are Vol 6 Part B 4.6 Table 4.9. "Claim" is what Espressif documents for the C5 controller in ESP-IDF v6.1.1
[esp-doc]; "test" is what `tools/conformance_c5.py` requires. A row whose feature is optional is judged **conditionally**:
if the DUT's LL_FEATURE_RSP sets the bit, the procedure must work; if not, the DUT must answer LL_UNKNOWN_RSP
(2.4.2.8). So the same suite judges any C5 build and never assumes a Kconfig choice.

| Feature (bit) | C5 claim [esp-doc] | test row | test expects |
|---|---|---|---|
| LE Encryption (0), DLE (5), 2M (8), Coded (11), CSA#2 (14), PAST sender/recipient (24, 25) | supported | C5-FEAT-1 | bit set on air |
| LL Privacy (6), Ext Scan Filter (7), Ext Adv (12), Periodic Adv (13), Periodic ADI (36) | supported | C5-HCI-10 | bit set in LE Read Local Supported Features (not valid on air: Table 4.9 "O") |
| LE Ping (4) | not listed (4.1 feature; on air "O") | C5-LL-2 | LL_PING_RSP; LL_UNKNOWN_RSP only if bit clear |
| Sleep Clock Accuracy Updates (26) | not listed | C5-LL-7 | conditional |
| Connection CTE Response (18) | supported in silicon caps, Kconfig default off, "supported" in the status table only with `SOC_BLE_CTE_SUPPORTED` | C5-LL-9 | conditional |
| LE Power Control (33, 34) | experimental, Kconfig default off | C5-LL-8 | conditional |
| Connection Subrating (37) | experimental, Kconfig default off | C5-LL-12 | conditional |
| Channel Classification (39) | experimental | C5-LL-10 | conditional |
| PAwR (43, 44), Advertising Coding Selection (40) | experimental, default off | none yet | no rows: need raw advertising-channel PDUs from the peer (simulator issue 5497) |
| ISO (28-31), Decision-Based Filtering (42), ISOAL (45), Channel Sounding (46-48), LL Extended Feature Set (63) | unsupported / developing 2026-12 | C5-FEAT-2, C5-HCI-9 | bit clear; LE Read All Local Supported Features -> 0x01 |

## Stock C5 observations

Control: the eight stock images of `docs/reference/stock-idf/esp32c5/` (ESP-IDF v6.1.1, `IDF_VERSION`), built by
`tools/reference_images.sh OUT c5`. Their ELFs, bootloaders and partition tables stay out of the repo (Espressif blob).

**On simulator main (`ece5430c`, 2026-12-01): no row reaches the air.** A C5 machine on a BLE medium is refused ("the
ESP32-C5 platform has no radio yet"), and without a medium the app ELF starts at its entry with `sp = 0` (no C5 ROM in
the simulator) and runs away. Filed as simulator issue 5595 with the evidence; the BLE MAC itself is
simulator issue 169. Until both land every C5 conformance, ll_brute and fault_matrix row is `not-reached` on the
control, and the identity rows (C5-ID-*, C5-FEAT-*, C5-HCI-10/11) state what Espressif documents, not what the stock
controller was seen to send. The first run that reaches the air must fill this section; a disagreement between the
stock controller and an [esp-doc] row is resolved from the spec and recorded here, not by editing the row to match.

Control results, simulator main `ece5430c`, 2026-12-01 (logs: `esp32-open-ble-captures/2026-12-01/c5-tests/`):

| suite | image | rows | pass | FAIL | not-reached | skip | every non-pass row is |
|---|---|---|---|---|---|---|---|
| conformance_c5 | bleprph, phy_prph, multi_adv, periodic_adv, blecent, hci_uart (each) | 88 | 0 | 0 | 54 | 34 (2 peer, 32 no HCI) | simulator gap #5595 (no radio, no boot); the 2 `skip (peer)` are also peer gap #5382 |
| ll_brute --quick (periph) | bleprph | 444 | 0 | 19 | 277 | 148 peer | simulator gap #5595; the 19 FAIL ("DUT neither answered nor advertised again", LL/connect/*) are the judge reading a refused scenario as silence, not a DUT verdict; skips: peer gaps #5382 / #5497 |
| ll_brute --quick (central) | blecent | 259 | 0 | 0 | 111 | 148 peer | as above |
| fault_matrix --quick | bleprph | 334 | 0 | 0 | 125 | 179 peer, 30 calibration | as above |

The table predates the `skip (model)` verdict: the tools now report a run the simulator refuses that way, with the
simulator's error line, so the FAIL and not-reached counts above read `skip (model)` on a rerun (not rerun yet).

No row is classified "not supported by stock": that needs the stock controller on air first.

Static facts from the stock binary [stock, symbol table and disassembly only]:

- Controller: `libble_app.a` (v6.1.1 `components/bt/controller/lib_esp32c5`), NimBLE-LL-derived (`r_ble_ll_*`,
  `r_ble_lll_*`, task `ble_ll_task`). No BLE code in the C5 ROM (no `esp32c5.rom.ble*.ld`).
- bleprph.elf binds 938 ROM symbols (cache, libc, flash, PHY, coexist, pm): the image cannot run without the C5 ROM.
- MMIO touched by the controller library (`lui` targets): 0x600A1xxx/0x600A2xxx (257 sites, the BLE MAC window),
  0x600A9xxx (modem syscon 0x600A9C00), 0x600AAxxx, 0x600ADxxx, 0x60010xxx (interrupt matrix).

## Not specified here

- RF rows (R-RF-*) and data whitening need a radio-level oracle (the simulator has none; silicon with an SDR).
- Espressif vendor HCI commands (OGF 0x3F, `esp_bt_vs.h`): not part of the Core spec; no row until a stock host is seen
  to depend on one.
- Timing figures (advDelay spread, wake-up margins, T_IFS jitter) measured on C3 silicon are **not** C5 requirements.
  Where a later row needs one it is tagged [assumption: C3-measured] until a C5 bench measurement replaces it.
