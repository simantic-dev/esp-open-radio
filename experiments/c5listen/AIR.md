# C5 reception with a known BLE advertiser

The nRF sniffer verified the C3 test advertisement on the selected
channel during **96 of 96 C5 groups**. The C5 reported **zero ADDRESS
events** in 1,920 ordinary windows with the front-end ADC clock on.
Its channel-selected analog pair matched the requested value throughout.
This rules out a silent advertiser during the test groups. It leaves
C5 tuning, oscillator lock and ADC activity unresolved.

[Aggregate logs](../../docs/reference/c5-rx-air.txt) ·
[Check the counts](check_air.py) · [SEQUENCE probe](INDEX.md)

## Measurements

One ESP32-C5 v1.0, one ESP32-C3 v0.4 and an nRF Sniffer for Bluetooth LE
on the same host. The two listening images are the [SEQUENCE builds](../../docs/reference/c5-rx-index.txt)
with unchanged SHA-256 digests. The C5 stayed in the same no-PHY
session. Each load reported reset cause `15` and power `0C000000` in
ROM and RAM. TXRF stayed off on the C5. Only the C3 ran the ESP-IDF
Bluetooth controller. No controller writes or ambient packets were saved.

| C5 order | Test token | nRF 37 | nRF 38 | nRF 39 | Same-channel reports within trimmed groups |
|---|---|---:|---:|---:|---:|
| Forward | eceb4f | 234 | 286 | 304 | 199 |
| Reverse | 1775b6 | 195 | 251 | 307 | 179 |

The three channel columns cover the entire span from the first C5
group start to the last group end. Their sum is 1,577 verified reports.
The last column is a subset. Each of the 96 groups contained 40 C5
windows. The host timestamped the listener's `tune` and `RX` lines
and the arrival of sniffer reports with the same monotonic clock.
It discarded 120 ms at each end of each group for the subset, then
counted reports on the channel selected by the C5. Groups lasted
773–829 ms. Serial buffering and processing delay limit this comparison
to groups. It cannot establish overlap with an individual window or
provide a packet loss rate.

| C5 setting | Groups | Windows | Same-channel nRF reports inside trimmed groups | C5 ADDRESS / verified |
|---|---:|---:|---:|---|
| Ordinary access address, ADC clock on | 48 | 1,920 | 181 | 0 / 0 |
| Ordinary access address, ADC clock off | 24 | 960 | 99 | 0 / 0 |
| Complemented address, ADC clock on | 24 | 960 | 98 | 0 / 0 |

The C5 counted all address matches, including ambient ones. With no
matches there was no C5 PDU to attribute to a sender. At READY and END
the block `0x63` pair matched the test word in 3,840/3,840 windows.
At the late check all pairs read `6667`. In reverse group 12 (zero-based,
channel 39), one immediate post-disable pair already equaled its pre-RX
sample. The earlier [SEQUENCE run](INDEX.md) recorded zero such returns.
The cause of this single difference is unknown.

## Repeat the comparison

1. Start a passive scan with [tools/sniff.py](../../tools/sniff.py) on
   an idle nRF Sniffer. The host used the [ping procedure from #327](https://github.com/simantic-dev/esp-open-radio/pull/327).
   Send GO_IDLE, REQ_SCAN_CONT with payload `00`, then PING_REQ.
   Discard everything through PING_RESP. Use a 20 ms serial read timeout.
2. After two seconds start a nonconnectable legacy advertiser on all
   three primary channels. The C3 ran the Open Radio C3/S3 PHY-link
   test peer from RAM using ESP-IDF v5.4.4, advertising map 7, interval
   160 units (100 ms nominal), and a 75 s stop timer. Each start chose
   a new six-character lowercase hexadecimal token. To reproduce with an
   equivalent advertiser, use static random address `C2:76:61:0F:91:33`,
   AD bytes `02 01 06 07 09` followed by the six ASCII characters.
3. Two seconds after the advertiser reports READY, use the
   [no-PHY loader](INDEX.md#reproduction-and-limits) with the C5 SEQUENCE
   image, first forward then reverse in separate advertiser runs.
   Check that each run ends before the peer stops. Wait for DONE and
   return the C5 directly to ROM between runs.
4. For nRF advertising reports, skip the sniffer header using its
   length byte. Require 27 remaining bytes beginning with access address
   `D6 BE 89 8E`. Remove the pad after the two PDU header bytes. Require
   the exact PDU prefix `62 11 33 91 0F 61 76 C2 02 01 06 07 09`
   and the current token. Require both the sniffer CRC flag and the
   BLE CRC-24 over the unpadded PDU with seed `555555`. The host used
   the [E217 bit order](../../tools/trace/e217_rx.py) and checked its
   implementation against the E216 test vector.
5. Continue observation for 2.5 seconds after the peer stops, then send
   GO_IDLE. Neither token appeared with a valid CRC before its sender
   load or more than 250 ms after its stop report. The two CRC checks
   agreed on the matching reports. Run `python3 check_air.py` here to
   validate the stored group counts and C5 outcomes. The checker cannot
   recompute packet CRCs from aggregates.

A preliminary attempt required first byte `42`. It rejected this
peer's `62` header. The attempt had no verified air control and is
excluded from both tables. Both reported runs used fresh tokens and
the exact `62` filter.
