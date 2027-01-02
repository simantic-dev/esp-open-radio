# ESP32-C5 front-end clocks and channel control

On one C5 v1.0 after PHY startup, clearing the FE ADC clock stopped
address matches even though the expected channel and analog pair were
still present. A second test isolated a change in that pair to bits 7
and 8 of `0x600A0034`. Writing just those bits reproduced the change
without recovering a valid packet.

[Board log](../../docs/reference/c5-rx-gain.txt) · [Check the counts](check_gain.py)
· [Channel offset](OFFSET.md)

After a separate power removal, the same four inputs produced no
change from idle to READY. The [cold tests](#power-on-and-two-usb-reloads)
are separate from the retained comparisons below.

## What stayed fixed

The five retained images ran in order on one 48 MHz board after the
[previous offset tests](OFFSET.md). USB ROM reloads preserved power
`FF800000` at entry. Each image used `EC000000` during RX with TXRF off.
No image called PHY startup or linked an object from libphy.a. Prior
initialization still matters. No vendor write sequence, address or
packet contents were captured.

Each table row combines both orders. Each stage used 40 windows per
channel, 37–39 in pass 0 and 39–37 in pass 1. The input at BTMAC
`+0x508` was 0, 24 or 78, with whitening set for that channel. Channel
control `0x600A001C` was `54000000` after release. The READY result at
`0x600A0020[14:8]` was 4, 28 or 82. In all 7,200 table and ACTIVITY
windows, DONE was high at READY and END and low just after disable.
It could already be high before RX.

“Changed” compares block `0x63` offsets 4–5 immediately before RX and at
READY. In these retained runs **only channel 39** showed a difference.
[Earlier entry conditions](README.md#bit-29-during-passive-reception)
gave a different pattern. An unchanged pair can accompany good packets.
The reference is the first ordinary READY pair on the same channel in
each image. Its value stays on the device. The alias at offsets 36–37
and the nonblank offset 1 check passed throughout.

“Verified” requires an address match, hardware CRC event, no timeout,
legacy advertising header and length checks, and matching software CRC24.
Ambient traffic varied. The counts cannot rank sensitivity.

## GAIN

The clock names follow ESP-IDF v6.1.1
[modem_syscon_reg.h](https://github.com/espressif/esp-idf/blob/v6.1.1/components/soc/esp32c5/include/modem/modem_syscon_reg.h)
and [sleep_phy.c](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_hw_support/lowpower/port/esp32c5/sleep_phy.c).
The baseline ORs `0x5FF` and bits 19–20 into `0x600A9C14` and clears
`0x600A7030[29]`. The Wi-Fi MAC was never started. The `gates` counts
confirm each setting at READY.

| Stage | Change from baseline | Windows | Matches | Verified |
|---|---|---:|---:|---:|
| 0 | None | 960 | 613 | 566 |
| 1 | Set AGC_DIS, `0x600A7030[29]` | 240 | 145 | 132 |
| 2 | Clear FE ADC clock, `0x600A9C14[20]` | 240 | 0 | 0 |
| 3 | Clear PWDET clock, `0x600A9C14[19]` | 240 | 180 | 167 |
| 4 | Complement access address | 240 | 0 | 0 |

Order was 0, 1, 0, 2, 0, 3, 0, 4 then the same with 1 and 3 exchanged.
The two stage 0 blocks immediately after restoring the ADC clock verified
82 and 61 packets. All 1,920 READY pairs matched their channel reference.

### ACTIVITY

The `edges` image compared 512 consecutive pairs of reads at
`0x600A0830` before RX and again after READY. Only complemented-address
windows were sampled. Stage order was 0, 4, 1, 2, 3, 4, 0 then the same
with 1 and 3 exchanged. Only stage 0 used the ordinary address.

All 1,200 sampled windows completed both loops before END. The union
of changing bits in **each** 40-window group was `0107C000` in both
phases, including with the ADC clock cleared. With that clock cleared,
459 successive pairs differed before RX and 672 after READY out of
122,880 comparisons each. This activity cannot establish ADC operation.
Each `move` row gives phase (0 idle, 1 READY), complete windows, union
and intersection of per-window XOR masks, and count of unequal pairs.

## NEIGHBOR

A C6 observation at channel control +0x18 motivated this C5 test. The
addresses here are C5 measurements. Hold bit 30 of `0x600A001C` low
while clearing or restoring the selected word. Check readback before
release. Test `0x600A0034` then `0x600A0024` and reverse that order.

| Word | Stage | Windows | Changed | Matches | Verified |
|---|---|---:|---:|---:|---:|
| `0x600A0034` | 0 entry | 240 | 80 | 94 | 79 |
| | 1 clear | 240 | 0 | 0 | 0 |
| | 2 restore | 240 | 80 | 76 | 65 |
| | 3 complemented address | 240 | 80 | 0 | 0 |
| `0x600A0024` | 0 entry | 240 | 80 | 61 | 22 |
| | 1 clear | 240 | 80 | 4 | 0 |
| | 2 restore | 240 | 80 | 41 | 18 |
| | 3 complemented address | 240 | 80 | 0 | 0 |

### WALK and PAIR78

WALK cleared one bit of the saved `0x600A0034` word per trial, then
repeated in reverse order with the channel order reversed. Each row
covers three complemented-address windows. The two digits per channel
mean changed from idle and equal to reference. Rows −1 and 33 use
entry, row 32 writes zero. Only clears of bit 7 or 8 and the zero word
suppressed the channel 39 change. A clear can be a no-op on a bit that
was already low. All 210 windows passed the channel sum, DONE, alias,
offset 1 and no-address checks.

PAIR78 wrote whole words under reset and checked them before and after
each 40-window group. Order was 0, 1, 2, 3, 4, 5, 0 then reversed.

| Stage | Word | Windows | Changed | Matches | Verified |
|---|---|---:|---:|---:|---:|
| 0 | Entry | 480 | 160 | 208 | 180 |
| 1 | `0` | 240 | 0 | 0 | 0 |
| 2 | `0x80` | 240 | 0 | 0 | 0 |
| 3 | `0x100` | 240 | 0 | 0 | 0 |
| 4 | `0x180` | 240 | 80 | 0 | 0 |
| 5 | `0x180`, complemented address | 240 | 80 | 80 | 0 |

All 480 READY pairs with `0x180` matched their channel reference. The
80 events with the wrong address split evenly between 37 and 38. None
passed verification. These readings establish neither RF lock nor a
working receive setup from power-on.

## Power-on and two USB reloads

The board was disconnected for ten seconds and reconnected with BOOT
held. PAIR78 was the first RAM program. ROM and RAM both reported reset
reason `01`, with power `08000000` and `0C000000` respectively. WALK
and MARKER followed through native USB resets (reason `15`, both power
readings `0C000000`). This is one power cycle. No installed application
or PHY startup ran between these three images.

| Image | Ordinary windows | Complemented address | Pair changes at READY | Matches |
|---|---:|---:|---:|---:|
| PAIR78 | 1,440 | 240 | 0 | 0 |
| WALK | 0 | 840 | 0 | 0 |
| MARKER | 0 | 792 | 0 | 0 |

The digital result was 4, 28 or 82 in all 3,312 windows. DONE was high
at READY and END and low at the post-disable check. Each READY pair
matched its +32 alias, and offset 1 matched the nonblank initial value.
Only PAIR78 tested ordinary packet reception. It verified zero packets.
All three images used RX power `EC000000` and kept TXRF off.

**PAIR78.** Entry at `0x600A0034` was zero. Stages and channel order
matched the retained run. In particular, writing `0x180` gave no pair
change in the 160 channel 39 windows across both address settings.
The reference for this image is its own first READY pair per channel.

**WALK.** The cold build writes explicit values to `0x600A0034` under
channel reset. These tests were motivated by the C6 channel +0x18
comparison. Each `slots` row records pass, word and three idle/READY
pairs in channel order. Test 0–31 shifted by 5, 10, 15 and 20, then
place adjacent codes (7, 8), (8, 7), (11, 12) and (12, 11) in fields
starting at bits 5, 10 and 15, lower field first. Reverse word and
channel order on the second pass. All 840 pairs read `6667` at both
samples. These are trial inputs. No C5 field meaning follows from them.

**MARKER.** For each target word `0`, `180`, `3160` and `20E0` (hex),
write zero then one bit at a time to `0x600A0024` under channel reset.
The logged readback before each group of three matched in 264/264
groups. The second pass reversed word, bit and channel order, still
starting each word with zero. Before each trial write and verify
`0x63.5` on select 4. Alternate `66` and `67` by group, starting with
`66` in pass 0 and `67` in pass 1. Each `marker` row gives pass, target
word, bit (−1 for zero), readback and three idle/READY pairs.
The explicit select-4 write leaves that route selected for the trial.
All 396 samples of each marker held at both endpoints. The probe
restored the selector, both control words and the low byte. This tests
software access and endpoint equality. It cannot exclude a transient
change between samples.

## Reproduce

Use the [ROM reload procedure](README.md#reproduce-the-three-entries)
on an idle C5 with ESP-IDF v6.1.1 and esptool 4.12.0. For retained
entries run the separate PHY control first and return to ROM. From this
directory build the images in separate directories.

```sh
for probe in GAIN ACTIVITY NEIGHBOR WALK PAIR78; do
    idf.py -B "build-$probe" -D IDF_TARGET=esp32c5 -D COLD_RX=OFF \
        -D PHY_CONTROL=OFF -D RX_PROBE="$probe" build
done
python3 check_gain.py
```

Run each with `python ../../tools/trace/c5_listen.py --retained PORT build-PROBE/c5listen.bin`.
Wait for DONE before each USB reload into ROM. The `sum` and `RX` rows
use the [offset experiment format](OFFSET.md#reproduce). Binary hashes
identify the recorded builds. Later probe selections were added in
sequence. No image was flashed.

### First image after removing power

Build separately. Follow the [power removal and BOOT procedure](README.md#listening-after-power-removal)
immediately before launching this image, without running any retained
probe or the PHY control first.

```sh
idf.py -B build-first -D IDF_TARGET=esp32c5 -D COLD_RX=ON \
    -D PHY_CONTROL=OFF -D RX_PROBE=PAIR78 build
python ../../tools/trace/c5_listen.py --cold PORT build-first/c5listen.bin
```

The cold variant requires a zero entry word at `0x600A0034`. Its analog
reference is local to this image. Compare the change counts to the zero
word on the same entry. A reference match across two different images
cannot be inferred from these counters.

After PAIR78 reports DONE, reload directly into ROM for each additional
image in order. Use the same `--cold` loader option for each.

```sh
for probe in WALK MARKER; do
    idf.py -B "build-first-$probe" -D IDF_TARGET=esp32c5 -D COLD_RX=ON \
        -D PHY_CONTROL=OFF -D RX_PROBE="$probe" build
done
```
