# ESP32-C5 receive offset

**Bit 26 is one way to supply +4.** On this C5 v1.0, three settings
produced the same seven-bit result at READY and received advertisements
after PHY startup. With no previous PHY startup, the same digital result
was present but no packet passed. The earlier [bit 26 comparison](README.md#channel-control-bit-26)
kept the BTMAC input fixed.

## Packet comparison

Let `f` be 0, 24 or 78 for advertising channels 37, 38 or 39. The listener
keeps the corresponding whitening index fixed while varying BTMAC
`+0x508` and bits 27–24 of `0x600A001C`. All other bits of the latter
word are zero except bits 28 and 30. For example, channel 38 worked with
`24 / 54000000`, `28 / 50000000` and `32 / 5C000000` (decimal BTMAC input
and hex channel word).

[SUM measurements](../../docs/reference/c5-channel-sum.txt) across three
USB reloads on the same board after one PHY startup. The three successful
groups each verified packets on every channel in both channel orders.

| Group | BTMAC input | Correction | Result | Windows | Matches | Software CRC passes |
|---|---|---:|---|---:|---:|---:|
| 0, reference | f | +4 | f + 4 | 1,440 | 660 | 569 |
| 2 | f | 0 | f | 720 | 0 | 0 |
| 3 | f + 4 | 0 | f + 4 | 720 | 345 | 284 |
| 4 | f + 4 | +4 | f + 8 | 720 | 0 | 0 |
| 5 | f + 8 | −4 | f + 4 | 720 | 318 | 261 |
| 1, complemented access address | f + 4 | 0 | f + 4 | 720 | 0 | 0 |

Each run used 40 windows per channel in group order 0, 2, 3, 4, 5, 1, 0
and then reversed both group and channel order. Reference counts include
both ends. Traffic was ambient, so the counts cannot rank sensitivity.
The values are digital offsets. No oscillator frequency was measured.

In a separate UPPER run, the high half of `0x600A0020` stayed nonzero
through channel reset. Clearing that half while holding bit 30 low
left it zero at READY in 240/240 windows. CRC passes before, during and
after the intervention were 49, 44 and 40 in 240 windows each. The
negative control gave zero matches. The probe restores the original
upper half and reports only whether it was nonzero.

## What the front end reports

The [FRONT survey](../../docs/reference/c5-channel-request.txt) sampled
21 FE coex, 35 FE data and 56 FE control words in the ranges named by
[ESP-IDF v6.1.1](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_phy/esp32c5/phy_init_data.c).
It found an offset-dependent response at `0x600A0020`. The
[PATH test](../../docs/reference/c5-channel-offset.txt) separates the
inputs without prior PHY startup.

- Write `n` to the low byte of `0x600A001C`. For the manual check, pulse
  bit 17 after releasing reset. Read `0x600A0020` after 500 µs.
- Reset again, omit the pulse, write `m` to BTMAC `+0x508` and start RX.
  Hold whitening at 37 and use the complemented access address. Observe
  READY, END, disabled and 500 µs after disabled.
- One input stayed at 24 while the other took 0, 1, 2, 4, 8, 16, 24, 32,
  39, 64 and 78. A separate sweep held `n = 24` and tested all 32 combinations
  of bits 27–23 at `m = 0, 24, 78`. Both tests ran in both orders.

With bit 28 set and bit 29 clear, define `d` as the four-bit two's-complement
value of bits 27–24, from −8 through +7. The following describes the
**low 16 bits** of `0x600A0020` in the tested cases. Bit 23 had no effect
on the sum. BTBB `+0x06C[12:6]` mirrored `m` before correction.

| Sample | Bit 15 | Bits 14–8 | Bits 7–0 | DONE |
|---|---:|---|---|---:|
| Manual pulse + 500 µs | 0 | n | 2 × n | 1 |
| READY and END after fresh reset | 0 | (m + d) mod 128 | 0 | 1 |
| Immediately after disabled | 1 | n | 2 × n | 0 |
| Disabled + 500 µs | 0 | n | 2 × n | 1 |

With bits 28 and 29 both set, the manual result still held. After the
second reset, READY and END read zero. Both disabled samples read
`2 × n`. DONE stayed low through those four automatic samples.
With both bits clear even the manual pulse gave only `2 × n` and DONE
stayed low. All 368 trials agreed with these cases. Analog block 0x63
offsets 4–5 read `6667` at every READY.

The high half matters when comparing logs. In the retained SUM runs the
whole word never equaled just the shifted sum. The second and third runs
checked bits 14–8 separately and matched in 3,360/3,360 windows. The third
also confirmed nonzero bits above bit 15 in every window. In the no-PHY
SUM run the complete word equaled the shifted sum in 1,680/1,680 windows.
All 1,680 had zero address matches. Neither digital readback nor analog
pair equality is a substitute for a verified packet.

## Manual request and clock controls

The [REQUEST run](../../docs/reference/c5-channel-request.txt) alternated
`6666` and `6667` at 0x63 offsets 4–5. It checked the marker before each
trial, required initial DONE low and checked the +32 alias after 500 µs.
All 768 pulses with bit 28 set completed, including the bit 29 arm.
The 384 pulses without bit 28 and 384 omitted pulses gave no DONE.
No endpoint differed from its marker. A transient change remains possible.

The four stages crossed the entry and select-4-only values of
`0x600AF81C[23:0]` with two clock setups. Odd stages added the 20 and
40 MHz FE clocks at `0x600A9C14[12:11]` and forced FE and BT clocks at
`0x600A9C08[7:3]`. Stages 2 and 3 used select 4 only. Each stage ended
with 120 ordinary and 40 wrong-address windows. No matches were recorded.

## Reproduce

Use the [RAM listener setup](README.md#reproduce) and
[ROM reload procedure](README.md#reproduce-the-three-entries).
The no-PHY series followed the previous power-on PAIR and ROUTE probes.
All entries here were USB reloads (reason `15`). These are not independent
power cycles. No firmware was flashed and no vendor writes were traced.

From this directory, with ESP-IDF v6.1.1 active, build separate images.

```sh
for probe in REQUEST FRONT PATH SUM; do
    idf.py -B "build-cold-$probe" -D IDF_TARGET=esp32c5 -D COLD_RX=ON \
        -D PHY_CONTROL=OFF -D RX_PROBE="$probe" build
done
for probe in SUM UPPER; do
    idf.py -B "build-keep-$probe" -D IDF_TARGET=esp32c5 -D COLD_RX=OFF \
        -D PHY_CONTROL=OFF -D RX_PROBE="$probe" build
done
```

Use `--cold` for the first four images in order, reloading into ROM
between them. Run the separate `build-phy` control only after completing
the no-PHY work. Then use `--retained` for SUM and UPPER. The control
verified 165 packets in 720 ordinary windows. The first retained pilot
stopped at a guard that excluded zero and all-ones reference samples.
The comparison now accepts either value and checks the alias and a
separate nonblank offset 1 instead. No incomplete pilot enters the counts.

The log names identify successive instrumentation versions. The first
two SUM images in the log tested whole-word equality, the next added
the seven-bit check and the last split the other bits into three counts.
The current source prints the last format. Each `sum` row applies to the
next `RX` row. Reference equality compares the 0x63 pair to the first
ordinary READY sample on that channel. All sums use `PMU_RF_PWC = EC000000`
during RX. Run `python3 check_offset.py` to check the PATH matrix and
recompute the retained SUM table from the recorded logs.
