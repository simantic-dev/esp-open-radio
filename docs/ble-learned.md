# Bluetooth LE: what the real boards taught us, and which simulator test pins each fact

Same layout as `docs/wifi-learned.md`. Raw silicon output is in `docs/reference/`; the write-up is in
`docs/measured-behaviour.md` (E-numbers below). `tools/ble_silicon_checks.py` runs the rows marked **test** on the simulator
with the expected value read from the capture file; a mismatch is a simulator bug, never a test edit.
Source class: `silicon` = read on a board and kept as a capture file, `sim` = seen only in the simulator, `blob-only` = from the
vendor controller or public maps, never read on a board. Facts that were measured but whose raw output was not kept are in
section 4: they are not claimed as silicon here until a capture exists. Core base `0x60031000` (C3 and S3).

## 1. Confirmed on silicon (capture file in the repo)

| # | Chip | Fact | Evidence | Test |
|---|------|------|----------|------|
| S1 | C3 | after the BT domain is powered and de-isolated (`RTC_CNTL_DIG_PWC` bit 11, `DIG_ISO` bit 22 cleared) and the LP clock set to XTAL/40, the core reads: VERSION `+0x004` `09001b00`, RWBLECONF `+0x008` `0f22d0b0`, INTCNTL `+0x00c` `0060003f`, `+0x048` `0003fff7`, `+0x0f8` `00000211`, `+0x150` `00000010` and 12 more non-zero reset words | `e59-core-reset-values.txt` (core rows below `+0x200`) | **test** (18 words) |
| S2 | C3 | the block at `0x60035000`, same state: static words `+0x024` `024e01ff`, `+0x028` `b0000000`, `+0x02c` `2`, `+0x030/03c/048/054` `64`, `+0x080` `7ff`, `+0x084` `3202`, `+0x094` `4` | `e59-core-reset-values.txt`; the same values in the AFTER_INIT column of `e58-silicon-bb-defaults.txt` | **test** (10 words) |
| S3 | C3 | the vendor controller changes `0x60035084` `3202 -> 0c003c03`, `0x60035098` `0 -> 06400000`, `0x6003509c` `0 -> 00140064` at `esp_bt_controller_enable` | `e58-silicon-bb-defaults.txt` (AFTER_INIT / AFTER_ENABLE) | needs the vendor controller; not run |
| S4 | C3 | the baseband block `0x60011000` has non-zero defaults after `esp_bt_controller_init` (e.g. `+0x00c` `0199aea8`, `+0x020` `21c15545`), several change at enable | `e58-silicon-bb-defaults.txt` | needs the vendor controller; not run |
| S5 | C3 | the vendor's init walks `+0x0f8` through a 46-store table ending at `0x1221`; 266 core, 93 baseband, 7 `0x60035000` stores before the first advertising event | `e65-silicon-store-trace.txt`, `e67-silicon-store-trace.txt` (E65, E67) | not observable with poke (blob behaviour) |
| S6 | C3 | the blob read-modify-writes `+0x2c4/+0x2c8` as mapping entries are programmed (`0 -> 1 -> 3 -> ... -> 07fe007f`); exchange memory is at `((entry & 0x3ffff) << 2) | 0x3fc00000` | `e68-silicon-load-store-trace.txt`, `e67-silicon-store-trace.txt` (E67, E68) | not observable with poke |
| S7 | C3 -> S3 | our firmware's ADV_IND received by a stock S3 scanner, payload byte for byte, 200 of 200 events completed | `e69-receiver-scan.txt` (E69) | air only; conformance ADV-1/ADV-4 cover the frame in sim |
| S8 | C3 | vendor and open images answered SCAN_REQ at the sniffer; the open image dropped weak (< -74 dBm) ones | `e99c-vendor-sniff.txt`, `e99c-open-sniff.txt`, `e99c-open-uart.txt` (E99c) | RSSI not modelled; not run |
| S9 | S3 | after `m b` and `p b` alone (fw/poke, no other writes), the core reads VERSION `+0x004` `09001b00`, RWBLECONF `+0x008` `0f22d0b0`, INTCNTL `+0x00c` `00e0003f` (C3 `0060003f`), `+0x048` `0003fff7`, `+0x0f8` `00000211`, `+0x178/+0x17c` `003f0f0f`/`0030f0f0` (same as C3), and the rest of the 100-word window; all 0 before bring-up | `e200-s3-core-reset-values.txt` (raw serial, rev v0.2, 2026-12-03) | **test** (197 words, 182 match sim 0.11.3) |
| S10 | S3 | the `0x60035000` block after the same bring-up: static words `+0x024` `024e01ff`, `+0x028` `b0000000`, `+0x02c` `2`, `+0x030/03c/048/054` `64`, `+0x080` `7ff`, `+0x084` `3202`, `+0x094` `4`, `+0x128` `001fe000`; `+0x09c` `0` | `e200-s3-core-reset-values.txt` | **test** (same rows as S9) |
| S11 | S3 | `0x60035000` is a free-running 1 MHz counter: `d 60035000 1 100` deltas 99307, 99939, 99808 (per 100 ms); `d 60035000 1 1000` deltas 999394, 1000461 (per 1 s); repeated `r` reads rise monotonically (`00123608` to `006a3d2d`) | `e201-s3-ble-counter.txt` (raw serial, 2026-12-04) | not tested (the value is a rate, not a reset word); C3 has the same rate in R2 but no raw log |
| S12 | S3 | `0x6003507c` changes on every read (`f7d7836b`, `4ebf3098`, `c4294cd1`): a random word, not a register | `e201-s3-ble-counter.txt` | not tested (random); skipped in both S3 checks |
| S13 | S3 | the core window `+0x000..+0x1fc` reads 0 for all 128 words before `m b`/`p b`; after them 19 words are non-zero, and every word matches the post-bring-up reads in e200 | `e202-s3-core-before-after.txt` (raw serial, full `r` before and after, per-word table) | **test** (127 power-on words, new pre-bring-up step; 16 sim mismatches, see M6) |
| S14 | S3 | the fw/poke bring-up alone (`m b`, `p b`) leaves `SYSTEM_BT_LPCK_DIV_INT` `0x600c0028` at `00000000` and `SYSTEM_BT_LPCK_DIV_FRAC` `0x600c002c` at `01001001` (both boot values); it does not write the BT low-power clock | `e203-s3-pwr-clk-at-enable.txt`, section 2 (poke) | **test** (9 words after bring-up: 4 match, 5 sim mismatches, see M6) |
| S15 | S3 | stock ESP-IDF 5.4.4 BT controller, probe app: `esp_bt_controller_init` writes the BT LP clock (`0x600c0028` `00000000` to `00000028`, `0x600c002c` `01001001` to `04001000`, the C3 R3 values) and clears `RTC_CNTL_DIG_PWC` `00020000` to `0` (bit 17, WIFI_FORCE_PD) and `RTC_CNTL_DIG_ISO` `10000080` to `00000080` (bit 28, WIFI_FORCE_ISO); BT bits 11 and 22 are already clear before init. `SYSCON_WIFI_CLK_EN` `0x60026014` goes `ffffdfdf` to `ff87d850` at init (XOR `0x78078f` = SYSTEM_WIFI_CLK_WIFI_BT_COMMON_M) and back to `ffffdfdf` at enable. At enable: `SYSCON_WIFI_BB_CFG` `0x6002600c` `0` to `10000000` (bit 28), `SYSTEM_PERIP_CLK_EN0` bit 28 (SYSTEM_APB_SARADC_CLK_EN) `0` to `1`, `SYSTEM_PERIP_RST_EN0` bit 28 (SYSTEM_APB_SARADC_RST) `1` to `0` | `e203-s3-pwr-clk-at-enable.txt`, section 1 (probe; words listed with header names) | not tested (needs the vendor controller). S3-only: on C3 the LP clock step is at enable (R3), on S3 it is at init |

## 2. Sim only

| # | Chip | Observation | Evidence |
|---|------|-------------|----------|
| M1 | C3 | conformance on the open controller (sim 0.11.3): 24 pass, 2 control-fails (ADV-5, CON-1), 7 not-reached (no central/initiator/ext-adv run), 23 skip | `esp32-open-ble-captures/2026-12-04/ble-esp32c3.txt` |
| M2 | S3 | same run: 25 pass, 1 FAIL (S3-1, own FeatureSet octets), 2 control-fails, 10 not-reached, 23 skip | `esp32-open-ble-captures/2026-12-04/ble-esp32s3.txt` |
| M3 | C3, S3, C5 | earlier conformance / LL brute / fault-matrix runs | `esp32-open-ble-captures/2026-11-30/`, `2026-12-01/{s3-tests,c5-tests}/` |
| M4 | C3 | with poke and the S1 bring-up, 16 of 28 S1/S2 words match silicon; `+0x178/+0x17c` and ten `0x60035000` words read 0 | `tools/ble_silicon_checks.py` (this PR) |
| M5 | S3 | the same checks with `m b` and `p b` only: 182 of 197 S3 words match silicon (sim 0.11.3); the 15 that differ: `0x6003100c` (sim `0060003f`), `0x60031178` and `0x6003117c` (sim 0), and 12 words of the `0x60035000` block that sim reads 0 (`+0x018` sim `0007e09e`, silicon 0; `+0x024/028/02c/030/03c/048/054/080/084/094/128`) | `tools/ble_silicon_checks.py` (this PR) |

## 3. Blob only (hypotheses)

| # | Chip | Claim | Source | Next step |
|---|------|-------|--------|-----------|
| B1 | C3, S3 | register names/offsets from the public RW-BLE map, incl. a possible -0x10 shift; `+0x024` (public BDADDRL) does not hold the device address | `docs/rw-ble-public-map.md`, `docs/rw-ble-registers.md` | per-register poke on a powered core |
| B2 | C3 | the vendor enable sequence (mapping entries `+0x204..`, `+0x2c4` bitmask) as recorded under emulation | `e55-enable-sequence.txt`, `e95-sim-m3-*-writes.txt` (emulated, not silicon) | compare against E67/E68 |

## 4. Measured, raw output not kept (re-capture before treating as silicon)

| # | Chip | Fact (from the E-text) | Where described |
|---|------|------------------------|-----------------|
| R1 | C3 | core window reads all 0 before bring-up, also after power-domain + BT clocks + `esp_phy_enable` | measured-behaviour.md, "0x60031000" experiments |
| R2 | C3 | `0x60035000` is a 1 MHz free-running counter (the BT LP clock), repeated at `+0x400/+0x800/+0xc00`; `+0x3f8` `02001141` | "is 0x60035000 a free-running counter". S3 now proven (S11, e201); the C3 raw log is still not kept |
| R3 | C3 | `DIG_PWC` `0x800 -> 0`, `DIG_ISO` `00400080 -> 00000080`, `BT_LPCK_DIV_INT` `0 -> 0x28`, `_FRAC` `01001001 -> 04001000` at controller enable | "what does the vendor controller enable". The S3 analogue is S15 (the LP clock step there is at init, and the bits are the S3's WIFI and BT bits) |
| R4 | S3 | same core address and VERSION `09001b00` as the C3 (rev v0.2); no BT LP-clock registers | `docs/chips.md` (E162, E169). The VERSION part is S9. The "no BT LP-clock registers" part is wrong: `SYSTEM_BT_LPCK_DIV_*` at `0x600c0028/2c` exists and is written at init (S15, e203) |
| M6 | S3 | round 2 checks (sim 0.11.3, 297 of 333 pass): power-on, 16 of 127 words differ (sim non-zero, silicon 0): `60031004` (sim `09001b00`), `60031008` (`0f22d0b0`), `6003100c` (`0060003f`), `60031048` (`0003fff7`), `60031070` (`2`), `60031078` (`c8000100`), `6003107c` (`e400e400`), `600310e0` (`01fe0096`), `600310f8` (`211`), `60031124` (`10001`), `60031148` and `60031150` (`10`), `60031160` (`300000dc`), `60031184`, `600311a4`, `600311c4` (`000a0000`); after bring-up, 5 of 9 e203 words differ: `600c002c` (sim `01000000`), `60008094` (sim `00030d40`), `6002600c` (sim `f7339f7a`), `60026014` (sim `00fb9fcf`), `60026018` (sim `1f4f3f94`); the 15 e200 words of M5 are unchanged | `tools/ble_silicon_checks.py` run on sim 0.11.3, `fw/poke` S3 ELF; output kept in the PR body, not in the repo |
