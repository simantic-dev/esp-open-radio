# Tools

Host-side scripts and the bench firmware they drive. Run them from the repository root unless a script says otherwise.
This is an index only: the files sit in one flat folder because they import each other by name.

## Python packages

Most simulator and analysis scripts use only the Python standard library. The third-party packages used by the bench,
sniffer, phone and trace tools are listed in `requirements.txt` (`pip install -r tools/requirements.txt`). Several are
only needed by a few scripts:

| Package | Used by |
|---|---|
| `pyserial` | Serial console, sniffer and `fw/poke` drivers (`air_cap.py`, `cap.py`, `fw_poke.py`, `run_cycles.py`, `silicon_conformance.py`, `sniff.py`, `sniff_follow.py`, `trace/e235_s31_conn.py`, `trace/e57_bisect.py`, and scripts importing `trace/pair.py`). |
| `esptool` | Download-mode register pokes (`phy_poke.py`, `trace/e245_example.py`), flash bisecting (`trace/e57_bisect.py`), and image-merging/flashing shell scripts (already included in an activated ESP-IDF Python environment). |
| `bleak` | Host Bluetooth central/scanner scripts (`mac_gatt_read.py`, `run_cycles.py`, `phone/mac_sheet.py`, `trace/e218_scan.py`, `trace/e219_adv.py`, `trace/e220_conn.py`, `trace/e235_s31_conn.py`). |
| `cryptography` | Only three CCM/CCMP trace checks (`trace/e257_ccm.py`, `trace/e257_mic.py`, `trace/e266_ccmp_check.py`). |
| `bumble[android]` | Only `phone/android_bridge.py` (`phone/run.sh android`, bridging onto the Android Emulator's netsim radio). |
| `logic2-automation` | Only `saleae_capture.py` (Saleae Logic 2 Automation server). |

## Sniffer and on-air capture

| File | What it does |
|---|---|
| `air_cap.py` | Reset boards, then log their consoles and a Pico 2 W Wi-Fi sniffer side by side, host-timestamped. |
| `air_profile.py` | usage: air_profile.py LABEL=glob [LABEL=glob ...] (sniff_follow.py jsonl captures; side-by-side air profile, E156) Per controller (label). |
| `cap.py` | usage: cap.py PORT SECS OUT -- reset the board (RTS), record its console with timestamps for SECS. |
| `evcap_decode.py` | usage: evcap_decode.py C3LOG [SNIFF.jsonl] [--ctx N=4] [--classify] [--rxt] --rxt. |
| `saleae_agg.py` | usage: saleae_agg.py DIR [--loss run1,run2 ...] (DIR holds mark-<id>.csv (Saleae export), mark-<id>.jsonl (sniffer), mark-<id>.c3 per run; the runs listed in -- |
| `saleae_capture.py` | usage: saleae_capture.py OUT.csv SECONDS [RATE_HZ=100000000] [CHANNELS=5,6,7] Timed digital capture through the Logic 2 Automation server (Preferences > Automat |
| `saleae_events.py` | usage: saleae_events.py DIGITAL.csv [--sniff SNIFF.jsonl] [--jsonl OUT.jsonl] [--ev CH=7 --rx CH=6 --an CH=5] Turns a Saleae Logic 2 digital export (transitions |
| `sn_reuse.py` | Find every place where the DUT's PDU was not acknowledged and its next PDU is not a retransmission (Core Spec Vol 6 Part B 4.5.9), with the frames around it. |
| `sniff.py` | Minimal nRF Sniffer for BLE client -- no Wireshark needed. |
| `sniff_follow.py` | Follow one advertiser with the nRF Sniffer and decode the connection. |
| `sniffed_judge.py` | Judge the BLE conformance rows the C6-central runner could not see, from nRF Sniffer captures (tools/sniffed_run.py). |
| `sniffed_links.py` | Per-link table of a follow capture (tools/sniff_follow.py / sniffed_stress.py). |
| `pcap_filter.py` | Keeps only our own boards in a BLE capture, so no bystander's device is published; `--check` is run by the host tests. |
| `sniffed_pcap.py` | sniff_follow.py JSONL capture -> pcap (LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR = 256) for Wireshark. |
| `sniffed_run.py` | Run tools/silicon_conformance.py's scripted C6 central against a DUT while the nRF Sniffer records the air. |
| `sniffed_stress.py` | Sniffed run of a tools/bench/c6_central bench mode (BENCH_MODE 1 stress, 2 traffic, 3 probes) against a DUT. |
| `violation_context.py` | usage: violation_context.py CAPTURE.jsonl [N=3] -- for each spec_check R1 / R3 violation, print the frames of the N events before and after it. |

## Simulator runs

| File | What it does |
|---|---|
| `coverage.py` | Spec test coverage. |
| `fault_matrix.py` | Blind BLE fault matrix. |
| `gate.sh` | The only gate: build the controller image and boot it in the simulator. |
| `ll_brute.py` | Brute-force BLE link layer cases, enumerated from Core 6.0 Vol 6 Part B (not from any implementation). |
| `reference_images.sh` | Build the stock Espressif reference images tools/ll_brute.py judges itself against. |
| `silicon_vs_sim.py` | Show where the simulator differs from recorded silicon, per chip and per requirement. |
| `sim_central.sh` | Our central on the simulator. |
| `sim_central_link.py` | Our controller as central against stock bleprph or our own peripheral: connect, read, change the timing, pair, reconnect with the bond. |
| `sim_central_exerciser/` | Simulator central exerciser |
| `sim_faults.py` | The simulator findings of E173 as regression cases. |
| `sim_frames_to_capture.py` | usage: sim_frames_to_capture.py REC_DIR/frame.jsonl OUT.jsonl [MASTER_MACHINE] Turns the BLE frames of a simulator `--record` run into the capture format of too |
| `phone/run.sh` | The phone test sheet against an image in the simulator, from a surface: `host` (a script), `ios` (CoreBluetooth in the iOS Simulator) or `android` (the Android Emulator's Bluetooth stack). |
| `phone/mac_sheet.py` | The same sheet over the air against a real board, from this Mac's Bluetooth (needs bleak). |
| `c5_sim_image.py` | Join the ESP32-C5's boot ROM to a flash image, so that the simulator can boot it. |
| `gen2_images.sh` | Build the ESP32-C5 and C6 images tools/conformance_c5.py and tools/sim_faults.py run: ours and Espressif's. |
| `sim_images.sh` | Build the images tools/sim_faults.py and tools/conformance.py run. |
| `sim_regress.sh` | The sim gate: our default nimble-peripheral image against the stock ESP32-S3 central (tools/bench-central) on the simulator, as the simulator's fixture repository fixture tes |
| `sim_smoke_test.sh` | Pre-flight for the hardware lane. |
| `sim_wifi_mac.py` | Does the simulator's Wi-Fi MAC register block behave like the chip's? |
| `soak_sim.sh` | Sim soak: tools/soak_sim.sh <config e.g. |

## Conformance and specification checks

| File | What it does |
|---|---|
| `conformance.py` | Blind BLE controller conformance. |
| `conformance_c5.py` | ESP32-C5 conformance. |
| `conformance_peer.py` | The air-side stimulus of tools/conformance.py. |
| `conformance_wifi.py` | Blind Wi-Fi conformance: our station (`fw/openwifi`) and Espressif's driver against the same 802.11 requirements. |
| `openwifi_images.sh` | Build our Wi-Fi station for tools/conformance_wifi.py. |
| `mac_gatt_read.py` | Mac side of M6: scan for OPENBLE-NIMBLE, connect, discover, read the characteristic. |
| `peers.py` | Poke a BLE controller ELF by hand with one of the link-layer test peers (table. |
| `run_cycles.py` | usage: run_cycles.py PORT N LOG OUT -- serial log (bounded, timestamped) + N Mac cycles + adv check. |
| `silicon_conformance.py` | Run the BLE conformance requirements on silicon. |
| `silicon_kit.sh` | Build the four images the silicon test plan (docs/silicon-test-plan.md) flashes and write them, with the esptool commands, to an output directory. |
| `soak_sil.sh` | Silicon soak: tools/soak_sil.sh <first-run-number> <runs-per-config> 8 configurations (interval 7.5/15/30/50 ms x encryption on/off) of tools/bench-central buil |
| `spec_check.py` | usage: spec_check.py CAPTURE.jsonl [...] (captures from tools/sniff_follow.py, data frames only are used) Checks the slave's behaviour against Core Spec Vol 6 P |
| `verify_no_bt_link.sh` | Confirms no vendor BT controller code made it into the final binary -- map-file inspection only, never opens the vendor libraries' contents (see CONTRIBUTING.md). |

## Register measurement

| File | What it does |
|---|---|
| `ble_silicon_checks.py` | Silicon facts about the ESP32-C3 Bluetooth LE core (0x60031000) and the block beside it (0x60035000) as simulator tests. |
| `datasheet.sh` | Render a docs/*.md register document as a stamped PDF. |
| `fw_poke.py` | Host side of fw/poke. |
| `phy_poke.py` | Poke the ESP32-C3's radio registers from the host, chip in download mode, no firmware (issue #52). |
| `wifi_checks/` | Folder of l-t.yaml, uart_driver.py |
| `wifi_reference_images.sh` | Build the stock Wi-Fi control images tools/conformance_wifi.py judges itself against. |
| `wifi_silicon_checks.py` | Silicon facts about the S3/C3-layout Wi-Fi MAC block (base 0x60033000) as simulator tests. |

## Bench firmware (projects flashed onto a second board)

| File | What it does |
|---|---|
| `bench/` | Folder of c3_bt_enable_regs, c6_central, s3_bt_enable_regs |
| `bench-central/` | S3 test central for esp-open-radio. |
| `bench-extscan/` | S3 extended scanner for esp-open-radio (M10). |
| `bench-s3-periph/` | S3 test peripheral for esp-open-radio (M11). |
| `stock-bench-periph/` | CONTROL ARM for E134 (a source for the comparison only, never linked into the open controller; same precedent as tools/stock-extadv). |
| `stock-extadv/` | Instrument check for M10. |

## Analysis for single log entries

| File | What it does |
|---|---|
| `e134_pairs.py` | usage: e134_pairs.py DIR -- reads DIR/b<N>-c3.log (trace build console), b<N>-sn.jsonl (tools/sniff_follow.py), b<N>-s3.log. |
| `e147_analyze.py` | usage: e147_analyze.py q1/q2/q3 C3LOG [C3LOG...] (each .jsonl sits next to its log; E147+ tables) q1. |
| `e89_csa2_check.py` | spec sample (Core Vol 6 Part C 3.1). |
| `e89_snapdiff.py` | Diffs the register and Exchange Memory snapshots of log entry E89. |
| `trace/` | Folder of e213_cmd_bits.py, e213_cmd_effects.py, e213_follow.py, e213_live.py, e213_mac_table.py, e213_rx_hunt.py |
