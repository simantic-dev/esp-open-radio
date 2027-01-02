# ESP32-S3 reception of a C3 advertisement without libphy

An ESP32-S3 rev v0.2 running role 40 received 51 CRC-valid copies of the
test advertisement across five separate RAM loads in the first series. Two more loads without
the test advertiser produced zero matches. An ESP32-C3 rev v0.4 ran the
[stock ESP-IDF peer](peer/main/peer.c), role 42. The S3 performed tuning,
capture, demodulation, dewhitening and CRC verification on the board.
Its final link and map exclude the vendor BT controller, `libphy.a` and
`libbtbb.a`. The C3 deliberately uses Espressif's controller and PHY.

After isolating the two firmware projects in this directory, we repeated
the test with fresh builds. The receiver decoded 6 and 9 more frames in
two paired runs and zero in an idle control. The line below run 7 separates the two builds.

![First packet magnitude and ten run counts](burst.png)

[Recorded console lines and first-frame samples](burst-samples.txt.gz) ·
[Run counts](burst-results.csv) · [Replay checker](check_burst.py) ·
[Decoder](main/burst.c) · [RX controls](main/adc.c)

## Test conditions

| Setting | Value |
|---|---|
| Receiver | One fixed channel, 39, nominal 2480 MHz, LE 1M |
| Transmitter | ADV_NONCONN_IND on channels 37–39 for 2600 ms |
| Address | Random, `C2:76:61:0F:91:33` |
| PDU header and length | `62 11` as received |
| Advertising data | `02 01 06 07 09 52 57 41 49 52 3F` (local name `RWAIR?`) |
| Received CRC in on-air byte order | `16 CD B4` |
| First series, 10 s each | 12, idle 0, 14, 10, 3, idle 0, 12 |
| Rebuilt pair, 10 s each | 6, idle 0, 9 |

Each match comes from a separate capture. A run may miss advertisements
during processing or at buffer boundaries. Counts give no delivery rate.
The plot shows eight-sample RMS magnitude after DC removal. The 216 µs
bracket spans 27 bytes at the nominal bit rate. The receiver saves the
first matched window in each run. The other 59 matches have on-board
checks and console records only.

## Receive path

After a loader reset and an analog domain cycle, [the tuning code](main/window.h)
requests 2426, 2402 and 2480 MHz. For each frequency it sweeps capacitor
codes 144–248 and holds the midpoint of a continuous zero-status window.
At the final setting the word is `32 AA AB`. The [capture setup](main/iq.c)
reserves 64 KiB at `0x3FCD0000` and selects the I/Q lanes. Role 40 sets `0x60006110[15:14]`,
clears `0x6002600C[1]` after the enable edge and writes PBUS (0,1) =
`0x1D4` and (1,2) = `0x040`. The TX groups remain off. These settings
worked together on this board. The individual requirements are unknown.
The RX force and gain interface and the 16 MS/s selector follow
[eSpDR](https://github.com/h0m3us3r/eSpDR/blob/main/esp32s3/src/board.h).

Each single shot uses `0x60033D5C[16]` and 15,872 signed 10-bit I/Q pairs.
Six consecutive 512-pair blocks must pass a variance threshold. A coarse
trigger compares 64 bits against the advertising access address and
whitened header/address prefix, allowing five mismatches. Multiple timing
candidates can trigger on one packet. The final check redemodulates all
216 bits from I/Q, including the preamble, at nearby sample phases.
It requires exact sync, channel 39 dewhitening, a matching 24-bit CRC,
PDU type, random address flag, length, test address and payload. It never
fills in missing bits. Only the first match per shot is counted.

Earlier scanner pilots gave 19 stock-peer reports with standard PHY
startup and zero with manual tuning alone. A combined scanner pilot also
gave zero and the samples were constant after scanning. The software
decoder bypasses that scanner. Several earlier gain and trigger settings
missed the peer. The first seven records use one receiver image. The final three use the rebuild.

This demonstrates fixed-channel reception of a known test frame. A
general scanner, channel hopping, TX calibration, connections without
the PHY library, cold power-on and sensitivity remain unverified.
The S3 still uses ESP-IDF system clocks, register access and ROM delays.

## Reproduction

Export ESP-IDF v5.4.4. From this directory, build the S3 receiver
(role 40) and the independent C3 advertiser (role 42) separately.

```sh
set -eu
idf.py -B build -D IDF_TARGET=esp32s3 build
bash ../../tools/verify_no_bt_link.sh build/phy_link.map
grep 'LINK_LIBRARIES = ' build/build.ninja > build/link.txt
if grep -Eq 'lib(phy|btbb)\.a|-l(phy|btbb)([[:space:]]|$)' build/link.txt build/phy_link.map; then exit 1; fi
(cd peer && idf.py -B build -D IDF_TARGET=esp32c3 build)
grep -q 'libbtdm_app.a(' peer/build/stock_peer.map
grep -q 'libphy.a(' peer/build/stock_peer.map
```

Use `build/phy_link.bin` on the S3 and `peer/build/stock_peer.bin` on
the C3 using esptool's `load_ram` command. Keep each native USB serial
port open after loading. Runs 1–7 used the following SHA-256
digests before removing other bench modes from the source.

```text
2008ad8b0f30eb39335243b28b4790b5b1bfd4082d42cb6c918285c300dd6ab8  esp32s3-40.bin
619ae9dcd4c87e2b3093cd90d7e57cb098082e0ce4c4b18aa47ee3f86f74ca4f  esp32c3-42.bin
```

Runs 8–10 used the two projects here, built against `bb21464` with ESP-IDF
v5.4.4 and esptool v4.14.0. Binary digests identify the measured builds.

```text
fab79ed276a3fe5c02aa0b4bc378e468e6ead91ec88839165f30dd28fc11627c  phy_link.bin
209d534dc51c0c940b88aedba345a7c27c860fff520904a363215aecdb39f5eb  stock_peer.bin
```

Verify both idle boards. RAM loading interrupts running applications
and the S3 analog power cycle clears volatile calibration. Neither test
writes flash, NVS or eFuses. Load the S3 first. After `RX 0`, load the
C3, or leave the peer off for an idle control. Save both consoles with
the S3 role line first. The peer must finish within the receive window.
Keep the S3 console open through `RESTORE` and `END iq`, then reset both
boards. Serial output may be buffered between ports. The combined log
does not provide synchronized timestamps.

```sh
python3 check_burst.py burst-samples.txt.gz | diff - burst-results.csv
python3 check_burst.py path/to/combined.log
```

The checker expects one first-frame dump per successful load. It uses
the reported sample offset, reconstructs the bit stream from the saved
6,144 pairs and checks the CRC using a bit-array implementation. An
idle control must have no matches. Tuning and restore checks must pass
in both cases. The console archive omits loader messages and hardware
identifiers.
