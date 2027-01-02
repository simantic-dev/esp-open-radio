# Comparing the C5 and C6 channel controller

Open Radio's C5 and C6 experiments give the same sequence of three DONE
readings when we align the controls relative to the request bit. This
comparison covers one board of each type. It does not establish the layout
of other chips.

| Function | ESP32-C5 v1.0 | ESP32-C6 v0.2 |
|---|---|---|
| Channel register | 0x600A001C | 0x600A00C0 |
| Reset release | 30 | 30 |
| Request bit | 17 | 14 |
| Control 11 positions above request | 28 | 25 |
| Control 12 positions above request | 29 | 26 |
| DONE | 0x600A0028 bit 8 | 0x600A00CC bit 8 |

The register, reset, request and DONE definitions come from ESP-IDF's
[C5](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_hw_support/lowpower/port/esp32c5/sleep_phy.c)
and [C6](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_hw_support/lowpower/port/esp32c6/sleep_phy.c)
sleep code. The C5 team's adjacent-bit result in
[PR #312](https://github.com/simantic-dev/esp-open-radio/pull/312) motivated
the C6 test. The two extra controls are observations on hardware.

## Completion without PHY initialization

The [C5 record](https://github.com/simantic-dev/esp-open-radio/blob/c7f558a6a040171bb5e0f09410a69adf779f5e90/docs/reference/c5-cold-listen.txt)
includes two ROM reloads and the first RAM image after a separate physical
power cycle with BOOT held. The [C6 record](results/pair/independent.txt)
uses two UART loader resets on a 40 MHz board. Its installed application
can run between tests. Both use IDF startup and ROM delays. Both tests
used RF power word EC000000 with TXRF clear.

For each mask and pulse choice, hold bit 30 low for 10 µs, release it and
require DONE low. Pulse the request bit or omit the pulse. Read DONE after
500 µs. Repeat 32 times, then run 20 passive BLE windows on each of
channels 37, 38 and 39. Reverse the arm order on the other boot.
The three digits below are DONE at READY, END and immediately after
disabled. All 180 C5 and 120 C6 windows per individual condition agreed.

| Extra controls | Explicit pulse | DONE at 500 µs | DONE during RX |
|---|---|---|---|
| Neither | No or yes | 0 | 000 |
| +11 | No | 0 | 110 |
| +11 | Yes | 1 | 110 |
| +11 and +12 | No | 0 | 000 |
| +11 and +12 | Yes | 1 | 111 |

A high DONE that persists through disable may be the earlier manual result.
The three samples alone cannot distinguish a held status from a suppressed
automatic request. Bit 25 alone on C5 and bit 28 alone on C6 both gave 000.
On C6, bits 25 and 28 together reproduced the 25 and 26 pattern. Bits 25
and 29 together gave DONE at 500 µs even with no explicit pulse in 64/64
trials, then 110 during RX. The paired layout has limits.

## Separate the requested offset from analog readback

On C6, with whitening fixed at 37, we wrote 0, each single bit from 1 to
64, and 78 to BTMAC +0x508. All 72 READY reads at BTBB +0x06C bits 12–6
matched. At offset 24, changing only whitening to 37, 38 and 39 left all
24 reads at 24. The C5 record gives the same 0, 24 and 78 offsets for
the advertising channels, with whitening changed alongside frequency.

The C6 analog block 0x63 offsets 4 and 5 stayed at DDDD in all 1,776
windows before the manual controls. Holding offset 24 and whitening 38,
we wrote 0889 and 6EEF in both orders, then restored DDDD. The 24 READY
reads matched the deliberate writes. All 1,800 windows timed out with zero
address matches. The C5 sampled 6667 on the first READY in each group.
The baseband readback confirms the request reached that block. It cannot
certify that the synthesizer followed it.

## C6 control with working reception

The separate [reference build](main/reference.h) calls
`esp_phy_enable(PHY_MODEM_BT)`. It uses our BLE receive code after that
call. For each channel the firmware keeps the first fraction read at READY,
compares subsequent reads for equality, and emits counts only. The
[record](results/pair/reference.txt) contains no configuration dump, device
addresses or packet contents.

| Condition | Windows | Offset matched at BTBB | Fraction matched its channel | DONE | Address events | Verified PDUs |
|---|---:|---:|---:|---|---:|---:|
| Ordinary RX | 960 | 960 | 960 | 110 | 695 | 356 |
| Complemented access address | 240 | 240 | 240 | 110 | 0 | 0 |
| Set bit 26 alone | 240 | 240 | 0 | 111 | 0 | 0 |
| Set bit 28 alone | 240 | 240 | 0 | 111 | 0 | 0 |

At entry both tested bits were clear and bit 25 was set. For each
intervention we set the indicated bit on top of the existing control
word for 40 windows at a time. We checked the bit after disable and
cleared it between groups. In every affected window, the fraction read
at READY differed from **all three** first-channel references. The
reference words themselves were distinct on subsequent checks. We did
not test whether the intervention readings were constant or whether
the analog bus remained responsive to other reads during the change.

* Forward, channels 37–39, verified counts across the three channels
  were 46 ordinary, 0 wrong address, 39 ordinary, 0 bit 26, 41 ordinary,
  0 bit 28 and 49 ordinary.
* Reverse, channels 39–37, counts were 43 ordinary, 0 wrong address,
  48 ordinary, 0 bit 28, 46 ordinary, 0 bit 26 and 44 ordinary.

A verified legacy advertising PDU requires an address event, hardware
CRC pass, clear +0x860, PDU type 0–6, length 6–37 and software CRC-24
matching BTMAC +0x40C. The 356 receptions comprised 117, 124 and 115 on
channels 37, 38 and 39. Ambient packets can repeat. No transmitter was
scheduled, so these counts do not measure sensitivity or packet loss.

These interventions affect more than the software's interpretation of
DONE. The baseband tracked the requested offset while address detection
and the normal analog readback disappeared together. We have not isolated
the cause, measured absolute RF frequency, or reproduced the initialized
analog behavior from the loader. The [C5 team](https://github.com/simantic-dev/esp-open-radio/pull/312)
subsequently tested bit 29 on a working receiver. C6 bit 28 is a separate
observation. See also the [bit 23 compensation experiment](OFFSET.md).

## Does RX leave the idle frequency word in place?

A [second comparison](results/pair/idle.txt) with the current
[firmware](main/reference.h) adds a sample before every RX start. At READY
we also read the [alias](../../docs/analog-readback.md) 32 addresses higher
and compare offset 1 of the same analog block against its initial value.
This checks whether a blank or inconsistent bus explains the result.

| Condition | Windows | READY equals pre-start | READY matches channel | Address events | Verified PDUs |
|---|---:|---:|---:|---:|---:|
| Ordinary RX | 960 | 0 | 960 | 691 | 377 |
| Complemented access address | 240 | 0 | 240 | 0 | 0 |
| Bit 26 set | 240 | 240 | 0 | 1 | 0 |
| Bit 28 set | 240 | 240 | 0 | 0 | 0 |

Across all 1,680 READY samples the alias agreed, the offset 1 control
retained its nonzero, non-FF value and the word was never 0000 or FFFF.
The single address event on channel 38 with bit 26 set did not pass
verification. All four returns to ordinary RX yielded verified packets.

**The fraction stayed at the pre-start reading with either bit set.**
It changed normally even for a complemented address. This separates the
observed channel change from address detection. The tests cannot exclude
transient changes between reads or a readback multiplexer. They measure
a register transition. The oscillator frequency remains unmeasured.

## Reproduce

On 2 January 2027 UTC the C6 tests ran from RAM on one ESP32-C6 rev 0.2
using ESP-IDF v5.4.4 and esptool 4.12.0. The independent image had no
allocated libphy, libbtbb, libbt, libble_app or librftest archive members.
The reference had libphy. Each image ran in both orders and the 8 MiB
flash digest matched before and after each pair of runs. A shorter pilot
that triggered the task watchdog is excluded. The final firmware yields
between windows with the watchdog enabled.

To replay the archived counts without hardware, run
`python3 experiments/c6air/test_pair.py` at the repository root.

For new trials, use an idle dedicated bench, a known base MAC and the
UART0 bridge. Each command resets the C6 and the installed application
can run between tests. The probes issue no transmit commands. The
reference includes normal PHY calibration. Build in separate directories
with ESP-IDF active. From the repository root run the independent test
first.

```sh
(cd experiments/c6air && idf.py -B "$PWD/../../build/pair" \
    -D SDKCONFIG="$PWD/../../build/pair.config" -D IDF_TARGET=esp32c6 \
    -D AIR_NO_PHY=1 -D AIR_OPEN=1 -D AIR_PAIR=1 build)
python3 experiments/c6air/pair.py "$C6" "$MAC6" forward
python3 experiments/c6air/pair.py "$C6" "$MAC6" reverse

(cd experiments/c6air && idf.py -B "$PWD/../../build/reference" \
    -D SDKCONFIG="$PWD/../../build/reference.config" -D IDF_TARGET=esp32c6 \
    -D AIR_REFERENCE=1 build)
python3 experiments/c6air/pair.py "$C6" "$MAC6" forward --reference
python3 experiments/c6air/pair.py "$C6" "$MAC6" reverse --reference
```

The runner checks chip and MAC before loading RAM. The bench wrapper
separately checked the flash digest. The logs omit serial port and
loader chatter. MASK gives the extra bits in hex, pulse choice and
number of completions out of 32. OBS gives offset, whitening channel,
windows, DONE counts at READY/END/disabled, first baseband and fraction
words in hex, number matching both first readings, addresses and timeouts.
REF gives channel, wrong-address flag, bit set (zero for none), matching
baseband, matching own fraction, differing from both other channels
(counted after the first three groups), addresses, verified PDUs, three
DONE counts and, in the earlier reference.txt only, matches to the baseline of
the last channel in the sweep. The current image produces the idle.txt
format. Its last four counts instead give equality with the pre-start
word, alias agreement, offset 1 agreement and blank words.
