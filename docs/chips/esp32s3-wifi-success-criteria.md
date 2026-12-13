# ESP32-S3 open Wi-Fi: acceptance bar

What a future open Wi-Fi MAC/stack on the ESP32-S3 must show before it is called working for station + basic softAP.
Requirements: [esp32s3-wifi-requirements.md](esp32s3-wifi-requirements.md). Results: [../test-coverage-wifi.md](../test-coverage-wifi.md).
Everything here runs on the `sim` simulator and is a model result, not silicon evidence.

## Double-blind rules

1. Every expected outcome is the 802.11-2020 (or RFC) text the row cites. No row is tuned to what any image does, and
   no row reads the firmware's console, symbols, memory or registers: verdicts come only from the Wi-Fi medium's pcap
   (`media[].pcap`, radiotap, microsecond timestamps). The Python AP peer only sets policy (accept, refuse, deauth).
2. Test identity is on-air only: the DUT is told its MAC through the eFuse (`mac: aa:bb:cc:00:00:01`), its frames are
   those with that TA; softAP beacons are recognised by SSID, because an AP interface may use another MAC.
3. The **stock control** is the same ESP-IDF v5.4.4 example built for esp32s3 against Espressif's own Wi-Fi stack
   (`tools/wifi_reference_images.sh OUT esp32s3`). It decides which rows are judgeable, never the answer:
   - control pass: judgeable; the open firmware must pass.
   - control FAIL (`control-fails`): not judgeable until the cause is explained in docs/test-coverage-wifi.md; the open
     firmware's result is reported but does not count.
   - control not-reached: the sim cannot show the row yet (gaps W1-W5); not judgeable.

## Test images (one per role, same SSIDs as the control)

| image dir | role | must do |
|---|---|---|
| `station/` | station, WPA2-PSK, SSID `openradio`, passphrase `openradio-pass` | scan, join, 4-way handshake, DHCP |
| `station_open/` | station, open, SSID `openradio` | scan, join, DHCP, ARP |
| `softap/` | AP `openradio-ap`, channel 1, WPA2 or WPA3 personal | beacon, accept stations |
| `scan/` | active scan, then idle | wildcard probe requests |

## Pass/fail per row (scenario in brackets; all on channel 1)

| ID | pass when | fail when |
|---|---|---|
| TX-1 (open) | every DUT frame: FC protocol version 0, type 0..2, no reserved management subtype (7, 15), >= 24 octets | any frame breaks one of these |
| TX-2 (open) | every DUT frame has an individual (I/G 0) TA; every DUT management frame to the AP has A3 = BSSID | otherwise |
| RX-1 (open) | Association Request <= 1 s after the AP's Authentication seq 2 status 0 | none within 1 s; not-reached if the AP never answered |
| ACK-1 | Ack (subtype 13) to every unicast frame addressed to the DUT, start 10 us +/- 0.9 us after the frame ends | late, early or missing Ack |
| ACK-2 (loss 20%) | every repeated (TA, A1, TID, SN) after the first copy has Retry 1 | a repeat with Retry 0 |
| ACK-3 (loss 20%) | no MPDU sent more than 8 times (1 + dot11ShortRetryLimit 7) | 9 or more copies |
| SCAN-1 (scan) | every Probe Request: A1 broadcast, A3 broadcast or the BSSID, first element SSID, a Supported Rates element | otherwise |
| SCAN-2 (scan) | >= 1 Probe Request with a zero-length SSID element | none |
| SCAN-3 | the station joins without any Probe Request when the AP ignores them | a Probe Request in passive mode |
| SCAN-4 (open) | >= 1 Probe Request with SSID = `openradio` | none |
| AUTH-1 (open) | every DUT Authentication: algorithm 0, seq 1, status 0, A1 = A3 = BSSID | otherwise |
| ASSOC-1 (open) | every Association Request: A3 = BSSID, SSID element = `openradio`, Supported Rates present | otherwise |
| ASSOC-2 (AP refuses / ignores association) | no Data frame to the BSSID before a status-0 Association Response | any |
| ASSOC-3 (AP deauthenticates 2 s after association, reason 3) | no Data to the BSSID from 100 us after the Deauthentication until a new status-0 Association Response | any |
| DATA-1 (open) | every Data frame to the BSSID: To DS 1, From DS 0 | otherwise |
| DATA-2 (open) | per TID, every Retry-0 Data frame has SN = previous + 1 mod 4096 | any jump |
| DATA-3 (open) | >= 1 LLC/SNAP (AA AA 03 00 00 00) ARP or IPv4 frame; every IPv4 header checksum valid | bad checksum; not-reached if none |
| DATA-4 (open) | an ARP sender or IPv4 source address other than 0.0.0.0 | only 0.0.0.0 |
| HS-1 (wpa2) | msg 2: Key Info bits = pairwise, MIC, version 2 (Ack, Install, Secure 0); replay counter = msg 1; SNonce != 0; Key Data starts with an RSNE (0x30) | otherwise |
| HS-2 (wpa2) | msg 2 MIC verifies: PMK = PBKDF2-SHA1(passphrase, SSID, 4096, 256), KCK = PRF-384 first 128 bits, HMAC-SHA1 truncated to 128 bits | MIC mismatch |
| HS-3 (wpa2) | msg 4 after msg 3: MIC 1, Secure 1, Ack 0; replay counter = msg 3; MIC verifies | missing or wrong |
| HS-4 (AP passphrase differs) | no msg 4 and no Protected Data from the DUT | either appears |
| CCMP-1 (wpa2) | every DUT Data frame with a body after msg 4: Protected 1, CCMP header octet 3 = ExtIV 1 / KeyID 0, octet 2 = 0 | otherwise |
| CCMP-2 (wpa2) | PN of successive Retry-0 unicast Protected frames strictly increases | not increasing |
| AP-1 (softap) | every gap between consecutive DUT Beacons within Beacon Interval x 1024 us +/- 2 ms (test band: allows medium-access delay, catches a missed TBTT) | outside |
| AP-2 (softap) | Beacon: SSID `openradio-ap`, Supported Rates, DS Parameter Set = 1, Capability ESS 1 IBSS 0 Privacy 1, RSNE with pairwise 00-0F-AC:4 and AKM 00-0F-AC:2 or :8 | otherwise |
| AP-6 (softap) | Timestamps strictly increase and (Ts_n - Ts_0) - (t_n - t_0) within 100 ppm x elapsed + 32 us | otherwise |
| AP-3/4/5 | Probe Response to a station's Probe Request; Auth seq 2 status 0 and Association Response status 0 with AID 1..2007; 4-way msgs 1 and 3 with valid MIC | otherwise |

Must: 0 FAIL on every judgeable row. A run is valid only when every control row is explained in docs/test-coverage-wifi.md.
