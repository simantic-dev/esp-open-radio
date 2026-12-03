# BLE Core 6.0 LE controller: requirements, and what the ESP32-S31 reports

Spec-only requirements for the private esp-open-radio controller and a later simulator model. Source: Bluetooth Core v6.3 local copy (`daeta_sheets/bluetooth/ble-spec`, via `bleq`); v6.3 contains all 6.0 additions. Version of introduction comes from Vol 1 Part C (v6.0 adds Channel Sounding, LL Extended Feature Set, Decision-Based Advertising Filtering, ISOAL enhancements, Monitoring Advertisers, Frame Space Update; v6.1 Randomized RPA Updates; v6.2 Shorter Connection Intervals, UTP/test mode, CS attack resilience; v6.3 CS inline PCT, PHY-specific RTT). Bits marked "unverified" are not dated by the local text. No vendor controller source was used. Host stack sections read host code only.

**Status: Part 2 (HCI read on the S31) was run 2026-11-28 as S31-E13** (`esp32s31.md`; raw log `esp32-open-ble-captures/2026-11-28/s31/e13-hci-identity.log`, app diff `e13-hci-identity-bleprph.diff` against IDF v6.1 bleprph). Result: the S31 controller exposes no LE Read All Local Supported Features, so feature pages 1+ are not readable over HCI. **Update (S31-E14):** CTE and ISO commands are absent from the Supported Commands bitmap but the controller answers LE Read Antenna Information, Set CIG Parameters (0x09), Create BIG and Set Connectionless CTE Tx Parameters (0x42) with real statuses, not Unknown HCI Command.

## Part 1: FeatureSet decode (Vol 6 Part B 4.6, Table 4.9)

FeatureSet octets are sent LSB first. S31 LL_FEATURE_RSP bytes `ff 79 ff f7 90 1b 00 00` (S31-E5) = 64-bit value 0x00001b90f7ff79ff. S3 LL_FEATURE_REQ `ff f9 01 00 00 00 00 00`. Send-to-peer Y = set correctly, O = zero or correct and ignored by peer, N = zero on air. Host-set bits (32, 38, 41, 47, 73) default to zero unless the host sets them. Bits 64+ are on page 1+ and not in these 8 octets. Bits 33 and 34 must be equal (Table 4.9 note); the flattened table prints both as "LE Power Control Request".

**S31 set bits:** 0-8, 11-14, 16-26, 28-31, 36, 39, 40, 41, 43, 44. **S3 set bits:** 0-8, 11-16. S31 clear and notable: 9, 10, 15, 27, 32-35, 37, 38, 42, 45-48, 63. S31 LL version 0x0e (Core 6.0), S3 0x09 (5.0) per S31-E5.

| Bit | Feature (Table 4.9) | Send to peer / host-set | Vol 6 Part B § | Intro | S31 | S3 |
|---|---|---|---|---|---|---|
| 0 | LE Encryption | Y / N | 4.6.1 | 4.0 | 1 | 1 |
| 1 | Connection Parameters Request procedure | Y / N | 4.6.2 | 4.1 | 1 | 1 |
| 2 | Extended Reject Indication | Y / N | 4.6.3 | 4.1 | 1 | 1 |
| 3 | Peripheral-initiated Features Exchange | Y / N | 4.6.4 | 4.1 | 1 | 1 |
| 4 | LE Ping | O / N | 4.6.5 | 4.1 | 1 | 1 |
| 5 | LE Data Packet Length Extension | Y / N | 4.6.6 | 4.2 | 1 | 1 |
| 6 | LL Privacy | O / N | 4.6.7 | 4.2 | 1 | 1 |
| 7 | Extended Scanning Filter Policies | O / N | 4.6.8 | 4.2 | 1 | 1 |
| 8 | LE 2M PHY | Y / N | 4.6.9 | 5.0 | 1 | 1 |
| 9 | Stable Modulation Index - Transmitter | Y / N | 4.6.10 | 5.0 | 0 | 0 |
| 10 | Stable Modulation Index - Receiver | Y / N | 4.6.11 | 5.0 | 0 | 0 |
| 11 | LE Coded PHY | Y / N | 4.6.9 | 5.0 | 1 | 1 |
| 12 | LE Extended Advertising | O / N | 4.6.12 | 5.0 | 1 | 1 |
| 13 | LE Periodic Advertising | O / N | 4.6.13 | 5.0 | 1 | 1 |
| 14 | Channel Selection Algorithm #2 | Y / N | 4.6.14 | 5.0 | 1 | 1 |
| 15 | LE Power Class 1 | Y / N | Vol 6 Part A 3 | 5.0 | 0 | 1 |
| 16 | Minimum Number of Used Channels procedure | Y / N | 4.6.15 | 5.0 | 1 | 1 |
| 17 | Connection CTE Request | Y / N | 4.6.16 | 5.1 | 1 | 0 |
| 18 | Connection CTE Response | Y / N | 4.6.17 | 5.1 | 1 | 0 |
| 19 | Connectionless CTE Transmitter | O / N | 4.6.18 | 5.1 | 1 | 0 |
| 20 | Connectionless CTE Receiver | O / N | 4.6.19 | 5.1 | 1 | 0 |
| 21 | Antenna Switching During CTE Tx (AoD) | O / N | 4.6.20 | 5.1 | 1 | 0 |
| 22 | Antenna Switching During CTE Rx (AoA) | O / N | 4.6.21 | 5.1 | 1 | 0 |
| 23 | Receiving Constant Tone Extensions | Y / N | 4.6.22 | 5.1 | 1 | 0 |
| 24 | Periodic Adv Sync Transfer - Sender | Y / N | 4.6.23 | 5.1 | 1 | 0 |
| 25 | Periodic Adv Sync Transfer - Recipient | Y / N | 4.6.24 | 5.1 | 1 | 0 |
| 26 | Sleep Clock Accuracy Updates | Y / N | 4.6.25 | 5.1 | 1 | 0 |
| 27 | Remote Public Key Validation | N / N | 4.6.26 | 5.1 | 0 | 0 |
| 28 | CIS - Central | Y / N | 4.6.27 | 5.2 | 1 | 0 |
| 29 | CIS - Peripheral | Y / N | 4.6.27 | 5.2 | 1 | 0 |
| 30 | Isochronous Broadcaster | Y / N | 4.6.28 | 5.2 | 1 | 0 |
| 31 | Synchronized Receiver | Y / N | 4.6.29 | 5.2 | 1 | 0 |
| 32 | CIS (Host Support) | Y / Y | 4.6.27 | 5.2 | 0 | 0 |
| 33 | LE Power Control Request (a) | Y / N | 4.6.31 | 5.2 | 0 | 0 |
| 34 | LE Power Control Request (b) / Power Change Indication | Y / N | 4.6.31 | 5.2 | 0 | 0 |
| 35 | LE Path Loss Monitoring | Y / N | 4.6.32 | 5.2 | 0 | 0 |
| 36 | Periodic Advertising ADI support | O / N | 4.6.34 | 5.3 | 1 | 0 |
| 37 | Connection Subrating | Y / N | 4.6.35 | 5.3 | 0 | 0 |
| 38 | Connection Subrating (Host Support) | Y / Y | 4.6.35 | 5.3 | 0 | 0 |
| 39 | Channel Classification | Y / N | 4.6.36 | 5.3 | 1 | 0 |
| 40 | Advertising Coding Selection | Y / N | 4.6.37 | 5.4 | 1 | 0 |
| 41 | Advertising Coding Selection (Host Support) | Y / Y | 4.6.37 | 5.4 | 1 | 0 |
| 42 | Decision-Based Advertising Filtering | N / N | 4.6.43 | 6.0 | 0 | 0 |
| 43 | Periodic Adv with Responses - Advertiser | Y / N | 4.6.38 | 5.4 | 1 | 0 |
| 44 | Periodic Adv with Responses - Scanner | Y / N | 4.6.39 | 5.4 | 1 | 0 |
| 45 | ISOAL Unsegmented Framed Mode | Y / N | 4.6.44 | 6.0 | 0 | 0 |
| 46 | Channel Sounding | Y / N | 4.6.41 | 6.0 | 0 | 0 |
| 47 | Channel Sounding (Host Support) | Y / Y | 4.6.41 | 6.0 | 0 | 0 |
| 48 | Channel Sounding Tone Quality Indication | N / N | 4.6.42 | 6.0 (unverified; 6.0..6.3) | 0 | 0 |
| 63 | LL Extended Feature Set | Y / N | 4.6.40 | 6.0 | 0 | 0 |
| 64 | Monitoring Advertisers | N / N | 4.6.45 | 6.0 | pg1+ | pg1+ |
| 65 | Frame Space Update | Y / N | 4.6.46 | 6.0 | pg1+ | pg1+ |
| 66 | UTP OTA mode | Y / N | 4.6.47 | 6.2 | pg1+ | pg1+ |
| 67 | UTP HCI mode | N / N | 4.6.48 | 6.2 | pg1+ | pg1+ |
| 72 | Shorter Connection Intervals | Y / N | 4.6.50 | 6.2 | pg1+ | pg1+ |
| 73 | Shorter Connection Intervals (Host Support) | Y / Y | 4.6.50 | 6.2 | pg1+ | pg1+ |
| 74 | LE Flushable ACL Data | N / N | 4.6.51 | 6.1..6.3 (unverified) | pg1+ | pg1+ |
| 75 | Channel Sounding Enhancement #1 | Y / N | 4.6.52 | 6.3 (HCI Set CS Security Requirements are 6.3) | pg1+ | pg1+ |
S31 set bits [0, 1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 13, 14, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 28, 29, 30, 31, 36, 39, 40, 41, 43, 44]
S3 set bits [0, 1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 13, 14, 15, 16]

Host-controlled bit 41 being 1 on the S31 means the host (NimBLE) set Advertising Coding Selection (Host Support) through LE Set Host Feature; it is not evidence about silicon. The S3 sets bit 15 (Power Class 1) and the S31 does not.

## Part 2: HCI reads on the S31 (S31-E13, MEASURED)

Board: Korvo-1 rev v0.0, IDF v6.1 `--preview` bleprph plus a task issuing the reads through `ble_hs_hci_cmd_tx` 1.5 s after sync. Every read returned success except one; no length-mismatch reset occurred.

| Read (opcode) | Raw return params (excl. status) | Decode |
|---|---|---|
| Read Local Version (0x1001) | `0e 00 00 0e e5 02 00 00` | HCI version 0x0e (Core 6.0), HCI revision 0x0000, LMP version 0x0e, company 0x02E5 (Espressif), LMP subversion 0x0000 |
| Read Local Supported Features (0x1003) | `00 00 00 00 60 00 00 00` | octet 4 bits 5, 6: BR/EDR not supported, LE supported |
| LE Read Local Supported Features (0x2003) | `ff 79 ff ff 90 1b 00 00` | 0x00001b90ffff79ff; equals the on-air FeatureSet (Part 1) except bit 27 (Remote Public Key Validation) set over HCI, clear on air (host-side check, Send = N). Bit 41 set by host. No 6.0 bits (42, 45-48, 63) |
| LE Read Buffer Size v1 (0x2002) | `ff 00 18` | ACL length 255, 24 packets |
| LE Read Buffer Size v2 (0x2060) | `ff 00 18 00 00 00` | ACL 255 x 24; ISO length 0, ISO packets 0 (despite CIS/BIS feature bits 28-31 set) |
| LE Read Supported States (0x201C) | `ff ff ff ff ff 03 00 00` | bits 0-41 all set (every state combination) |
| LE Read Filter Accept List Size (0x200F) | `0c` | 12 |
| LE Read Resolving List Size (0x202A) | `04` | 4 |
| LE Read Periodic Advertiser List Size (0x204A) | `05` | 5 |
| LE Read Max Advertising Data Length (0x203A) | `72 06` | 0x0672 = 1650 |
| LE Read Number of Supported Advertising Sets (0x203B) | `02` | 2 |
| LE Read Transmit Power (0x204B) | `f1 14` | min -15 dBm, max +20 dBm |
| **LE Read All Local Supported Features (0x2087)** | none | **status 0x01 Unknown HCI Command** (NimBLE rc 0x201); supported-commands bit 47.2 is clear |

**Supported commands** (`ReadLocalSupportedCommands` v1, 64 octets): `20 00 00 00 00 40 00 00 00 00 e0 00 00 00 28 22 00 00 00 00 00 00 00 00 00 f7 ff ff 7f 00 00 00 00 f0 f9 ff ff ff ff 07 e0 e3 ff ff fb 1f e4 03` then zeros. Decoded against Vol 4 Part E 6.27 (251-octet table in the local spec; octets 0-24 are Classic/baseband and not examined). The controller returned a 64-octet field, so octets 64-250 are unread; only octets up to 47 are non-zero.

- **Present, pre-6.0:** all legacy LE (octets 25-28), data length, resolving list, PHY, extended advertising incl. Set Extended Advertising Parameters v1 and **v2** (46.2), periodic advertising incl. **Set Periodic Advertising Parameters v2** (47.1), extended create connection v1 and **v2** (47.0), periodic advertiser list, Read/Write RF Path Compensation, Set Privacy Mode, PAST (40.5-41.1), Read Buffer Size v2 (41.5), full ISO set CIG/CIS/BIG/ISO data path/ISO test (41.6-44.0), Set Host Feature **v1** (44.1), Enhanced Read Transmit Power / path loss / transmit power reporting (44.3-44.7), Transmitter Test **v4** (45.0), Set Ecosystem Base Interval and codec reads (45.1-45.4), PAwR subevent and response data and Set Periodic Sync Subevent (46.5-46.7), Request Peer SCA (43.2).
- **Absent, pre-6.0:** CTE commands (39.3-40.4) although FeatureSet bits 17-22 are set, Read Local P-256 Public Key and Generate DHKey v1/v2 (34.1-34.2, 41.2), Modify Sleep Clock Accuracy (41.4), Read ISO Link Quality (44.2), Configure Data Path (45.5), Set Data Related Address Changes (45.6), Set Min Encryption Key Size (45.7), Set Default Subrate and Subrate Request (46.0, 46.1).
- **Absent, Core 6.0 and later (all of them):** Enable Monitoring Advertisers (28.7), the Channel Sounding commands, Set Decision Data and Set Decision Instructions (46.3, 46.4), Read All Local Supported Features (47.2), Read All Remote Features (47.3), Set Host Feature v2 (47.4), Monitored Advertisers list commands (47.5-48.0), Frame Space Update (48.1), Set RPA Timeout v2 (48.2), OTA/UTP and Connection Rate commands (48.3-48.7), Read Local Supported Commands v2 (49.0), Set Event Mask v2 (49.1), CS capability v2 and security commands (49.2-49.5).

**Reading.** The controller reports Core 6.0 (HCI and LL version 0x0e) but implements none of the 6.0 HCI additions and claims none of the 6.0 FeatureSet bits; its command set is a Core 5.4 set. LL Extended Feature Set (bit 63) is clear and the HCI command for pages 1+ is unknown, so **no feature page 1+ is exposed**; Monitoring Advertisers, Frame Space Update, UTP, Shorter Connection Intervals and the other bits 64+ are absent, not unknown, on this evidence. The suspected 250-byte buffer for LE Read All Local Supported Features was never exercised: the command was rejected before a return buffer mattered, so NimBLE's length check on that command is untested. Note a size mismatch: the controller returned 64 octets for Supported Commands, and Read Local Supported Commands v2 (251 octets) is absent.

## (a) What a Core 6.0 LE controller must implement

Mandatory means "shall" in the cited section for an LE-only Controller; optional features are in (b).

**Layers** (Vol 0 Part D 2.1.2, Table 2.2): HCI lower role, LL (Vol 6 Part B) and RFPHY (Vol 6 Part A) are mandatory. LESEC (Vol 6 Part E) if LE Encryption is supported; ISOAL if any ISO feature; CS (Vol 6 Part H) only with Channel Sounding.

**Radio.** The LE 1M PHY is mandatory, Coded is optional (Vol 6 Part A 2). GFSK BT=0.5, modulation index 0.45 to 0.55 (Part A 3.1); centre frequency within +/-150 kHz (Part A 3.3).

**States.** At least one state machine supporting Advertising or Scanning (Vol 6 Part B 1.1). Initiating implies Connection (Central); connectable Advertising implies Connection (Peripheral) (Table 1.1, 1.1.1). A device with only some states need not implement features used only by the others (1.1.2).

**Packet layer.** Access Address rules (2.1.2): advertising AA 0x8E89BED6; data AAs random, no more than six equal bits in a row, not within one bit of the advertising AA, at most 24 transitions, at least two transitions in the top six bits, extra rules if Coded is supported. CRC-24 x^24+x^10+x^9+x^6+x^4+x^3+x+1 (3.1.1). Data whitening (3.2). Advertising PDUs (2.3.1), data PDUs, LL Control PDUs (2.4.2, opcodes 0x00-0x3F). Advertising event types a scanner must receive: Table 4.4 (4.4.3.7).

**Timing.** T_IFS 150 us default (4.1.1); T_MAFS 300 us (4.1.2); T_MCES 150 us (4.1.5). Active clock +/-50 ppm, 2 us jitter (4.2.1); sleep clock +/-500 ppm, 16 us jitter (4.2.2); window widening = (txCA/1e6)*(receiveWindowEnd - timeOfLastSync) + J, J = 2 us active or 16 us sleep (4.2.4, Table 4.1). Supervision timeout (4.5.2), connection setup windows (4.5.3-4.5.5), SN/NESN (4.5.9).

**Channel selection.** CSA#1 (4.5.8.2); CSA#2 (4.5.8.3) used unless either side cleared ChSel (4.5); supporting it means ChSel in ADV_IND/ADV_DIRECT_IND/CONNECT_IND (4.6.14).

**Procedures:** Connection Update (5.1.1), Channel Map Update (5.1.2), Feature Exchange (5.1.4), Version Exchange (5.1.5), ACL Termination (5.1.6); LL_UNKNOWN_RSP for unsupported opcodes (2.4.2.8).

**HCI** (Vol 4 Part E Table 3.1, LE column). Unconditionally mandatory: Reset, Set Event Mask, Read Local Version Information, Read Local Supported Features, Read BD_ADDR, LE Read Local Supported Features Page 0, LE Read Supported States, LE Read/Add/Remove/Clear Filter Accept List, LE Test End, Command Complete and Command Status events. Everything else is conditional (Appendix A). Unsupported commands return 0x01 (4.5.1); supporting a command means supporting its feature (3.2).

**6.0 additions:** nothing is mandatory unless a 6.0 feature is claimed. LE Read All Local Supported Features is mandatory only with LL Extended Feature Set (C.70). Read Local Supported Commands v2 (251 octets, OCF 0x0010, octet 49 bit 0) is new.

### Requirement IDs

One row per spec section of the list above, for `tools/coverage.py`. Spec is Vol 6 Part B unless named. A test covers a row when
it cites that section or a subsection of it (or the row's ID); the row is granular to the section, not to each sentence in it.

| ID | Spec | Requirement |
|---|---|---|
| R-RF-1 | Vol 6 Part A 2 | LE 1M PHY supported |
| R-RF-2 | Vol 6 Part A 3.1 | GFSK BT=0.5, modulation index 0.45..0.55 |
| R-RF-3 | Vol 6 Part A 3.3 | centre frequency within +/-150 kHz |
| R-PKT-1 | 2.1.2 | access address rules: advertising AA 0x8E89BED6, data AA constraints |
| R-PKT-2 | 3.1.1 | CRC-24 polynomial and CRCInit |
| R-PKT-3 | 3.2 | data whitening |
| R-PKT-4 | 2.3.1 | advertising PDU formats |
| R-PKT-5 | 2.4.2 | LL control PDU formats (opcodes 0x00-0x3F) |
| R-PKT-6 | 2.4.2.8 | LL_UNKNOWN_RSP to an unsupported opcode |
| R-PKT-7 | 4.4.3.7 | a scanner receives the advertising event types of Table 4.4 |
| R-TIM-1 | 4.1.1 | T_IFS 150 us |
| R-TIM-2 | 4.1.2 | T_MAFS 300 us minimum between auxiliary frames |
| R-TIM-3 | 4.1.5 | T_MCES 150 us minimum between connection events |
| R-CLK-1 | 4.2.1 | active clock +/-50 ppm, 2 us jitter |
| R-CLK-2 | 4.2.2 | sleep clock +/-500 ppm, 16 us jitter |
| R-CLK-3 | 4.2.4 | window widening |
| R-CON-1 | 4.5.2 | supervision timeout |
| R-CON-2 | 4.5.3 | connection setup: transmit window (central) |
| R-CON-3 | 4.5.4 | connection setup: transmit window placement (WinOffset, WinSize) |
| R-CON-4 | 4.5.5 | connection setup: peripheral role, first connection event |
| R-CON-5 | 4.5.9 | acknowledgement and flow control (SN/NESN) |
| R-CSA-1 | 4.5.8.2 | Channel Selection Algorithm #1 |
| R-CSA-2 | 4.5.8.3 | Channel Selection Algorithm #2 |
| R-CSA-3 | 4.6.14 | ChSel set in ADV_IND / ADV_DIRECT_IND / CONNECT_IND when CSA#2 is supported |
| R-PROC-1 | 5.1.1 | Connection Update procedure |
| R-PROC-2 | 5.1.2 | Channel Map Update procedure |
| R-PROC-3 | 5.1.4 | Feature Exchange procedure |
| R-PROC-4 | 5.1.5 | Version Exchange procedure |
| R-PROC-5 | 5.1.6 | ACL Termination procedure |
| R-ENC-1 | 5.1.3 | Encryption procedures (LE Encryption feature) |
| R-ENC-2 | Vol 6 Part E 1 | LE link-layer security (AES-CCM, MIC) |
| R-HCI-1 | Vol 4 Part E 4.5 | unsupported command: status 0x01 Unknown HCI Command |
| R-HCI-2 | Vol 4 Part E 7.3.2 | Reset |
| R-HCI-3 | Vol 4 Part E 7.3.1 | Set Event Mask |
| R-HCI-4 | Vol 4 Part E 7.4.1 | Read Local Version Information |
| R-HCI-5 | Vol 4 Part E 7.4.3 | Read Local Supported Features |
| R-HCI-6 | Vol 4 Part E 7.4.6 | Read BD_ADDR |
| R-HCI-7 | Vol 4 Part E 7.8.3 | LE Read Local Supported Features Page 0 |
| R-HCI-8 | Vol 4 Part E 7.8.27 | LE Read Supported States |
| R-HCI-9 | Vol 4 Part E 7.8.14 | LE Read Filter Accept List Size |
| R-HCI-10 | Vol 4 Part E 7.8.15 | LE Clear Filter Accept List |
| R-HCI-11 | Vol 4 Part E 7.8.16 | LE Add Device To Filter Accept List |
| R-HCI-12 | Vol 4 Part E 7.8.17 | LE Remove Device From Filter Accept List |
| R-HCI-13 | Vol 4 Part E 7.8.30 | LE Test End |
| R-HCI-14 | Vol 4 Part E 7.7.14 | Command Complete event |
| R-HCI-15 | Vol 4 Part E 7.7.15 | Command Status event |
| R-HCI-16 | Vol 4 Part E 7.1.6 | Disconnect (C.3) |
| R-HCI-17 | Vol 4 Part E 7.7.5 | Disconnection Complete event (C.3) |
| R-HCI-18 | Vol 4 Part E 7.7.65.1 | LE Connection Complete event (C.3) |
| R-HCI-19 | Vol 4 Part E 7.7.65.3 | LE Connection Update Complete event (C.3) |
| R-HCI-20 | Vol 4 Part E 7.8.20 | LE Read Channel Map (C.3) |
| R-HCI-21 | Vol 4 Part E 7.8.21 | LE Read Remote Features Page 0 (C.3) |
| R-HCI-22 | Vol 4 Part E 7.7.65.4 | LE Read Remote Features Page 0 Complete event (C.3) |
| R-HCI-23 | Vol 4 Part E 7.7.19 | Number Of Completed Packets event (C.3) |
| R-HCI-24 | Vol 4 Part E 7.1.23 | Read Remote Version Information (C.3) |
| R-HCI-25 | Vol 4 Part E 7.7.12 | Read Remote Version Information Complete event (C.3) |
| R-HCI-26 | Vol 4 Part E 7.5.4 | Read RSSI (C.3) |
| R-HCI-27 | Vol 4 Part E 7.3.35 | Read Transmit Power Level (C.3) |
| R-HCI-28 | Vol 4 Part E 7.8.22 | LE Encrypt (C.4) |
| R-HCI-29 | Vol 4 Part E 7.8.23 | LE Rand (C.4) |
| R-HCI-30 | Vol 4 Part E 7.7.39 | Encryption Key Refresh Complete event (C.4) |

## (b) Optional features: who has what, and priority

S31/S3 columns are the on-air FeatureSet bit (Part 1); "HCI" is added from the board read in Part 2 where it differs. Priority: **P0** needed for stock NimBLE + ESP-IDF examples to work, **P1** used by common apps, **P2** showcase / 6.0 additions. Priorities for hosts come from section (e).

| Feature (bit) | Intro | S31 | S3 | Prio | Why |
|---|---|---|---|---|---|
| LE Encryption (0) | 4.0 | 1 | 1 | P0 | SMP pairing; host sends LE Encrypt/Rand/Start Encryption/LTK reply (e) |
| Conn Param Request (1), Ext Reject (2), Periph-init Feature Exch (3) | 4.1 | 1 | 1 | P1 | NimBLE `ble_gap` reads `LE_FEAT_CONN_PARAM_REQUEST`; falls back to LL_CONNECTION_UPDATE_IND |
| LE Ping (4) | 4.1 | 1 | 1 | P1 | Write Authenticated Payload Timeout is conditional (C.7) |
| Data Length Extension (5) | 4.2 | 1 | 1 | P0 | E5: both sides send LL_LENGTH_REQ at connect; Bluedroid writes suggested default data length at init |
| LL Privacy (6) | 4.2 | 1 | 1 | P1 | Resolving list, address resolution enable; Bluedroid reads resolving-list size if bit 6 set |
| Ext Scan Filter Policies (7) | 4.2 | 1 | 1 | P2 | |
| LE 2M PHY (8) / Coded PHY (11) | 5.0 | 1 / 1 | 1 / 1 | P1 | `ble_phy` example (E8, E9); LE Set PHY, Set Default PHY, PHY Update Complete |
| Stable Modulation Index Tx/Rx (9, 10) | 5.0 | 0 | 0 | P2 | RF property only |
| LE Extended Advertising (12) | 5.0 | 1 | 1 | **P0** | stock `bleprph` defaults to extended advertising (E2) |
| LE Periodic Advertising (13) | 5.0 | 1 | 1 | P1 | E11, E11b, E11c |
| Channel Selection Algorithm #2 (14) | 5.0 | 1 | 1 | **P0** | ChSel=1 in ADV_IND/CONNECT_IND (E1, E5) |
| LE Power Class 1 (15) | 5.0 | 0 | 1 | P2 | |
| Min Used Channels (16) | 5.1 | 1 | 1 | P2 | |
| CTE: Conn req/resp, connectionless Tx/Rx, AoD/AoA, Receiving (17-23) | 5.1 | 1 (all) | 0 | P2 | S31 claims all seven bits; HCI CTE commands are all absent from the S31 supported-commands bitmap (S31-E13) |
| PAST sender/recipient (24, 25) | 5.1 | 1 / 1 | 0 | P2 | |
| Sleep Clock Accuracy Updates (26) | 5.1 | 1 | 0 | P2 | LL_CLOCK_ACCURACY_REQ/RSP (0x1D/0x1E) |
| Remote Public Key Validation (27) | 5.1 | 0 | 0 | P2 | host-side check, not sent to peer (Send = N) |
| CIS central/peripheral, ISO Broadcaster, Sync Receiver (28-31) | 5.2 | 1 (all) | 0 | P2 | LE Audio; NimBLE reads Buffer Size v2 only if `BLE_ISO` |
| LE Power Control Request (33/34), Path Loss Monitoring (35) | 5.2 | 0 | 0 | P2 | |
| Periodic Advertising ADI (36) | 5.3 | 1 | 0 | P1 | rides with periodic advertising |
| Connection Subrating (37, 38) | 5.3 | 0 | 0 | P2 | |
| Channel Classification (39) | 5.3 | 1 | 0 | P2 | LL_CHANNEL_REPORTING_IND/STATUS_IND |
| Advertising Coding Selection (40, 41) | 5.4 | 1 / 1 | 0 | P2 | bit 41 is host-controlled: set by host, not a silicon property |
| PAwR advertiser/scanner (43, 44) | 5.4 | 1 / 1 | 0 | P2 | |
| Decision-Based Advertising Filtering (42) | **6.0** | 0 | 0 | P2 showcase | |
| ISOAL Unsegmented Framed (45) | **6.0** | 0 | 0 | P2 | needs ISO |
| Channel Sounding (46, 47), Tone Quality (48) | **6.0** | 0 | 0 | P2 showcase | |
| LL Extended Feature Set (63) | **6.0** | 0 | 0 | P2 | gates all features at bit 64+ |
| Monitoring Advertisers (64), Frame Space Update (65) | **6.0** | absent | page 1 | P2 showcase | S31: LL Extended Feature Set clear, all-features HCI command unknown (S31-E13) |
| UTP (66-69), Shorter Conn Intervals (72, 73), Flushable ACL (74), CS Enh #1 (75) | 6.1 to 6.3 | absent | page 1 | P2 | beyond 6.0; S31 as above |

**Reading.** The S31 reports LL version 0x0e (Core 6.0) but its first-page FeatureSet has **none** of the 6.0-new bits (42, 45, 46, 47, 48, 63). Everything it claims is Core 5.4 or older. Bits 64+ are not exposed: the S31 rejects LE Read All Local Supported Features (Part 2, S31-E13). Anyone modelling "the S31" as a 6.0-feature chip would be wrong on this evidence.

## (c) Per-feature notes: 6.0-new features

The S31 claims **no** 6.0-new bit in the first FeatureSet page (Part 1). These are model targets for the 6.0 additions, plus the newest bits it does claim (5.4).

- **Frame Space Update (bit 65, Vol 6 Part B 4.6.46, 5.1.30).** LL_FRAME_SPACE_REQ/RSP (0x3B/0x3C) change T_IFS_ACL_CP/PC, T_MCES, T_IFS_CIS, T_MSS_CIS per PHY from 150 us (4.1.1). Responder picks FS in [FS_Min, FS_Max] or rejects with LL_REJECT_EXT_IND; effective by the 6th anchor point; receive windows widen during transition. Measure T_IFS before and after on 1M and 2M; S31-E4/E5/E8 give the 150 us baseline.
- **Monitoring Advertisers (bit 64, 4.6.45, 4.4.3.8).** Controller-only: list of advertisers with RSSI low/high thresholds and timeout; events on loss and recovery. No new PDUs. Measure event latency vs advertising interval.
- **Decision-Based Advertising Filtering (bit 42, 4.6.43).** ADV_DECISION_IND (2.3.1.11), decision filter policies (4.3.3.2), decision PDU scanning (4.4.3.6) driven by host Set Decision Data/Instructions. Measure which decision PDUs are reported for given instructions.
- **LL Extended Feature Set (bit 63, 4.6.40, 5.1.4.3).** LL_FEATURE_EXT_REQ/RSP (0x2B/0x2C) for pages 1+; HCI LE Read All Local/Remote Supported Features. Measure max page and page-1 octets over air and HCI.
- **Channel Sounding (bits 46/47, 4.6.41, 4.5.18, 5.1.23-5.1.29, Part H).** Security start, capabilities, config, start, termination, channel map, FAE procedures (LL PDUs 0x2D-0x3A); step modes 0-3, CSA#3 (Part H 4.1), T_MES 150 us (4.1.4), stable phase (Part A 3.4). Measure step timing, tone phases, subevent results with a CS peer.
- **ISOAL Unsegmented Framed (bit 45, 4.6.44).** Needs CIS/BIG first.
- **Claimed 5.4 bits.** PAwR (43/44, 4.6.38-39): AUX_SYNC_SUBEVENT_IND/RSP, LL_PERIODIC_SYNC_WR_IND (0x2A). Advertising Coding Selection (40/41, 4.6.37): host chooses S2/S8; bit 41 is host-set.

## (d) Cross-reference to measured entries

| Behaviour | Entry |
|---|---|
| Legacy advertising, ChSel=1, 37/38/39, advDelay | S31-E1 |
| Stock bleprph defaults to extended advertising; legacy/extended mix rejected | S31-E2, E10 |
| T_IFS 150 us, scanned-event schedule | S31-E4 |
| Peripheral: CSA#2, T_IFS 150-151 us, LL_VERSION 0x0e/0x02e5/0x0000, FeatureSet, DLE | S31-E5 |
| Supervision timeout | S31-E6 |
| 2M and Coded PHY | S31-E8, E9, E9b, E9c |
| TX power levels | S31-E10, E10b, E10c |
| Periodic advertising | S31-E11, E11b, E11c |
| Multiple connections, anchors | S31-E12, E12b, E12d |

Unmeasured: HCI-level reads (Part 2), what backs CTE bits 17-23 and ISO bits 28-31, the page-1 FeatureSet.

## (e) Host-stack requirements

Read from `$IDF_PATH/components/bt/host/` (host code only). Zephyr and BlueZ: **not checked** (no local source); treat them as generic HCI hosts that follow the same Vol 4 Part E rules.

### Transport on ESP

- **VHCI.** The host talks to the on-chip controller through `esp_vhci_host_*` (`components/bt/include/esp32s31/include/esp_bt.h`): `esp_vhci_host_register_callback({notify_host_send_available, notify_host_recv})`, `esp_vhci_host_check_send_available()`, `esp_vhci_host_send_packet(data, len)`. `data[0]` is the H4 packet-type byte (0x01 command, 0x02 ACL, 0x04 event, 0x05 ISO), so the framing is H4 minus the UART. NimBLE reaches it via `components/bt/porting/transport/driver/vhci/hci_driver_standard.c` (`hci_driver_vhci_host_tx` / `..._controller_tx`).
- **UART H4** exists only when the controller is disabled (`BT_NIMBLE_TRANSPORT_UART`, `host/nimble/Kconfig.in`); an external controller. Not the S31 path.
- **Command flow.** One outstanding command until Command Complete/Status; Num_HCI_Command_Packets gates the next (Vol 4 Part E 4.4). NimBLE `ble_hs_hci_cmd_tx` blocks on the ack and **resets the host** if the return-parameter length is not exactly what the host expects (`ble_hs_hci.c`, "on success we should always get full response"). A controller that returns a short or long Command Complete breaks NimBLE, not just that command.
- **Data flow.** The host sizes its ACL credit pool from LE Read Buffer Size and decrements per packet; the controller must return credits with Number_Of_Completed_Packets (Vol 4 Part E 4.1.1; NimBLE `ble_hs_hci_evt_num_completed_pkts` rejects a length mismatch). Controller-to-host flow control (`Set_Controller_To_Host_Flow_Control`, `Host_Buffer_Size`, `Host_Number_Of_Completed_Packets`) is sent by Bluedroid when `C2H_FLOW_CONTROL_INCLUDED` and appears in NimBLE's source; keep it implemented.

### Init sequence

| Step | NimBLE (`ble_hs_startup_go`) | Bluedroid (`device/controller.c start_up`) |
|---|---|---|
| 1 | HCI_Reset | HCI_Reset |
| 2 | Read Local Version Information (needs HCI version at least 4.0; **event masks are gated by this version number**) | (classic buffer size if classic built in); Set C2H flow control and adv-report flow control if enabled |
| 3 | Read Local Supported Commands | Read Local Version, Read BD_ADDR, Read Local Supported Commands, Read Local Supported Features (+ extended page, Write LE Host Support) |
| 4 | Read Local Supported Features | LE Read Filter Accept List Size |
| 5 | Set Event Mask (and Set Event Mask Page 2) | LE Read Buffer Size v1 (v2 if ISO built) |
| 6 | LE Set Event Mask (bits chosen by HCI version, see below) | LE Read Supported States |
| 7 | LE Read Buffer Size v1 (v2 if `BLE_ISO`); falls back to BR/EDR Read Buffer Size if LE ACL length is 0 | LE Read Local Supported Features |
| 8 | LE Read Local Supported Features | LE Read Resolving List Size (only if feature bit 6) |
| 9 | Read BD_ADDR | LE Read Max Adv Data Length (only if bit 12 and 5.0-only build); LE Read Num Adv Sets / periodic list size per build |
| 10 | (IRK generation via store callback) | Write Suggested Default Data Length then Read it (only if bit 5) |
| 11 | - | LE Set Event Mask, Set Event Mask |

NimBLE LE Set Event Mask by HCI version (`ble_hs_startup.c`): 4.0 bits 0-4; 4.1 bit 5; 4.2 bits 6, 9, 10; 5.0 bits 11-19; 5.1 bits 20-22 (CTE) and 23; 5.2 ISO/path-loss/power-report bits 24-33; 5.3 subrate (bit 34); 5.4 PAwR events and, if `BLE_CHANNEL_SOUNDING` is built, CS events (bits 43-50); **6.0 adds bit 42 (LE Read All Remote Features Complete) and, if `BLE_MONITOR_ADV`, bit 51 (Monitored Advertisers Report)**. Because the S31 reports 0x0e, NimBLE sets the 6.0 bits and expects the controller to accept the mask without error. A model must accept the full 64-bit mask.

### Command families: pick one

- NimBLE chooses legacy or extended at **build time** (`BT_NIMBLE_EXT_ADV`): with it on, the legacy GAP advertising API returns `BLE_HS_ENOTSUP` before anything reaches the controller (S31-E2). Stock `bleprph` defaults to extended.
- Vol 4 Part E 3.1.1: after the host has used one family it must not use the other until reset; the controller returns Command Disallowed (0x0C). S31-E10 measured this on silicon. Table 3.2 in the spec lists the pairs.
- A controller that sets bit 12 (Extended Advertising) must implement the extended counterpart of every legacy command it supports (Vol 4 Part E 3.1.1).

### Command x host matrix

Legend: **M** = host fails or resets without it; **U** = used if the supported-commands bit or feature bit is set; **-** = host source has no use. Commands taken from the `BLE_HCI_OCF_*` references in NimBLE `host/src/*.c`, and `hci_packet_factory.c` / `controller.c` for Bluedroid. "Z/BZ" = Zephyr/BlueZ, not checked.

| Command (Vol 4 Part E §) | NimBLE | Bluedroid | Note |
|---|---|---|---|
| Reset (7.3.2) | M | M | |
| Read Local Version (7.4.1) | M | M | version gates NimBLE masks |
| Read Local Supported Commands (7.4.2) | M | M | |
| Read Local Supported Features (7.4.3) | M | M | Bluedroid requires LE-supported bit (page 0, octet 4 bit 6) |
| Read BD_ADDR (7.4.6) | M | M | |
| Set Event Mask (7.3.1), LE Set Event Mask (7.8.1) | M | M | |
| LE Read Buffer Size v1 (7.8.2) | M | M | |
| LE Read Buffer Size v2 | U (ISO) | U (ISO) | |
| LE Read Local Supported Features (7.8.3) | M | M | |
| LE Read Supported States (7.8.27) | - | M | |
| LE Read Filter Accept List Size (7.8.14) | U | M | |
| LE Read Resolving List Size (7.8.41) | - | U (bit 6) | |
| LE Read Maximum Advertising Data Length / Num Adv Sets | - | U | |
| LE Set Advertising Parameters/Data/Scan Rsp Data/Enable | U (legacy build) | U | |
| LE Set Extended Advertising Parameters (v1/v2)/Data/Scan Rsp Data/Enable, Set Adv Set Random Address, Remove/Clear Adv Sets | U (ext build) | U (5.0 build) | |
| LE Set Random Address | M | M | |
| LE Set Scan Parameters/Enable; Set Extended Scan Parameters/Enable | U | U | |
| LE Create Connection / Extended Create Connection / Create Connection Cancel | U | U | |
| LE Connection Update; Remote Conn Param Request (evt) Reply / Negative Reply | U | U | bit 1 |
| LE Set Data Length; Write/Read Suggested Default Data Length; LE Data Length Change (evt) | U | U | bit 5 |
| LE Set PHY, Set Default PHY, Read PHY, PHY Update Complete (evt) | U | U | bits 8, 11 |
| LE Add/Remove/Clear Resolving List, Set Address Resolution Enable, Set RPA Timeout, Set Privacy Mode, Read Local/Peer Resolvable Address | U | U | bit 6 |
| LE Encrypt, LE Rand, LE Start Encryption, LTK Request Reply / Negative Reply, Encryption Change / Key Refresh (evt) | M if pairing | M if pairing | C.4, bit 0 |
| Disconnect, Read Remote Version, Read RSSI, LE Read Remote Features, Read Channel Map | U | U | C.3 |
| Number_Of_Completed_Packets (evt) | M | M | |
| Host Buffer Size, Host Number Of Completed Packets, Set C2H Flow Control | U | U | |
| Periodic Advertising Create Sync/Cancel/Terminate, Set Periodic Adv Parameters/Data/Enable, Periodic Advertiser List, PAST | U | U | bit 13, 24, 25 |
| LE Set Host Feature | U (6.x) | - | bits 32, 38, 41, 47 |
| LE Read All Local Supported Features / Read All Remote Features | U (NimBLE 6.1 `ble_hs_hci_rd_all_local_supp_features`) | U (`btm_ble_read_all_local_supp_features`) | 6.0; only if supported-commands octet 47 bit 2 |
| CIS/BIG/ISO data path commands | U (ISO) | U (ISO) | |
| CTE, CS, Monitored Advertisers, Frame Space Update, UTP, Subrate, Path loss, Transmit-power reporting | U | U | only on feature request from the app |
| LE Test Mode (Tx/Rx/End, v2) | U (DTM) | - | |

**Pinned implementation hazards** (from the source above): (1) fixed-length return parameters; (2) NimBLE LE-feature use reads the first 32 bits only for connection feature caching (`conn->supported_feat`, `ble_gap.c`); (3) NimBLE's own `ble_hs_hci_rd_all_local_supp_features()` passes `sizeof(rsp)` where `rsp` includes the status byte (250), but Command Complete return parameters exclude status in `ble_hs_hci_process_ack` (249); if the S31 supports that command, NimBLE's own helper would reset the host. `UNVERIFIED` which side is right: Part 2 uses 249.

### Effect on priorities

Everything marked M above is P0 and is unconditional for the open controller: the 14 mandatory commands from Part 3(a), plus Reset, Buffer Size, Set/LE Set Event Mask accepting 6.0 masks, Read Supported States, Random Address, Number_Of_Completed_Packets, and the full extended advertising command family (stock NimBLE) including **rejecting a family mix with 0x0C**. Features under U are P1 (privacy, PHY, periodic, DLE, connection parameter request) or P2.

## Appendix A: LE HCI commands and events by requirement (Vol 4 Part E Table 3.1, LE column)

Bracketed number is the version of introduction; E (excluded) rows omitted. Condition text from the table notes.

**M** - Mandatory for every LE Controller

Command Complete (evt) [1.1], Command Status (evt) [1.1], LE Add Device To Filter Accept List [4.0], LE Clear Filter Accept List [4.0], LE Read Filter Accept List Size [4.0], LE Read Local Supported Features Page 0 [4.0], LE Read Supported States [4.0], LE Remove Device From Filter Accept List [4.0], LE Test End [4.0], Read BD_ADDR [1.1], Read Local Supported Features [1.1], Read Local Version Information [1.1], Reset [1.1], Set Event Mask [1.1]


**C.3** - C.3: Mandatory if the LE Controller supports Connection State, otherwise excluded.

Disconnect [1.1], Disconnection Complete (evt) [1.1], LE Connection Complete (evt) [4.0], LE Connection Update Complete (evt) [4.0], LE Read Channel Map [4.0], LE Read Remote Features Page 0 [4.0], LE Read Remote Features Page 0 Complete (evt) [4.0], Number Of Completed Packets (evt) [1.1], Read Remote Version Information [1.1], Read Remote Version Information Complete (evt) [1.1], Read RSSI [1.1], Read Transmit Power Level [1.1]


**C.4** - C.4: Mandatory if LE Feature (LE Encryption) is supported, otherwise excluded.

Encryption Key Refresh Complete (evt) [2.1 + EDR], LE Encrypt [4.0], LE Rand [4.0]


**C.6** - C.6: Mandatory if LE Feature (Connection Parameters Request procedure) is supported, otherwise excluded.

LE Remote Connection Parameter Request (evt) [4.1], LE Remote Connection Parameter Request Negative Reply [4.1], LE Remote Connection Parameter Request Reply [4.1]


**C.7** - C.7: Mandatory if LE Feature (LE Encryption) and LE Feature (LE Ping) are supported, otherwise excluded.

Write Authenticated Payload Timeout [4.1]


**C.8** - C.8: Mandatory if LE Feature (LE Data Packet Length Extension) is supported, otherwise optional.

LE Data Length Change (evt) [4.2], LE Read Maximum Data Length [4.2], LE Read Suggested Default Data Length [4.2], LE Set Data Length [4.2], LE Write Suggested Default Data Length [4.2]


**C.9** - C.9: Mandatory if LE Feature (LL Privacy) is supported, otherwise excluded.

LE Add Device To Resolving List [4.2], LE Clear Resolving List [4.2], LE Read Resolving List Size [4.2], LE Remove Device From Resolving List [4.2], LE Set Address Resolution Enable [4.2], LE Set Privacy Mode [5.0]


**C.10** - C.10: Optional if LE Feature (LL Privacy) is supported, otherwise excluded.

LE Read Local Resolvable Address [4.2], LE Read Peer Resolvable Address [4.2], LE Set Data Related Address Changes [5.3]


**C.11** - C.11: Mandatory if LE Feature (LE 2M PHY) or LE Feature (LE Coded PHY) is supported, otherwise optional.

LE PHY Update Complete (evt) [5.0], LE Read PHY [5.0], LE Set Default PHY [5.0], LE Set PHY [5.0]


**C.15** - C.15: Mandatory if LE Controller supports transmitting scannable advertisements, otherwise excluded.

LE Set Scan Response Data [4.0]


**C.16** - C.16: Mandatory if LE Feature (Periodic Advertising) is supported and the LE Controller supports both Scanning State and Synchronization State, otherwise excluded.

LE Periodic Advertising Create Sync Cancel [5.0], LE Periodic Advertising Create Sync [5.0]


**C.17** - C.17: Mandatory if LE Feature (Extended Advertising) is supported and the LE Controller supports Advertising State, otherwise excluded.

LE Advertising Set Terminated (evt) [5.0], LE Clear Advertising Sets [5.0], LE Read Maximum Advertising Data Length [5.0], LE Read Number of Supported Advertising Sets [5.0], LE Remove Advertising Set [5.0], LE Scan Request Received (evt) [5.0], LE Set Advertising Set Random Address [5.0], LE Set Extended Advertising Data [5.0], LE Set Extended Advertising Enable [5.0], LE Set Extended Scan Response Data [5.0]


**C.18** - C.18: Mandatory if LE Feature (Periodic Advertising) is supported and the LE Controller supports Advertising State, otherwise excluded.

LE Set Periodic Advertising Data [5.0], LE Set Periodic Advertising Enable [5.0]


**C.19** - C.19: Mandatory if LE Feature (Extended Advertising) is supported and the LE Controller supports Scanning State, otherwise excluded.

LE Extended Advertising Report (evt) [5.0], LE Scan Timeout (evt) [5.0], LE Set Extended Scan Enable [5.0], LE Set Extended Scan Parameters [5.0]


**C.21** - C.21: Mandatory if LE Feature (Periodic Advertising) is supported and the LE Controller supports Synchronization State, otherwise excluded.

LE Add Device To Periodic Advertiser List [5.0], LE Clear Periodic Advertiser List [5.0], LE Periodic Advertising Sync Lost (evt) [5.0], LE Periodic Advertising Terminate Sync [5.0], LE Read Periodic Advertiser List Size [5.0], LE Remove Device From Periodic Advertiser List [5.0]


**C.22** - C.22: Mandatory if the LE Controller supports sending Transmit Power in advertisements or if LE Feature (LE Power Control Request) is supported, otherwise optional.

LE Read RF Path Compensation [5.0], LE Write RF Path Compensation [5.0]


**C.23** - C.23: Mandatory if LE Feature (LE Channel Selection Algorithm #2) is supported, otherwise excluded.

LE Channel Selection Algorithm (evt) [5.0]


**C.25** - C.25: Mandatory if LE Feature (Connection CTE Request) is supported, otherwise excluded.

LE Connection CTE Request Enable [5.1], LE Connection IQ Report (evt) [5.1], LE CTE Request Failed (evt) [5.1], LE Set Connection CTE Receive Parameters [5.1]


**C.26** - C.26: Mandatory if LE Feature (Connection CTE Response) is supported, otherwise excluded.

LE Connection CTE Response Enable [5.1], LE Set Connection CTE Transmit Parameters [5.1]


**C.27** - C.27: Mandatory if LE Feature (Connectionless CTE Transmitter) is supported, otherwise excluded.

LE Set Connectionless CTE Transmit Enable [5.1], LE Set Connectionless CTE Transmit Parameters [5.1]


**C.28** - C.28: Mandatory if LE Feature (Connectionless CTE Receiver) is supported, otherwise excluded.

LE Connectionless IQ Report (evt) [5.1], LE Set Connectionless IQ Sampling Enable [5.1]


**C.31** - C.31: Mandatory if LE Feature (Connection CTE Request) or LE Feature (Connection CTE Response) or LE Feature (Connectionless CTE Transmitter) or LE Feature (Connectionless CTE Receiver) is supported, otherwise excluded.

LE Read Antenna Information [5.1]


**C.32** - C.32: Mandatory if LE Feature (Periodic Advertising Sync Transfer – Recipient) is supported, otherwise optional if LE Feature (Periodic Advertising) is supported and the LE Controller supports Synchronization State, otherwise excluded.

LE Set Periodic Advertising Receive Enable [5.1]


**C.33** - C.33: Mandatory if LE Feature (Periodic Advertising Sync Transfer – Sender) is supported and the LE Controller supports Scanning State, otherwise excluded.

LE Periodic Advertising Sync Transfer [5.1]


**C.34** - C.34: Mandatory if LE Feature (Periodic Advertising Sync Transfer – Sender) is supported and the LE Controller supports Advertising State, otherwise excluded.

LE Periodic Advertising Set Info Transfer [5.1]


**C.35** - C.35: Mandatory if LE Feature (Periodic Advertising Sync Transfer – Recipient) is supported, otherwise excluded.

LE Set Default Periodic Advertising Sync Transfer Parameters [5.1], LE Set Periodic Advertising Sync Transfer Parameters [5.1]


**C.36** - C.36: Mandatory if the LE Controller supports Central role or supports both Peripheral role and LE Feature (Channel Classification), otherwise optional if LE Feature (Extended Advertising) is supported and the LE Controller supports Advertising State or if LE Feature (Isochronous Broadcaster) is supported, otherwise excluded.

LE Set Host Channel Classification [4.0]


**C.37** - C.37: Mandatory if the LE Controller can change its sleep clock accuracy, otherwise excluded.

LE Modify Sleep Clock Accuracy [5.1]


**C.39** - C.39: Mandatory if LE Feature (Connected Isochronous Stream - Central) is supported, otherwise excluded.

LE Create CIS [5.2], LE Remove CIG [5.2], LE Set CIG Parameters [5.2], LE Set CIG Parameters Test [5.2]


**C.40** - C.40: Mandatory if LE Feature (Connected Isochronous Stream - Peripheral) is supported, otherwise excluded.

LE Accept CIS Request [5.2], LE CIS Request (evt) [5.2], LE Reject CIS Request [5.2], Read Connection Accept Timeout [1.1], Write Connection Accept Timeout [1.1]


**C.41** - C.41: Mandatory if LE Feature (Isochronous Broadcaster) is supported, otherwise excluded.

LE Create BIG [5.2], LE Create BIG Complete (evt) [5.2], LE Create BIG Test [5.2], LE Terminate BIG [5.2], LE Terminate BIG Complete (evt) [5.2]


**C.42** - C.42: Mandatory if LE Feature (Synchronized Receiver role) is supported, otherwise excluded.

LE BIG Create Sync [5.2], LE BIG Sync Established (evt) [5.2], LE BIG Sync Lost (evt) [5.2], LE BIG Terminate Sync [5.2]


**C.43** - C.43: Mandatory if the LE Controller supports Random Device Addresses, otherwise optional if the LE Controller supports transmitting packets, otherwise excluded.

LE Set Random Address [4.0]


**C.44** - C.44: Mandatory if LE Feature (Sleep Clock Accuracy Updates) and either LE Feature (Connected Isochronous Stream - Central) or LE Feature (Connected Isochronous Stream - Peripheral) are supported, otherwise optional if LE Feature (Sleep Clock Accuracy Updates) is supported, otherwise excluded.

LE Request Peer SCA [5.2]


**C.45** - C.45: Mandatory if LE Feature (Connected Isochronous Stream - Central), or LE Feature (Connected Isochronous Stream - Peripheral), or LE Feature (Isochronous Broadcaster) is supported, otherwise excluded.

LE ISO Transmit Test [5.2], LE Read ISO TX Sync [5.2]


**C.46** - C.46: Mandatory if LE Feature (Connected Isochronous Stream - Central), or LE Feature (Connected Isochronous Stream - Peripheral), or LE Feature (Synchronized Receiver role) is supported, otherwise excluded.

LE ISO Read Test Counters [5.2], LE ISO Receive Test [5.2]


**C.47** - C.47: Mandatory if LE Feature (Connected Isochronous Stream - Central), or LE Feature (Connected Isochronous Stream - Peripheral), or LE Feature (Isochronous Broadcaster), or LE Feature (Synchronized Receiver role) is supported, otherwise excluded.

LE ISO Test End [5.2], LE Remove ISO Data Path [5.2], LE Setup ISO Data Path [5.2]


**C.50** - C.50: Optional if LE Feature (Connected Isochronous Stream - Central), or LE Feature (Connected Isochronous Stream - Peripheral), or LE Feature (Synchronized Receiver role) is supported, otherwise excluded.

LE Read ISO Link Quality [5.2]


**C.51** - C.51: Mandatory if LE Feature (LE Power Control Request) is supported, otherwise excluded.

LE Enhanced Read Transmit Power Level [5.2], LE Read Remote Transmit Power Level [5.2], LE Set Transmit Power Reporting Enable [5.2], LE Transmit Power Reporting (evt) [5.2]


**C.52** - C.52: Mandatory if LE Feature (LE Path Loss Monitoring) is supported, otherwise excluded.

LE Path Loss Threshold (evt) [5.2], LE Set Path Loss Reporting Enable [5.2], LE Set Path Loss Reporting Parameters [5.2]


**C.54** - C.54: Mandatory if LE Feature (Synchronized Receiver) is supported, otherwise optional.

LE BIGInfo Advertising Report (evt) [5.2]


**C.57** - C.57: Mandatory if LE Feature (Connection Subrating) is supported, otherwise excluded.

LE Set Default Subrate [5.3], LE Subrate Change (evt) [5.3], LE Subrate Request [5.3]


**C.58** - C.58: Mandatory if LE Feature (Channel Classification) is supported, otherwise excluded.

Read AFH Channel Assessment Mode [1.2], Write AFH Channel Assessment Mode [1.2]


**C.59** - C.59: Mandatory if the LE Controller supports Central role, otherwise excluded.

LE Create Connection [4.0]


**C.60** - C.60: Mandatory if the LE Controller supports Central role and LE Feature (LE Encryption), otherwise excluded.

LE Enable Encryption [4.0]


**C.61** - C.61: Mandatory if the LE Controller supports Peripheral role and LE Feature (LE Encryption), otherwise excluded.

LE Long Term Key Request (evt) [4.0], LE Long Term Key Request Negative Reply [4.0], LE Long Term Key Request Reply [4.0]


**C.62** - C.62: Mandatory if the LE Controller supports Central role or supports both Peripheral role and LE Feature (Connection Parameters Request Procedure), otherwise excluded.

LE Connection Update [4.0]


**C.63** - C.63: Mandatory if the LE Controller supports Scanning state and LE Feature (LL Privacy), otherwise excluded.

LE Directed Advertising Report (evt) [4.2]


**C.64** - C.64: Optional if the Controller supports transmitting packets, otherwise excluded.

LE Read Transmit Power [5.0]


**C.67** - C.67: Mandatory if LE Feature (Periodic Advertising with Responses - Advertiser) is supported, otherwise excluded.

LE Periodic Advertising Response Report (evt) [5.4], LE Periodic Advertising Sub­event Data Request (evt) [5.4], LE Set Periodic Advertising Subevent Data [5.4]


**C.68** - C.68: Mandatory if LE Feature (Periodic Advertising with Responses - Scanner) is supported, otherwise excluded.

LE Set Periodic Advertising Response Data [5.4], LE Set Periodic Sync Subevent [5.4]


**C.70** - C.70: Mandatory if the LE Controller supports LE Feature (LL Extended Feature Set), otherwise optional.

LE Read All Local Supported Features [6.0]


**C.71** - C.71: Mandatory if the LE Controller supports Connection State and LE Feature (LL Extended Feature Set), otherwise optional if the LE Controller supports Connection State, otherwise excluded.

LE Read All Remote Features [6.0]


**C.72** - C.72: Mandatory if the LE Controller supports the LE Read All Remote Features command, otherwise excluded.

LE Read All Remote Features Complete (evt) [6.0]


**C.73** - C.73: Mandatory if LE Feature (Decision-Based Advertising Filtering) is supported and the LE Controller supports Advertising State, otherwise excluded.

LE Set Decision Data [6.0]


**C.74** - C.74: Mandatory if LE Feature (Decision-Based Advertising Filtering) is supported and the LE Controller supports Scanning State, otherwise excluded.

LE Set Decision Instructions [6.0]


**C.75** - C.75: Mandatory if LE Feature (Channel Sounding) is supported, otherwise excluded.

LE CS Config Complete (evt) [6.0], LE CS Create Config [6.0], LE CS Procedure Enable [6.0], LE CS Procedure Enable Complete (evt) [6.0], LE CS Read Remote FAE Table [6.0], LE CS Read Remote FAE Table Complete (evt) [6.0], LE CS Read Remote Supported Capabilities [6.0], LE CS Remove Config [6.0], LE CS Security Enable [6.0], LE CS Security Enable Complete (evt) [6.0], LE CS Set Channel Classification [6.0], LE CS Set Default Settings [6.0], LE CS Set Procedure Parameters [6.0], LE CS Subevent Result Continue (evt) [6.0], LE CS Subevent Result (evt) [6.0], LE CS Test [6.0], LE CS Test End [6.0], LE CS Test End Complete (evt) [6.0]


**C.76** - C.76: Mandatory if LE Feature (Channel Sounding) and initiator role are supported, otherwise excluded.

LE CS Write Cached Remote FAE Table [6.0]


**C.78** - C.78: Mandatory if LE Feature (Monitoring Advertisers) is supported, otherwise excluded.

LE Add Device To Monitored Advertisers List [6.0], LE Clear Monitored Advertisers List [6.0], LE Enable Monitoring Advertisers [6.0], LE Monitored Advertisers Report (evt) [6.0], LE Read Monitored Advertisers List Size [6.0], LE Remove Device From Monitored Advertisers List [6.0]


**C.79** - C.79: Mandatory if LE Feature (Frame Space Update) is supported, otherwise excluded.

LE Frame Space Update [6.0], LE Frame Space Update Complete (evt) [6.0]


**C.80** - C.80: Mandatory if the LE Read Local P-256 Public Key command is supported, otherwise excluded.

LE Read Local P-256 Public Key Complete (evt) [4.2]


**C.81** - C.81: Mandatory if the LE Generate DHKey command is supported, otherwise excluded.

LE Generate DHKey Complete (evt) [4.2]


**C.82** - C.82: Mandatory if the LE Generate DHKey command is supported, otherwise optional.

LE Read Local P-256 Public Key [4.2]


**C.83** - C.83: Mandatory if LE Feature (UTP OTA mode) is supported, otherwise excluded.

LE Enable UTP OTA Mode [6.2]


**C.84** - C.84: Mandatory if LE Feature (UTP HCI mode) is supported, otherwise excluded.

LE UTP Receive (evt) [6.2], LE UTP Send [6.2]


**C.85** - C.85: Mandatory if LE Feature (Shorter Connection Intervals) is supported, otherwise excluded.

LE Connection Rate Change (evt) [6.2], LE Connection Rate Request [6.2], LE Read Minimum Supported Connection Interval [6.2], LE Set Default Rate Parameters [6.2]


**C.86** - C.86: Mandatory if LE Feature (LE Flushable ACL Data packets) is supported, otherwise excluded.

Read Automatic Flush Timeout [1.1], Write Automatic Flush Timeout [1.1]


**C.91** - C.91: ?

LE CS Set Default Security Requirements [6.3]


**C.92** - C.92: ?

LE CS Set Security Requirements [6.3]


**C.94** - C.94: Mandatory if the LE Create Connection or LE Extended Create Connection command is supported, otherwise excluded.

LE Create Connection Cancel [4.0]


**C.95** - C.95: Mandatory if the LE Request Peer SCA command is supported, otherwise excluded.

LE Request Peer SCA Complete (evt) [5.2]


**C.96** - C.96: Optional if the LE Controller supports Connection State, otherwise excluded.

Set Controller To Host Flow Control [1.1]


**C.97** - C.97: Mandatory if Advertising State is supported, otherwise excluded.

LE Read Advertising Physical Channel Tx Power [4.0], LE Set Advertising Data [4.0], LE Set Advertising Enable [4.0], LE Set Advertising Parameters [4.0]


**C.98** - C.98: Mandatory if Scanning State is supported, otherwise excluded.

LE Advertising Report (evt) [4.0], LE Set Scan Enable [4.0], LE Set Scan Parameters [4.0]


**C.107** - C.107: Mandatory if the Set Controller To Host Flow Control command is supported, otherwise excluded.

Host Buffer Size [1.1], Host Number Of Completed Packets [1.1]


**C.109** - C.109: Mandatory if the Set MWS Signaling command is supported, otherwise excluded.

Get MWS Transport Layer Configuration [CSA3], Set MWS Transport Layer [CSA3]


**C.145** - C.145: ?

Set Event Mask Page 2 [3.0 + HS]


**C.155** - C.155: ?

Authenticated Payload Timeout Expired (evt) [4.1], Read Authenticated Payload Timeout [4.1]


**C.156** - C.156: ?

Configure Data Path [5.2], Read Local Supported Codec Capabilities [5.2], Read Local Supported Controller Delay [5.2]


**[v1]E[v2]O** - 

Read Local Supported Codecs [CSA25.2]


**[v1]C.99[v2]O** - C.99: Mandatory if LE Generate DHKey command [v2] is supported, otherwise optional.

LE Generate DHKey [4.25.1]


**[v1]M[v2]C.222** - C.222: ?

LE Set Event Mask [4.06.3]


**[v1]M[v2]C.223** - C.223: ?

Read Local Supported Commands [1.26.3]


**[v1]C.3[v2]C.55** - C.3: Mandatory if the LE Controller supports Connection State, otherwise excluded.; C.55: Mandatory if LE Feature (Connected Isochronous Stream - Central), or LE Feature (Connected Isochronous Stream - Peripheral), or LE Feature (Isochronous Broadcaster) is supported, otherwise optional if the LE Controller supports Connection State, otherwise excluded.

LE Read Buffer Size [4.05.2]


**[v1]C.4[v2]C.56** - C.4: Mandatory if LE Feature (LE Encryption) is supported, otherwise excluded.; C.56: Optional if LE Feature (LE Encryption) is supported, otherwise excluded.

Encryption Change (evt) [1.15.3]


**[v1]C.9[v2]C.10** - C.9: Mandatory if LE Feature (LL Privacy) is supported, otherwise excluded.; C.10: Optional if LE Feature (LL Privacy) is supported, otherwise excluded.

LE Set Resolvable Private Address Timeout [4.26.1]


**[v1]C.16[v2]C.88** - C.16: Mandatory if LE Feature (Periodic Advertising) is supported and the LE Controller supports both Scanning State and Synchronization State, otherwise excluded.; C.88: Mandatory if LE Feature (Periodic Advertising with Responses - Scanner) is supported, otherwise optional if the LE Periodic Advertising Sync Established event [v1] is supported, otherwise excluded.

LE Periodic Advertising Sync Established (evt) [5.05.4]


**[v1]C.18[v2]C.67** - C.18: Mandatory if LE Feature (Periodic Advertising) is supported and the LE Controller supports Advertising State, otherwise excluded.; C.67: Mandatory if LE Feature (Periodic Advertising with Responses - Advertiser) is supported, otherwise excluded.

LE Set Periodic Advertising Parameters [5.05.4]


**[v1]C.20[v2]C.67** - C.20: Mandatory if LE Feature (Extended Advertising) is supported and the LE Controller supports Initiating State, otherwise excluded.; C.67: Mandatory if LE Feature (Periodic Advertising with Responses - Advertiser) is supported, otherwise excluded.

LE Extended Create Connection [5.05.4]


**[v1]C.21[v2]C.87** - C.21: Mandatory if LE Feature (Periodic Advertising) is supported and the LE Controller supports Synchronization State, otherwise excluded.; C.87: Mandatory if LE Feature (Periodic Advertising with Responses - Scanner) is supported, otherwise optional if the LE Periodic Advertising Report event [v1] is supported, otherwise excluded.

LE Periodic Advertising Report (evt) [5.05.4]


**[v1]C.24[v2]C.69** - C.24: Mandatory if the LE Controller supports Connection State and either LE Feature (LL Privacy) or LE Feature (Extended Advertising) is supported, otherwise optional if the LE Controller supports Connection State, otherwise excluded.; C.69: Mandatory if LE Feature (Periodic Advertising with Responses - Advertiser) or LE Feature (Periodic Advertising with Responses - Scanner) is supported, otherwise excluded.

LE Enhanced Connection Complete (evt) [4.25.4]


**[v1]C.35[v2]C.89** - C.35: Mandatory if LE Feature (Periodic Advertising Sync Transfer – Recipient) is supported, otherwise excluded.; C.89: Mandatory if LE Feature (Periodic Advertising with Responses - Scanner) is supported, otherwise optional if the LE Periodic Advertising Sync Transfer Received event [v1] is supported, otherwise excluded. C.91 Optional if LE Feature (Channel Sounding) is supported, otherwise excluded. C.92 Mandatory if the LE CS Set Default Security Requirements command is supported, otherwise excluded.

LE Periodic Advertising Sync Transfer Received (evt) [5.15.4]


**[v1]C.65[v2]C.66** - C.65: Mandatory if LE Set Extended Advertising Parameters command [v2] is supported, otherwise mandatory if LE Feature (Extended Advertising) is supported and the LE Controller supports Advertising State, otherwise excluded.; C.66: Mandatory if LE Feature (Advertising Coding Selection) is supported, otherwise optional if LE Feature (Extended Advertising) is supported and the LE Controller supports Advertising state, otherwise excluded.

LE Set Extended Advertising Parameters [5.05.4]


**[v1]C.75[v2]C.48** - C.75: Mandatory if LE Feature (Channel Sounding) is supported, otherwise excluded.; C.48: Mandatory if LE Feature (Channel Sounding Enhancement #1) is supported, otherwise optional if LE Feature (Channel Sounding) is supported, otherwise excluded.

LE CS Read Local Supported Capabilities [6.06.3], LE CS Read Remote Supported Capabilities Complete (evt) [6.06.3], LE CS Write Cached Remote Supported Capabilities [6.06.3]


**[v1] C.49[v2] C.77** - C.49: Mandatory if LE Feature (Connected Isochronous Stream - Central), or LE Feature (Connected Isochronous Stream - Peripheral), or LE Feature (Connection Subrating), or LE Feature (Advertising Coding Selection), or LE Feature (Channel Sounding) is supported, otherwise optional.; C.77: Mandatory if LE Feature (Shorter Connection Intervals) is supported, otherwise optional if the LE Set Host Feature command [v1] is supported, otherwise excluded.

LE Set Host Feature [5.26.0]


**[v1] C.38[v2] C.159** - C.38: Mandatory if LE Feature (Connected Isochronous Stream - Central) or LE Feature (Connected Isochronous Stream - Peripheral) is supported, otherwise excluded.; C.159: ?

LE CIS Established (evt) [5.2Erratum 18552]


**[v1]C.2[v2]C.13[v3]C.30** - C.2: Mandatory if the LE Controller supports receiving packets, otherwise excluded.; C.13: Mandatory if LE Feature (LE 2M PHY) or LE Feature (LE Coded PHY) or LE Feature (Stable Modulation Index - Receiver) is supported, otherwise optional if the LE Controller supports receiving packets, otherwise excluded.; C.30: Mandatory if LE Feature (Connection CTE Request) or LE Feature (Connectionless CTE Receiver) is supported, otherwise optional if the LE Controller supports receiving packets, otherwise excluded.

LE Receiver Test [4.05.05.1]


**[v1]C.1[v2]C.12[v3]C.29[v4]C.53** - C.1: Mandatory if the LE Controller supports transmitting packets, otherwise excluded.; C.12: Mandatory if LE Feature (LE 2M PHY) or LE Feature (LE Coded PHY) or LE Feature (Stable Modulation Index - Transmitter) is supported, otherwise optional if the LE Controller supports transmitting packets, otherwise excluded.; C.29: Mandatory if LE Feature (Connection CTE Response) or LE Feature (Connectionless CTE Transmitter) is supported, otherwise optional if the LE Controller supports transmitting packets, otherwise excluded.; C.53: Mandatory if LE Feature (LE Power Control Request) is supported, otherwise optional if the LE Controller supports transmitting packets, otherwise excluded.

LE Transmitter Test [4.05.05.15.2]


**O** - Optional

Data Buffer Overflow (evt) [1.1], Hardware Error (evt) [1.1], Set Ecosystem Base Interval [5.2], Set External Frame Configuration [CSA3], Set MWS Channel Parameters [CSA3], Set MWS Scan Frequency Table [CSA3], Set MWS Signaling [CSA3]

