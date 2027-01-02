# ESP32-C5 channel code selects the analog bytes

**The adjusted RX code selects two adjacent bytes from a fixed table.**
On one C5 v1.0, the same addressing rule predicted the pair after a
manual request, at RX READY and after disable in all 1,792 INDEX trials.
A separate test applied two or six bytes without a manual pulse.
In 4,320 ordinary RX windows there were zero address matches and zero
software-CRC-verified advertisements. RF frequency, lock and ADC activity
remain unverified.

[Probe](main/index.h) · [RX loop](main/transition.h) ·
[Logs](../../docs/reference/c5-rx-index.txt) · [Checker](check_index.py)

## Lookup rule

Use the [832-byte window](TIMING.md#channel-frequency-memory). The first
four entries were `63 04 63 05` hex. With `0x600A0024 = 0` and
`0x600A0034 = 1`, block `0x63` offsets 4 and 5 read the bytes at
indices `i` and `i+1`. Each entry occupies the low byte of a word
at `0x600AE000 + 4 × index`. The following rule fits the tested rows.

```text
i = stride × (code + 2) − adjustment
```

| Input | Measured settings |
|---|---|
| Stride | Write `stride << 9` to `0x600A0028` under channel reset. Bit 8 of the same word reports DONE |
| Adjustment | 0 for `0x600A0030 = 0x00800000`. At stride 4, setting bit 7 gave 2 |
| Manual and late code | Low seven bits supplied at `0x600A001C` |
| READY code | `(BTMAC[0x508][6:0] + correction) mod 128`. Tested correction 0 and +4 in `0x600A001C[27:24]` |
| Code readback | `0x600A0020[14:8]` at each sample |

For example, with stride 2, correction +4 and adjustment 0, BTMAC
input 24 produces code 28. The two indices are 60 and 61, at
`0x600AE0F0` and `0x600AE0F4`. The code chooses the pair while
the table and both selector words stay fixed. The earlier
[TABLE experiment](TABLE.md) used explicit starting indices.

## INDEX

The probe held channel reset, forced the FE memory clock, selected
the window with `0x600AF038[0]`, wrote and checked a single table,
then cleared the selector. For k = 2…415 the bytes at indices 2k
and 2k+1 were `0x10 + floor(k/32)` and `0x20 + k mod 32`.
The checker confirms all adjacent pairs starting at indices 4…830
are unique, including odd starts. The selected starts in this sweep
range from 4 to 774. This test does not cover every possible start.

| Group | Stride | Correction | 0x600A0030 bit 7 | BTMAC +0x508 bit 8 |
|---:|---:|---:|---:|---:|
| 0 | 2 | 0 | 0 | 0 |
| 1 | 3 | 4 | 0 | 0 |
| 2 | 4 | 4 | 0 | 0 |
| 3 | 6 | 4 | 0 | 0 |
| 4 | 4 | 4 | 1 | 0 |
| 5 | 2 | 4 | 0 | 1 |
| 6 | 2 | 4 | 0 | 0 |

Each group swept x = 0…127. The reverse image reversed groups and x.
A manual pulse used `x XOR 64`, followed by a 200 µs wait and a fresh
channel reset. Automatic RX used x, whitening fixed to channel 37
and the complemented advertising access address. This separates the
manual and RX inputs. The mirror at BTBB +0x06C bits 12–6 returned x.
The READY pair matched its +32 alias and remained at END. DONE was
high at READY and END, low on disable and high again at the late check
after 200 µs. The late code and pair matched the manual ones.

The C6 team's channel-map question motivated groups 5 and 6.
The probe checked bit 8 readback. In 256 paired comparisons, toggling
it left the seven-bit mirror, READY code and pair unchanged. Its RF
effect is unknown. The complemented address was a control throughout
INDEX. These trials are excluded from the listening totals below.

## Listening with two and six bytes

TUNE and SEQUENCE held `0x600A0024` clear and left bit 7 of
`0x600A0030` clear. Each table stayed fixed across all channels and
clock controls. The firmware reset the channel logic between groups
of 40 windows and released it with `0x54000000`. It sent no manual
channel pulse, issued no explicit burst and made no direct analog
writes during listening. Code 0 supplied the late pair `6667`.

| Channel | BTMAC input | Code | TUNE start | SEQUENCE start | d = 60 | d = 72 |
|---|---:|---:|---:|---:|---|---|
| 37 | 0 | 4 | 12 | 36 | 1111 | 0E38 |
| 38 | 24 | 28 | 60 | 180 | 7777 | 638E |
| 39 | 78 | 82 | 168 | 504 | 5DDD | 238E |

The data pairs in hex are test inputs from [STAGE](TIMING.md#two-bytes-through-ready).
Neither divisor has been established for the C5.

- **TUNE** used stride 2, `0x600A0028 = 0x400` under reset and
  `0x600A0034 = 1`. The first four entries were the INDEX header.
- **SEQUENCE** used stride 6, `0x600A0028 = 0xC00` under reset
  and `0x600A0034 = 0x0A418820`. The first twelve entries were
  `63 04 63 05 63 13 68 07 68 00 68 00` hex. The six data bytes
  were the high and low test bytes, then `91 08 20` and a final
  control byte. This combines the pair with the earlier
  [ROUTE inputs](README.md#analog-routing-on-the-same-cold-session).
  Endpoint samples cannot establish the order of individual bus writes.

| SEQUENCE | Final byte at RX / code 0 | Block 0x68 at READY | After disable and 200 µs | Windows |
|---|---|---|---|---:|
| Normal | 30 / 20 | 30 08 3F 7F | 20 08 00 00 | 1,920 |
| Swapped | 20 / 30 | 20 08 00 00 | 30 08 3F 7F | 1,920 |

The four bytes above are offsets 0, 7, 2 and 3 in that order.
Block `0x63` offset 19 read `91` at READY in all 3,840 windows.
The two response bytes followed the control at all three channels.
After SEQUENCE the probe cycled power bit 31 and checked that offset 19
returned to `10`.

| Run | Ordinary, ADC clock on | Ordinary, ADC clock off | Complemented, clock on | Correct pair at READY and END | ADDRESS / verified |
|---|---:|---:|---:|---:|---|
| TUNE | 960 | 480 | 480 | 1,920/1,920 | 0 / 0 |
| SEQUENCE | 1,920 | 960 | 960 | 3,840/3,840 | 0 / 0 |

The [GAIN setup](GAIN.md#gain) enabled the front-end clocks and
cleared AGC_DIS. Stages 0 and 2 used the ordinary address with clocks
enabled. Stage 1 cleared the FE ADC clock. Stage 3 complemented the
address. Forward order was 0, 1, 2, 3 and reverse was 0, 3, 2, 1.
The ADC clock bit at READY matched each setting. The analog pair changed
even with the clock cleared. This rules out using that change alone as
an ADC activity check.

Forward order used d = 60 then 72, normal then swapped for each
SEQUENCE divisor, and channels 37–39. Reverse order reversed these
three choices. The late sample returned to `6667` in all 5,760 windows.
DONE followed the [TABLE sampling pattern](TABLE.md#controls-and-results).
The first ordinary READY pair per channel in each image supplies the
`sum` reference. The checker independently calculates each target pair.

## Reproduction and limits

One ESP32-C5 v1.0, 48 MHz crystal, TXRF off, RX power `EC000000`.
All six RAM images were native USB reloads in the same no-PHY session.
ROM and RAM reported reset cause `15` and entry power `0C000000`.
These are not independent power cycles. Each image restored 832/832
entries and its link map showed no allocated libphy.a sections.
Only test inputs and measured outcomes are reported. No vendor writes
or received packet contents were recorded.

Follow the [power removal](README.md#listening-after-power-removal)
and [ROM reload](README.md#reproduce-the-three-entries) procedures.
Use ESP-IDF v6.1.1 to build here and esptool 4.12.0 for the loader.

```sh
for probe in INDEX SEQUENCE TUNE; do
    for reverse in OFF ON; do
        idf.py -B "build-$probe-$reverse" -D IDF_TARGET=esp32c5 \
            -D PHY_CONTROL=OFF -D COLD_RX=ON -D REVERSE="$reverse" \
            -D RX_PROBE="$probe" build
    done
done
python ../../tools/trace/c5_listen.py --cold PORT build-INDEX-OFF/c5listen.bin
python3 check_index.py
```

Replace PORT and repeat the loader command for each image in build
order. Wait for DONE and return directly to ROM between images.
The checker reads the committed logs. Binary hashes identify the
recorded builds. Later modes were added after the initial INDEX runs.
