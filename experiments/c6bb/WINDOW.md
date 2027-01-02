# C6 oscillator tuning from the UART loader

On one ESP32-C6 rev 0.2, a manual sweep found a bounded range of coarse
codes at each of 29 requested frequencies from 2402 through 2458 MHz.
All 116 selected midpoints read back inside that range. The automatic
search immediately before each sweep read inside it 50 times. **Absolute
frequency and PLL lock remain unmeasured.** The C6 still missed the S3's
BLE test packets after centering.

![C6 coarse code ranges by requested frequency](window.svg)

The [measurements](../../docs/reference/c6-window.csv) are from 2 January
2027 UTC on a 40 MHz board. [window.c](window.c) is a freestanding RAM
program with no linked libraries or ROM calls. It inherits the UART ROM
loader's state after an RTS reset. The installed flash application can run
between trials. A power cycle without prior firmware remains untested.

## What moves the window

We used Open Radio's E247 frequency model with N = 40. The program writes
the 16-bit fraction at analog block 0x63, registers 4 and 5, between
writes of 0x10 and 0xE0 to 0x62.0. It records the automatic search result
at 0x62.5 and status at 0x62.12, then sweeps 0x62.1 from 0x90 to 0xF0 and
back. The receiver power mask is 0xE0000000. TXRF stays clear.

In eight boots we tested all four combinations below, reversing both
frequency and sweep order. Each boot uses 2402, 2426 and 2450 MHz and
returns to its starting setting. A valid interval has status 4 below the
interval, 0 inside it and 8 above it, in increasing code order.

| 0x62.11 bit 6 | 0x62.2 bit 4 | Bounded on both passes | Response |
|---|---|---|---|
| 1 | 0 | 8/8 | Midpoints D6, C9 and BC in increasing frequency order |
| 1 | 1 | 0/8 | 9 throughout |
| 0 | 0 | 0/8 | No bounded interval |
| 0 | 1 | 0/8 | No bounded interval |

In every one of the 32 triggered captures the low 20 bits remained
constant across 8192 words. All 32 omitted triggers left the bank untouched.
The diagram uses a separate four-boot run with no captures.

## Repetition across the lower band

With the working bit combination, we requested 29 frequency words at
2 MHz spacing on each boot, in ascending, descending, descending and
ascending order. These are repeated measurements on a single chip.

* The 232 passes each had one interval, four to six codes wide. Both
  edges agreed exactly in 111/116 pairs. The selected midpoint from the
  first pass lay inside both intervals in all 116 pairs. All four boots
  agreed on the midpoint for 26/29 settings. The others differed by one.
* The 50 automatic results with status 0 were within one code of the
  selected midpoint. The other 66 had status 4 and returned 0x84 or 0x88.
  The automatic search always preceded the manual sweep, so this does
  not separate settling time from the effect of writing the code.
* The E247 integer term above this range remains open. Do not extrapolate
  to BLE advertising channel 39 at 2480 MHz.

The CSV stores both traces in increasing code order, one hex digit per
read, starting at 0x90. The case and stage are hexadecimal. Empty center
fields indicate no bounded run. Empty I/Q fields indicate no capture.
Each row includes the ELF digest and boot time. The grid cases are a and b.

## Test during BLE reception

The [packet trial](../c6air/main/open.h) scans a shorter interval from
0xAC to 0xE0 in both directions and takes the midpoint of the overlap.
It rejects a missing edge, reversed transition or empty overlap.
The C6 image uses IDF startup and ROM delays. Its allocated linker map
has no members from libphy, libbtbb, libbt, libble_app or librftest.
The S3 reference uses Espressif PHY startup.

| C6 receive image | Verified S3 test packets | Record |
|---|---:|---|
| Initialized, 37 then 38 | 20 + 21 | [Before](../c6air/results/window/0-rx.txt) |
| Manual, forward | 0 | [Forward](../c6air/results/window/1-center.txt) |
| Manual, reverse | 0 | [Reverse](../c6air/results/window/2-center.txt) |
| Initialized, 38 then 37 | 19 + 21 | [After](../c6air/results/window/3-rx.txt) |

The last two END fields are selected code and count of READY checks
where that code read back and 0x62.12 was zero. All 420 checks passed.
There were zero access address events. Four matched bursts accounted
for 168 windows and 96 scheduled test transmissions. The remaining 252
windows were silent-source or wrong-channel controls. Timing varies
by arm, so these counts cannot estimate sensitivity. The initialized
controls use the original receiver without the extra analog reads.
Both boards were reset and their 8 MiB flash digests matched.

The next measurement should establish whether a known external signal
changes the raw samples with this setup. A source-off trace and a
frequency step would distinguish a stationary internal pattern from a
moving receive signal. Check gain, ADC clocks and sample routing before
adjusting packet decoding.

## Prior work and reproduction

[ESPARGOS](https://github.com/ESPARGOS/esp-sdr/blob/1e8715f04a7776cadf5767db8613c9cd23200b75/docs/rx-controls.md)
describes the voltage window and its limits as a lock indicator.
[h0m3us3r's S3 study](https://github.com/h0m3us3r/eSpDR/blob/main/docs/RADIO.md#tuning-the-pll)
inspired the bidirectional C6 test. [kbeckmann's C6 receiver](https://github.com/kbeckmann/esp32-multiband-sdr/blob/be034e55524d3cab649e549505a67efdb5f44def/src/firmware/main/radio.c#L149-L168)
uses PHY calibration before retuning. The C6 measurements here come from
our own programs. We did not trace or replay vendor controller writes.

From the repository root, replay the recorded checks with no hardware.

```sh
python3 experiments/c6bb/test.py
python3 experiments/c6air/test.py
```

For a new measurement use the [UART0 setup](CHANNEL.md#reproduce) and
an idle dedicated board. The test resets the device. Use an isolated RF
bench for analog experiments. This program issues no transmit commands.
Use a fresh log directory.

```sh
bash experiments/c6bb/build.sh
mkdir build/c6bb/window-logs
n=0
for c in 2 5 0 7 6 1 4 3 a b b a; do
    n=$((n + 1))
    python3 experiments/c6bb/window.py "build/c6bb/window-$c.elf" \
        --port "$PORT" --expected-mac "$BASE_MAC" \
        --log "build/c6bb/window-logs/$(printf '%02d' "$n").log" || exit 1
done
python3 experiments/c6bb/window.py build/c6bb/window-logs/*.log > build/c6bb/window.csv
```

For the optional two-board trial first build the [packet controls](../c6air/README.md#repeat-on-a-dedicated-bench).
The S3 transmits short advertisements. Use the authorized bench with
both ports reserved. Build the additional receiver with ESP-IDF v5.4.4.

```sh
(cd experiments/c6air && idf.py -B "$PWD/../../build/center" \
    -D SDKCONFIG="$PWD/../../build/center.config" -D IDF_TARGET=esp32c6 \
    -D AIR_NO_PHY=1 -D AIR_OPEN=1 -D AIR_WINDOW=1 build)
python3 experiments/c6air/bench.py "$C6" "$MAC6" "$S3" "$MAC3" center
python3 experiments/c6air/bench.py "$C6" "$MAC6" "$S3" "$MAC3" center --reverse
```
