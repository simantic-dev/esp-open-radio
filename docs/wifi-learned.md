# Wi-Fi MAC: what the real boards taught us, and which simulator test pins each fact

Every row is one fact with its source class. Raw silicon output is in `docs/reference/`; the write-up is in
`docs/measured-behaviour.md` (E174, E189-E192, E200, E202-E207). `tools/wifi_silicon_checks.py` runs the rows marked
**test** on the simulator with the expected value taken from silicon; a mismatch is a simulator bug, never a test edit.
Source class: `silicon` = read on a board, `sim` = seen only in the simulator. Offsets are from the block base (S3/C3 `0x60033000`, C6/C5 `0x600a4000`,
S31 `0x20104000`).

## 1. Confirmed on silicon

| # | Chip | Fact | Evidence | Test |
|---|------|------|----------|------|
| S1 | S3 | 243 words of the block accept writes; masks e.g. `+0xc30/34/38` `1fa8ffff`, `+0xca8` `00ff07ff`, `+0xcb0` `000007ff`, `+0xccc/+0xd04` `ff3fffff`, `+0x088` `000fffff` | `e204-s3-wifi-mac-masks.txt` | `sim_wifi_mac.py` MASKS (`--masks`) |
| S2 | C6, C5, S31 | writable words: 319 (C6), 338 (C5), 355 (S31) | `e203/e202-*-masks.txt`, `e189-s31-wifi-mac.txt` | `sim_wifi_mac.py` (C6, C5, S31) |
| S3 | S3 | interrupt: raw `+0xc38`, enable `+0xc34`, masked `+0xc3c` (read-only, writes ignored), clear `+0xc40`; all mask `1fa8ffff`; with enable 0 the masked word is 0 | `e204-s3-wifi-mac-slots.txt:18-27`, E204 text | **test** INT-1..3 |
| S4 | S3 | `+0xc30` takes the same mask but did not gate `+0xc3c` | E204 text | not observable alone (see INT-2) |
| S5 | S3, C3 | bit 21 alone in the idle slot word `+0xcd0` (no descriptor) sets cause bit 19 (`0x80000`) of `+0xc38` and bit 23 of `+0xca8`: an idle-queue event, NOT a transmit. Same poke into `+0xd08` (queue 0) does nothing | `e204-s3-wifi-mac-slotbit.txt:88-91`, `slots.txt:14-17`; open-mac#6 `docs/silicon/e220-s3-openmac-assoc.txt`, `e221-c3-openmac-assoc.txt` runs `e204_poke`/`poke_queue0` | **test** SLOT-1 |
| S6 | S3, C3 | bit 31 or 30 alone in an idle word: no cause, no status. `0xc0000000` in PLCP0 after descriptor `|0x00400000` + PLCP1/PLCP2/duration IS the transmit trigger | `e204-s3-wifi-mac-slots.txt:6-13`; open-mac#6 `docs/silicon/e220-s3-openmac-assoc.txt`, `e221-c3-openmac-assoc.txt` | **test** SLOT-2 |
| S7 | S3 | cause bit 19 is cleared by writing `+0xc40`; writing `+0xc3c` does not | `e204-s3-wifi-mac-slots.txt:15-21` | **test** SLOT-3 |
| S8 | S3 | eight slots, trigger words `+0xcd0+8n`; slot n sets bit 23-n of `+0xca8` (cumulative `00800000` ... `00ff0000`); slot 1 also raises `+0xc38` bit 26 | `e204-s3-wifi-mac-follow.txt` WRITE `+0xcd0..+0xd08` | **test** SLOT-4 (bit 26 not checked) |
| S9 | S3 | `+0xca8` is writable (`00ff0000` reads back); writing the bits to `+0xca4` clears it; `+0xcac` reads 0 | `e204-s3-wifi-mac-slots.txt:19-23` | **test** SLOT-5 |
| S10 | S3 | RX list: `+0x088` follows the base; `+0x08c` keeps the first base after a reset (bit 4 of `+0xc00`, value `00011114`), `+0x090/094` stay 0 | `e206-s3-fw-rx-list.txt` | **test** RXL-1 |
| S11 | C6 | same RX list behaviour at `+0x084..+0x090` | `e206-c6-fw-rx-list.txt` | not run (no C6 poke image in CI yet) |
| S12 | C5 | RX list differs: `+0x084` and `+0x090` follow the base, `+0x088/08c` stay 0 | `e206-c5-fw-rx-list.txt` | not run (C5 needs IDF 5.5) |
| S13 | S3, C5 | slot config word (`+0xccc` S3, `+0xcf8` C5): bits 0-11 set = no cause and no status on trigger; bits 24-27 change only the flag bits | `e207-s3-slot-bits.txt`, `e207-c5-slot-bits.txt` | needs timing; not run |
| S14 | S3, C5 | with config low bits set the trigger raises no cause at once; cause `04000000` appears 0.1-1 s later (also with PHY off) | `e207-s3-slot-pending.txt`, `e207-c5-slot-pending.txt` | needs timing; not run |
| S15 | S31 | slot words `+0xd00+0x10n` set `+0xc44` bit 19 and `+0xcb4` bit 23-n; `+0xcb0` clears the status, `+0xc4c` the cause; pairs `+0xc2c&+0xc30 -> +0xc34`, `+0xc40&+0xc44 -> +0xc48` | `e190`, `e191`, `e192-s31-wifi-mac*.txt` | S31 model needs `ESP32S31_ROM`; not run |
| S16 | C6, C5, S31 | the same mechanism as the S3: trigger bit 21, cause bit 19, status 23:16 in reverse slot order, W1C word beside the status | `e202/e203-*-slots.txt`, E204 text | not run (S3/C3 only here) |
| S17 | C6 | RX pointers move only if `+0x070`, `+0x07c`, `+0x080` are set; RF-test receive leaves the descriptors and buffers untouched | `e207-c6-rx-minimal-set.txt`, `rx-control.txt`, `rx-live.txt` | not observable (RF test) |
| S18 | S3, C6, C5 | RF-test pairs: C6<->S3 receive (229/229, 197/197); C5 receives nothing from either | `e207-rftest-pairs.txt` | not observable in sim |
| S19 | C5 | time-varying words in the modem window (`600a30bc`, `600a4e28`, `600ad800`, ...) | `e200-c5-fw.txt` | excluded from masks/follow runs |

## 2. Sim only

| # | Chip | Observation | Evidence |
|---|------|-------------|----------|
| M1 | C3, S3 | stock station/softAP control images: 22 pass, 7 not-reached, 1 FAIL of 30 rows; FAIL = AP-6, beacon Timestamp is 0 | `captures/2026-12-02/wifi-tests/esp32{c3,s3}-control.txt` |
| M2 | C3, S3 | not-reached rows: W1 to W3 are gaps of the tool since sim 0.11.6 and 0.12.0 (Ack frames are logged; the peer can be a station and a silent AP), W4 is open (no frame on the pcap twice under loss) | same files |
| M3 | C3 | with the open MAC, a slot trigger frees slot 0 and the TX-done path runs (112 "slot 0 is now free" in a 6 s run); C3 sim reset values `+0xc38=0500463f`, `+0xc34=01a879e0` | `openmac/c3/tx-run3.log`, `tx-dbg1.log`, `tx-experiment.patch` |
| M4 | C3 | open MAC associates and exchanges frames in the sim | `openmac/c3/assoc-run1.log` |
| M5 | ESP32 | open MAC on the original ESP32: 60 unhandled bus writes (e.g. `0x60033d38`), illegal-instruction panics | `openmac/esp32/main-run.log` |
| M6 | S3, C3 | block with no Wi-Fi driver running is passive storage (see section 3): masks 1023 writable words vs 243 on silicon | `wifi_silicon_checks.py` log, `sim_wifi_mac.py` |

## 3. First simulator results (sim 0.11.0)

See the PR description for the table. Summary: on a poke image with no Wi-Fi driver the sim's S3 and C3 blocks behave as plain
storage, so every row of section 1 marked **test** is a mismatch; the open-MAC runs (M3) show the model does act once a driver
programs it, so the checks should be re-run with the driver started once the driver case is wired (follow-up).


Note (2026-12-05): C3 TX-done cause/status match the S3, but open-mac on a C3 rev v0.4 put no frame on air (C6 promiscuous saw none), so on C3 "TX done" does not prove emission.