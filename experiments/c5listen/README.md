# ESP32-C5 passive BLE listener

This RAM experiment counts legacy advertising-channel PDUs without sending a
scan request. It uses the [C5 Bluetooth register sequence](../../docs/chips/esp32c5.md)
and reports aggregate counts. No addresses or payloads are printed.

[Front-end clocks and channel control](GAIN.md) covers the ADC clock test,
channel readback and packet verification after PHY startup.

[Channel memory and analog commands](TIMING.md) records how to stage
both bytes before RX without PHY startup and how to check them at READY.

[Automatic RX and disable](TABLE.md) shows how the C5 applies a selected
record at READY and what changes after RX stops.

[Channel-indexed analog writes](INDEX.md) gives the lookup rule, a
two-byte example and a six-byte test across blocks 0x63 and 0x68.

[Controlled BLE reception test](AIR.md) compares the C5 with an nRF
sniffer while a C3 broadcasts a fresh test identifier.

## Reproduce

Use an idle C5 v1.0 with native USB Serial/JTAG. The loader resets the chip on
entry and exit. The installed app may run before and after the test. Use an
idle board whose existing firmware may safely run. The probe changes analog
power, clocks and radio registers. It does not write firmware to flash.

With ESP-IDF v6.1.1 active, build from this directory. Use esptool 4.12 for
the Python runner (a separate environment if needed). Replace PORT with the
native USB serial device.

```sh
idf.py -D IDF_TARGET=esp32c5 -D PHY_CONTROL=OFF -D REVERSE=OFF build
python ../../tools/trace/c5_listen.py PORT build/c5listen.bin
idf.py -D PHY_CONTROL=OFF -D REVERSE=ON build
python ../../tools/trace/c5_listen.py PORT build/c5listen.bin
idf.py -D PHY_CONTROL=ON -D REVERSE=OFF build
python ../../tools/trace/c5_listen.py PORT build/c5listen.bin
```

The first two builds omit the PHY startup call. The third explicitly calls
`esp_phy_enable(PHY_MODEM_BT)` once before listening. Each run starts from a
loader reset. Prior RF calibration or modem state can survive this reset.
A true power-on test requires independent control of power and boot mode.

## Read the counts

Each line covers 60 receive windows on one channel. `end` and `off` count the
corresponding hardware events. `address` counts access-address matches and
`hw` counts completed windows with the CRC-good event. `verified` also requires
an address event, a legacy PDU type 0–6, a length of 6–37 bytes and a software
CRC-24 over the header and payload matching BTMAC +0x40C. The access address
is 0x8E89BED6, complemented for the negative controls. Counts can include
repeated advertisements. The number sent is unknown.

Before each `cycled` group the test clears PMU_RF_PWC bit 31 for 2 ms, restores
it and writes block 0x63 offset 19 on select 4. `gate` and `after` show that
byte and offset 0 of 0x68 on select 5 and 0x65 on select 12, before and after
the group. A starting value need not persist while listening.

## C5 v1.0 results

[Board log](../../docs/reference/c5-listen.txt) from one board with a
previously running PHY-assisted peripheral. The two builds without the
PHY call verified 188, 349 and 292 PDUs on channels 37, 38 and 39 respectively.
All 829 hardware CRC passes also passed the software check. The complemented
access address produced zero matches in 720 windows.

| Build | Initial | Start 10 | Start 11 | Start 12 | Start 13 | Wrong address |
|---|---:|---:|---:|---:|---:|---:|
| No PHY call, forward | 87 | 77 | 62 | 67 | 75 | 0 |
| No PHY call, reverse | 99 | 92 | 80 | 101 | 89 | 0 |
| PHY control, forward | 98 | 76 | 80 | 78 | 71 | 0 |

Each starting condition has 180 windows per build. Wrong-address counts
combine two groups of 180. Traffic was ambient and varied over time, so the
counts do not measure sensitivity or a delivery ratio. In all twelve cycled
groups, the final readback was `91` at 0x63 offset 19, `30` at 0x68 offset 0
and `00` at 0x65 offset 0. The test does not establish when that change
happened or which setting is necessary for reception.

The two no-call builds had no libphy.a object contributions between
"Linker script and memory map" and "Cross Reference Table" in the GNU link
maps. The PHY control did. This does not exclude retained hardware state.

## Listening after power removal

Use a separate build directory and the ESP-IDF version above. The cold build
enables the PHY and BT **clocks** via the public modem clock API. It excludes
the PHY startup call. Use esptool 4.12 for the Python step.

```sh
idf.py -B build-cold -D IDF_TARGET=esp32c5 -D COLD_RX=ON -D PHY_CONTROL=OFF -D REVERSE=OFF build
python ../../tools/trace/c5_listen.py --cold PORT build-cold/c5listen.bin
```

Before running Python, remove all power from the board for ten seconds.
Hold BOOT while restoring power, release BOOT after two seconds, and leave
RESET alone. Confirm the native USB port belongs to the C5. The runner
attaches directly to ROM with no reset command and closes the port without
booting the flash app. A USB reset reason can still appear. Do not use a ROM
reset code or the power word alone to infer a physical power cycle.

The runner accepts ROM power words `08000000` and `0C000000`. The first was
seen immediately after manual power removal. The second was also present
after direct ROM reloads of our RAM test. At RAM application entry the
firmware checks for `0C000000` before enabling clocks. The receiver uses
`PMU_RF_PWC = EC000000`, with TXRF clear. Each group has 20 receive windows
on each of channels 37, 38 and 39. The test restores the starting power word
on normal completion. Other modem state can persist between ROM reloads.

### Channel request

The [C5 sleep code in ESP-IDF v6.1.1](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_hw_support/lowpower/port/esp32c5/sleep_phy.c)
identifies the active-low reset at `0x600A001C[30]`, request at bit 17
and DONE at `0x600A0028[8]`. We varied the other bits on hardware.
For each mask the test holds reset for 10 µs, releases it and checks that
DONE is low. It then pulses bit 17 or omits the pulse and reads DONE after
500 µs. It repeats this 32 times before starting receive windows.

| Extra bits | Manual pulse | DONE after 500 µs per run | DONE at READY / END / disabled |
|---|---|---:|---|
| None or 25 | Either | 0/32 | 0 / 0 / 0 |
| 28 | No | 0/32 | 1 / 1 / 0 |
| 28 | Yes | 32/32 | 1 / 1 / 0 |
| 28 and 29 | No | 0/32 | 0 / 0 / 0 |
| 28 and 29 | Yes | 32/32 | 1 / 1 / 1 |

With bit 29 set, a high value can persist from the manual request through
disable. Check for an initial low before counting a new completion.

### Receive results

The [measurements](../../docs/reference/c5-cold-listen.txt) cover one
48 MHz C5 v1.0 across two physical power cycles with BOOT held. The
same forward binary ran after both a USB loader reset and a power-on reset.

| Run | Reset reason (hex) | ROM power | RAM entry power | Clock word at 0x600A9C14 after setup |
|---|---|---|---|---|
| Reverse, after earlier RAM probes | `15` USB_UART_HPSYS | `0C000000` | `0C000000` | `003FFDFF` |
| Forward, after reverse | `15` USB_UART_HPSYS | `0C000000` | `0C000000` | `003FFDFF` |
| Forward, first image after power removal | `01` POWERON_RESET | `08000000` | `0C000000` | `003FE000` |

The first two runs shared a power cycle. The initial RAM probe in that
session stopped before enabling the radio because it expected the ROM
power word at app entry. Later probes used direct USB reloads. The third
run entered ROM after a separate power cut. ROM and RAM both reported
the power-on reason. The installed application did not run between ROM
and the listener. Every recorded trial result matched the earlier forward
run despite the different clock word.

Each run reached READY, END and disabled in all 780 windows. All 720
standard-address windows and 60 complemented-address windows per run timed
out with BTMAC +0x860 equal to 1. No address match or verified packet
occurred. We used ambient traffic without a simultaneous reference receiver.

The first READY sample of each group showed `01004006`, `01004606` and
`01005386` at BTBB +0x06C on channels 37, 38 and 39. Bits 12–6 give
0, 24 and 78. Analog block 0x63 offsets 4–5 stayed at `66 67` in all
samples. DONE establishes completion of a digital request. We have no
measurement of the actual oscillator frequency or lock.

With bit 28 set and no manual pulse, four additional groups per run
cycled power bit 31, set 0x63 offset 19 to `91` and alternated offset 1
between `AB` and `AA`. At 0x68 on select 5, we wrote `08` to offset 7 and
`20` then `30` to offset 0. Offsets 2–3 returned `3F 7F` with `AB` and
`3F 40` with `AA`. READY samples showed `91` at 0x63 offset 19 and `30`
at 0x68 offset 0. The RF effect remains unresolved.

Set `-D REVERSE=ON` in the cold build to reverse the order of both tests.
The two cold link maps had no libphy.a object contributions in the linked
memory map. No vendor controller writes were traced.

## Bit 29 during passive reception

[Three runs and a standalone request](../../docs/reference/c5-transition.txt)
on the same C5 v1.0 distinguish an uninitialized receiver from one that
retains state across a USB loader reset. The first run followed earlier RAM
tests without PHY startup. All three reported USB reset reason `15`. Only
the separate first-image experiment above confirmed a power-on reset.

| Entry | ROM power | Ordinary address matches / 720 | Software CRC passes on 37 / 38 / 39 | Total verified | Verified after clearing bit 29 / 240 |
|---|---|---:|---|---:|---:|
| Before PHY startup | `0C000000` | 0 | 0 / 0 / 0 | 0 | 0 |
| Call PHY once | `0C000000` | 459 | 148 / 138 / 122 | 408 | 138 |
| USB reload, no further PHY call | `FF800000` | 464 | 142 / 146 / 122 | 410 | 142 |

Each run used five groups of 40 windows per channel, first in order 37–39
then 39–37. Groups 0, 2 and 4 used the normal address. Group 1 complemented
the address. Group 3 set only bit 29 of `0x600A001C` before receiving and
cleared it before group 4. Bit 28 was set throughout. Both negative controls
had zero matches in 240 windows each per run. The last column is part of
the ordinary total. Traffic was ambient.

- All 3,600 windows reached READY, END and disabled. DONE was high at READY
  and END. Immediately after disable it was high only in group 3. Unlike
  the reset-per-arm experiment above, each group followed previous RX
  windows without resetting the channel register. DONE was already high
  before RX in 3,590 windows. A high sample need not be a fresh completion.
- Compare block 0x63 offsets 4–5 immediately before RX and at READY.
  Before PHY startup the pair never changed. In **each** of the two working
  runs it changed on 37 and 38 in 640/640 windows with bit 29 clear,
  including the wrong-address group. It stayed equal in 320/320 such
  windows on 39 and 240/240 windows with bit 29 set across all channels.
  Channel 39 received valid packets with equal samples. These reads alone
  cannot establish tuning or lock.
- At READY, all 3,600 channel mirrors at BTBB +0x06C[12:6] matched
  BTMAC +0x508. The pair matched its +32 alias and offset 1 matched a
  nonblank initial sample every time. No analog byte values from the
  initialized state, vendor writes or packet contents were recorded.

Each `RX` row gives group, channel, four DONE counts (before RX, READY,
END, disabled), changed pair, post-disable pair equal to pre-RX, alias
match, offset 1 match, channel mirror match, address matches and verified
packets. The post-disable read happens after sampling DONE and before
the one-tick delay. The rows report counts independently.

### Reproduce the three entries

Use the same tool versions and ROM entry procedure as above. Build into
separate directories. The first and third link maps had no libphy.a object
contributions. The middle image explicitly initializes the PHY.

```sh
idf.py -B build-pre -D IDF_TARGET=esp32c5 -D RX_TRANSITION=ON -D COLD_RX=ON -D PHY_CONTROL=OFF build
idf.py -B build-phy -D IDF_TARGET=esp32c5 -D RX_TRANSITION=ON -D COLD_RX=OFF -D PHY_CONTROL=ON build
idf.py -B build-keep -D IDF_TARGET=esp32c5 -D RX_TRANSITION=ON -D COLD_RX=OFF -D PHY_CONTROL=OFF build
```

Wait for DONE before each reload. To return to ROM between runs without
launching the flash app, use the native USB port with esptool 4.12
(`PORT` is a shell variable here).

```sh
reload_rom() {
    python -c 'import esptool.cmds, sys
chip = esptool.cmds.detect_chip(sys.argv[1], connect_attempts=2)
chip._port.close()' "$PORT"
}
python ../../tools/trace/c5_listen.py --cold "$PORT" build-pre/c5listen.bin
reload_rom
python ../../tools/trace/c5_listen.py --cold "$PORT" build-phy/c5listen.bin
reload_rom
python ../../tools/trace/c5_listen.py --retained "$PORT" build-keep/c5listen.bin
```

The flags check the **incoming** ROM power and suppress resets. The image
determines whether the PHY starts. The third run requires the retained
power word. Losing power invalidates that comparison.

### Standalone request check

[request.c](request.c) isolates the manual request on the same board after
one further USB reload. It enables the measured clock mask and the two
I2C clock bits, leaves power alone, and never starts RX. It writes a
short result on UART0 and native USB. Build with riscv32-esp-elf GCC
14.2.0 and esptool 4.14.0 for image conversion.

```sh
riscv32-esp-elf-gcc -march=rv32imac -mabi=ilp32 -mno-relax -Os -ffreestanding -nostdlib \
    -Wall -Wextra -Werror -Wl,-Ttext=0x40800000,-e,_start -o build-keep/request.elf request.c
python -m esptool --chip esp32c5 elf2image -o build-keep/request.bin build-keep/request.elf
# Back in the runner environment
reload_rom
python ../../tools/trace/c5_listen.py --retained "$PORT" build-keep/request.bin
```

Require `C5 0000080880800000` followed by `DONE`. A leading X means a
guard failed. Each digit counts DONE in eight trials. The first eight
digits cover masks none, 25, 28 and 28+29, each without then with a bit
17 pulse. The last eight reverse the entire order. The bounded poll
checks occurrence only. This repeats the earlier cold manual result in a
different entry state. It does not test automatic channel selection.

## Channel-control bit 26

**Follow-up.** [The signed offset experiment](OFFSET.md) shows that
`0x600A001C[27:24]` supplies a correction. Adding four to the BTMAC input
allows reception with bit 26 clear. The comparison below kept BTMAC fixed.

On a C5 v1.0 with prior PHY startup, writing `0x54000000` to
`0x600A001C` gave verified advertisements on all three channels.
Clearing just bit 26 produced zero address matches. After removing
power, **neither word produced an address match**. This comparison
holds BTMAC +0x508 at 0, 24 and 78. Cold reception
remains open.

| Entry | Channel word | Windows | Matches | Verified on 37 / 38 / 39 |
|---|---|---:|---:|---|
| [USB reload after PHY startup](../../docs/reference/c5-rx-channel.txt) | `50000000` | 480 | 0 | 0 / 0 / 0 |
| Same run | `54000000` | 480 | 379 | 98 / 114 / 117 |
| [First image after power removal](../../docs/reference/c5-rx-cold-pair.txt) | `50000000` | 480 | 0 | 0 / 0 / 0 |
| Same run | `54000000` | 480 | 0 | 0 / 0 / 0 |

Both PAIR runs alternated the two words twice in each channel order
(stages 0–3). Each stage held bit 30 low for 10 µs, wrote the complete
word, waited 500 µs and received 40 windows per channel without a manual
request. After stage 3 the complemented access address gave zero matches
in 240 additional windows per run. Both runs held `PMU_RF_PWC` at
`EC000000` during RX. DONE was high at READY and END and low immediately
after disable in all 2,400 windows. Every channel mirror and analog alias
check passed. The analog pair changed between pre-RX and READY in 161/480
and 160/480 ordinary windows respectively on the retained run and never
on the cold run. These counts do not measure oscillator frequency or lock.

### Isolating the field

Before PAIR, two [retained runs](../../docs/reference/c5-rx-channel.txt)
tested clearing bits in the channel word. The probe kept the entry word
locally for restoration. It neither logged its value nor traced writes.
Stages 0–3 are entry, reset with fields preserved, reset with only bits
28 and 30 set, and restore with reset. Stages 4–8 each start from the
entry word, clear the indicated mask and repeat the reset. Stage 9
restores the entry word with reset. The second pass reverses channels
and stages 4–8. Counts below sum both passes, 240 ordinary windows per
cell. Each pass also used a wrong-address group on channel 37 at stage 2.

| Stage | FIELDS cleared | Verified | BITS cleared | Verified |
|---|---|---:|---|---:|
| 0 / 1 | Entry / reset only | 146 / 177 | Entry / reset only | 149 / 159 |
| 2 / 3 | Minimal word / restore | 0 / 161 | Minimal word / restore | 0 / 133 |
| 4 | 0–7 | 157 | 23 | 153 |
| 5 | 8–16 | 163 | 24 | 148 |
| 6 | 18–22 | 162 | 25 | 146 |
| 7 | 23–27 | 0 | 26 | 0 |
| 8 | 31 | 164 | 27 | 171 |
| 9 | Restore | 161 | Restore | 161 |

Clearing bits 0–7 changed the pre-RX versus READY comparison on
37 / 38 / 39 from 80 / 80 / 0 differences at entry to 1 / 0 / 79.
Clearing bit 26 alone left 80 / 80 / 0 differences while suppressing
matches. PAIR compares two explicit channel words while the rest of the
receiver retains its prior state.

### Analog routing on the same cold session

The [ROUTE run](../../docs/reference/c5-rx-cold-pair.txt) followed the
cold PAIR run through a USB loader reset. The installed application and
the PHY had not run. Each stage cycles power bit 31 for 2 ms and restores
`EC000000` for 2 ms. After confirming `0x63.4/.5 = 6667`, it changes the
low byte to `66` as a marker, sets up the route below, then resets the
channel logic and releases it with `54000000`.

| Stage | Writes after the marker | 0x68 offsets 2–3 before channel reset, both orders |
|---|---|---|
| 0 | None | `00 00` |
| 1 | 0x63 offset 19 = `91` | `3F 79` |
| 2 | Stage 1, 0x63 offset 1 = `AB`, trigger below | `3F 7F` |
| 3 | Stage 1, 0x63 offset 1 = `AA`, same trigger | `3F 40` |

The trigger writes `08` to 0x68 offset 7 and `20` to offset 0, waits
200 µs, writes `30` to offset 0 and waits 2 ms. The second pass reverses
stages and channel order. Each `marker_misses` counts windows where either
the pre-RX or READY sample differed from `6666`. All 1,040 windows retained
the marker at both samples, including 80 wrong-address controls. All
reached READY, END and disabled with zero address matches. The readback
does not show what happened between samples.

### Cycling RF power after PHY startup

The [power series](../../docs/reference/c5-rx-power.txt) preceded the mask
experiments. Each row gives verified packets on channels 37 / 38 / 39
in 40 ordinary windows each. The probe wrote the low word for 2 ms, then
the target for 2 ms before listening. The target was `EC000000` except
in stages 0 and 7, which used `FF800000`. The reverse run read channels
39–37 and reversed stages 2–4. Counts below are always in channel order
37–39.

| Stage | Low word | Forward | Reverse |
|---|---|---|---|
| 0 | `FF800000` | 27 / 25 / 28 | 23 / 23 / 22 |
| 1 | `EC000000` | 27 / 27 / 24 | 25 / 24 / 24 |
| 2 | `CC000000` | 25 / 31 / 25 | 0 / 1 / 18 |
| 3 | `AC000000` | 28 / 26 / 23 | 0 / 1 / 17 |
| 4 | `6C000000` | 1 / 29 / 22 | 2 / 1 / 14 |
| 5 | `0C000000` | 0 / 27 / 25 | 0 / 0 / 18 |
| 6 | `04000000` | 0 / 28 / 23 | 8 / 1 / 14 |
| 7 | `FF800000` | 0 / 24 / 24 | 19 / 0 / 14 |

The first cycle of bit 31 (stage 4) followed 77 verified packets in
the forward run and 73 in reverse. The next 120 windows gave 52 and 17.
Later stages can carry state from earlier ones. The changed counts cannot
establish sensitivity or isolate an effect of bits 29 and 30. The two
PHY controls after the forward and reverse runs verified 503 and 471
ordinary packets. No complemented-address control produced a match.

### Reproduction

Use the tool versions and `reload_rom` function above. From this directory,
build each image with its own build directory. Select only one probe and
leave `PHY_CONTROL` off for these images.

```sh
idf.py -B build-pair -D IDF_TARGET=esp32c5 -D RX_PROBE=PAIR -D COLD_RX=OFF -D PHY_CONTROL=OFF build
idf.py -B build-cold-pair -D IDF_TARGET=esp32c5 -D RX_PROBE=PAIR -D COLD_RX=ON -D PHY_CONTROL=OFF build
idf.py -B build-route -D IDF_TARGET=esp32c5 -D RX_PROBE=ROUTE -D COLD_RX=ON -D PHY_CONTROL=OFF build
```

For the retained tests, use the first command with `RX_PROBE` set to
`POWER`, `FIELDS`, `BITS` or `PAIR`. Build a second POWER image with
`-D REVERSE=ON`. After PHY startup and a ROM reload, use
`python ../../tools/trace/c5_listen.py --retained "$PORT" BUILD/c5listen.bin`.
Replace BUILD with the corresponding directory. Wait for DONE, then
reload ROM between each image. The order was POWER, the earlier
`build-phy` control, reverse POWER, that control again, a preliminary
check of stages 0–3, FIELDS, BITS and PAIR.

For the cold comparison, remove power and enter ROM with BOOT held as
described above. Run the following commands only after the board is in ROM.

```sh
python ../../tools/trace/c5_listen.py --cold "$PORT" build-cold-pair/c5listen.bin
reload_rom
python ../../tools/trace/c5_listen.py --cold "$PORT" build-route/c5listen.bin
```

The recorded first image reported reset reason `01` in ROM and RAM.
ROUTE reported `15` after the USB reload. Neither cold image nor any
of the retained probe images had libphy.a object contributions in the
linked memory map. The separate PHY controls did call the PHY.
