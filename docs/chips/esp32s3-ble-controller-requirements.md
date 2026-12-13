# ESP32-S3 BLE controller: requirements

Requirement IDs for an open BLE link layer on the ESP32-S3, written before any S3 firmware exists. The future firmware
is judged against this table, the tests that cite it (`tools/coverage.py --chip esp32s3`, docs/test-coverage-s3.md)
and the acceptance bar in [esp32s3-success-criteria.md](esp32s3-success-criteria.md).

Sources, and nothing else (each row is tagged):

- **[spec]** Bluetooth Core 6.0 (local copy `datasheets/bluetooth/ble-spec`, Vol 6 Part B unless the row names another part).
- **[Espressif-doc]** public Espressif material: the ESP32-S3 datasheet (Bluetooth LE section: Bluetooth 5, 125 kbit/s,
  500 kbit/s, 1 Mbit/s, 2 Mbit/s, advertising extensions, multiple advertising sets, channel selection algorithm #2,
  Wi-Fi/Bluetooth coexistence on one antenna) and ESP-IDF v5.4.4 Kconfig help and `soc_caps.h` for esp32s3
  (`components/bt/controller/esp32c3/Kconfig.in`, which esp32s3 shares; `components/bt/host/nimble/Kconfig.in`;
  `SOC_BLE_50_SUPPORTED`, `SOC_BLE_DEVICE_PRIVACY_SUPPORTED`, `SOC_PHY_COMBO_MODULE`). S3 and C3 link the same
  controller library family (`components/bt/controller/lib_esp32c3_family`).
- **[silicon]** measurements of a stock ESP32-S3 in docs/measured-behaviour.md (E109, E110, E112, E113, E120) and the
  S31 requirements doc (S31-E5): its own FeatureSet `ff f9 01 00 00 00 00 00` sent on air, LL version 0x09.
- **[stock]** what the stock ESP-IDF v5.4.4 images (docs/reference/stock-idf/esp32s3/) do on the simulator. Used only to say
  which rows the control reaches, never to set an expected value.

No open-controller source and no simulator radio model source was read to write this.

## What the S3 claims (FeatureSet page 0, Vol 6 Part B 4.6 Table 4.9) [silicon]

Bits set: 0 LE Encryption, 1 Connection Parameters Request, 2 Extended Reject Indication, 3 Peripheral-initiated
Features Exchange, 4 LE Ping, 5 Data Length Extension, 6 LL Privacy, 7 Extended Scanning Filter Policies, 8 LE 2M PHY,
11 LE Coded PHY, 12 Extended Advertising, 13 Periodic Advertising, 14 CSA#2, 15 LE Power Class 1, 16 Minimum Number of
Used Channels. Everything else clear: no Stable Modulation Index, no CTE, no PAST, no SCA update, no ISO, no power
control, no subrating, nothing from 5.1 onward. LL version 0x09 (Core 5.0). A controller that claims a bit must
implement the procedure behind it (4.6); one that does not claim it must answer that procedure's PDUs with
LL_UNKNOWN_RSP (2.4.2.8).

## Limits [Espressif-doc]

| item | value | source |
|---|---|---|
| controller activities (connections + scan + sync + advertising sets + periodic) | 1..10, default 6 | `BT_CTRL_BLE_MAX_ACT` |
| NimBLE concurrent connections | 1..9, default 3 | `BT_NIMBLE_MAX_CONNECTIONS` (range 1 9 on this target) |
| extended advertising instances (host) | 0..4 | `BT_NIMBLE_MAX_EXT_ADV_INSTANCES` |
| periodic syncs (host) | 0..8 | `BT_NIMBLE_MAX_PERIODIC_SYNCS` |
| TX power | -24..+20 dBm, 3 dB steps (+20 is the Power Class 1 bit) | `BT_CTRL_DFT_TX_POWER_LEVEL_*` |
| low-power (sleep) clock | main XTAL, external 32.768 kHz, or internal 136 kHz RC ("a lot larger than 500 ppm", not for connections) | `BT_CTRL_LOW_POWER_CLOCK` |
| modem sleep | off by default; not available with UART HCI | `BT_CTRL_MODEM_SLEEP` |
| Wi-Fi coexistence | one 2.4 GHz radio and antenna shared in time; optional Tx/Rx time limit on Coded connections | datasheet, `BT_CTRL_COEX_PHY_CODED_TX_RX_TLIM` |
| HCI transport | VHCI (in-chip) or UART H4 | `BT_CTRL_HCI_MODE_*` |

## Requirement IDs

Same row format as docs/chips/ble-core-6.0-controller-requirements.md so `tools/coverage.py` reads both: one row per
spec section, a test covers a row when it cites that section or a subsection (or the row's ID). The R-RF..R-HCI rows
are the C3 table unchanged (same IDs: the Core requirements do not depend on the chip). Rows from R-PHY on are added
for the S3. Must / should is set in esp32s3-success-criteria.md.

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
| R-PHY-1 | 4.6.9 | LE 2M PHY supported, FeatureSet bit 8 [silicon, Espressif-doc] |
| R-PHY-2 | Vol 6 Part A 2 | LE Coded PHY S=2 and S=8 (500 / 125 kbit/s), FeatureSet bit 11 [silicon, Espressif-doc] |
| R-PHY-3 | 5.1.10 | PHY Update procedure: LL_PHY_REQ answered (LL_PHY_RSP as peripheral, LL_PHY_UPDATE_IND as central), new PHY from the instant [spec] |
| R-PHY-4 | 4.6.10 | Stable Modulation Index (bits 9, 10) not claimed [silicon] |
| R-FEAT-1 | 5.1.4 | own FeatureSet octets 1-7 = f9 01 00 00 00 00 00, octet 0 = ff (FeatureSet_USED in a RSP) [silicon] |
| R-FEAT-2 | 5.1.5 | LL_VERSION_IND VersNr 0x09, CompId 0x02E5 [silicon (VersNr), spec Assigned Numbers (CompId)] |
| R-PROC-6 | 5.1.7 | Connection Parameters Request procedure, FeatureSet bit 1 [spec, silicon E113] |
| R-PROC-7 | 5.1.8 | LE Ping procedure, FeatureSet bit 4 [spec, silicon E109] |
| R-PROC-8 | 5.1.9 | Data Length Update up to 251 octets / 2120 us, FeatureSet bit 5 [spec, silicon E110] |
| R-PROC-9 | 5.1.11 | Minimum Number Of Used Channels procedure, FeatureSet bit 16 [spec, silicon] |
| R-PROC-10 | 5.2 | procedure response timeout 40 s ends the link with 0x22 [spec] |
| R-PROC-11 | 2.4.2.8 | PDUs of procedures the S3 does not claim (CTE, PAST, SCA update, CIS, power control, subrating, channel classification) answered with LL_UNKNOWN_RSP [spec 2.4.2.8, silicon FeatureSet] |
| R-PRIV-1 | 4.6.7 | LL Privacy: resolvable private addresses resolved in the controller, TxAdd/RxAdd set [spec, silicon E112, Espressif-doc] |
| R-ADV-1 | 4.4.2 | legacy connectable undirected advertising (ADV_IND, SCAN_REQ/SCAN_RSP, CONNECT_IND) [spec] |
| R-ADV-2 | 4.4.2.2.1 | advertising interval >= 20 ms plus advDelay 0..10 ms pseudo-random [spec] |
| R-EXT-1 | 2.3.4 | extended advertising: ADV_EXT_IND on the primary channels, AuxPtr to AUX_ADV_IND on a secondary channel, FeatureSet bit 12 [spec, Espressif-doc, silicon E120] |
| R-EXT-2 | 4.4.2.10 | advertising sets: up to 4 sets interleaved, each with its own SID and interval [spec, Espressif-doc] |
| R-EXT-3 | 4.4.2.12 | periodic advertising: AUX_SYNC_IND every periodic interval, SyncInfo in AUX_ADV_IND, FeatureSet bit 13 [spec, Espressif-doc] |
| R-EXT-4 | 4.4.5 | synchronization state: follow a periodic train (up to 8 syncs) [spec, Espressif-doc] |
| R-EXT-5 | 4.4.2.2.2 | extended advertising on LE Coded as primary PHY and 2M / Coded as secondary PHY [spec, Espressif-doc] |
| R-SCAN-1 | 4.4.3.2 | active scanning: SCAN_REQ / AUX_SCAN_REQ at T_IFS, backoff [spec] |
| R-SCAN-2 | 4.4.3.4 | extended scanner follows AuxPtr chains on 1M and Coded [spec, silicon E120] |
| R-INIT-1 | 4.4.4 | initiating on the primary (CONNECT_IND) and secondary (AUX_CONNECT_REQ / AUX_CONNECT_RSP) channels [spec] |
| R-ACT-1 | 1.1.1 | permitted state combinations, up to 10 concurrent controller activities (connections <= 9 with NimBLE) [spec, Espressif-doc] |
| R-LPC-1 | 4.2.2 | sleep clock within +/-500 ppm when connections use it: main XTAL or 32.768 kHz crystal; the 136 kHz RC is not allowed for connections [spec, Espressif-doc] |
| R-LPC-2 | 2.3.3.1 | CONNECT_IND SCA field (as central) no better than the sleep clock really in use [spec] |
| R-TXP-1 | Vol 6 Part A 3 | Power Class 1 (FeatureSet bit 15): up to +20 dBm, -24..+20 dBm settable [silicon, Espressif-doc] |
| R-COEX-1 | 4.5.1 | Wi-Fi coexistence: when Wi-Fi holds the shared radio, connection events may be skipped but the link must not drop within connSupervisionTimeout [Espressif-doc, spec 4.5.2] |
| R-HCIT-1 | Vol 4 Part A 2 | UART (H4) HCI transport: packet indicators 0x01/0x02/0x04, 115200 8N1 in the test bed [spec, Espressif-doc] |

## Not testable in the simulator suites (kept as rows so the gap stays visible)

- R-RF-*, R-TXP-1: RF quantities (modulation, frequency, power) need a signal analyser; the simulator carries frames, not RF.
- R-COEX-1: needs Wi-Fi traffic on the same die; none of the stock BLE images enables Wi-Fi and there is no AP peer.
  Silicon-only test: bleprph + a Wi-Fi iperf client on one S3, link held 10 min.
- R-LPC-1: the sleep clock source is a board/sdkconfig choice; the suites can only vary the DUT's clock error
  (`--dut-ppm`, `clockPpm`), not which oscillator runs.
