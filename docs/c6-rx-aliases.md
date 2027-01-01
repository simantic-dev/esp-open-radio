# Do the eight C6 tuning addresses change the received spectrum?

One ESP32-C6 rev 0.2 with a 40 MHz crystal, 1 January 2027 UTC.
The [earlier bus test](analog-readback.md) found eight copies of the same
two bytes. Here we wrote through each copy while the receiver was running.

**All eight pairs showed evidence of receive tuning.** All 128 writes
read back across every pair. The predicted new bin beat the old one in
116/128 captures, with a median advantage of 6.91 dB. Every individual
address favored the new bin in at least 6/8 trials. Only 11/128 predictions
were the strongest bin in the spectrum. These results support a shared
tuning word on this board without establishing identical RF performance.

![Spectrum differences for 16 addresses, split by high and low byte](assets/c6-rx-aliases.svg)

## How to repeat it

Use the [C6 UART0 RAM build](../fw/README.md#c6-capture-with-the-poke-server)
and an idle board. Check the reserved bank and set the expected base MAC as
described there. Run each setting on a separate boot.

```sh
for mode in words aliases aliases-reverse aliases-ab-reverse aliases-ab endpoints
do
    python3 tools/trace/c6_divider.py "$PORT" --expected-mac "$BASE_MAC" "$mode" || break
done
```

Espressif's public test API starts RX once on channel 7 per boot. After startup
the [host tool](../tools/trace/c6_divider.py) uses the RAM console to set
block `0x62`, register `0x10`, bit 3, then write one byte per step through
block `0x63`. The [C6 bus function](../fw/poke/main/main.c) sends all eight
address bits through `0x600AF804`. It does not mask the page bits away.
This tests direct control after startup. A ROM-independent cold start and
absolute RF reception remain untested.

The first forward sweep starts at C000 and visits B000, B080, C080, C000 on
each page in ascending order. The reverse sweep visits C080, B080, B000,
C000 in descending page order. After looking at those two boots we chose
A000 in place of C000 for the second pair and ran reverse first. That makes
**every step a one-bit change**, including the high byte. The low byte
always toggles bit 7. Read all eight pairs before and after each capture,
with a 50 ms wait before capture. Restore the saved bytes, verify all pairs,
restore the divider, stop RX and reset.

## What counts as a match?

Using [E278](measured-behaviour.md#e278----c6-receive-divider-and-direct-tuning-2026-12-31),
predict the signed baseband bin from the word W. For these settings the
nearest crystal harmonic is 51 × 40 MHz. The units in the numerator are MHz.

```text
k = ((2400 + 60 × W / 65536) × 5/6 − 2040) / (80 / 8192)
```

| Word | Bin | Word with low bit 7 set | Bin |
|---|---:|---|---:|
| A000 | −896 | A080 | −886 |
| B000 | −576 | B080 | −566 |
| C000 | −256 | C080 | −246 |

One high-byte step moves the prediction by 320 bins (3.125 MHz), one
low-byte step by 10 bins (97.65625 kHz). For each 8192-sample bank, verify
both signed sums and sums of squares, remove the mean and apply a periodic
Hann window to I + jQ at nominal 80 MS/s. No peak search enters the score.

In the [reduced data](reference/c6-rx-aliases.txt), subtract `other_high_dB`
for addresses ending in 4, or `other_low_dB` for those ending in 5, from
`target_dB`. This compares the new and old predicted bins **in the same
capture**. Count strictly positive differences. The global peak excludes
bins −10 through +10. An additional paired check averages the two dB
differences for opposite directions along the same edge at the same
address. This cancels a fixed preference for one frequency. Counts describe
one board and repeated boots, with no assumption of independent samples.

| Sweep in boot order | New bin stronger | Median difference | New bin strongest |
|---|---:|---:|---:|
| B/C forward | 24/32 | +5.16 dB | 0/32 |
| B/C reverse | 31/32 | +7.93 dB | 4/32 |
| A/B reverse | 31/32 | +7.95 dB | 4/32 |
| A/B forward | 30/32 | +6.51 dB | 3/32 |

High-byte changes favored the predicted bin 56/64 times and low-byte
changes 60/64. Excluding the seven captures where I or Q reached a rail
leaves 109/121. Of 64 opposite-direction pairs, 62 favored the prediction.
The exceptions were A000 ↔ B000 at `0x24` (−0.63 dB average) and
C000 ↔ C080 at `0xE5` (−5.65 dB average). Only the latter missed in
both directions.

## Follow-up on the two low-byte endpoints

On a separate boot we repeated C000 → C080 → C000 through addresses
`05 E5 E5 05`, repeating that order four times. We chose this test after
seeing the two misses at `0xE5` and kept it separate from the main score.

| Address | New bin stronger | Median difference | Positive round trips |
|---|---:|---:|---:|
| 0x05 | 12/16 | +2.73 dB | 6/8 |
| 0xE5 | 14/16 | +4.59 dB | 7/8 |

No capture hit a rail or put the expected bin first globally. Neither
address won every comparison. The repeat gives no clear evidence for a
persistent failure at `0xE5`.

## Why score two bins?

We first repeated E278's five direct word writes per boot. The local search
selects the strongest bin within two bins of either sign. The table counts
only exact signed matches to the prediction. The global column uses the
strongest bin outside the central 21 bins.

| Run | RAM image | Exact local | Exact global |
|---|---|---:|---:|
| [E278, two earlier boots](reference/e278-c6-divider.txt) | Original | 10/10 | 9/10 |
| baseline | Rebuild | 4/5 | 0/5 |
| old1 | Original | 5/5 | 0/5 |
| old2 | Original | 3/5 | 2/5 |
| new2 | Rebuild | 1/5 | 0/5 |

Both images gave weaker results here. We cannot assign the difference to
the rebuild or assume identical board and bench conditions across dates.
The alias sweeps all used the rebuild. No external reference transmitter
was used. We retained spectral summaries only. All nine RAM boots
completed RX stop and reset. The 8 MiB flash checksum matched before and after.

The capture method follows [ESPARGOS](https://espargos.net/espsdr/).
The divider hypothesis comes from [h0m3us3r's eSpDR](https://github.com/h0m3us3r/eSpDR)
and the crystal reference test from [Konrad Beckmann's work](https://kbeckmann.github.io/esp32-multiband-sdr/docs/findings.html#lo).
