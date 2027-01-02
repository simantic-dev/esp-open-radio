# C6 packet reception and the channel controller

See the [receive path and register sequence](../../docs/open-phy-register-map.md#610-receive-path) for the hardware behind these tests.

The [Nordic RADIO comparison](COUNT.md) tests predictions for the C6
channel map, bit counter and CRC error event.

The [modem I²C burst test](BURST.md) programs both frequency bytes with
one request and checks the effect on BLE reception.

The [channel offset comparison](OFFSET.md) tests two ways to select
the same BLE channel and checks both with and without PHY startup.

The [fraction byte tests](PATH.md) follow the code into block 0x63 and
compare analog readback with verified reception.

On 1 January 2027 UTC, an ESP32-S3 rev 0.2 sent numbered nonconnectable
BLE advertisements to an ESP32-C6 rev 0.2. Open Radio ran both packet
engines. All 403 independently checked receptions on the C6 required the
build with `esp_phy_enable(PHY_MODEM_BT)`. The link map for that C6 image
contains libphy. It has no allocated libbtbb, libbt, libble_app or librftest
members. The S3 reference uses libphy and includes a libbtbb member.

In the C6 builds without those libraries, all 1,218 windows reported ready
and ended. None detected an access address. These builds still use IDF
startup, clocks, ROM delay functions and a ROM loader reset. No power
cycle was performed.

The [C6 oscillator window study](../c6bb/WINDOW.md) tests manual coarse
tuning without PHY startup and repeats the BLE check at the selected code.

The [C5 and C6 comparison](PAIR.md) separates the requested baseband
offset from analog readback and tests two bits on a working C6 receiver.

## Recheck the evidence

From the repository root run `python3 experiments/c6air/test.py`. The
[results](results) contain only our matching test frames, aggregate event
counts, firmware hashes and checks. Host verification recomputes the
24-bit CRC over the exact PDU and compares it with BTMAC +0x40C. It also
checks the tag, sequence uniqueness within the burst, address, header,
channel, length and signal-level valid flag. One example from channel 37
has the test name `OR6-BA`, PDU `42110601c6eeffc002010607084f52362d4241`
and CRC register `B0BB9A`.

Each arm uses 42 receive windows. A source arm schedules 24 packets,
numbered A through X. Busy channels can end a window early. The receiver
can finish its windows before the transmitter finishes, so these counts
cannot estimate packet loss or sensitivity. Tags can repeat between
boots. The 403 count is receptions across runs.

| Test | Ordered counts | Reverse run | Evidence |
|---|---|---|---|
| Channels 37, 38, 39 | 15, 19, 24 | 17, 22, 22 on 39, 38, 37 | [forward](results/s3-control1.txt), [reverse](results/s3-control2.txt) |
| 2402 → 2404 → 2402 MHz | 19, 0, 21 | 16, 0, 9 | [forward](results/s3-tune1.txt), [reverse](results/ack-tune.txt) |
| 2426 → 2428 → 2426 MHz | 13, 0, 17 | 19, 0, 20 | Same two tuning runs |
| Channel 37, bit 25 set → clear → restored | 15, 0, 16 | 11, 0, 18 | [forward](results/bit-control.txt), [reverse](results/bit-reverse.txt) |
| Channel 38, bit 25 set → clear → restored | 19, 0, 24 | 24, 0, 23 | Same two bit tests |

All silent and wrong-channel controls had zero matches. The tuning tests
changed only BTMAC +0x508 for the receiver frequency, leaving the whitening
value at +0x554 and the S3 channel fixed. The embedded tag changed for each
burst. Absolute LO frequency was not measured. No external sniffer was used.

**Bit 25 at 0x600A00C0.** On the initialized receiver, clearing this bit
between bursts eliminated address detections in all 168 affected windows.
Returning the bit restored reception in all four comparisons. With bit
25 clear, channel DONE at 0x600A00CC[8] stayed high at every sampled
boundary, including after disable. With bit 25 set it was high at ready
and end, then low after disable. A high status alone cannot certify tuning.
This extends the [standalone channel test](../c6bb/CHANNEL.md). The
internal role of this bit remains unresolved.

## Without PHY startup

* [Plain MAC and baseband](results/s3-noinit1.txt) and its [reverse](results/s3-noinit2.txt)
  had 588 windows. The working controls bracketed these two boots.
* [Manual front-end setup](results/s3-open1.txt), [reverse](results/s3-open2.txt)
  and [event checks](results/ack-open.txt) had 630 windows. The receiver
  turned on the receive supplies, started the synthesizer search and used
  the E247 N=40 prediction for 2402 and 2426 MHz. The words 0889 and 6EEF
  held through the windows. DONE was set after each request. In the last
  run it was also high at ready and end in 210/210 windows and low after
  disable in 210/210. The digital handshake therefore does not isolate the
  missing analog step. Independent lock, gain and calibration remain open.

The C5 rev 1.0 pilot yielded [no matching packets](results/first-rx.txt)
at level 9 or [at level 11](results/b-rx.txt). The first S3 pilot got 15
matches before a timer error in the following arm. We parked the event
timer after each burst and excluded that incomplete run. The C5 cause
remains unknown. All three boards returned to hardware reset and their
8 MiB flash digests matched the initial checks.

The first S3 runs preceded the frequency command. Later builds added
boundary readings, then the bit control. The image hash in each file
identifies that revision. ACK fields give DONE before and after a 2 ms
idle wait, then counts at start, ready, end and disabled. RX fields are
channel, tag, ready, address, ended, hardware-good and test matches.
Hardware-good can include unrelated traffic. Only exact test matches
were exported as P rows.

## Repeat on a dedicated bench

Use a free C6 UART0 bridge and S3 USB Serial/JTAG, verify their base MACs
and reserve both boards. This runs RAM firmware and resets both boards.
The S3 transmits short test bursts. The C6 only starts RX. Use an
authorized RF bench. The optional bit control changes one undocumented
field on the calibrated receiver and restores it before the next arm.

With ESP-IDF v5.4.4 active, from the repository root run

```sh
(
  set -e
  cd experiments/c6air
  for mode in rx noinit open s3; do
    chip=esp32c6
    no_phy=0
    manual=0
    case "$mode" in
      s3) chip=esp32s3 ;;
      noinit) no_phy=1 ;;
      open) no_phy=1; manual=1 ;;
    esac
    out="$PWD/../../build/$mode"
    idf.py -B "$out" -D IDF_TARGET="$chip" -D SDKCONFIG="$out.config" \
      -D AIR_NO_PHY="$no_phy" -D AIR_OPEN="$manual" build
  done
)
python3 experiments/c6air/bench.py "$C6" "$MAC6" "$S3" "$MAC3" rx
```

Use esptool 4.12.0. Replace the last argument with `noinit` or `open`
for the negative controls. For initialized comparisons use `rx --tune`
or `rx --bit25`. Add `--reverse` for reversed arm order. The optional
C5 reference uses `--source tx`, a separate `build/tx` and ESP-IDF v6.1.1.
