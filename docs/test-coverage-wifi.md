# Wi-Fi spec test coverage: stock control results

`tools/conformance_wifi.py --chip <chip> <images>` run on the stock ESP-IDF v5.4.4 examples (getting_started/station,
station with an empty passphrase, getting_started/softAP, scan; built by `tools/wifi_reference_images.sh`), the `sim` simulator
0.11.0 (build 2a91e8b2), 2026-12-02. Verdicts come from the Wi-Fi medium's pcap only. A row the stock control fails is
`control-fails`: not judgeable against the open firmware until explained. Model run, not silicon evidence.

| ID | rung | ESP32-C3 | ESP32-S3 | observation (C3; S3 where it differs) |
|---|---|---|---|---|
| TX-1 | R1 | pass | pass | 18 frames |
| TX-2 | R1 | pass | pass | 17 frames to AP |
| RX-1 | R1 | pass | pass | C3: 2916 us; S3: 2603 us |
| ACK-1 | R2 | not-reached | not-reached | not on the medium pcap: no ACK/control frames are logged (sim gap W1) |
| ACK-2 | R2 | not-reached | not-reached | no DUT retransmission on air under medium loss (sim gap W4) |
| ACK-3 | R2 | not-reached | not-reached | no DUT retransmission on air under medium loss (sim gap W4) |
| SCAN-1 | R3 | pass | pass | 11 Probe Requests |
| SCAN-2 | R3 | pass | pass | 11 of 11 |
| SCAN-3 | R3 | not-reached | not-reached | the scripted AP always answers probe requests; no knob to stay silent (sim gap W3) |
| SCAN-4 | R3 | pass | pass | 1 of 1 |
| AUTH-1 | R4 | pass | pass | 1 Authentication frames |
| ASSOC-1 | R4 | pass | pass | 1 requests |
| ASSOC-2 | R4 | pass | pass | no Class 3 frames; AP did not answer |
| ASSOC-3 | R4 | pass | pass | re-associated |
| DATA-1 | R5 | pass | pass | 8 Data frames |
| DATA-2 | R5 | pass | pass | 8 MSDUs |
| DATA-3 | R5 | pass | pass | 6 ARP, 2 UDP |
| DATA-4 | R5 | pass | pass | 10.0.2.15 |
| HS-1 | R6 | pass | pass | key info 0x010a |
| HS-2 | R6 | pass | pass | MIC verified |
| HS-3 | R6 | pass | pass | key info 0x030a, MIC verified |
| HS-4 | R6 | pass | pass | no msg 4, no protected Data |
| CCMP-1 | R6 | pass | pass | 8 protected |
| CCMP-2 | R6 | pass | pass | 8 PNs increasing |
| AP-1 | R7 | pass | pass | C3: BI 102400 us, gaps 101830..102957 us; S3: BI 102400 us, gaps 101908..103016 us |
| AP-2 | R7 | pass | pass | cap 0x0431, ssid b'openradio-ap', ch 01, rsne 0100000fac040100000fac040100000fac08c000 |
| AP-6 | R7 | control-fails | control-fails | C3: 33 of 33 beacons off; Timestamps [0, 0, 0]; S3: 31 of 31 beacons off; Timestamps [0, 0, 0] |
| AP-3 | R7 | not-reached | not-reached | no Python station peer exists (sim gap W2) |
| AP-4 | R7 | not-reached | not-reached | no Python station peer exists (sim gap W2) |
| AP-5 | R7 | not-reached | not-reached | no Python station peer exists (sim gap W2) |

ESP32-C3: 22 pass, 1 control-fails, 7 not-reached of 30.

ESP32-S3: 22 pass, 1 control-fails, 7 not-reached of 30.

## Simulator gaps (rows not-reached or control-fails because of the sim, not the firmware)

- **W1** The Wi-Fi medium pcap carries no control frames (Ack, RTS/CTS); no Ack appears for any unicast frame in
  any run, so SIFS timing (ACK-1) cannot be observed.
- **W2** There is no Python station peer: `Wireless.ScriptedWiFiPeer` is AP-only (attributes `Ssid`, `Passphrase`,
  `Channel`, `Security` open|wpa2|wpa3, `mac`; hooks `on_assoc`, `on_frame`, `on_handshake_done`; ctx `deauth`,
  `beacon_loss`, `wrong_password`, `set_rssi`). The medium's `station:` is in-engine (Rust), which this suite may not
  use as a peer. AP-3/4/5 wait on it.
- **W3** The scripted AP cannot be told to ignore Probe Requests, so passive scanning (SCAN-3) cannot be isolated.
  There is also no raw-frame TX from a Python peer (`ctx` has no send), so no crafted/malformed frame tests.
- **W4** `impairment: {rules: [{kind: loss, probability: 0.2}]}` with `seed: 1` is accepted but produces no MAC
  retransmission: the loss run's pcap has the same frames as the unimpaired run (100 vs 102 records, 0 repeated
  (TA, SN) pairs). Retry behaviour (ACK-2/3) is unobservable.
- **W5** Beacons the ESP32-C3 and ESP32-S3 softAP send carry Timestamp = 0 in every beacon (33 C3, 31 S3; on
  silicon the MAC writes the TSF into the field at transmit). AP-6 is control-fails on both chips for this reason.
- The Wi-Fi peer `ctx` has no `now_us`, and `--frames` does not log Wi-Fi; the pcap (`media[].pcap`) is the only
  timed air log. Its timestamps are microseconds; whether they mark frame start or end is undocumented.

Logs, pcaps and scenarios of this run: `~/dev/simantic/esp32-open-ble-captures/2026-12-02/wifi-tests/` (not in the repo).
