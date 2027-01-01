# ESP32-C6 channel request from the UART loader

On one rev 0.2 C6, **bit 25 at `0x600A00C0` let our own channel request
reach DONE with all four RF power controls clear**. This gives us a
digital startup test before analog bring-up. The synth word stayed where
we put it. I/Q remained constant within each standalone capture.

[Measurements and firmware hashes](../../docs/reference/c6-channel.txt)
from 1 January 2027 UTC. These are RTS resets into the ROM loader, with
a 40 MHz crystal. The flash app can run between tests. The standalone
programs inherit loader state and call no ROM functions or libraries.
A power cycle with no prior firmware execution remains untested.

## Repeated request test

[request.c](request.c) checks that the clock map and both front-end
clock words start at zero and the channel word reads `0x40000000` after
clock setup. It leaves `PMU_RF_PWC` unchanged at `0x08000000`. The smallest
working setup tested was case `2d2000` and its reverse `2f2000`.

1. Select the PLL clock root and the 80 MHz CPU divider as in [the clock test](README.md).
2. Force on FE APB and FE 80 MHz at `0x600A9818` (bits 16 and 13).
   Force on the modem I²C master at `0x600AF01C` (bit 2).
3. Hold bit 30 of `0x600A00C0` low with bit 25 set for 32 loop iterations.
   Release reset by setting bit 30. Check the word and require
   `0x600A00CC[8]` to be zero. This rejects a stale completion.
4. Pulse bit 14 high then low. Poll `0x600A00CC[8]` for up to 10,000 reads.
   No analog bus command, data dump, Wi-Fi driver or PHY initialization
   is needed for this test.

Each case ran on two boots, reversing the order of four arms. Each arm
ran 32 times per boot. Counts are repeated trials on one device.

| Clock change from case 252000 | Cases | Both bit 25 and pulse | Pulse only | Bit 25 only | Neither |
|---|---|---:|---:|---:|---:|
| FE clocks enabled and forced, I²C forced | 252000, 272000 | 64/64 | 0/64 | 0/64 | 0/64 |
| Omit FE enable writes, retain force | 2d2000, 2f2000 | 64/64 | 0/64 | 0/64 | 0/64 |
| I²C enable at 600AF018 bit 2 instead of force | 152000, 172000 | 0/64 | 0/64 | 0/64 | 0/64 |
| Leave I²C clocks as found | 52000, 72000 | 0/64 | 0/64 | 0/64 | 0/64 |
| Omit FE 80 MHz | 250000, 270000 | 0/64 | 0/64 | 0/64 | 0/64 |
| Leave CPU clock as found | 212000, 232000 | 0/64 | 0/64 | 0/64 | 0/64 |

The test measures completion in a bounded window. The CPU change also
changes elapsed time per poll. An exploratory boot omitting FE APB
failed its instrument checks and was excluded. The role of bit 25 inside
the controller is unknown.

## Where the bit came from

The [public ESP-IDF sleep code](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_hw_support/lowpower/port/esp32c6/sleep_phy.c)
names the reset, request and completion bits. The clock names come from
[MODEM_SYSCON](https://github.com/espressif/esp-idf/blob/v5.4.4/components/soc/esp32c6/include/modem/modem_syscon_reg.h)
and [MODEM_LPCON](https://github.com/espressif/esp-idf/blob/v5.4.4/components/soc/esp32c6/include/modem/modem_lpcon_reg.h).
Bit 25 comes from a hardware experiment. In a separate RAM image after
`esp_phy_enable(PHY_MODEM_WIFI)`, [the probe](../../fw/poke/main/c6_rx_fields.h)
cleared one active bit for a fresh request and restored the word. Only
removing bit 25 among eight candidates prevented completion at 200 µs in
both orders. An omitted pulse and a fresh successful request bracketed
the test. We retained functional results, without recording or replaying
vendor startup writes.

With the E278 channel 7 receiver running, removing FE 80 MHz blocked
fresh completion while 30/30 banks still had nonzero I/Q variance.
Removing FE 160 MHz allowed completion with 30/30 banks flat. Both
recovered when the clocks returned. Baseband reset also recovered.
Front-end reset left samples flat through the delayed check and a new
channel request failed. Comparing stable reads 20 ms apart across
307 addresses identified 51 persistent differences on both FE resets.

A second test covered 42 of those words, excluding the eight channel
words and PWDET at `0x600A0810`. On two boots after ordinary PHY startup,
524 of 576 individual clears read back correctly before and after a
512-word capture. After 100 µs settling, at least 503 of 510 pairs differed
from the pair two positions earlier. No held clear stopped variation.
Clearing either the baseband gate or FE 160 MHz did stop it on both boots.
This screen cannot exclude changes in sensitivity, gain or frequency.

## How far this gets us

[channel.c](channel.c) adds the E272 SRAM capture with omitted triggers
and guard checks. Each of 28 boots produced ten triggered banks of 8192
words. The low 20 bits were constant within **all 280**. The first 12
boots varied clocks, reset, maps, power and synth search without bit 25.
None reached DONE. With bit 25 and a request, DONE rose at stages 2 and 6
even with receive power off. The status was low on the first read of
each request and high by the end of polling. It stayed low on the shams.

Cases 31e, 31f, 71f and 71e set the E247 fractional word at analog block
`0x63`, bytes 4 and 5, to A000 and B000 in both orders. All four requests
across the two pulsed boots completed. Each marker persisted through
the pulse and the corresponding omission. The probe checked restoration
of the initial word. A successful handshake alone cannot establish PLL
lock, tuning, reception or packet decoding.

The separate IDF controls in [domains.py](domains.py) help reject false positives.

* Without linked PHY, BT baseband or RF test objects, six boots yielded six
  constant banks and six banks with just two alternating pairs. Compare
  the low 20 bits at lag two before accepting variation.
* With normal PHY startup but no RF test library, setting the baseband
  gate at `0x600A981C[1]` produced variation on four boots. Restoring it
  returned the samples to flat. The gate alone on a clocks-only control
  once produced 3257 distinct pairs. Variation needs an RF reference.
* In the normal PHY image the predicted signed FFT bin beat the other bin
  in only 9/16 A000/B000 comparisons. This is inconclusive. See
  [E278](../../docs/reference/e278-c6-divider.txt) and
  [the divider test](../../tools/trace/c6_divider.py) for the different
  initialized receiver conditions and credit to h0m3us3r and kbeckmann.

The next independent receiver check needs a repeatable response to a
known external signal, including a source-off control. Wi-Fi and BLE
packet checks remain separate.

## Reproduce

From the repository root with the ESP-IDF v5.4.4 toolchain, esptool 4.x,
a free UART0 bridge and the expected base MAC, run the digital check.

```sh
bash experiments/c6bb/build.sh
python3 experiments/c6bb/test.py
mkdir -p build/c6bb/logs
for c in 252000 152000 52000 250000 212000 2d2000 2f2000 232000 270000 72000 172000 272000
do
    python3 experiments/c6bb/run.py "build/c6bb/request-$c.elf" \
        --port "$PORT" --expected-mac "$BASE_MAC" --log "build/c6bb/logs/request-$c.log" || break
done
python3 experiments/c6bb/run.py build/c6bb/logs/request-2d2000.log
```

The reader refuses existing log paths. Instrument success checks the
run structure. Compare the arm counts separately. For paired captures
substitute `channel-103.elf` and controls `channel-102.elf` and
`channel-03.elf` with fresh logs. These three leave RF power off.
`channel_done` reports first, seen and last status. The shot's `done`
is the separate SRAM dump completion bit.

Other channel cases with case bit 3 set use receive power and analog
writes. IDF tests may run vendor calibration. Use an isolated RF bench
for these tests and for the undocumented field interventions. No
transmit command is issued. The TX power bit check cannot rule out
unintended emissions.

Build the two optional UART RAM controls into fresh directories.

```sh
(
  cd fw/poke
  for mode in c6basic c6noinit
  do
    out="$PWD/../../build/$mode"
    flag=0
    if [ "$mode" = c6noinit ]; then flag=1; fi
    idf.py -B "$out" -D SDKCONFIG="$out.config" -D IDF_TARGET=esp32c6 \
      -D POKE_C6_CAPTURE=1 -D POKE_C6_NO_PHY="$flag" \
      -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.c6capture;sdkconfig.c6uart;sdkconfig.c6basic" build || exit 1
    grep '_heap_start =' "$out/poke.map"
  done
)
python3 experiments/c6bb/domains.py "$PORT" --expected-mac "$BASE_MAC" noinit
```

Check that the heap starts below `0x40840000`. In the noinit map, check
allocated sections for members of libphy, libbtbb and librftest. The
linker also lists unused archives and discarded sections. The basic
image still links libphy and libbtbb. Use `basic` for the baseband gate,
`basic-ack` and `basic-ack-reverse` for individual channel clears,
and `basic-fields` and `basic-fields-reverse` for the 42-word screen.
Each invocation resets the chip. The other initialized modes such as
`req-fe80` require the [E278 UART RAM build](../../fw/README.md).
