# ESP32-C5 channel memory at RX start and disable

**An automatic RX request can apply both bytes of a record in C5
channel memory without prior PHY startup.** With three records loaded,
firmware selected a record by writing a starting index. Rotating that
index changed the pair at READY while the digital channel code stayed
fixed. The [INDEX follow-up](INDEX.md) shows how the code selects the pair
with a fixed table and selector settings.

[Probe](main/table.h) · [RX measurements](main/transition.h) ·
[Two RAM logs](../../docs/reference/c5-rx-table.txt) ·
[Checker](check_table.py) · [Earlier explicit burst](TIMING.md)

## Scope

One ESP32-C5 v1.0 with a 48 MHz crystal. Both runs were native USB RAM
reloads in the [same no-PHY session](GAIN.md#power-on-and-two-usb-reloads).
ROM and RAM reported reset cause `15` and entry power `0C000000` in hex.
Neither run was the first image after power removal. Neither link map
allocated sections from libphy.a. RX power was `EC000000`, TXRF off.
The experiment did not record vendor writes or packet contents.

Across 2,880 ordinary and 480 complemented access-address windows there
were **zero ADDRESS events and zero software-CRC-verified PDUs**.
Analog readback establishes neither RF frequency nor oscillator lock.
External RF response and ADC activity were not measured here.

## What was written

Hold the channel in reset with `0x600A001C = 0x10000000`. Force the
FE memory clock with `0x600AF01C[4]`. Set `0x600AF038[0]`, write and
check 832 byte values at `0x600AE000 + 4 × i`, then clear the selector.
The [earlier memory test](TIMING.md#channel-frequency-memory) describes
the tested range. Restore all 832 bytes under reset after the run.
Both images verified 832/832 after restoration.

Each record has six consecutive entries, in ascending address order.
For example, entries 12–17 in the first forward table hold
`63 04 5D 63 05 DD` hex. The result at block `0x63`, offsets 4 and 5,
is `5DDD`. All entries from 18 onward hold `05`. Index 24 supplies
the control with no `63` record. No explicit I²C burst was issued.

| Test input | Start 0 | Start 6 | Start 12 |
|---|---|---|---|
| BTMAC input at +0x508 | 0 | 24 | 78 |
| Digital result at READY | 4 | 28 | 82 |
| Table A, d = 60 | 1111 | 7777 | 5DDD |
| Table B, d = 72 | 0E38 | 638E | 238E |

The last two rows give the low 16 bits of `floor(result × 65536 / d)`
in hex. These [test words](TIMING.md#two-bytes-through-ready) have
no established C5 frequency assignment.

With channel reset asserted, write the following two registers. This
describes tested combinations only. The shifts specify how the probe
constructed the words. Field widths and other encodings remain open.

| Register | Input | Observed effect |
|---|---|---|
| `0x600A0024` | `(rx << 22) \| (back << 12) \| 0x82` | `rx` selects the READY pair. `back` selects the manual and late pair. Tested starts 0, 6, 12 and the fill control at 24 |
| `0x600A0024` | Replace `0x82` with `0x42` | READY changed only the high byte. The late pair still took both bytes |
| `0x600A0034` | 1 for both bytes, 0 for the control | With 0 and the `0x82` form, only the high byte changed at both samples |

For instance, with Table A, channel 37, `0x600A0024 = 0x00006082`
and `0x600A0034 = 1`, the pair went from `6667` to `1111` at
READY, held at END and read `7777` at the late sample. Changing the
first word to `0x00018082` left `1111` at the late sample. Both groups
omitted the manual pulse.

## Controls and results

The forward image ran Table A then B, modes 0–6, channels 37–39.
The second reversed all three orders. Each group had 40 windows.
A table stayed fixed for all 21 groups. “Next” means cycling starts
0 → 6 → 12 → 0 regardless of execution order. “High” means the
specified record's high byte with the primed low byte `67`.

| Mode | RX start | Back start | READY and END | Late pair | Windows |
|---:|---|---|---|---|---:|
| 0 | Fill | Next | 6667 | Next | 480 |
| 1 | Target, 0x42 form | Next | Target high | Next | 480 |
| 2 | Target, +0x34 zero | Next | Target high | Next high | 480 |
| 3 | Next | Next | Next | Next | 480 |
| 4 | Target | Next | Target | Next | 480 |
| 5 | Target, complemented address | Next | Target | Next | 480 |
| 6 | Target | Fill | Target | Target | 480 |

Modes 0–3 first tested a separate bit 17 pulse using the digital result
as manual input. All 48 manual pairs matched the late column. Modes
4–6 omitted the pulse and reached the target in 1,440/1,440 windows.
The reversed image began with mode 6 before any manual pulse.

Before **every** RX start, software wrote and verified `6667` on select
4. RX used channel control `0x54000000`, BTMAC input 0, 24 or 78 and
the matching whitening index. At READY, the input mirror, digital
result, +32 analog alias and nonblank offset-1 check passed in every
window. All END samples equaled READY. The late pair was sampled
after the disabled event, an immediate DONE check and pair read,
then a 200 µs delay. Each late pair matched its +32 alias.

DONE at `0x600A0028[8]` was high at READY and END, low at the immediate
post-disable check and high again at the late check in 3,360/3,360
windows. It was already high just before RX starts 2–40 of each group
(39/40 idle samples). A single high read cannot establish a fresh
completion. The sampling points do not time either transition.

## Reproduce

Use the [power removal procedure](README.md#listening-after-power-removal)
on a dedicated board, keep the installed application out of the session,
and follow the [USB ROM reload procedure](README.md#reproduce-the-three-entries).
Use ESP-IDF v6.1.1 for the builds and esptool 4.12.0 for the loader.
Build from this directory.

```sh
for reverse in OFF ON; do
    idf.py -B "build-table-$reverse" -D IDF_TARGET=esp32c5 -D PHY_CONTROL=OFF \
        -D COLD_RX=ON -D REVERSE="$reverse" -D RX_PROBE=TABLE build
done
python ../../tools/trace/c5_listen.py --cold PORT build-table-OFF/c5listen.bin
# After DONE, return directly to ROM before loading the second image.
python ../../tools/trace/c5_listen.py --cold PORT build-table-ON/c5listen.bin
python3 check_table.py
```

The checker reads the committed logs. A `table` row uses `ffff` for
an omitted pulse. The `pair` row gives the first READY word, number
equal to that first word, END matches against each window's READY,
first late word, number equal to that late word and late DONE count.
The `sum` reference is the first ordinary READY pair for that channel
in that image. It differs between orders. The `staged` count compares
against the requested channel's calculated target independently.
