# Following the C6 channel code into the synthesizer

On one ESP32-C6 rev 0.2 with a 40 MHz crystal, the same three digital
channel codes gave three different outcomes after PHY startup. We could
lose reception with the expected analog word, keep reception with a
different word, or lose both the word change and reception.

We used ESP-IDF v5.4.4 RAM images, esptool 4.12.0 and UART loader resets
on 2 January 2027 UTC. Earlier flash application execution is possible.
The assisted image calls `esp_phy_enable(PHY_MODEM_BT)`. Open Radio
drives the packet engine in both images. The probe keeps PMU_RF_PWC[28]
clear during the comparison. No transmitter was commanded.

## Clearing one field at a time

The C5 team’s upper-half test suggested trying the corresponding
C6 readback and adjacent words. Our [two boots](results/pair/path.txt)
reverse both intervention order and channel order. Each intervention has
a normal group before and after it. Each group uses 12 receive windows
per channel. We held channel reset low for 10 µs, saved and cleared the
masked field, released reset with `0x42800000` and waited 500 µs. We
restored and checked the field under reset before the next group.

Across 2,736 windows, channel codes were always 4, 28 and 82 for
advertising channels 37, 38 and 39. DONE was high at READY and END,
low after disable. The analog word is block 0x63 offsets 4 and 5 at
READY. Each match compares it with the same channel in that boot's first
group. Counts are ambient observations and can include repeats.

| Field cleared at 0x600A0000 + offset | Word matches / windows | Address events | Verified PDUs on 37 / 38 / 39 |
|---|---:|---:|---|
| Normal groups combined | 1368 / 1368 | 1044 | 191 / 254 / 215 |
| C8, full word | 72 / 72 | 0 | 0 / 0 / 0 |
| C8[7:0] | 72 / 72 | 0 | 0 / 0 / 0 |
| D0, full word | 72 / 72 | 60 | 12 / 16 / 12 |
| D4, full word | 72 / 72 | 20 | 14 / 0 / 0 |
| D4[15:8] | 72 / 72 | 16 | 10 / 0 / 0 |
| D8, full word | 0 / 72 | 0 | 0 / 0 / 0 |
| D8[7:0] | 72 / 72 | 56 | 10 / 14 / 13 |
| D8[15:8] | 0 / 72 | 62 | 16 / 21 / 19 |
| D8[23:16] | 0 / 72 | 0 | 0 / 0 / 0 |
| D8[31:24] | 72 / 72 | 0 | 0 / 0 / 0 |
| DC, full word | 72 / 72 | 54 | 9 / 11 / 9 |
| Complemented access address | 72 / 72 | 0 | 0 / 0 / 0 |

With D8 cleared the word was zero or all ones and matched the pre-start
sample throughout. C4[31:16], D4[7:0] and D4[31:24] already read zero
under reset, so these comparisons cannot show the effect of removing
them. The other byte clears at C8 and D4 retained reception on all
channels. The [packet checks](OFFSET.md#method-and-replay) include hardware
and software CRC-24. These counts do not measure sensitivity.

## Selecting individual bytes

We wrote our own patterns to `0x600A00D8` under reset, then used
`0x42000000` with automatic RX and no manual pulse. Whitening was fixed
at 37. These trials measure register responses only. For each word we
compared the sample just before START with the sample at READY.

In the [initialized image](results/pair/drive_ref.txt), single bits 8,
13, 18 and 23 each made the high byte follow the channel code. Adding
bit 4 or 10 to bit 8 kept that effect. Adding bit 5, 6, 7 or 9 removed
it. That gives a candidate five-bit field at [9:5]. We tested the same
two values in four positions, at shifts 5, 10, 15 and 20.

| Field value | Response at READY |
|---|---|
| 7 | Low byte of the computed fraction at 0x63.5 |
| 8 | High byte at 0x63.4 |

For an input code `c`, the prediction was `floor(c × 65536 / 60) mod 65536`.
We tested each adjacent pair of positions in both assignments, setting
the remaining bits to zero. The six patterns gave the same full 16-bit
answer in **96/96** samples across two boots. For example,
`0x000020E0` puts 7 at [9:5] and 8 at [14:10]. Reversing these to
`0x00001D00` did not swap the bytes.

| Input | 0 | 1 | 2 | 4 | 28 | 59 | 60 | 82 |
|---|---|---|---|---|---|---|---|---|
| Word at READY | 0000 | 0444 | 0888 | 1111 | 7777 | FBBB | 0000 | 5DDD |

The [independent image](results/pair/drive.txt) ran the same tests with
IDF startup, modem clocks and ROM delays. No PHY startup call was made
and the allocated sections in the link map contained no libphy members.
D8 started at zero. The programmed word held, the digital channel code
matched and DONE asserted at READY in all 624 windows, yet both fraction
samples stayed DDDD throughout. The missing startup condition remains
open. The arithmetic predicts sampled register values. It establishes
neither oscillator lock nor packet reception with these six patterns.

## Reproduce

Use the [two gate builds](OFFSET.md#method-and-replay) and a dedicated
C6 with a known MAC. Run from the repository root. The board runner
loads RAM and resets after each invocation. The bench wrapper separately
compared the full 8 MiB flash digest before and after each series.

```sh
for order in forward reverse; do
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --reference --path
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --reference --drive
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --drive
done
python3 experiments/c6air/test_pair.py
```

[Probe source](main/path.h). Each PATH line follows three CODE and REF
pairs. PATH gives group number, offset and mask in hex, whether the
masked entry was nonzero, whether it stayed clear at the checks, and
whether restore matched. CODE and REF use the E288 format with the
decimal offset as the label. DRIVE gives D8 in hex, requested and
observed codes in decimal, then pre-start and READY fractions in hex.
ENTRY is D8 before the independent trial. Each drive series includes
zero before and after 37 patterns, with eight inputs per pattern.
