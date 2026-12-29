# Wi-Fi spec test coverage

`tools/conformance_wifi.py --chip <chip> <images>` on the `sim` simulator. Verdicts come from the Wi-Fi medium's pcap only.
Model runs, not silicon evidence.

## Stock control: Espressif's driver on the ESP32-C3 and S3

The stock ESP-IDF v5.4.4 examples (getting_started/station, station with an empty passphrase, getting_started/softAP, scan;
built by `tools/wifi_reference_images.sh`), `sim` 0.12.0, the CI run of 2026-12-29 on `main` (3e1e82af). A row the stock
control fails is `control-fails`: not judgeable against the open firmware until explained.

| ID | rung | ESP32-C3 | ESP32-S3 | observation (C3; S3 where it differs) |
|---|---|---|---|---|
| TX-1 | R1 | pass | pass | 18 frames |
| TX-2 | R1 | pass | pass | 17 frames to AP |
| RX-1 | R1 | pass | pass | C3: 2943 us; S3: 2602 us |
| ACK-1 | R2 | not-reached | not-reached | not timed yet: the pcap has the Ack frames (tool gap W1) |
| ACK-2 | R2 | not-reached | not-reached | no MPDU is on the pcap twice under medium loss (gap W4) |
| ACK-3 | R2 | not-reached | not-reached | no MPDU is on the pcap twice under medium loss (gap W4) |
| SCAN-1 | R3 | pass | pass | 11 Probe Requests |
| SCAN-2 | R3 | pass | pass | 11 of 11 |
| SCAN-3 | R3 | not-reached | not-reached | not written yet: the scripted AP can stay silent (tool gap W3) |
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
| AP-6 | R7 | pass | pass | C3: 33 beacons; S3: 32 beacons |
| AP-3 | R7 | not-reached | not-reached | not written yet: the scripted peer can be a station (tool gap W2) |
| AP-4 | R7 | not-reached | not-reached | not written yet: the scripted peer can be a station (tool gap W2) |
| AP-5 | R7 | not-reached | not-reached | not written yet: the scripted peer can be a station (tool gap W2) |

ESP32-C3: 23 pass, 7 not-reached of 30.

ESP32-S3: 23 pass, 7 not-reached of 30.

## Our own station: `fw/openwifi` on the ESP32-C6

`sta.c` and `wpa.c` on our own register writes, built by `tools/openwifi_images.sh` (WPA2 and open, `-DOPENWIFI_SIM=1`,
channel 1), `sim` 0.12.1 (build 951c9707), run by hand on 2026-12-29. **Not in CI yet (#158), and no stock C6 control was run**,
so a FAIL here would not yet be told apart from a simulator fault. No board has run this image.

```
tools/openwifi_images.sh build/openwifi          # ESP-IDF v5.4.4 activated
tools/conformance_wifi.py --chip esp32c6 build/openwifi
```

| ID | rung | ESP32-C6, ours | observation |
|---|---|---|---|
| TX-1 | R1 | pass | 32 frames |
| TX-2 | R1 | pass | 31 frames to AP |
| RX-1 | R1 | pass | 1123 us |
| ACK-1 | R2 | not-reached | not timed yet: the pcap has the Ack frames (tool gap W1) |
| ACK-2 | R2 | not-reached | no MPDU is on the pcap twice under medium loss (gap W4) |
| ACK-3 | R2 | not-reached | no MPDU is on the pcap twice under medium loss (gap W4) |
| SCAN-1 | R3 | not-reached | our station has no such mode: no image |
| SCAN-2 | R3 | not-reached | our station has no such mode: no image |
| SCAN-3 | R3 | not-reached | not written yet: the scripted AP can stay silent (tool gap W3) |
| SCAN-4 | R3 | pass | 1 of 1 |
| AUTH-1 | R4 | pass | 1 Authentication frames |
| ASSOC-1 | R4 | pass | 1 requests |
| ASSOC-2 | R4 | pass | no Class 3 frames; AP did not answer |
| ASSOC-3 | R4 | pass | re-associated |
| DATA-1 | R5 | pass | 29 Data frames |
| DATA-2 | R5 | pass | 29 MSDUs |
| DATA-3 | R5 | pass | 7 ARP, 2 UDP |
| DATA-4 | R5 | pass | 10.0.2.15 |
| HS-1 | R6 | pass | key info 0x010a |
| HS-2 | R6 | pass | MIC verified |
| HS-3 | R6 | pass | key info 0x030a, MIC verified |
| HS-4 | R6 | pass | no msg 4, no protected Data |
| CCMP-1 | R6 | pass | 29 protected |
| CCMP-2 | R6 | pass | 29 PNs increasing |
| AP-1 | R7 | not-reached | our station has no such mode: no image |
| AP-2 | R7 | not-reached | our station has no such mode: no image |
| AP-6 | R7 | not-reached | our station has no such mode: no image |
| AP-3 | R7 | not-reached | not written yet: the scripted peer can be a station (tool gap W2) |
| AP-4 | R7 | not-reached | not written yet: the scripted peer can be a station (tool gap W2) |
| AP-5 | R7 | not-reached | not written yet: the scripted peer can be a station (tool gap W2) |

ESP32-C6, our station: 18 pass, 12 not-reached of 30. The 12: 5 rows need a scan or softAP image our station does not have,
7 are the gaps below. The consoles agree with the pcap: `keys -> up` and 20 of 20 pings on WPA2, and with the wrong
password the access point ends the handshake with reason 15 and the station never reaches `up`.

What the tool needed for this: the C6 in its chip list, and a `merged.bin` per folder in place of an ELF. The simulator
builds a flash image from the app ELF for the C3 and S3 but not for the C6; given the ELF, the C6 never boots.

## Gaps (rows not-reached)

The first three are gaps of **this tool**: the simulator has had what the rows need since the version named.

- **W1** (tool) The medium pcap logs Ack frames in both directions on `sim` 0.12.0 and 0.12.1, 10 us after the frame they
  answer. The tool does not time them yet, so ACK-1 is not judged. Whether the pcap time marks a frame's start or its end is
  undocumented, which ACK-1 needs.
- **W2** (tool) Since `sim` 0.11.6 a script with `ROLE = "station"` joins the softAP of the DUT (scan, authentication,
  association, 4-way handshake as supplicant, DHCP) and `on_frame` sees what it receives. AP-3/4/5 are not written.
- **W3** (tool) Since `sim` 0.11.6 `ctx.respond_to_probes(False)` keeps the scripted AP silent (SCAN-3), and
  `ctx.send_frame(mpdu)` puts any 802.11 frame on air, malformed ones included. No row uses either. No scenario sends
  crafted or malformed frames yet; the host fuzz test of #157 is to cover the parser's memory safety on a laptop instead.
- **W4** (open) Under `impairment: {rules: [{kind: loss, probability: 0.2}]}` with `seed: 1` no MPDU is on the pcap twice,
  so ACK-2/3 find no retransmission to judge. On the stock C3, 3 DUT frames carry Retry = 1, each on the pcap once. Our own
  C6 station sends no frame with Retry = 1 in that run (#151 asks what its hardware does). Not explained: whether the pcap
  leaves out a dropped attempt.
- **W5** (closed) softAP beacons carried Timestamp = 0 on `sim` 0.11.0. AP-6 passes on 0.12.0 on both chips.
- The Wi-Fi peer `ctx` has no `now_us`, and `--frames` does not log Wi-Fi; the pcap (`media[].pcap`) is the only timed air
  log. Its timestamps are microseconds.

Earlier run: `sim` 0.11.0, 2026-12-02, 22 pass, 1 control-fails (AP-6), 7 not-reached on both chips.
