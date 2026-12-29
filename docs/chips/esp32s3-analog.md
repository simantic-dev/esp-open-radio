# ESP32-S3 Analog Side Register Reference

**Analog bus blocks, front-end and RF words, with what each bit does to a running receiver**

An esp-open-radio document, by Simantic. Measured on one board. Not an Espressif publication.

## Contents

1. [Overview and scope](#1-overview-and-scope)
2. [System integration](#2-system-integration): blocks, the analog bus and its two masters, power and resets, memory-mapped pages
3. [Synthesiser blocks 0x62 and 0x63](#3-synthesiser-blocks-0x62-and-0x63)
4. [Radio blocks 0x64, 0x65, 0x67 and 0x6B](#4-radio-blocks-0x64-0x65-0x67-and-0x6b)
5. [System blocks 0x61, 0x66, 0x69, 0x6A and 0x6D](#5-system-blocks-0x61-0x66-0x69-0x6a-and-0x6d)
6. [Front end, RF block and the receive corrections](#6-front-end-rf-block-and-the-receive-corrections)
7. [Programming sequences](#7-programming-sequences)
8. [Bench verification](#8-bench-verification)
- [Appendix A: Evidence index](#appendix-a-evidence-index)
- [Appendix B: Files](#appendix-b-files)
- [Appendix C: Glossary](#appendix-c-glossary)
- [Appendix D: Every register](#appendix-d-every-register)

## 1. Overview and scope

This document describes the analog side of the ESP32-S3 radio as far as it has been measured: the eleven blocks on the
internal analog bus, the front-end page at `0x60006000`, the RF page at `0x6001C000`, how they are powered, reset and
reached, which bits hold a write, which registers follow which, and what each bit does to the samples of a running
receiver. The vendor publishes field names for four of the eleven blocks and nothing for the rest; its PHY library is closed.

It is a map and a set of measured effects, not yet a replacement for the vendor's bring-up. The receiver whose samples
are used here is started by the vendor PHY library through ESP-IDF's public RF test calls. What that library wrote into a
register is never given: every value in this document is a power-on default or one written by us, and every effect is
that of our own single-bit write, restored afterwards.

To start: Section 2.2 is the bus transaction, Section 6.3 the receive corrections, Appendix D lists every register and
word with what each bit did.

### 1.1 Status summary

**Table 1-1: What has been measured**

| Subject | Result | Section | Confidence |
|---|---|---|---|
| Analog bus: blocks, select bits, command word | 11 blocks answer; read and write from the host and from firmware | 2.2 | MEASURED |
| Two bus masters and the routing word | `ANA_CONFIG2` bits [16:4] hand each block to one of two command words | 2.2 | MEASURED |
| Power bits, cold start, three kinds of reset | Clearing a power bit returns its blocks to their defaults | 2.3 | MEASURED |
| Power-on value and writable bits of every analog register | 154 registers, bit by bit; two boards agree on every writable register | 3, 4, 5, D | MEASURED |
| Which register follows which, at rest | 1115 holding bits inverted one at a time against 432 observers | 3.3, 5, D | MEASURED |
| Synthesiser tuning loop from our own writes | Starts, settles and holds from three writes | 3.4 | MEASURED |
| Every analog bit against a running receiver | see Table 8-2 | 3.5, 4, 5 | MEASURED |
| Every front-end bit against a running receiver | see Table 8-2 | 6 | MEASURED |
| Receive DC offset: switch and codes | Switch `+0x104` [28]; two binary-weighted codes in `+0x078` | 6.3 | MEASURED |
| Receive I/Q imbalance correction | Switch `+0x07C` [27]; what it does to I and Q measured with a known step; balance bits `+0x078` [30:28], `+0x070` [20]; per-path fields in `+0x074` | 6.3 | MEASURED |
| Receive chain enables, gain and bias bits in the analog blocks | bits of `0x61`, `0x62`, `0x64`, `0x65`, `0x67`, `0x6A`, each with its effect | 4, 5 | MEASURED |
| Select bit of block `0x61` | `ANA_CONFIG` [22] | 5.1 | MEASURED |
| Which bits differ between idle, receive and a transmitted tone | positions only | 6.5 | MEASURED |
| Carrier frequency against the registers | 30 MHz x (N + word / 65536): word in `0x63.4` and `0x63.5`, N = 80 + `0x63.3` [1:0]; coarse code `0x62.1`; the loop holds over 20 MHz | 3.6 | MEASURED (with the vendor's bring-up running) |
| Transmit-side effect of the calibration registers | see Section 4.4 | 4.4 | MEASURED (with the vendor's bring-up running) |
| A receiver brought up with no vendor call | none | 1.2 | NOT MEASURED |

### 1.2 What still depends on vendor calls

> [!WARNING]
> The analog bus, the power bits and every register in this document are reached with our own writes. A working
> receiver is not: the live measurements run on top of the vendor PHY library.

**Table 1-2: Vendor calls used**

| Call | Needed for | What is known |
|---|---|---|
| none | everything in Sections 2 to 5 marked "at rest", from download mode | The chip's ROM loader only |
| ESP-IDF start-up code and `wifi_module_enable()` (open source) | the same from firmware | Sets the clock words; it also writes blocks `0x61`, `0x66`, `0x6A` and `0x6D`, so power-on values are taken from download mode |
| `esp_phy_rftest_init()`, `esp_phy_wifi_rx()`, `esp_phy_wifi_tx_tone()` | "receiver live" and Section 6.5 | Closed PHY library. What it writes is not recorded here |

### 1.3 Conventions

- **Register names.** An analog register is written block, dot, register number in decimal: `0x62.5`. A front-end word
  is `FE+0x104` or, inside Section 6, just `+0x104`; an RF word is `RF+0x02C`. Names in capitals with an `I2C_`,
  `ANA_` or `RTC_CNTL_` prefix are the vendor's published names (ESP-IDF v5.4.4, `components/soc/esp32s3`). Every other
  name ("synthesiser", "DC offset code") is ours and is a reading of the measurement.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Hexadecimal carries a `0x` prefix or is in code type. Sample values are counts of the 10-bit capture
  (Section 7.4): -512 to 511.
- **Holds.** A bit holds if it reads back inverted after being written inverted. A bit that does not hold is either read-only or not there.
- **Inverted.** With the receiver live a bit is inverted against whatever it held and restored afterwards. Which way it
  went is not recorded, so an effect is "of this bit", not "of setting this bit".
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 1-3: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 8.1 |
| PUBLISHED | A name or meaning from ESP-IDF's published headers, not measured here |
| INFERRED | Concluded from measurements or from published names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour that a reader would not expect |

## 2. System integration

### 2.1 Blocks

**Table 2-1: Analog bus blocks**

| Block | Our reading | Registers | Select bit | Routing bit | Power bit | Published | Section |
|---|---|---|---|---|---|---|---|
| `0x61` | low-power bias and brown-out detector | 9 | 22 | 15 | none | `regi2c_ulp.h`, `regi2c_lp_bias.h`, `regi2c_brownout.h`, 6 fields | 5.1 |
| `0x62` | radio synthesiser | 13 | 11 | 7 | `PLL_I2C_PU` | no | 3 |
| `0x63` | radio synthesiser, loop | 6 | 9 | 5 | `PLL_I2C_PU` | no | 3 |
| `0x64` | receive chain | 11 | 8 | 4 | `RFRX_PBUS_PU` | no | 4.1 |
| `0x65` | clock generation for the converters | 3 | 16 | 13 | `CKGEN_I2C_PU` | no | 4.2 |
| `0x66` | system PLL (`I2C_BBPLL`) | 11 | 17 | 14 | none | `regi2c_bbpll.h`, 44 fields | 5.2 |
| `0x67` | tables: three of sixteen entries, and trims | 57 | 10 | 6 | none | no | 4.3 |
| `0x69` | SAR converters and temperature sensor (`I2C_SAR_ADC`) | 9 | 18 | 16 | none | `regi2c_saradc.h`, 14 fields | 5.3 |
| `0x6A` | bias and references for the radio | 8 | 13 | 9 | none | no | 5.4 |
| `0x6B` | transmit side | 12 | 12 | 8 | `TXRF_I2C_PU` | no | 4.4 |
| `0x6D` | regulators (`I2C_DIG_REG`) | 15 | 14 | 10 | none | `regi2c_dig_reg.h`, 11 fields | 5.5 |

Block ids `0x60`, `0x68`, `0x6C`, `0x6E` and `0x6F` do not answer (MEASURED on the ESP32-C3, E178; the S3 answers on the
same ids, E181). "Registers" counts those that hold a bit or read non-zero at power-on. The readings of `0x64`, `0x65`, `0x6A` and
`0x6B` are INFERRED from the effects in Sections 4 and 5 and from the power bit names.

### 2.2 The analog bus

The blocks sit on an internal serial bus. A transaction is one write to a command word; the answer is read from the same
word. MEASURED (E178, E246).

**Table 2-2: Bus words**

| Word | Address | Use |
|---|---|---|
| command, master A | `0x6000E004` | reaches a block whose routing bit is clear |
| command, master B | `0x6000E000` | reaches a block whose routing bit is set |
| `I2C_MST_ANA_CONF0` | `0x6000E040` | PUBLISHED: [2] and [3] force the system PLL's stop signal, [24] its calibration done |
| `ANA_CONFIG` | `0x6000E044` | select bits [18:8], one per block (Table 2-1): cleared to select, a transaction with the block's bit set reads `0xFF` |
| `ANA_CONFIG2` | `0x6000E048` | routing bits [16:4] (Table 2-1): clear for master A, set for master B. Bits [31:24] do not hold |

**Table 2-3: Command word**

| Bits | Field |
|---|---|
| [7:0] | block id |
| [15:8] | register number |
| [23:16] | data: written, or after a read the value read |
| [24] | write |
| [25] | busy: reads one until the transaction is done |
| [26] | read |

**Two masters (MEASURED, E246).** With all routing bits clear, as the ROM loader leaves them, every block answers on
`0x6000E004` and none on `0x6000E000`. Setting one routing bit moves exactly one block to the other command word: it
stops answering on `0x6000E004` (reads `0xFF`) and starts answering on `0x6000E000`, each tested with the other routing
bits clear. All eleven blocks have a routing bit; bits [12:11] hold and move nothing. After ESP-IDF's start-up code the
word reads with bits [16:8] and [6] set, so firmware that uses `0x6000E004` alone reaches only `0x62`, `0x63` and
`0x64`. This is the "host id" argument of ESP-IDF's `regi2c` calls (INFERRED). `fw/poke` clears the routing bits for
the length of one transaction and restores them.

> [!NOTE]
> HW QUIRK: block `0x61` is selected by bit 22, outside the published field `ANA_CONFIG_M` ([17:8]). The bit is clear
> after reset, so the block answers whatever is done to bits [18:8]; E178 recorded that as "under any select bit".
> `0x69` is on bit 18, the published `I2C_SAR_M`.

Registers above the last one of a block read as the low ones again: the register number is taken modulo 32, and modulo
64 in block `0x67` (MEASURED, E180, E246).

### 2.3 Power bits and resets

**Table 2-4: Power bits of `RTC_CNTL_ANA_CONF` (`0x60008034`, published names)**

| Bit | Name | Blocks that answer only with it set |
|---|---|---|
| [31] | `PLL_I2C_PU` | `0x62`, `0x63` |
| [30] | `CKGEN_I2C_PU` | `0x65` |
| [28] | `RFRX_PBUS_PU` | `0x64` |
| [27] | `TXRF_I2C_PU` | `0x6B` |

The other seven blocks answer with none set; `0x61` reads all zeros until the four bits are set (MEASURED, E210).

**Table 2-5: What returns a block to its power-on values**

| Event | Radio blocks `0x62` to `0x65`, `0x6B` | `0x67` | Evidence |
|---|---|---|---|
| Its power bit cleared and set | yes | no power bit | E178 |
| Reset through the board's UART bridge (the chip's enable pin) | yes; `RTC_CNTL_ANA_CONF` reads `0x00440000` after it | yes | E209 |
| Deep sleep | yes | not tested | E178 |
| Reset over the chip's own USB serial/JTAG port | no | no | E181, E210 |

### 2.4 Memory-mapped pages

**Table 2-6: Pages of the analog side**

| Page | Our name | Words that hold a bit | Readable when |
|---|---|---|---|
| `0x60006000` | front end (`FE`) | 86 of 128; the page repeats every `0x200` | always, also in download mode |
| `0x6001C000` | RF block (`RF`) | 229 of 1024 | system clock on the PLL and one bit of `SYSTEM_WIFI_CLK_EN` set since reset (E179, E209); reads zero otherwise |
| `0x6001D000` | not identified (`BB`) | 35 of 64 tested | as the RF block |

Counted from firmware at rest (E246, `docs/reference/e246-s3-words.txt`): each word written all ones, all zeros and
restored. No word of the three pages moved by itself in that state.

## 3. Synthesiser blocks 0x62 and 0x63

The synthesiser is the one part of the analog side that works on its own: no memory-mapped register is involved, and it
runs from download mode with no firmware (E208).

### 3.1 Block 0x62

**Table 3-1: Block 0x62 registers**

| Reg | Power-on | Holds | What is known | Confidence |
|---|---|---|---|---|
| 0 | `70` | `FF` | [7] hold: with the loop running, the code in use reads steady. [5] changes status registers 6 and 12. [4] cleared with the loop running: the code wanders | MEASURED |
| 1 | `00` | `FF` | start value of the code: shows in register 5 for a read or two, then the loop moves it. Receiver live: [7] changes the I/Q balance. With a carrier running: the oscillator's coarse code, about 1.45 MHz a step (3.6) | MEASURED |
| 2 | `18` | `FF` | forced code: with [7] set, register 6 [3:0] shows bits [3:0] of this register. [4] and [7] change status registers 6 and 12 | MEASURED |
| 3 | `71` | `FF` | [5] changes status registers 6 and 12. Receiver live: [5] changes the I/Q balance and correlation | MEASURED |
| 4 | `2C` | `FF` | [4] lowers the code the loop settles on; [5] changes register 6 | MEASURED |
| 5 | `7F`, moves alone | status | the code in use, 7 bits. At rest it sits at `7F`; about one read in four returns `00` | MEASURED |
| 6 | `04` | status | [3:0] shows a forced code | MEASURED |
| 7 | `04` or `05`, moves alone | status | [0] alternates at rest. [1] is the "finished" flag the vendor bring-up polls (E75) | MEASURED |
| 8 | `80` | `FF` | inverted whole it moves registers 5, 6, 7 and 12; no single bit does | MEASURED |
| 9 | `F0` | `FF` | [4] changes register 6 | MEASURED |
| 10 | `A0` | `FF` | none found | MEASURED |
| 11 | `24` | `FF` | [6] changes register 7 | MEASURED |
| 12 | `04`, moves alone | status | result of a loop step: three levels (`00`, `04`, `08`) while the loop runs | MEASURED |

Power-on values are equal on two boards (E208 and E246) and equal to the ESP32-C3's in every writable register (E181).

### 3.2 Block 0x63

**Table 3-2: Block 0x63 registers**

| Reg | Power-on | Holds | What is known | Confidence |
|---|---|---|---|---|
| 0 | `37` | `FF` | [4] sends a settled code back to `7F`. With a carrier running: [3] switches the fraction of the frequency word off (3.6) | MEASURED |
| 1 | `A3` | `FF` | [1] cleared takes `0x62.5` from `7F` to `00` | MEASURED |
| 2 | `00` | `FF` | [0] changes `0x62.12` | MEASURED |
| 3 | `29` | `DF` | [1] loop on. [2], [4], [6], [7] change `0x62.12`; [4] and [7] change `0x62.7`. HW QUIRK: [5] reads one and does not hold a zero. With a carrier running: [1:0] the whole part of the frequency, in steps of 30 MHz (3.6) | MEASURED |
| 4 | `66` | `FF` | [4] and [7] lower the code the loop settles on. High byte of the frequency word, 117.1875 kHz a step (3.6) | MEASURED |
| 5 | `66` | `FF` | Low byte of the frequency word, 457.8 Hz a step (3.6) | MEASURED |

### 3.3 Couplings at rest

Each holding bit of every analog register was inverted alone, three times, and all other analog registers, the 128
front-end words, 64 RF words and 16 words of `0x6001D000` compared before and after (E246,
`docs/reference/e246-s3-couple.txt`; firmware at rest). Registers `0x62.5` and `0x62.7` move by themselves and were
left out as observers.

**Table 3-3: Bits that move a synthesiser status register (3 of 3)**

| Bit inverted | `0x62.6` | `0x62.12` |
|---|---|---|
| `0x62.0` [5] | [3:2] | [1] |
| `0x62.2` [4] | [2:1] | [3:2] |
| `0x62.2` [7] | [3:2] | [1] |
| `0x62.3` [5] | [3:2] | [2] |
| `0x62.4` [5] | [2] | |
| `0x62.9` [4] | [2:1] | |
| `0x63.1` [1] | [2:0] | [3:2] |
| `0x63.2` [0], `0x63.3` [2], [4], [6], [7] | | [3:2] |
| `0x6A.0` [2], `0x6A.7` [0] | [2:1], [3:2] | |
| `0x6A.1` [1], [2] | | [3:2] |
| `0x61.6` [6] | [2:1], and every register of `0x63` reads differently | |

The last three rows are the only places where a block outside `0x62` and `0x63` reaches the synthesiser: two bits each of
`0x6A` registers 0, 1 and 7, and the published `I2C_ULP_EXT_CODE` bit [6] of `0x61`, which changes what all of block
`0x63` reads. INFERRED: `0x6A` and `0x61` supply the synthesiser's bias or reference.

No bit of any analog block changed a front-end, RF or `0x6001D000` word at rest, and no front-end word changed an analog
register: ten bits of four front-end words appeared to move `0x62.5` and a 12-round check showed that register reading
`00` instead of `7F` as often without the bit as with it (`docs/reference/e246-s3-fecouple.txt`).

### 3.4 The tuning loop

MEASURED from the host with no firmware (E208), after the cold start of Section 7.2.

**Table 3-4: Synthesiser tuning loop**

| Step | Register | Value | Observed |
|---|---|---|---|
| At rest | none | none | The code in use, `0x62.5`, sits at `7F`, the top of its range |
| Start | `0x63.3` | [1] set | `0x62.5` settles by itself in `4F`..`5F` from any start value in `0x62.1`; `0x62.12` alternates `00` / `04` / `08` |
| Hold | `0x62.0` | [7] set | `0x62.5` reads `50`, twelve reads of twelve |
| Force a code | `0x62.2` | [7] set, code in the low bits | `0x62.6` [3:0] shows the low four bits of the code |

> [!NOTE]
> Nothing was measured on air for this loop from our own cold start: whether the held code is right for a channel is
> NOT MEASURED. With the vendor's bring-up running, the registers that select the channel are measured (Section 3.6).

### 3.5 Against a running receiver

Of the 72 holding bits of `0x62` and the 47 of `0x63`, these changed the received samples in at least three of four
passes (MEASURED):

| Bit | Effect of inverting it |
|---|---|
| `0x62.3` [5] | Q becomes larger than I (deviation ratio 1.1 to 0.56..0.65) and the two correlated (+0.17 to +0.31); DC of Q moves by -17 to -44 |
| `0x62.1` [7] | deviation ratio 1.1 to 0.74..0.80 |
| `0x62.2` [4] | noise up 4.5 to 5.2 dB on channel 14, DC moves by I +8 to +22, Q +16 to +29 |
| `0x63.3` [5] | noise up 3.2 to 3.3 dB on channel 14 (not on channel 1). This is the bit that does not hold a zero |

A change of I/Q balance from a synthesiser bit fits a change in the two phases of its output (INFERRED).

> [!WARNING]
> The instrument is the statistics of received noise. A bit that moves the synthesiser's frequency and nothing else
> changes none of them, so "no change" in these two blocks does not mean "no function". The frequency was measured
> afterwards with a second radio on air (Section 3.6).

### 3.6 Frequency, measured with a second board (E247)

A second board (an ESP32-C6) sent a single tone by ESP-IDF's public RF test call, and this chip received it with the
vendor receive test on Wi-Fi channel 6 (2437 MHz). The capture of Section 7.4 gives the tone's distance from this
chip's own carrier to a fraction of a kHz (Section 8.5). Each register of `0x62` and `0x63` was then written by us with
the tone fixed. A carrier that left the passband was looked for by moving the tone through Wi-Fi channels 1 to 14.
Every figure is MEASURED unless marked. A single-bit result says "inverted" and gives its shift without sign, because
the bit started from what the vendor's call had left.

**Table 3-5: The frequency word**

| Register | Bits | Weight | Measured |
|---|---|---|---|
| `0x63.4` | [7:0] | 117.1875 kHz for the lowest bit, 15 MHz for the highest | single bits [0] to [6]: 117.1, 234.4, 468.7, 937.5, 1875.0, 3750.0, 7500.0 kHz. Our codes `00` to `AA`, every fifth: 585.9 to 586.0 kHz per five codes |
| `0x63.5` | [7:0] | 457.8 Hz for the lowest bit, 58.6 kHz for the highest | single bits [0] to [7]: 0.4, 0.9, 1.8, 3.7, 7.3, 14.6, 29.3, 58.6 kHz. Our codes `00` to `FF`, every seventeenth: 7.78 kHz per step, 116.6 kHz over 255 codes |
| `0x63.3` | [1:0] | 30 MHz and 60 MHz | [0] inverted on channel 6: the carrier locks exactly 30.000 MHz lower. [1] inverted on channel 1: exactly 60.000 MHz higher. Both need the coarse code moved (Table 3-6) |

`0x63.4` and `0x63.5` are one 16-bit binary fraction, `0x63.4` the high byte, and `0x63.3` [1:0] is the whole part
counted from 80:

    carrier = 30 MHz x (N + word / 65536),   N = 80 + 0x63.3[1:0]

- **Checked in absolute terms.** With the word written `8000` by us, the carrier was found at 2415.031 MHz after the
  receive call for channels 1 and 3, 2445.031 MHz for channels 6 and 9, and 2475.032 MHz for channels 11, 13 and 14,
  each seen from five to eight tone channels that agree within 0.4 kHz. That is 30 MHz x 80.5, 81.5 and 82.5, plus
  the 31 kHz by which this board's crystal stood above the other's that hour. So N is 80, 81 and 82 for the three
  thirds of the band.
- **The whole part, by our own write.** On channel 6 (N = 81) with the word `8000`, `0x63.3` [0] inverted and the coarse
  code set by us to any of `C9` to `E1`, the carrier is at 2415.030 MHz, locked (spread 0.0 to 0.1 kHz): N = 80. On
  channel 1 (N = 80), [1] inverted and the coarse code at `A2` to `B7`: 2475.030 MHz, locked (spread 0.8 to 2.7 kHz):
  N = 82. Without the coarse code moved, either bit inverted leaves the loop out of lock (Table 3-7). The value 3 of
  the field (N = 83, above 2490 MHz) is NOT MEASURED.
- **30 MHz** is three quarters of the 40 MHz crystal. INFERRED: the oscillator runs at four thirds of the carrier and a
  fractional divider locks it to the crystal; nothing here measures the oscillator itself.
- **`0x63.0` [3] switches the fraction off.** Inverted, the carrier moves by 6999.7 kHz on channel 6 and by 2000.0 kHz
  on channel 11, locked both times: to 2430 and 2460 MHz, which is 30 MHz x N.
- **The loop holds.** The first capture after a write, a few milliseconds later, already reads the new frequency, and
  the five after it agree within 0.0 to 0.2 kHz.

**Table 3-6: How far the loop follows**

| State | What was changed | Locked | Outside that |
|---|---|---|---|
| Channel 6 as the receive call left it | the word, upwards from `0000` (2430.0 MHz) | to `AA00` (2449.9 MHz): 20 MHz without touching anything else | from `AF00` the carrier stays near 2450 MHz and wanders by 5 to 86 kHz between captures |
| the same | `0x63.4` [7] inverted (15 MHz) | no | the carrier sits 12.8 to 13.6 MHz from where it was, seen from 5 or 6 channels that agree within 38 to 74 kHz |
| the same | the coarse code `0x62.1`, our codes, every second | `B8` to `D2`, 14 codes in a row: the offset stays within 0.3 kHz | about 1.45 MHz a code, lower for a higher code, wandering by 7 to 66 kHz: `B6` +2.6 MHz, `B4` +5.7, `B2` +8.6; `D4` -3.0, `D8` -8.6, `DC` -14.4, `DE` -17.4 |
| Channel 6, word `8000`, `0x63.3` [0] inverted (2415 MHz) | the coarse code, every third | `C9` to `E1` | not locked |
| Channel 1, word `8000`, `0x63.3` [1] inverted (2475 MHz) | the coarse code, every third | `A2` to `B7` | not locked |

So `0x62.1` is the oscillator's coarse code: about 1.45 MHz a step, lower for a higher code (INFERRED from the unlocked
carrier; the window for 2415 MHz lies 17 codes above the one for 2437 MHz, which fits). The loop pulls in about 20 MHz
either side. With the loop locked the coarse code changes nothing that can be measured, neither the frequency nor the
level. The codes that lock are a property of this board at this temperature, not values to copy.

**Table 3-7: Single bits, inverted alone** (120 holding bits of registers 0 to 4 and 8 to 11 of `0x62` and 0 to 5 of
`0x63`; the 85 not marked moved the carrier by less than 1 kHz and its level by less than 2 dB)

| Bit | Carrier |
|---|---|
| `0x63.4` [6:0], `0x63.5` [7:0] | moves by the bit's weight (Table 3-5), locked |
| `0x63.0` [3] | moves to 30 MHz x N, locked (above) |
| `0x62.0` [5] | gone: not found between 2400 and 2496 MHz. The same bit is the synthesiser's enable on the ESP32-C6 |
| `0x62.1` [7], `0x62.3` [5] | gone: not found between 2400 and 2496 MHz |
| `0x62.1` [4] | 10.0 MHz away, not locked (wanders by 63 kHz), 15 dB lower |
| `0x62.1` [5] | 32.1 MHz away, not locked |
| `0x62.1` [6] | gone from the passband; one channel saw something 10.0 MHz away, which is not counted |
| `0x62.2` [3] | 4.4 MHz away, not locked (wanders by 38 kHz), 10 dB lower |
| `0x62.2` [4] | gone from the passband; the channels that see something disagree |
| `0x63.0` [1], `0x63.1` [1] | 21.4 and 23.0 MHz away, not locked |
| `0x63.0` [4], `0x63.3` [0], [4], [5] | 24.0 to 24.2 MHz away, not locked |
| `0x63.2` [0], `0x63.3` [1], [2], [3], [6], [7], `0x63.4` [7] | 12.6 to 12.9 MHz away, not locked |

"Not locked" means that the channels which see the carrier disagree by 14 to 74 kHz, against 0.1 to 0.4 kHz for a
locked one. The two places the carrier goes to, about 12.7 and about 24 MHz from the channel, are INFERRED to be the two
ends of what the loop can pull with the coarse code unchanged. Every bit came back within 1 kHz when restored.

**The forced code** (`0x62.2`, our values). With [7] set, codes `0` to `B` in [3:0] change nothing; `C`, `D`, `E`, `F`
move the carrier by 0.2, 1.6, 3.3 and 4.2 MHz and it is no longer locked (wanders by 15 to 105 kHz). With [7] and [4]
clear, `00` to `0F` change nothing. With [4] set and [7] clear (`10` to `1F`) there is no tone in the passband.
INFERRED: a second, finer code of the oscillator, which the loop absorbs up to a point.

`0x63.3` as a whole, our values `28` to `2F` (the power-on value and its neighbours, word `8000`): the carrier is 23.7 to
23.9 MHz below the channel and not locked for seven of the eight, so the bits of this register above [1:0] matter too,
and what they have to be is NOT MEASURED.

NOT MEASURED: bits [7:2] of `0x63.3`; the frequency word during transmit; the oscillator's own frequency; the same at
another temperature or on a second board; any of this from our own cold start with no vendor call (Section 3.4 starts
the loop, and its frequency can now be measured the same way).

## 4. Radio blocks 0x64, 0x65, 0x67 and 0x6B

At rest these four blocks are plain storage: every register listed holds all eight bits, and no bit of any of them
changes another analog register, a front-end word or an RF word (MEASURED, 648 bits, Section 3.3). What they do shows
only with the receiver running. Effects below repeated in the sweep on Wi-Fi channel 14 (4 of 4), in the re-run on
channel 1 and in a third pass of 7 shots each way (`e246-s3-bits-analog.txt`), unless a row says otherwise. Sizes are
the range over those passes.

### 4.1 Block 0x64: the receive chain

Power bit `RFRX_PBUS_PU`. Power-on `00 00 00 00 48 12 10 48 84 00 FF`; registers 0, 1 and 3 to 10 hold all bits, register 2 holds none.

**Table 4-1: Block 0x64 bits that change the received samples**

| Bit | Effect of inverting it | Our reading | Confidence |
|---|---|---|---|
| `0x64.5` [4] | gain index 76 to 0, noise down 16 to 22 dB, spectrum goes flat | a stage of the receive chain off: what is left is the converter's own noise | MEASURED, reading INFERRED |
| `0x64.8` [2] | the same: gain index to 0, noise down 16 to 24 dB, flat | a second enable of the same chain | MEASURED, reading INFERRED |
| `0x64.5` [1] | noise down 12 to 17 dB, flatter spectrum, DC moves by about I +30, Q +25 | a gain stage or its bias | MEASURED |
| `0x64.5` [0] | DC moves by I -11 to -19, Q -45 to -49; noise up 1.5 to 2 dB | offset of the Q path | MEASURED |
| `0x64.4` [3] | noise down 3.6 to 4.2 dB | gain or bias trim | MEASURED |
| `0x64.4` [1], [4] | noise down 3.5 to 3.8 dB (third pass only) | the same field, [4:1] | MEASURED once |
| `0x64.9` [7] | noise down 2.5 to 2.9 dB, I larger than Q by 23 to 40% | I path only | MEASURED |

The other 73 holding bits changed nothing that repeated, in noise at gain index 76.

### 4.2 Block 0x65: clocks of the converters

Power bit `CKGEN_I2C_PU`. Power-on `63 88 10`; three registers, all bits hold.

**Table 4-2: Block 0x65 bits that change the received samples**

| Bit | Effect of inverting it | Confidence |
|---|---|---|
| `0x65.0` [2], [5] | noise down 13 to 25 dB and a flatter spectrum (lag-1 correlation down by 0.30 to 0.37) | MEASURED |
| `0x65.0` [1], [3] | DC of Q moves by -35 to -46, I by +5 to +12 | MEASURED |
| `0x65.0` [4] | DC moves by I +36 to +40, Q -13 to -24 | MEASURED |
| `0x65.0` [6] | DC of Q moves by -31 to -54, and I and Q become correlated (-0.15 to -0.58) | MEASURED |
| `0x65.1` [7] | small: I mean +7 to +18 | MEASURED |

Six of the eight bits of register 0 act on the samples, and they act on I and Q differently. INFERRED: register 0
sets the clocks of the two receive converters (the power bit's published name is "clock generation"); the DC and
correlation changes fit a change of sampling phase. Registers 1 and 2: 15 of 16 bits change nothing.

### 4.3 Block 0x67: tables and trims

No power bit: the block answers always and is returned to its defaults only by a reset through the enable pin.
57 registers, all bits hold. The power-on values show its layout:

**Table 4-3: Block 0x67 layout**

| Registers | Power-on | Our reading | Receiver live |
|---|---|---|---|
| 0, 1 | `00 00` | mode bits (0 [6] is written by the vendor bring-up, E175) | none |
| 2, 3 | `2A F4` | configuration | `0x67.2` [5]: noise down 15 to 20 dB, flatter spectrum, DC moves by I +12 to +18, Q +36 |
| 4 to 19 | sixteen `10` | table of 16 entries, one byte each | `0x67.4` [4]: noise up 1.2 to 1.7 dB; [5]: down 2.3 dB (third pass). Registers 5 to 19: none |
| 20 to 35 | sixteen `1E` | table of 16 entries | none that repeats |
| 36 to 51 | sixteen `90` | table of 16 entries | `0x67.36` [0]: DC moves by I +32 to +36, Q +29 to +36; [1]: I -7 to -9, Q -18 to -22; [2]: I -17 to -19, Q -40 to -41. Registers 37 to 51: none |
| 52, 53 | `00 00` | not known | none that repeats |
| 54, 55, 56 | `55 55 AA` | not known | none that repeats |

In each of the three tables only the first entry acts on the samples, and the receiver sat at one gain index (76)
throughout. INFERRED: the tables are indexed by something the receiver holds constant in this test, most simply a gain
step, with entry 0 in use; the third table (registers 36 to 51) is a DC offset correction per step, and the first
(4 to 19) a small gain trim. Registers 28 to 31, which the vendor bring-up writes as a group of four (E175), are entries
8 to 11 of the second table and changed nothing here (also E244, 17 values each).

> [!NOTE]
> NOT MEASURED: any other entry in use. That needs the receiver at another gain index, which needs a signal of known level.

### 4.4 Block 0x6B: transmit side

Power bit `TXRF_I2C_PU`. Power-on `00 68 36 AB 08 78 A8 59 04 00 D8 07`; registers 1 to 11 hold all bits, register 0 none.

None of its 88 holding bits changed the received samples: 75 with no change and 13 that left the range once and did
not repeat (MEASURED). E244 found the same for 17 values each of registers 1 and 2. Registers 1 and 2 change when the
receive test selects a channel (Section 6.5).

**Against a transmitted signal (E247, MEASURED).** This chip sent 1 Mbit/s packets without pause by the vendor's test
call on channel 14, and the second board (an ESP32-C6) received them by its own test call and reported the mean level
of the good packets of a 0.6 s window, in tenths of a dBm (the call's own figure). Ten windows with nothing written
all read -22.0 dBm. Each holding bit was inverted alone for one window and restored; a change of 1 dB or more was
tried twice more and counts when all three agree.

**Table 4-4: Bits that change the transmitted level** (three windows each; negative is weaker)

| Bit inverted | Level | Bit inverted | Level |
|---|---|---|---|
| `0x6B.1` [3] | -1.8 to -1.9 dB | `0x6B.6` [1] | +2.0 dB |
| `0x6B.1` [5] | -1.3 to -1.4 dB | `0x6B.6` [4] | -2.0 dB |
| `0x6B.1` [6] | -2.7 to -2.8 dB | `0x6B.6` [5] | -3.6 to -3.7 dB |
| `0x6B.2` [2] | -1.0 dB | `0x6B.7` [2] | -1.0 dB |
| `0x6B.2` [3] | -3.5 to -3.6 dB | `0x6B.7` [3] | -3.4 dB |
| `0x6B.2` [5] | -1.3 to -1.4 dB | `0x6B.7` [6] | -3.4 to -3.5 dB |
| `0x6B.2` [6] | -1.7 dB | `0x6B.7` [7] | +1.6 to +1.7 dB |
| `0x6B.4` [2] | -2.2 to -2.3 dB | `0x6B.8` [3] | -3.1 dB |
| `0x6B.4` [3] | +1.6 dB | `0x6B.5` [3] | -1.4 to -1.5 dB |

18 of the 88 holding bits of the block; the other 70 stayed under 1 dB. So the block is on the transmit path, and the
two registers the bring-up's second calibration fills in, 1 and 2, are transmit trims: seven of their sixteen bits
move the level by 1 to 3.6 dB. Most single-bit changes lower the level, as they would around a tuned optimum (INFERRED).

The same sweep over the other places the bring-up stores results:

| Place | Result |
|---|---|
| `0x67.0` [6], the mode bit of the third calibration | inverted: 17.6 to 17.9 dB weaker |
| `0x67.2` [3] | inverted: 11.3 to 11.4 dB weaker |
| `0x67.2` [5] | inverted: no good packet in three windows (before: 262 to 308) |
| other bits of `0x67` registers 0 to 3 | under 1 dB (29 bits) |
| `0x67` registers 28 to 31, the quartet of the third calibration | under 1 dB, all 32 bits |
| front end `+0x180`, lowest byte inverted | 20.6 to 20.7 dB weaker, and half as many good packets |
| front end `+0x014` to `+0x030`, `+0x184` to `+0x1BC`, and the upper bytes of `+0x180` | under 1 dB, each byte inverted whole |

The level of a 1 Mbit/s packet does not show a carrier leak or an I/Q error of the transmitter, which is what a quartet
of two pairs would correct. So "under 1 dB" for the quartet and the stored words says only that they are not gain.
NOT MEASURED: the spectrum of what is sent (carrier leak, image, harmonics), other rates, another channel, and the
direction of each bit.

## 5. System blocks 0x61, 0x66, 0x69, 0x6A and 0x6D

These five answer with no radio power bit set. Four have published field names; the tables give those names with
what was measured. They matter to the radio because some of their bits reach it.

### 5.1 Block 0x61: low-power bias and brown-out detector

Select bit: `ANA_CONFIG` [22] (MEASURED, E246). It is clear after reset, which is why the block appeared to answer
"under any select bit" (E178). The vendor receive test leaves it set, and the block then reads `0xFF` until it is cleared.

**Table 5-1: Block 0x61**

| Reg | Power-on | Holds | Published field | Measured |
|---|---|---|---|---|
| 0 | `0F` | `FF` | [0] `I2C_ULP_IR_RESETB` | [0] inverted: the firmware stops answering (at rest and with the receiver live) |
| 1 | `02` | `FF` | | none |
| 2 | `08` | `FF` | | none |
| 3 | `49` | status | [0] `I2C_ULP_O_DONE_FLAG`, [3] `I2C_ULP_BG_O_DONE_FLAG` | reads `49` at power-on on two boards |
| 4 | varies | status | | read `49`, `81` and `7C` after three resets of this board and `52` on the other, steady within one boot: a measured code |
| 5 | `00` | see right | [2:0] `I2C_BOD_THRESHOLD`, [6] `I2C_ULP_IR_FORCE_CODE` | [0] inverted in download mode: the loader stops answering. [4] inverted from firmware: the firmware stops |
| 6 | `80` | `FF` | [7:0] `I2C_ULP_EXT_CODE` | [6] at rest: every register of `0x63` reads differently. Receiver live: [7] noise up 6.8 dB and DC by I -51, Q -22; [6] I and Q correlated (+0.11); [5], [4] DC by up to 11 |
| 7 | `0F` | `FF` | | none |
| 8 | `53` | see right | | [0] holds; [1] inverted: the loader stops answering, and so does the firmware |

The block reads all zeros until the four radio power bits are set (E210). The external code of register 6 reaches
the synthesiser and the receive chain, so this is a bias that the radio shares (INFERRED). HW QUIRK: three bits of
this block stop the chip; a reset through the enable pin recovers it each time.

### 5.2 Block 0x66: system PLL

All field names PUBLISHED (`regi2c_bbpll.h`, 44 fields, Appendix D.6). Power-on
`18 25 50 08 6B 80 63 00 C1 92 03` on one board and the same with register 8 = `C2` on the other; registers 0 to 6, 9 and 10 hold all bits.

**Table 5-2: Block 0x66, measured**

| Bit | Published field | Measured |
|---|---|---|
| `0x66.8` [7] | `OR_LOCK` | reads differently with any of 15 bits inverted at rest: `0x66.1` [4], `0x66.2` [3:0] (`OC_REF_DIV`), `0x66.3` [7:1] (`OC_DIV_7_0`), `0x66.4` [7], `0x66.5` [2], `0x66.9` [1] |
| `0x66.8` [1:0] | `OR_CAL_CAP` | follow `0x66.1` [4] (`IR_CAL_ENX_CAP`) |
| `0x66.4` [0] | `RSTB_DIV_ADC` | receiver live: the samples stop changing (4 of 4, three passes) |
| `0x66.4` [5] | `DIV_CPU` | receiver live: the spectrum goes flat (lag-1 correlation down by 0.57 to 0.62), level unchanged |
| `0x66.3` [7:1] | `OC_DIV_7_0` | receiver live: lag-1 correlation up by 0.03 to 0.09 per bit |

The published names agree with what the bits do: the lock flag drops when a divider changes, and holding the
converter's divider in reset stops the samples. This is the check of the method on a block whose meaning is known.
The firmware kept running through every single-bit change of this block.

### 5.3 Block 0x69: SAR converters and temperature sensor

Field names PUBLISHED (`regi2c_saradc.h`, Appendix D.8). Power-on `00 60 11 00 60 11 2F 00 05`, nine registers, all
bits hold. At rest no bit moves any observer; with the receiver live none of the 72 bits changes the samples
(MEASURED). The block is not part of the radio.

### 5.4 Block 0x6A: bias and references for the radio

Not published for this chip. Power-on `77 77 58 82 1C 0B 10 73`; register 5 is a status register (it read `11` on the
other board and `0B` here, and its bit [5] follows `0x6A.3` [0]); the others hold all bits.

**Table 5-3: Block 0x6A bits that reach the radio**

| Bit | At rest | Receiver live |
|---|---|---|
| `0x6A.0` [2] | moves `0x62.6` | noise down 1.6 to 1.8 dB |
| `0x6A.0` [3] | | noise down 1.9 to 3.3 dB, DC of I up 16 to 36 |
| `0x6A.0` [7] | | DC by I -14, Q -14 |
| `0x6A.1` [1] | moves `0x62.12` | noise up 6 dB, DC by I -42 to -48, Q -30 to -60 |
| `0x6A.1` [2] | moves `0x62.12` | I and Q correlated (-0.30 to -0.34), Q larger than I by a quarter to a half |
| `0x6A.1` [3] | | noise down 11.6 to 14.1 dB, flatter spectrum |
| `0x6A.1` [0] | | noise up 2.2 to 2.4 dB |
| `0x6A.4` [2] | the firmware stops answering | not tested |
| `0x6A.7` [0] | moves `0x62.6` | noise down 12 to 13 dB in three passes of four, DC moves |
| `0x6A.7` [1] | | noise down 12.1 to 13.6 dB, flatter spectrum |
| `0x6A.7` [7] | | noise up 2.8 to 3.2 dB |
| `0x6A.7` [6] | | noise down 1.5 to 1.7 dB |

Fourteen of the 50 bits tested change the received samples and five reach the synthesiser's status registers: more
than any other block. INFERRED: bias currents and reference voltages shared by the synthesiser and the receive chain.

### 5.5 Block 0x6D: regulators

Field names PUBLISHED (`regi2c_dig_reg.h`, Appendix D.11). Power-on `F0 04 80 04 98 18 98 18 1F 0F`, then status
registers 10 to 12, then `4E 80` in 13 and 14.

| Bit | Published field | Measured |
|---|---|---|
| `0x6D.6` [4] | `EXT_DIG_DREG`, the digital core voltage | inverted: the firmware stops answering (at rest and live) |
| `0x6D.6` [7] | `ENX_DIG_DREG` | `0x6D.12` [0] follows it |
| all other holding bits | | no observer moves at rest; none of 92 changes the received samples |

## 6. Front end, RF block and the receive corrections

### 6.1 The front-end page

128 words at `0x60006000`, 86 of which hold at least one bit (Appendix D.12). At rest nothing follows any of them
(Section 3.3). With the receiver live 2432 holding bits were inverted one at a time; 48 changed the samples four
times in four, in ten words.

**Table 6-1: Front-end words that act on a running receiver**

| Word | Bits | Effect of inverting one | Section |
|---|---|---|---|
| `+0x058` | [0] | noise up 30 to 36 dB and DC to about I +400, Q -400: the corrections of the whole chain are bypassed, or a test source is switched in | 6.4 |
| `+0x070` | [20] | I 34 to 46% larger than Q, I-Q correlation +0.09 to +0.14 | 6.3 |
| `+0x070` | [28] | the samples stop changing | 6.4 |
| `+0x074` | [8:3], [17:12] | two six-bit fields, Q and I: noise and DC of one path | 6.3 |
| `+0x078` | [10:2], [21:13] | two DC offset codes, Q and I | 6.3 |
| `+0x078` | [30:28] | I-Q correlation and balance | 6.3 |
| `+0x07C` | [27] | switch of the I/Q imbalance correction | 6.3 |
| `+0x088` | [22:19], [23] | level: down 2.3, 4.6, 7.6 and 16 dB for bits 19 to 22; bit 23 up 18 to 31 dB with the gain index dropping | 6.4 |
| `+0x08C` | [26] | the samples stop changing (also E232, E244) | 6.4 |
| `+0x100` | [21:20] | spectrum: lag-1 correlation down by 0.12 and 0.25, noise up 1.3 and 2.9 dB | 6.4 |
| `+0x104` | [28] | switch of a DC offset correction | 6.3 |
| `+0x110` | [22], [23] | its I half and its Q half | 6.3 |
| `+0x110` | [9], [15], [26] | the samples stop changing | 6.4 |

### 6.2 The port, at rest

`+0x104` with `+0x110` is used by three of the vendor's calibrations (E175). MEASURED at rest (E208): all 32 bits of
`+0x104` hold, default `0x5FFE0000`; bits [29:0] of `+0x110` hold, default `0x00000050`. `+0x110` [31] reads one while
any of bits [14:1] of `+0x104` is set; [30] is set by the first write to `+0x104` and stays. `+0x0C8` holds 21 bits
(`0x001CFFFF`) and `+0x0CC` 32; neither changes what the other reads.

### 6.3 The receive corrections

Four separate mechanisms act on the samples between the converter and the capture point. Each was found by its
effect and then measured bit by bit with 7 shots each way (`docs/reference/e246-s3-bits-front-end.txt`).

**DC offset codes, `+0x078` (MEASURED).** Two fields, each bit moving the mean of one path by twice as much as the bit below:

**Table 6-2: `+0x078`, change of the mean per bit (counts; three passes agree within 2)**

| Q field | bit 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|
| Q mean moves by | 3 | 7 to 9 | 12 to 15 | 27 | 54 | 111 | 222 | 445 | to the rail |

| I field | bit 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 |
|---|---|---|---|---|---|---|---|---|---|
| I mean moves by | 2 | 3 to 6 | 10 to 13 | 20 | 41 | 84 | 166 | 333 | to the rail |
| the same with `+0x07C` [27] inverted | 3 | 6 | 12 | 28 | 55 | 112 | 224 | 444 | to the rail |

One step of the Q code is 3.4 counts, and the Q field is not changed by the imbalance switch. The codes act with
`+0x104` [28] inverted as well (Q field, bits 2 to 9), so they are not what that switch turns off.

**The imbalance correction, `+0x07C` [27] (MEASURED).** With it inverted the I deviation is 30 to 43% larger than
the Q deviation and the two are correlated by +0.09 to +0.13 (five passes; E244 found +0.09 to +0.11 on another day).
The I row of Table 6-2 measures what the correction does to a known step put in before it: a step of 444 in I comes
out as 333 in I and -35 in Q, so the correction multiplies I by 0.75 and adds -0.08 of it to Q. Q passes unchanged.
INFERRED: the two coefficients (0.75 and -0.08 on this board, this boot) are held somewhere this document has not
found as a field; they are not any single bit of `+0x07C`.

**Balance bits, `+0x078` [30:28] and `+0x070` [20] (MEASURED).** `+0x078` [28] and [29] each move the I-Q correlation
by -0.15 to -0.20; [30] changes the ratio of I to Q deviation from 1.0 to 0.55. `+0x070` [20] does what `+0x07C` [27]
does (I larger by 34 to 46%, correlation +0.09 to +0.14). All four act the same with `+0x07C` [27] inverted, so they are
separate from that switch. Bits [27:22] of `+0x078` change nothing.

**Per-path fields, `+0x074` (MEASURED).** Bits [8:3] act on Q only and bits [17:12] on I only. Each bit raises the
noise of its path (Q field, bits 3 to 8: +0.4, +1.7, +3.1, +8.9, +13.1, +15.5 dB in the third pass) and moves its mean
(I field, bits 14 to 17: 21, 42, 81, 160 counts). NOT MEASURED: what they are. A scale factor would not move the
mean and an offset would not raise the noise; both happen.

**DC offset switch, `+0x104` [28] with `+0x110` [22] and [23] (MEASURED, E244 and E246).** Bit [28] inverted moves
the mean by I -58 to -62, Q -17 to -18 on this boot (E244: I -155 to -186, Q -55 to -77); `+0x110` [22] moves I
alone (-45 to -47) and [23] Q alone (-18). With `+0x104` [0] held inverted none of the three has any effect, nor has
`+0x110` [26]: bit [0] decides whether the port's bits act at all.

> [!NOTE]
> E244 read `+0x104` [28] as the switch of a tracking loop. With `+0x078` now known to hold static codes that act
> whatever that switch is, the two may be a coarse and a fine stage. Which of them the vendor's calibration fills in is NOT MEASURED.

### 6.4 Level, bandwidth and the bits that stop the samples

- **`+0x088` [23:19]** (MEASURED): bits 19 to 22 lower the noise by 2.3, 4.6, 7.6 and 15 to 16 dB, close to a
  binary-weighted field in steps of 2.3 dB, with no change of gain index. Bit 23 raises it by 18 to 31 dB and the gain
  index falls by 11 to 76 as the receiver's own gain control reacts. INFERRED: a digital gain after the converter.
- **`+0x100` [21:20]** (MEASURED on channel 14 in two passes; on channel 1 only bit 21 repeated): the lag-1 correlation of the noise drops, so the
  spectrum is wider. INFERRED: a filter bandwidth select.
- **`+0x058` [0]** (MEASURED, four passes): noise up 30 to 36 dB and a DC of several hundred counts in both paths.
- **Samples stop** (MEASURED, 4 of 4 in each of three passes): `+0x070` [28], `+0x08C` [26], `+0x110` [9], [15] and
  [26]. `+0x110` [26] leaves them at I -372, Q -475. In block `0x66`, `RSTB_DIV_ADC` does the same.

### 6.5 Which bits differ between idle, receive and a transmitted tone

One boot, ESP-IDF's public calls in order: `esp_phy_rftest_init()` (idle), `esp_phy_wifi_rx(6, 0)` (receive),
`esp_phy_test_start_stop(0)` (stopped), `esp_phy_wifi_tx_tone(1, 6, 0)` (tone). Six snapshots of every analog register,
the front-end page, 64 RF words and 16 words of `0x6001D000` in each state. Only positions are given
(`docs/reference/e246-s3-states.txt`). MEASURED.

**Table 6-3: Bits that read differently between two states and are steady within each**

| Step | Analog registers | Front-end words | RF words |
|---|---|---|---|
| idle to receive (a channel is set) | `0x62.1` [6:5], [1:0]; `0x62.5` the same; `0x63.3` [1:0]; `0x63.4` and `0x63.5` [7:5], [3:1]; `0x6B.1` [1]; `0x6B.2` [2:1] | `+0x024` to `+0x030`; `+0x11C` [12:9]; `+0x120` [18] | `+0x000` [22], [19], [17]; `+0x06C` [21:18] |
| receive to stopped | none | none | `+0x06C` [19:18], [16] |
| stopped to tone | none | `+0x000` [26]; `+0x040` [18:16], [14:13], [5]; `+0x0C0` [31]; `+0x104` [16:15], [13], [9], [6], [3], [0]; `+0x110` [30], [17:16]; `+0x118` [17:14], [12:4], [2], [0]; `+0x11C` [24:23], [21], [17:13]; `+0x120` [21:20], [18], [6:0]; `+0x124` [6:4], [2:0]; `+0x128` [9]; `+0x1E4` [10] | `+0x050` [6], [4] |

Words that move by themselves in at least one state, and were left out of the comparison bit by bit: `+0x0C0` [27:10],
`+0x114`, `+0x118`, `+0x11C`, `+0x120` [17:10], `RF+0x04C`, `RF+0x050`, `RF+0x06C`, `RF+0x078`, `RF+0x08C`, `0x6001D008`.

**Between channels (MEASURED, `docs/reference/e246-s3-chans.txt`).** The receive test on channels 1, 6, 11 and 14
in one boot, channel 1 visited twice. Registers that differ between channels and never within one: `0x62.1` and
`0x62.5` (bits [6:4], [2:1]; four distinct readings for four channels), `0x63.4` and `0x63.5` (all eight bits; four
readings), `0x63.3` [1:0] (three readings), `0x6B.1` [1] and `0x6B.2` [2:1] (two readings), the front-end words
`+0x024` to `+0x030` (four readings each), `+0x11C` [12:10] and `RF+0x06C` [17]. Nothing else in the analog blocks,
the front-end page or the first 64 RF words depends on the channel.

INFERRED:

- **Setting a channel writes the synthesiser and nothing else in the analog blocks besides `0x6B.1` and `0x6B.2`.**
  `0x63.4` and `0x63.5`, equal at power-on (`66 66`), take a different value on each of four channels: they are the
  pair to look at for the channel's divider. `0x62.1` is the start code of Section 3.4 and `0x63.3` [1] the loop bit.
- **Going from receive to transmit changes no analog-bus register.** The whole turn is in the front-end page: the port
  (`+0x104`, `+0x110`), `+0x040`, and the run `+0x118` to `+0x128`, which are zero at rest and do not hold writes.
- The stored words `+0x024` to `+0x030` are written when a channel is set, not at init.

### 6.6 The RF page

1024 words at `0x6001C000`; 229 hold at least one bit (Appendix D.13), 97 of them below `+0x400`. The page reads zero
until the system clock is on the PLL and a bit of `SYSTEM_WIFI_CLK_EN` has been set (E179, E209). At rest no RF word
follows any analog bit (first 64 words observed).

With the receiver live the words below `+0x400` were swept: 2577 holding bits, 17 changed the samples four times in
four (one pass, channel 14; not re-run on channel 1). Most of them move the gain index, which no front-end bit and
only two analog bits do: this page is where the receiver's gain is decided (INFERRED).

**Table 6-4: RF words that act on a running receiver (MEASURED, one pass)**

| Word | Bits | Effect of inverting one |
|---|---|---|
| `RF+0x028` | [25] | gain index down 19, noise down 4.6 dB, I and Q correlated (-0.20) |
| `RF+0x02C` | [23] | gain index down 6, noise down 5.7 dB |
| `RF+0x038` | [11], [15], [16] | gain index down 30, noise down 12 to 13 dB, each bit the same |
| `RF+0x05C` | [21], [22] | gain index to 0, noise down 17 dB, flat spectrum |
| `RF+0x0B4` | [25] | gain index to 0, noise down 16 dB, flat spectrum |
| `RF+0x0B8` | [0] | gain index to 0, samples otherwise unchanged |
| `RF+0x0B8` | [2] | the samples stop changing |
| `RF+0x0F8` | [25] | gain index down 3, noise down 1.9 dB |
| `RF+0x13C` | [19], [20], [21] | gain index +2, -4, -8; noise +1.5, -3.7, -5.9 dB |
| `RF+0x13C` | [22], [24] | noise down 19 dB with the gain index up 16, and down 64 |
| `RF+0x1B0` | [26] | gain index down 17, noise down 13 dB |

`RF+0x0B8` [0] changes the reported gain index and nothing else, and `RF+0x13C` [21:19] step it by 2, 4 and 8:
these are the bits to try for holding the receiver at a chosen gain index, which Section 8.4 lists as open. `RF+0x02C`,
which the vendor's fourth calibration writes (E175), acts on the gain through bit [23]. No bit of the words from
`+0x200` to `+0x3BC` held a write with the receiver live.

## 7. Programming sequences

Each sequence uses only our own writes. Addresses of `RTC_CNTL_ANA_CONF` and `ANA_CONFIG` are the published ones.

### 7.1 One analog-bus transaction

```c
#define REG(a) (*(volatile uint32_t *)(a))
/* sel: the block's select bit (Table 2-1; 22 for block 0x61). data < 0 reads. */
static uint8_t ana(uint8_t block, uint8_t reg, int sel, int data)
{
    uint32_t conf = REG(0x6000E044), conf2 = REG(0x6000E048), v;
    REG(0x6000E044) = (conf | 0x7FFu << 8) & ~(1u << sel);
    REG(0x6000E048) = conf2 & ~0x1FFF0u;              /* every block on the command word 0x6000E004 */
    REG(0x6000E004) = block | reg << 8 | (data < 0 ? 1u << 26 : (uint32_t)data << 16 | 1u << 24);
    while ((v = REG(0x6000E004)) & 1u << 25) { }      /* busy */
    REG(0x6000E048) = conf2; REG(0x6000E044) = conf;
    return v >> 16;
}
```

This is `fw/poke`'s command `i` and, without the routing word, `tools/phy_poke.py`'s transaction. Run it with
interrupts off if other code uses the bus.

### 7.2 Cold start of the radio blocks

1. Clear bits [31], [30], [28] and [27] of `RTC_CNTL_ANA_CONF` (`0x60008034`).
2. Set them. Blocks `0x62`, `0x63`, `0x64`, `0x65` and `0x6B` now answer and read their power-on values (E178).

Block `0x67` is not reset by this. A reset through the enable pin resets it.

### 7.3 Start and hold the synthesiser loop

1. Cold start (7.2).
2. `0x63.3` |= `0x02`: the code in `0x62.5` leaves `7F` and settles in `4F`..`5F`.
3. `0x62.0` |= `0x80`: the code reads steady.

Works from download mode with no firmware (E208). The frequency it settles on is NOT MEASURED.

### 7.4 Capture samples and compute their statistics

The capture engine is in the Wi-Fi MAC block (E223, E225). With a receiver running:

1. `0x600C101C` = 4: the RAM bank at `0x3FCD0000` is given to the engine (reserve it from the heap first).
2. `0x60033D5C` = `0x80000000 | n`, then the same with bit [19] set: n words are captured, at 80 per microsecond.
3. Wait for bit [18]. Clear the word and `0x600C101C`.
4. Each word: I in [9:0] and Q in [19:10], both signed, gain index in [27:20].

`fw/poke` command `g N` does this and prints the sums; `tools/trace/e246_s3.py` turns them into mean, deviation,
I-Q correlation and lag-1 correlation. With a third argument, `g N DIV STEP`, it also measures a narrow signal near a
given frequency (Section 8.5).

### 7.5 Reach block 0x61 while the vendor receive test runs

Clear `ANA_CONFIG` [22] before the transaction of 7.1 and set it again afterwards.

## 8. Bench verification

### 8.1 Test setup

**Table 8-1: Setup**

| Item | Value |
|---|---|
| Board | ESP32-S3 development board, chip revision v0.2, MAC `e8:3d:c1:xx:xx:xx`; core revision not read |
| Second board (E208 to E210 only) | ESP32-S3 revision v0.2, MAC `48:ca:43:af:1f:d0` |
| Link | the board's UART bridge, 115200 baud; its reset line is the chip's enable pin |
| At rest, host | download mode, `tools/phy_poke.py`, no firmware |
| At rest, firmware | `fw/poke` built with ESP-IDF v5.4.4: command `m`, then the four power bits set |
| Receiver live | `fw/poke`: `m`, `x i`, `x r 14 0` (vendor PHY `phy_version 711`); antenna as fitted, ordinary room |
| Instrument | capture of 16380 words at 80 MS/s (205 us), statistics on the chip; a figure is the median of 3, 5 or 7 shots |
| Scripts | `tools/trace/e246_s3.py`, `tools/trace/e246_tables.py` |
| Date | 2026-12-28 and 2026-12-29 |

### 8.2 Method of the live sweep

For each bit that holds: invert it, take the median of 3 shots, restore it. If a statistic leaves the range of the
baseline (taken over 18 shots and renewed every 64 bits) by more than the width of that range, the bit is tried three
more times, each against 5 shots taken just before; it counts as a change only if the same statistic leaves its range
in all four. After each register the baseline is checked, and the chip is reset and the receive test started again if
it did not come back.

Appendix D reports a change when it exceeds one of: 1 dB of noise power, 12 counts of mean, 0.05 of I-Q correlation,
15% of the I to Q deviation ratio, 0.03 of lag-1 correlation, any change of gain index. Smaller ones are marked
`small`; the mean wanders by up to 10 counts by itself, so those are not findings.

Baseline on channel 14: gain index 76, I-Q correlation 0.00 to 0.04, lag-1 correlation 0.87 to 0.89, no railed word.
HW QUIRK: the noise deviation differed from boot to boot, between 5 and 17 counts and not always equal in I and Q
(I 12, Q 6 in one boot; 7.4 and 6.2 in the next; 16.5 and 16.5 in E244). It was steady within a boot, and every
comparison here is within one boot.

### 8.3 Results

**Table 8-2: Sweep totals**

| Sweep | Bits tested | Change, 4 of 4 | Left the range once | No change | Firmware stops |
|---|---|---|---|---|---|
| Analog blocks at rest (couplings) | 1115 | 34 move another register | n/a | 1080 | 5, of which 4 while testing whether the bit holds |
| Analog blocks, receiver live | 1110 | 56 | 98 | 953 | 3 |
| Front-end page, receiver live | 2432 | 48 | 287 | 2097 | 0 |
| RF page below `+0x400`, receiver live | 2577 | 17 | 286 | 2274 | 0 |

Per block in Appendix D.15. Registers `0x6A.4` and `0x6D.6` were not swept live: one bit of each stops the firmware
(`0x6A.4` [2], `0x6D.6` [4], found at rest) and the sweep skipped the register. About one bit in nine left the range
on its first trial and not again: that is the rate at which something else is on the channel.

**Agreement between passes.** Block `0x61` was swept after the others and is not in this count. Of the 99 bits that changed the samples in the channel 14 sweep (analog and front end),
88 exceeded the thresholds above; 84 of those did so again on channel 1, which is a busy channel here. The DC code steps
of Table 6-2 agree within 2 counts over three passes. One effect of the first sweep did not repeat and is not claimed:
`0x62.1` [6], noise up 27 dB (a burst on the channel).

**Check against published names.** `I2C_BBPLL_OR_LOCK` drops when a divider bit is inverted; `RSTB_DIV_ADC` stops the
samples; `EXT_DIG_DREG` stops the firmware; `I2C_SAR_M` is select bit 18 and `ANA_SAR_CFG2_M` routing bit 16.

### 8.4 Not measured

- **Frequency without the vendor's bring-up.** Section 3.6 measures the carrier of a receiver the vendor library
  started. The loop of Section 3.4, started by us from a cold start, has not been measured on air.
- **The transmit side beyond level.** Section 4.4 has the level of a sent packet against block `0x6B`, part of `0x67`
  and the stored front-end words. The spectrum of what is sent, and the calibration loop of `+0x144`, are open: they
  need a receiver that captures samples of this board's signal.
- **Other gain indices.** The receiver sat at 76. Entries 1 to 15 of the three tables in block `0x67`, and any per-gain
  word, were therefore not exercised. Holding `+0x104` [0] inverted, which gave index 73 in E244, left it at 76 here.
  The bits of Table 6-4 that move the gain index were found last and not used for this.
- **Bit combinations and field values.** Every test inverts one bit. A field whose single bits each do little is missed.
- **Direction.** Whether an effect belongs to setting or clearing a bit is not recorded while vendor code holds the register.
- **The values the vendor's calibration arrives at**, on purpose: they have to come from our own procedure.
- **Block `0x6001D000`** against the receiver, the 137 RF words above `+0x3FC` that hold a bit, a second pass over the RF page, and the ESP32-C3.
- **Silicon other than revision v0.2**, and the core revision of this board.

### 8.5 The two-board frequency measurement (E247)

**Table 8-3: Setup**

| Item | Value |
|---|---|
| This board | as Table 8-1, `fw/poke`: `m`, `x i`, `x r 6 0` (channel 6 unless stated) |
| Other board | ESP32-C6 devkit, revision v0.2, a hand's width away, `fw/poke`: `m`, `x i`, `x o CHAN 50`, a single tone at a Wi-Fi channel's centre, 20 dB below full power (the call's backoff, published as 0.25 dB a unit) |
| Instrument | three captures of 16380 samples at 80 MS/s. The first gives a rough offset from the lag correlations. The second and third are turned back by that frequency on the chip and summed over segments of 64 and 1024 samples (`g N DIV STEP`); the phase from one segment to the next gives the rest |
| Figure | offset = this chip's carrier minus the tone, median of 3 or 5 such measurements |
| Script | `tools/trace/e247_freq.py` |
| Date | 2026-12-29 |

**Table 8-4: Checks of the method** (10 measurements each, `docs/reference/e247-method.txt`)

| Tone on channel | Expected | Median | Lowest to highest |
|---|---|---|---|
| 4 (2427 MHz) | +10 MHz | +10019.63 kHz | 0.08 kHz |
| 5 (2432 MHz) | +5 MHz | +5019.78 kHz | 0.19 kHz |
| 6 (2437 MHz) | 0 | +20.14 kHz | 0.43 kHz |
| 7 (2442 MHz) | -5 MHz | -4979.46 kHz | 0.39 kHz |
| 8 (2447 MHz) | -10 MHz | -9979.15 kHz | 0.29 kHz |
| 5 again | +5 MHz | +5021.01 kHz | 0.31 kHz |
| none | n/a | no steady value (-11.0 to +11.0 MHz); gain index 76 | n/a |

The five channels are 5000.0 kHz apart within 0.4 kHz, and the constant 20 kHz is the difference between the two
crystals (8 parts in a million). It moved by 1.2 kHz during this check and between 20 and 31 kHz over the session, so
an absolute frequency here is good to about that, and a difference taken within a minute to a fraction of a kHz.

HW QUIRK of the instrument: the receiver's gain control puts a strong tone at the converter's full scale, where 2 to 10%
of the samples clip. The harmonics that makes pull a frequency read from the lag correlations alone by up to 40 kHz,
in a pattern that repeats every 2.5 MHz of offset. The narrow sums are not affected: the first pass of this
measurement used the lag correlations only, showed register weights that were not binary, and was discarded.

A carrier counts as found on the other channels when at least two tone channels see it and agree within 200 kHz; a
locked carrier agrees within 0.5 kHz. One pass was made of each sweep.

## Appendix A: Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did not measure.

| Entry | Subject | Sections |
|---|---|---|
| E75 | The vendor bring-up's poll of `0x62.7` is an analog-bus read | 3.1 |
| E175 | Where the vendor bring-up acts (ESP32-C3) | 4.3, 6.2 |
| E178 | The analog bus from the host: select bits, power bits, cold start (ESP32-C3) | 2.2, 2.3, 7.2 |
| E179, E180 | Memory-mapped pages from the host; register periods | 2.2, 2.4 |
| E181, E210 | The S3 from power-on; resets that leave application state | 2.3, 5 |
| E208 | Synthesiser loop from our own writes; front-end port at rest | 3, 6.2, 7.3 |
| E209 | Block `0x67` from power-on; calibrations 2 to 4 do not answer at rest | 2.3, 4 |
| E223, E225 | The sample capture engine | 7.4 |
| E232 | What the receive path depends on | 6.4 |
| E244 | Calibration result registers against a live receiver; DC and imbalance switches | 4.3, 4.4, 6.3 |
| E246 | Two bus masters and routing; select bit of `0x61`; every bit at rest and against the receiver; correction words; states | all |
| E247 | Carrier frequency against the synthesiser registers, with an ESP32-C6 as tone source; transmit level against block `0x6B`, with the C6 as receiver | 3.6, 4.4, 8.5 |

## Appendix B: Files

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| `docs/reference/e246-s3-bus.txt` | Both command words against every block; routing bits; select bit of `0x61` |
| `docs/reference/e246-s3-classify.txt` | Power-on value and holding bits of every analog register, download mode |
| `docs/reference/e246-s3-words.txt` | Holding bits of the front-end, RF and `0x6001D000` words |
| `docs/reference/e246-s3-couple.txt`, `e246-s3-fecouple.txt` | Couplings at rest |
| `docs/reference/e246-s3-live-analog.txt`, `e246-s3-live-front-end.txt`, `e246-s3-live-rf.txt` | Single-bit sweeps against the receiver, channel 14 |
| `docs/reference/e246-s3-recheck-ch1.txt` | The hits again on channel 1 |
| `docs/reference/e246-s3-recheck-gain.txt` | The hits again with `+0x104` [0] held inverted |
| `docs/reference/e246-s3-bits-front-end.txt`, `e246-s3-bits-analog.txt` | Per-bit tables of the words and registers that act, 7 shots each way |
| `docs/reference/e246-s3-states.txt`, `e246-s3-chans.txt` | Bits that differ between states and between channels |
| `tools/trace/e246_s3.py` | All of the above |
| `tools/trace/e246_tables.py` | Writes Appendix D from the raw files |
| `docs/reference/e247-method.txt`, `e247-level.txt` | E247: checks of the two-board method |
| `docs/reference/e247-s3-bits.txt`, `e247-s3-word-bits.txt` | E247: single bits of `0x62` and `0x63` against the carrier |
| `docs/reference/e247-s3-word.txt`, `e247-s3-coarse.txt`, `e247-s3-abs.txt`, `e247-s3-n.txt` | E247: code sweeps of the frequency word and the coarse code; absolute check; the whole part |
| `docs/reference/e247-s3-tx.txt` | E247: transmit level against block `0x6B`, `0x67` and the stored front-end words |
| `tools/trace/e247_freq.py` | E247, all of it |
| `fw/poke` | The firmware; commands `i`, `j` and `g` |

## Appendix C: Glossary

| Term | Meaning |
|---|---|
| At rest | No vendor radio call has run since reset |
| Count | One step of the 10-bit captured sample |
| DC | The mean of the captured I or Q samples |
| Gain index | Bits [27:20] of a captured word; 76 in noise on this board |
| Holds | Reads back inverted after being written inverted |
| I-Q correlation | Correlation coefficient of I and Q over one capture; zero for a balanced receiver in noise |
| Lag-1 correlation | Magnitude of the correlation of a sample with the one before it; falls when the spectrum widens |
| Receiver live | The vendor receive test is running and our bit is written on top |
| Routing bit | Bit of `ANA_CONFIG2` that hands a block to the second bus master |
| Select bit | Bit of `ANA_CONFIG` cleared to address a block |

## Appendix D: Every register

Written by `tools/trace/e246_tables.py` from the raw files `docs/reference/e246-s3-*.txt`. All rows MEASURED on the board of Section 8.1.

- **Power-on**: read in download mode straight after a reset through the UART bridge, the four analog power bits set by us.
- **Holds**: mask of the bits that read back inverted after being written inverted, one at a time.
- **At rest**: other registers that read differently (3 of 3) with the bit inverted, firmware running, no vendor radio call.
- **Receiver live**: what the received samples do with the bit inverted alone while the vendor receive test runs on Wi-Fi channel 14
  (4 of 4 against a baseline taken just before). No entry means no change that repeated. `small` means a statistic left its range by less than the thresholds of Section 8.2.
  `(channel 14 only)`: the re-run on channel 1 showed no change of the same kind and sign. Block `0x61` and the RF page were not re-run.

### D.1 Analog block 0x61, 9 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `0F` | `FF` | [0] `ULP_IR_RESETB` | [0] firmware stops | [0] firmware stops; [3] small (mI) |
| 1 | `02` | `FF` |  |  |  |
| 2 | `08` | `FF` |  |  |  |
| 3 | `49` | `00` | [3] `ULP_BG_O_DONE_FLAG`; [0] `ULP_O_DONE_FLAG` |  |  |
| 4 | `7C`, differs from reset to reset | `00` |  |  |  |
| 5 | `00` (E210) | `00` below bit 0; the loader stops answering when bit [0] is inverted | [6] `ULP_IR_FORCE_CODE`; [2:0] `BOD_THRESHOLD` | [4] firmware stops | [4] firmware stops |
| 6 | `80` | `FF` | [7:0] `ULP_EXT_CODE` | [6] moves 62.6, 63.0, 63.1, 63.10, 63.11, 63.12, 63.13, 63.14, 63.15, 63.2, 63.3, 63.4, 63.5, 63.6, 63.7, 63.8, 63.9 | [4] noise -1.0 dB; [5] noise +2.2 dB; [6] DC I +27 Q -12, I-Q correlation +0.11, I/Q balance 0.94 to 0.75; [7] noise +6.8 dB, DC I -51 Q -22, I-Q correlation -0.09 |
| 7 | `0F` | `FF` |  |  |  |
| 8 | `53` (E210) | `01` below bit 1; the loader stops answering when bit [1] is inverted |  | [1] firmware stops | [1] firmware stops |

### D.2 Analog block 0x62, 13 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `70` | `FF` |  | [5] moves 62.12, 62.6 | [5] DC I -12 Q -5 (channel 14 only) |
| 1 | `00` | `FF` |  |  | [6] gain index -5, noise +26.6 dB, spectrum (lag-1 +0.09) (channel 14 only); [7] noise -2.4 dB, I-Q correlation +0.07, I/Q balance 1.16 to 0.74 |
| 2 | `18` | `FF` |  | [4] moves 62.12, 62.6; [7] moves 62.12, 62.6 | [3] small (mI); [4] noise +4.5 dB, DC I +12 Q +16, spectrum (lag-1 +0.03) |
| 3 | `71` | `FF` |  | [5] moves 62.12, 62.6 | [5] noise -1.8 dB, DC I +11 Q -35, I-Q correlation +0.17, I/Q balance 1.13 to 0.56 |
| 4 | `2C` | `FF` |  | [5] moves 62.6 |  |
| 5 | `7F`, moves alone | none (status) |  |  |  |
| 6 | `04` | `00` |  |  |  |
| 7 | `05`, moves alone | none (status) |  |  |  |
| 8 | `80` | `FF` |  |  |  |
| 9 | `F0` | `FF` |  | [4] moves 62.6 |  |
| 10 | `A0` | `FF` |  |  |  |
| 11 | `24` | `FF` |  |  |  |
| 12 | `04`, moves alone | none (status) |  |  |  |

### D.3 Analog block 0x63, 6 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `37` | `FF` |  |  | [4] noise +1.4 dB (channel 14 only) |
| 1 | `A3` | `FF` |  | [1] moves 62.12, 62.6 |  |
| 2 | `00` | `FF` |  | [0] moves 62.12 |  |
| 3 | `29` | `DF` |  | [2] moves 62.12; [4] moves 62.12; [7:6] moves 62.12 | [4] noise +1.4 dB (channel 14 only); [5] noise +3.3 dB (channel 14 only) |
| 4 | `66` | `FF` |  |  | [5] small (rho4) |
| 5 | `66` | `FF` |  |  |  |

### D.4 Analog block 0x64, 11 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `00` | `FF` |  |  |  |
| 1 | `00` | `FF` |  |  |  |
| 2 | `00` | `00` |  |  |  |
| 3 | `00` | `FF` |  |  |  |
| 4 | `48` | `FF` |  |  | [2] noise +1.0 dB (channel 14 only); [3] noise -4.2 dB |
| 5 | `12` | `FF` |  |  | [0] noise +2.1 dB, DC I -16 Q -49, I-Q correlation -0.05, spectrum (lag-1 -0.05); [1] noise -17.0 dB, DC I +33 Q +27, I/Q balance 1.07 to 1.73, spectrum (lag-1 -0.39); [4] gain index -76, noise -22.1 dB, I-Q correlation -0.14, I/Q balance 1.06 to 0.69, spectrum (lag-1 -0.68) |
| 6 | `10` | `FF` |  |  |  |
| 7 | `48` | `FF` |  |  |  |
| 8 | `84` | `FF` |  |  | [2] gain index -76, noise -23.5 dB, I-Q correlation -0.18, I/Q balance 1.09 to 0.69, spectrum (lag-1 -0.70) |
| 9 | `00` | `FF` |  |  | [7] noise -2.6 dB, DC I +7 Q +12, I/Q balance 1.10 to 1.38 |
| 10 | `FF` | `FF` |  |  |  |

### D.5 Analog block 0x65, 3 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `63` | `FF` |  |  | [1] noise +1.1 dB, DC I +5 Q -38; [2] noise -14.7 dB, DC I +25 Q +4, I/Q balance 1.08 to 0.78, spectrum (lag-1 -0.33); [3] noise +4.1 dB, DC I +7 Q -35; [4] gain index +4, noise +5.9 dB, DC I +39 Q -24, spectrum (lag-1 -0.04); [5] noise -19.3 dB, DC I +24 Q +11, I/Q balance 0.55 to 0.75, spectrum (lag-1 -0.36); [6] noise -1.7 dB, DC I -8 Q -36, I-Q correlation -0.15 |
| 1 | `88` | `FF` |  |  | [7] small (mI) |
| 2 | `10` | `FF` |  |  |  |

### D.6 Analog block 0x66, 11 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `18` | `FF` | [7:4] `IR_CAL_CK_DIV`; [3:0] `IR_CAL_DELAY` |  |  |
| 1 | `25` | `FF` | [7] `IR_CAL_UNSTOP`; [6] `IR_CAL_START`; [5] `IR_CAL_RSTB`; [4] `IR_CAL_ENX_CAP`; [3:0] `IR_CAL_EXT_CAP` | [4] moves 66.8 |  |
| 2 | `50` | `FF` | [7] `OC_ENB_FCAL`; [6:4] `OC_DCHGP`; [3:0] `OC_REF_DIV` | [3:0] moves 66.8 |  |
| 3 | `08` | `FF` | [7:0] `OC_DIV_7_0` | [7:1] moves 66.8 | [1] small (rho4); [2] spectrum (lag-1 +0.04); [4] spectrum (lag-1 +0.09) (channel 14 only); [6:5] spectrum (lag-1 +0.04); [7] spectrum (lag-1 +0.04) (channel 14 only) |
| 4 | `6B` | `FF` | [7] `OC_TSCHGP`; [6] `OC_ENB_VCON`; [5] `DIV_CPU`; [4] `DIV_DAC`; [3:2] `DIV_ADC`; [1] `MODE_HF`; [0] `RSTB_DIV_ADC` | [7] moves 66.8 | [0] samples stop changing; [5] spectrum (lag-1 -0.57) |
| 5 | `80` | `FF` | [7] `EN_USB`; [6:4] `OC_DR3`; [2:0] `OC_DR1` | [2] moves 66.8 |  |
| 6 | `63` | `FF` | [7:6] `OC_DLREF_SEL`; [5:4] `OC_DHREF_SEL`; [3] `INC_CUR`; [2:0] `OC_DCUR` |  |  |
| 7 | `00` | `00` |  |  |  |
| 8 | `C2` | `00` | [7] `OR_LOCK`; [6] `OR_CAL_END`; [5] `OR_CAL_OVF`; [4] `OR_CAL_UDF`; [3:0] `OR_CAL_CAP` |  |  |
| 9 | `92` | `FF` | [7:6] `BBADC_DREF`; [5:4] `BBADC_DVDD`; [3:2] `BBADC_DELAY2`; [1:0] `OC_VCO_DBIAS` | [1] moves 66.8 |  |
| 10 | `03` | `FF` | [7:6] `ENT_ADC`; [5:4] `DTEST`; [3] `ENT_PLL`; [2] `BBADC_INPUT_SHORT`; [1:0] `BBADC_DCUR` |  |  |

### D.7 Analog block 0x67, 57 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `00` | `FF` |  |  |  |
| 1 | `00` | `FF` |  |  |  |
| 2 | `2A` | `FF` |  |  | [5] noise -17.0 dB, DC I +15 Q +36, I/Q balance 1.06 to 1.47, spectrum (lag-1 -0.47) |
| 3 | `F4` | `FF` |  |  |  |
| 4 | `10` | `FF` |  |  | [4] noise +1.2 dB, spectrum (lag-1 -0.06) |
| 5 | `10` | `FF` |  |  |  |
| 6 | `10` | `FF` |  |  |  |
| 7 | `10` | `FF` |  |  |  |
| 8 | `10` | `FF` |  |  |  |
| 9 | `10` | `FF` |  |  |  |
| 10 | `10` | `FF` |  |  |  |
| 11 | `10` | `FF` |  |  |  |
| 12 | `10` | `FF` |  |  |  |
| 13 | `10` | `FF` |  |  |  |
| 14 | `10` | `FF` |  |  |  |
| 15 | `10` | `FF` |  |  |  |
| 16 | `10` | `FF` |  |  |  |
| 17 | `10` | `FF` |  |  |  |
| 18 | `10` | `FF` |  |  |  |
| 19 | `10` | `FF` |  |  |  |
| 20 | `1E` | `FF` |  |  |  |
| 21 | `1E` | `FF` |  |  |  |
| 22 | `1E` | `FF` |  |  |  |
| 23 | `1E` | `FF` |  |  |  |
| 24 | `1E` | `FF` |  |  |  |
| 25 | `1E` | `FF` |  |  |  |
| 26 | `1E` | `FF` |  |  |  |
| 27 | `1E` | `FF` |  |  |  |
| 28 | `1E` | `FF` |  |  |  |
| 29 | `1E` | `FF` |  |  |  |
| 30 | `1E` | `FF` |  |  |  |
| 31 | `1E` | `FF` |  |  |  |
| 32 | `1E` | `FF` |  |  |  |
| 33 | `1E` | `FF` |  |  |  |
| 34 | `1E` | `FF` |  |  |  |
| 35 | `1E` | `FF` |  |  |  |
| 36 | `90` | `FF` |  |  | [0] DC I +32 Q +34; [1] DC I -7 Q -22; [2] DC I -17 Q -40 |
| 37 | `90` | `FF` |  |  |  |
| 38 | `90` | `FF` |  |  |  |
| 39 | `90` | `FF` |  |  |  |
| 40 | `90` | `FF` |  |  |  |
| 41 | `90` | `FF` |  |  |  |
| 42 | `90` | `FF` |  |  |  |
| 43 | `90` | `FF` |  |  |  |
| 44 | `90` | `FF` |  |  |  |
| 45 | `90` | `FF` |  |  |  |
| 46 | `90` | `FF` |  |  |  |
| 47 | `90` | `FF` |  |  |  |
| 48 | `90` | `FF` |  |  |  |
| 49 | `90` | `FF` |  |  |  |
| 50 | `90` | `FF` |  |  |  |
| 51 | `90` | `FF` |  |  |  |
| 52 | `00` | `FF` |  |  |  |
| 53 | `00` | `FF` |  |  |  |
| 54 | `55` | `FF` |  |  |  |
| 55 | `55` | `FF` |  |  |  |
| 56 | `AA` | `FF` |  |  |  |

### D.8 Analog block 0x69, 9 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `00` | `FF` | [7:0] `SAR1_INITIAL_CODE_LOW` |  |  |
| 1 | `60` | `FF` | [3:0] `SAR1_INITIAL_CODE_HIGH` |  |  |
| 2 | `11` | `FF` | [6:4] `SAR1_DREF`; [2:0] `SAR1_SAMPLE_CYCLE` |  |  |
| 3 | `00` | `FF` | [7:0] `SAR2_INITIAL_CODE_LOW` |  |  |
| 4 | `60` | `FF` | [3:0] `SAR2_INITIAL_CODE_HIGH` |  |  |
| 5 | `11` | `FF` | [6:4] `SAR2_DREF` |  |  |
| 6 | `2F` | `FF` | [3:0] `TSENS_DAC` |  |  |
| 7 | `00` | `FF` | [7] `SAR2_ENCAL_GND`; [5] `SAR1_ENCAL_GND`; [4] `ENCAL_REF`; [3] `ENT_RTC`; [2] `ENT_TSENS`; [1:0] `DTEST_RTC` |  |  |
| 8 | `05` | `FF` |  |  |  |

### D.9 Analog block 0x6A, 8 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `77` | `FF` |  | [2] moves 62.6 | [1] small (mI); [2] noise -1.8 dB; [3] noise -2.7 dB, DC I +16 Q +6, I/Q balance 1.09 to 0.88; [6] small (mI mQ); [7] DC I -14 Q -14 |
| 1 | `77` | `FF` |  | [2:1] moves 62.12 | [0] noise +2.2 dB (channel 14 only); [1] noise +6.4 dB, DC I -42 Q -45; [2] DC I +4 Q -25, I-Q correlation -0.32, I/Q balance 1.11 to 0.79; [3] noise -14.1 dB, DC I +25 Q +2, I/Q balance 1.06 to 0.65, spectrum (lag-1 -0.29) |
| 2 | `58` | `FF` |  |  | [4] small (mI) |
| 3 | `82` | `FF` |  | [0] moves 6a.5 |  |
| 4 | `1C` | `FF` |  | [2] firmware stops |  |
| 5 | `0B` | `00` |  |  |  |
| 6 | `10` | `FF` |  |  |  |
| 7 | `73` | `FF` |  | [0] moves 62.6 | [0] noise +12.5 dB, DC I +71 Q -186, I-Q correlation -0.07, I/Q balance 1.05 to 1.37, spectrum (lag-1 -0.22); [1] noise -12.2 dB, DC I +13 Q -14, I-Q correlation -0.06, I/Q balance 1.08 to 0.65, spectrum (lag-1 -0.18); [6] noise -1.7 dB; [7] noise +3.2 dB, DC I -12 Q -9 |

### D.10 Analog block 0x6B, 12 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `00` | `00` |  |  |  |
| 1 | `68` | `FF` |  |  |  |
| 2 | `36` | `FF` |  |  |  |
| 3 | `AB` | `FF` |  |  |  |
| 4 | `08` | `FF` |  |  |  |
| 5 | `78` | `FF` |  |  |  |
| 6 | `A8` | `FF` |  |  |  |
| 7 | `59` | `FF` |  |  |  |
| 8 | `04` | `FF` |  |  |  |
| 9 | `00` | `FF` |  |  |  |
| 10 | `D8` | `FF` |  |  |  |
| 11 | `07` | `FF` |  |  |  |

### D.11 Analog block 0x6D, 15 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `F0` | `FF` |  |  |  |
| 1 | `04` | `FF` |  |  |  |
| 2 | `80` | `FF` |  |  |  |
| 3 | `04` | `FF` |  |  |  |
| 4 | `98` | `FF` | [7] `ENX_RTC_DREG`; [4:0] `EXT_RTC_DREG` |  |  |
| 5 | `18` | `FF` | [7] `ENX_RTC_DREG_SLEEP`; [4:0] `EXT_RTC_DREG_SLEEP` |  |  |
| 6 | `98` | `FF` | [7] `ENX_DIG_DREG`; [4:0] `EXT_DIG_DREG` | [4] firmware stops; [7] moves 6d.12 |  |
| 7 | `18` | `FF` | [7] `ENX_DIG_DREG_SLEEP`; [4:0] `EXT_DIG_DREG_SLEEP` |  |  |
| 8 | `1F` | `FF` |  |  |  |
| 9 | `0F` | `FF` | [7] `OR_EN_CONT_CAL` |  |  |
| 10 | `00` | `00` |  |  |  |
| 11 | `05` | `00` |  |  |  |
| 12 | `00` | `00` |  |  |  |
| 13 | `4E` | `FF` | [3] `XPD_DIG_REG`; [2] `XPD_RTC_REG` |  |  |
| 14 | `80` | `FF` |  |  |  |

### D.12 Front end, `0x60006000`, 86 words

Words not listed hold no bit and read zero.

| Offset | Holds | Note | Receiver live |
|---|---|---|---|
| `+0x000` | `0FFFFFFF` |  |  |
| `+0x004` | `FFFFFFFF` |  |  |
| `+0x008` | `FFFFFFFF` |  |  |
| `+0x00C` | `FFFFFFFF` |  |  |
| `+0x010` | `FFFFFFFF` |  |  |
| `+0x014` | `FFFFFFFF` |  |  |
| `+0x018` | `FFFFFFFF` |  |  |
| `+0x01C` | `FFFFFFFF` |  |  |
| `+0x020` | `FFFFFFFF` |  |  |
| `+0x024` | `FFFFFFFF` |  |  |
| `+0x028` | `FFFFFFFF` |  |  |
| `+0x02C` | `FFFFFFFF` |  |  |
| `+0x030` | `FFFFFFFF` |  |  |
| `+0x034` | `FFFFFFFF` |  |  |
| `+0x040` | `FFFFFFFF` |  |  |
| `+0x044` | `FFFFFFFF` |  |  |
| `+0x048` | `FFFFFFFF` |  |  |
| `+0x04C` | `FFFFFFFF` |  |  |
| `+0x050` | `FFFFFFFF` |  |  |
| `+0x054` | `07FFFFFF` |  |  |
| `+0x058` | `000003FF` |  | [0] noise +32.1 dB, DC I +409 Q -393, spectrum (lag-1 -0.24) |
| `+0x05C` | `FFFFFFFF` |  |  |
| `+0x060` | `FFFFFFFF` |  |  |
| `+0x064` | `000FFFFF` |  |  |
| `+0x068` | `000FFFFF` |  |  |
| `+0x06C` | `008FFFFF` |  |  |
| `+0x070` | `FFFFFFFF` |  | [20] noise +2.3 dB, I-Q correlation +0.10, I/Q balance 1.03 to 1.39; [28] samples stop changing |
| `+0x074` | `FFFFFFFF` |  | [3] spectrum (lag-1 -0.07); [4] noise +3.0 dB, I/Q balance 1.06 to 0.64, spectrum (lag-1 -0.07); [5] noise +5.7 dB, DC I +0 Q -12, I/Q balance 1.06 to 0.39, spectrum (lag-1 -0.09); [6] gain index +6, noise +11.0 dB, DC I -7 Q -18, I-Q correlation +0.06, I/Q balance 1.08 to 0.36, spectrum (lag-1 -0.11); [7] gain index +6, noise +16.9 dB, DC I -9 Q -37, I-Q correlation +0.09, I/Q balance 1.06 to 0.21, spectrum (lag-1 -0.13); [8] gain index +5, noise +20.7 dB, DC I -3 Q +91, I-Q correlation -0.08, I/Q balance 1.08 to 0.13, spectrum (lag-1 -0.23); [12] spectrum (lag-1 -0.06); [13] I-Q correlation -0.06, I/Q balance 1.07 to 1.24, spectrum (lag-1 -0.10); [14] noise +3.3 dB, DC I -18 Q +2, I-Q correlation -0.10, I/Q balance 1.08 to 1.82, spectrum (lag-1 -0.08); [15] noise +6.1 dB, DC I -38 Q +4, I-Q correlation -0.17, I/Q balance 1.08 to 2.74, spectrum (lag-1 -0.12); [16] noise +10.9 dB, DC I -75 Q +8, I-Q correlation -0.36, I/Q balance 1.07 to 3.96, spectrum (lag-1 -0.15); [17] gain index +6, noise +15.9 dB, DC I +135 Q -10, I-Q correlation -0.44, I/Q balance 1.07 to 4.03, spectrum (lag-1 -0.26) |
| `+0x078` | `FFFFFFFF` |  | [3:2] small (mQ); [4] DC I -1 Q -12; [5] DC I +0 Q -27; [6] DC I -0 Q +54; [7] DC I +1 Q -112; [8] DC I -1 Q -221, spectrum (lag-1 -0.03); [9] DC I -1 Q +445, spectrum (lag-1 -0.17); [10] samples at the rail (channel 14 only); [15:14] small (mI); [16] DC I -20 Q +1; [17] DC I +41 Q -4; [18] DC I -84 Q +7; [19] DC I -166 Q +16; [20] DC I +335 Q -35, spectrum (lag-1 -0.09); [21] samples at the rail (channel 14 only); [28] I-Q correlation -0.18; [29] DC I +15 Q -3, I-Q correlation -0.18; [30] DC I +12 Q -18, I-Q correlation +0.07, I/Q balance 1.07 to 0.55 |
| `+0x07C` | `FFFF3FFF` |  | [27] noise +1.2 dB, I-Q correlation +0.11, I/Q balance 1.09 to 1.43 |
| `+0x080` | `FFFFFFFF` |  |  |
| `+0x084` | `FFFFFFFF` |  |  |
| `+0x088` | `FFFFFF00` |  | [21] noise -8.2 dB; [22] noise -15.5 dB, spectrum (lag-1 -0.07); [23] gain index -24, noise +18.1 dB, DC I -12 Q +18, spectrum (lag-1 -0.26) |
| `+0x08C` | `FFFFFFFF` |  | [26] samples stop changing |
| `+0x090` | `000007FF` |  |  |
| `+0x094` | `000007FF` |  |  |
| `+0x0B0` | `FFFFFFFF` |  |  |
| `+0x0B4` | `FFFFFFFF` |  |  |
| `+0x0B8` | `FFFFFFFF` |  |  |
| `+0x0BC` | `0001FFFF` |  |  |
| `+0x0C0` | `000003FF` |  |  |
| `+0x0C4` | `000007FF` |  |  |
| `+0x0C8` | `001CFFFF` |  |  |
| `+0x0CC` | `FFFFFFFF` |  |  |
| `+0x0E0` | `FFFFFFFF` |  |  |
| `+0x0E4` | `FFFFFFFF` |  |  |
| `+0x0E8` | `FFFFFFFF` |  |  |
| `+0x0EC` | `FFFFFFFF` |  |  |
| `+0x0F0` | `FFFFFFFF` |  |  |
| `+0x0F4` | `FFFFFFFF` |  |  |
| `+0x0F8` | `FFFFFFFF` |  |  |
| `+0x0FC` | `FFFFFFFF` |  |  |
| `+0x100` | `0FFFFFFF` |  | [20] noise +2.5 dB, spectrum (lag-1 -0.25); [21] noise +1.5 dB, spectrum (lag-1 -0.12) |
| `+0x104` | `FFFFFFFF` |  | [28] noise -2.8 dB, DC I -62 Q -17 |
| `+0x108` | `00001FFF` |  |  |
| `+0x10C` | `FFFFFFFF` |  |  |
| `+0x110` | `3FFFFFFF` |  | [9] samples stop changing; [15] samples stop changing; [22] DC I -47 Q +7; [23] DC I +1 Q -18; [26] samples stop changing |
| `+0x140` | `1FFFFFFF` |  |  |
| `+0x144` | `7FFFFFFF` |  |  |
| `+0x158` | `0000003F` |  |  |
| `+0x180` | `FFFFFFFF` |  |  |
| `+0x184` | `FFFFFFFF` |  |  |
| `+0x188` | `FFFFFFFF` |  |  |
| `+0x18C` | `FFFFFFFF` |  |  |
| `+0x190` | `FFFFFFFF` |  |  |
| `+0x194` | `FFFFFFFF` |  |  |
| `+0x198` | `FFFFFFFF` |  |  |
| `+0x19C` | `FFFFFFFF` |  |  |
| `+0x1A0` | `FFFFFFFF` |  |  |
| `+0x1A4` | `FFFFFFFF` |  |  |
| `+0x1A8` | `FFFFFFFF` |  |  |
| `+0x1AC` | `FFFFFFFF` |  |  |
| `+0x1B0` | `FFFFFFFF` |  |  |
| `+0x1B4` | `FFFFFFFF` |  |  |
| `+0x1B8` | `FFFFFFFF` |  |  |
| `+0x1BC` | `FFFFFFFF` |  |  |
| `+0x1C0` | `FFFFFFFF` |  |  |
| `+0x1C4` | `10000000` |  |  |
| `+0x1C8` | `FFFFFFFF` |  |  |
| `+0x1D0` | `3FFFFFFF` |  |  |
| `+0x1D4` | `3FFFFFFF` |  |  |
| `+0x1D8` | `3FFFFFFF` |  |  |
| `+0x1DC` | `3FFFFFFF` |  |  |
| `+0x1E0` | `3FFFFFFF` |  |  |
| `+0x1E4` | `000007FF` |  |  |
| `+0x1FC` | `0FFFFFFF` |  |  |

### D.13 RF block, `0x6001C000`, 234 words

Words not listed hold no bit and read zero. The receiver-live column covers offsets up to `+0x3FC`.

| Offset | Holds | Note | Receiver live |
|---|---|---|---|
| `+0x000` | `0000FFFF` |  |  |
| `+0x004` | `FFBFFFFF` |  |  |
| `+0x008` | `FFFFFFFF` |  |  |
| `+0x00C` | `7FFFFFFF` |  |  |
| `+0x010` | `FFFFFFFF` |  |  |
| `+0x014` | `FFFFFFFF` |  |  |
| `+0x018` | `FCFFFFFF` |  |  |
| `+0x01C` | `FFFFFFFF` |  |  |
| `+0x020` | `FFFFFFFF` |  |  |
| `+0x024` | `FFFFFFFF` |  |  |
| `+0x028` | `7FFFFFFF` |  | [25] gain index -19, noise -4.6 dB, I-Q correlation -0.20 |
| `+0x02C` | `FFFFFFFF` |  | [23] gain index -6, noise -5.7 dB, spectrum (lag-1 -0.05) |
| `+0x030` | `FFFBFFFF` |  |  |
| `+0x034` | `FF7FFFFF` |  |  |
| `+0x038` | `FFFFFFFF` |  | [11] gain index -30, noise -12.7 dB, I/Q balance 1.00 to 1.17, spectrum (lag-1 -0.23); [15] gain index -30, noise -11.9 dB, spectrum (lag-1 -0.23); [16] gain index -30, noise -12.0 dB, spectrum (lag-1 -0.23) |
| `+0x03C` | `001FFFFF` |  |  |
| `+0x040` | `FFFFFFFF` |  |  |
| `+0x044` | `FE3FFFFF` |  |  |
| `+0x048` | `FFFFFFFF` |  |  |
| `+0x04C` | `00000000` | reads `01000000` in bits that do not hold |  |
| `+0x050` | `00000000` | reads `00000308` in bits that do not hold |  |
| `+0x054` | `FFFFFFFF` |  |  |
| `+0x058` | `FFFFFFFF` |  |  |
| `+0x05C` | `FFFFFFFF` |  | [21] gain index -76, noise -17.1 dB, DC I +12 Q -8, I/Q balance 1.00 to 3.14, spectrum (lag-1 -0.63); [22] gain index -76, noise -16.9 dB, DC I +12 Q -7, I/Q balance 1.00 to 2.01, spectrum (lag-1 -0.64) |
| `+0x060` | `7F7F7F7F` |  |  |
| `+0x064` | `7F7F7F7F` |  |  |
| `+0x068` | `FFFFFFFF` |  |  |
| `+0x070` | `FFFFFFFF` |  |  |
| `+0x074` | `FFFFFFFF` |  |  |
| `+0x078` | `00000000` | reads `02400000` in bits that do not hold |  |
| `+0x07C` | `FFFFFFFF` |  |  |
| `+0x080` | `FFFFFFFF` |  |  |
| `+0x084` | `FFFFFFFF` |  |  |
| `+0x088` | `000001FF` |  |  |
| `+0x08C` | `00000000` | reads `03FFFA00` in bits that do not hold |  |
| `+0x090` | `FFFFFFFF` |  |  |
| `+0x094` | `FFFFFFFF` |  |  |
| `+0x0A0` | `FFFFFFFF` |  |  |
| `+0x0A4` | `1FFFFFFF` |  |  |
| `+0x0A8` | `00003FFF` |  |  |
| `+0x0AC` | `1FFFFFFF` |  |  |
| `+0x0B0` | `FFFFFFFF` |  |  |
| `+0x0B4` | `FFFFFFFF` |  | [25] gain index -76, noise -16.4 dB, DC I +12 Q -8, I/Q balance 0.98 to 2.59, spectrum (lag-1 -0.66) |
| `+0x0B8` | `0001FFFF` |  | [0] gain index -76; [2] samples stop changing |
| `+0x0BC` | `1FFFFFFF` |  |  |
| `+0x0C4` | `7FFFFFFF` |  |  |
| `+0x0C8` | `FFFFFFFF` |  |  |
| `+0x0CC` | `FFFFFFFF` |  |  |
| `+0x0D0` | `01FFFFFF` |  |  |
| `+0x0D4` | `FFFFFFFF` |  |  |
| `+0x0D8` | `3FFFFFFF` |  |  |
| `+0x0DC` | `0001FFFF` |  |  |
| `+0x0E0` | `FFFFFFFF` |  |  |
| `+0x0E4` | `FFFFFFFF` |  |  |
| `+0x0E8` | `3FFFFFFF` |  |  |
| `+0x0EC` | `FFFFFFFF` |  |  |
| `+0x0F0` | `FFFFFFFF` |  |  |
| `+0x0F4` | `FFFFFFFF` |  |  |
| `+0x0F8` | `FFFFFFFF` |  | [25] gain index -3, noise -1.9 dB |
| `+0x0FC` | `1FFFFFFF` |  |  |
| `+0x104` | `FFFFFBFF` |  |  |
| `+0x108` | `FF7FFFFF` |  |  |
| `+0x10C` | `FFFFFFFF` |  |  |
| `+0x110` | `7F7F7F7F` |  |  |
| `+0x114` | `7F7F7F7F` |  |  |
| `+0x118` | `FFFFFFFF` |  |  |
| `+0x11C` | `007FFFFF` |  |  |
| `+0x120` | `FFFFFFFF` |  |  |
| `+0x124` | `FFFFFFFF` |  |  |
| `+0x128` | `FF000000` | reads `001F0C20` in bits that do not hold |  |
| `+0x12C` | `FEFFFFFF` |  |  |
| `+0x130` | `1FFFEFFF` |  |  |
| `+0x134` | `FFFFFFFF` |  |  |
| `+0x138` | `FF000FFF` | reads `00A00000` in bits that do not hold |  |
| `+0x13C` | `3FFFFFFF` |  | [19] gain index +2, noise +1.5 dB; [20] gain index -4, noise -3.7 dB; [21] gain index -8, noise -5.9 dB, spectrum (lag-1 -0.05); [22] gain index +16, noise -19.1 dB, DC I +11 Q -24, I/Q balance 1.00 to 1.36, spectrum (lag-1 -0.72); [24] gain index -64, noise -18.7 dB, I-Q correlation -0.07, spectrum (lag-1 -0.57) |
| `+0x140` | `FFFFFFFF` |  |  |
| `+0x144` | `00FFFFFF` |  |  |
| `+0x148` | `00FFFFFF` |  |  |
| `+0x14C` | `FFFFFFFF` |  |  |
| `+0x150` | `1FFFFFFF` |  |  |
| `+0x154` | `FFFFFFFF` |  |  |
| `+0x158` | `1FFFFFFF` |  |  |
| `+0x15C` | `00000003` |  |  |
| `+0x160` | `00000001` |  |  |
| `+0x194` | `FFFFFFFF` |  |  |
| `+0x1A0` | `3FFFFFFF` |  |  |
| `+0x1A4` | `07FFFFFF` |  |  |
| `+0x1A8` | `FFFFFFFF` |  |  |
| `+0x1AC` | `007FBFFF` |  |  |
| `+0x1B0` | `0FFFFFFF` |  | [26] gain index -17, noise -13.3 dB, spectrum (lag-1 -0.21) |
| `+0x1B4` | `FFFFFFFF` |  |  |
| `+0x1B8` | `03FFFFFF` |  |  |
| `+0x1BC` | `00000FFF` |  |  |
| `+0x1C0` | `07FFFFFF` |  |  |
| `+0x1C4` | `0001FFFF` |  |  |
| `+0x1C8` | `000001FF` |  |  |
| `+0x3FC` | `0FFFFFFF` |  |  |
| `+0x400` | `03FFFFFF` |  |  |
| `+0x404` | `8FFFF003` |  |  |
| `+0x408` | `07FFFFFF` |  |  |
| `+0x40C` | `01FFFFFF` |  |  |
| `+0x410` | `07FF1FFF` |  |  |
| `+0x414` | `07FF07FF` |  |  |
| `+0x418` | `07FF07FF` |  |  |
| `+0x41C` | `07FF07FF` |  |  |
| `+0x420` | `07FF07FF` |  |  |
| `+0x424` | `07FF07FF` |  |  |
| `+0x428` | `07FF07FF` |  |  |
| `+0x42C` | `07FF07FF` |  |  |
| `+0x430` | `07FF07FF` |  |  |
| `+0x434` | `07FF07FF` |  |  |
| `+0x438` | `07FF07FF` |  |  |
| `+0x43C` | `07FF07FF` |  |  |
| `+0x440` | `07FF07FF` |  |  |
| `+0x444` | `07FF07FF` |  |  |
| `+0x448` | `07FF07FF` |  |  |
| `+0x44C` | `07FF07FF` |  |  |
| `+0x450` | `0000007F` |  |  |
| `+0x454` | `000FFFFF` |  |  |
| `+0x458` | `001FFFFE` |  |  |
| `+0x45C` | `00FF3F3F` |  |  |
| `+0x460` | `FFFFFFFF` |  |  |
| `+0x7FC` | `0FFFFFFF` |  |  |
| `+0x800` | `001FFFFF` |  |  |
| `+0x804` | `03FFFFFF` |  |  |
| `+0x808` | `03FFFFFF` |  |  |
| `+0x80C` | `00000003` |  |  |
| `+0x810` | `00FF77F1` |  |  |
| `+0x814` | `0FFF0FFF` |  |  |
| `+0x818` | `0FFF0FFF` |  |  |
| `+0x81C` | `0FFF0FFF` |  |  |
| `+0x820` | `0FFF0FFF` |  |  |
| `+0x824` | `33FFF77F` |  |  |
| `+0x828` | `0FFF0FFF` |  |  |
| `+0x82C` | `0FFF0FFF` |  |  |
| `+0x830` | `0FFF0FFF` |  |  |
| `+0x834` | `00000FFF` |  |  |
| `+0x840` | `FFF7F3FF` |  |  |
| `+0x84C` | `01F1FFFF` |  |  |
| `+0x850` | `00007FFF` |  |  |
| `+0x854` | `00000001` |  |  |
| `+0x858` | `0001FFFF` |  |  |
| `+0x85C` | `0000000F` |  |  |
| `+0x860` | `3F3FFFFF` |  |  |
| `+0x864` | `0FFFFFFF` |  |  |
| `+0x868` | `000FFFFF` |  |  |
| `+0x86C` | `007F7FF7` |  |  |
| `+0x870` | `FFFFFFFF` |  |  |
| `+0x874` | `FFFFFFFF` |  |  |
| `+0x878` | `007F7FF7` |  |  |
| `+0x87C` | `3F3FFBFF` |  |  |
| `+0x880` | `FFFFFFFF` |  |  |
| `+0x884` | `FFFFFFFF` |  |  |
| `+0x888` | `FFFFFFFF` |  |  |
| `+0x88C` | `FFFFFFFF` |  |  |
| `+0x890` | `01F1F003` |  |  |
| `+0x894` | `00000000` | reads `00000080` in bits that do not hold |  |
| `+0x898` | `0FFF8FFF` |  |  |
| `+0xB84` | `0FFFFFFF` |  |  |
| `+0xC00` | `1FFFFFFC` |  |  |
| `+0xC04` | `FFFFFFFF` |  |  |
| `+0xC08` | `1FFFFFFF` |  |  |
| `+0xC0C` | `FF1FFFFF` |  |  |
| `+0xC10` | `FFFFFFFF` |  |  |
| `+0xC14` | `FFFFFFFF` |  |  |
| `+0xC30` | `FFFFFFFF` |  |  |
| `+0xC34` | `FFFFFFFF` |  |  |
| `+0xC38` | `0000001F` |  |  |
| `+0xC3C` | `FFFFFFFF` |  |  |
| `+0xC40` | `00000003` |  |  |
| `+0xC48` | `1FFFFFFF` |  |  |
| `+0xC4C` | `FFFFFFFF` |  |  |
| `+0xC50` | `003FFFFF` |  |  |
| `+0xC54` | `003FFFFF` |  |  |
| `+0xC58` | `001FFBFF` |  |  |
| `+0xC78` | `FFFFFFFF` |  |  |
| `+0xC7C` | `FFFFFFFF` |  |  |
| `+0xC80` | `FFFFFFFF` |  |  |
| `+0xC84` | `3FFFFFFF` |  |  |
| `+0xC88` | `00200000` |  |  |
| `+0xC8C` | `00000001` |  |  |
| `+0xC90` | `00777777` |  |  |
| `+0xC94` | `00777777` |  |  |
| `+0xC98` | `0FFFF3FF` |  |  |
| `+0xC9C` | `00777777` |  |  |
| `+0xCA0` | `FFFFFFFF` |  |  |
| `+0xCA4` | `01FFFFFF` |  |  |
| `+0xCAC` | `0001F000` |  |  |
| `+0xCB0` | `FFFFFFFF` |  |  |
| `+0xCB4` | `0000FFFF` |  |  |
| `+0xCB8` | `E0000000` |  |  |
| `+0xCC0` | `003F8000` |  |  |
| `+0xCC8` | `FFFFFFFF` |  |  |
| `+0xCCC` | `FFFFFFFF` |  |  |
| `+0xCD0` | `8FFFFFFF` |  |  |
| `+0xCD4` | `000003FF` |  |  |
| `+0xCD8` | `003FFFFF` |  |  |
| `+0xCDC` | `03FFFFFF` |  |  |
| `+0xCE0` | `3FFFFFFF` |  |  |
| `+0xCE4` | `7FFFFFFF` |  |  |
| `+0xCE8` | `7FFF7FFF` |  |  |
| `+0xCEC` | `000003FF` |  |  |
| `+0xCF0` | `003FFFFF` |  |  |
| `+0xCF4` | `001FFFFF` |  |  |
| `+0xCF8` | `3FFFFFFF` |  |  |
| `+0xCFC` | `FFFFFFFF` |  |  |
| `+0xD00` | `00000FFF` |  |  |
| `+0xD04` | `1FFFFFFF` |  |  |
| `+0xD08` | `1FFFFFFF` |  |  |
| `+0xD0C` | `00000FFF` |  |  |
| `+0xD10` | `0000007F` |  |  |
| `+0xD14` | `000003FF` |  |  |
| `+0xD18` | `FFFFFFFF` |  |  |
| `+0xD1C` | `0000007F` |  |  |
| `+0xD20` | `0FFFF0FF` |  |  |
| `+0xD24` | `00000FFF` |  |  |
| `+0xD28` | `01FFFFFF` |  |  |
| `+0xD2C` | `FFFFFFFF` |  |  |
| `+0xD30` | `FFFFFFFF` |  |  |
| `+0xD34` | `FFFFFFFF` |  |  |
| `+0xD38` | `FFFFFFFF` |  |  |
| `+0xD3C` | `FFFFFFFF` |  |  |
| `+0xD40` | `07FFFFFF` |  |  |
| `+0xD44` | `7FFFFFFF` |  |  |
| `+0xD48` | `3FFFFFFF` |  |  |
| `+0xD4C` | `0000FFFF` |  |  |
| `+0xD50` | `00777777` |  |  |
| `+0xD54` | `00777777` |  |  |
| `+0xD58` | `FFFFFFFF` |  |  |
| `+0xD5C` | `FFFFFFFF` |  |  |
| `+0xD60` | `FFFFFFFF` |  |  |
| `+0xD64` | `FFFFFFFF` |  |  |
| `+0xFF8` | `FFFFFFFF` |  |  |
| `+0xFFC` | `0FFFFFFF` |  |  |

### D.14 Block at `0x6001D000`, 37 words

Words not listed hold no bit and read zero. Not swept with the receiver live.

| Offset | Holds | Note | Receiver live |
|---|---|---|---|
| `+0x000` | `07FFFDFF` |  |  |
| `+0x004` | `7FFFFFFF` |  |  |
| `+0x008` | `00000000` | reads `00003000` in bits that do not hold |  |
| `+0x00C` | `001FFFFF` |  |  |
| `+0x010` | `FFFFFFFF` |  |  |
| `+0x014` | `FFC07FFF` |  |  |
| `+0x018` | `007FFFFF` |  |  |
| `+0x024` | `03EFFFFF` |  |  |
| `+0x028` | `0000FFFF` |  |  |
| `+0x02C` | `0001FFFF` |  |  |
| `+0x030` | `000007FF` |  |  |
| `+0x034` | `007FFFFF` |  |  |
| `+0x038` | `04000FFF` |  |  |
| `+0x03C` | `FFFFFFFF` |  |  |
| `+0x040` | `C0000000` |  |  |
| `+0x044` | `0000003F` |  |  |
| `+0x048` | `0000003F` |  |  |
| `+0x04C` | `00000000` | reads `00000001` in bits that do not hold |  |
| `+0x054` | `0000000F` |  |  |
| `+0x058` | `E7FFFFFF` |  |  |
| `+0x05C` | `000E1A74` | reads `0011E109` in bits that do not hold |  |
| `+0x068` | `20009FFF` |  |  |
| `+0x06C` | `3FFFFFFF` |  |  |
| `+0x070` | `FFFFFF00` |  |  |
| `+0x074` | `03FFFFFF` |  |  |
| `+0x078` | `FFFFFFFF` |  |  |
| `+0x07C` | `00FFFFFF` |  |  |
| `+0x080` | `00000FFF` |  |  |
| `+0x084` | `3FFFFFFF` |  |  |
| `+0x088` | `3FFFFFFF` |  |  |
| `+0x08C` | `FFFF0000` |  |  |
| `+0x090` | `000000FF` |  |  |
| `+0x094` | `0001FFFF` |  |  |
| `+0x098` | `FFFFFFFF` |  |  |
| `+0x09C` | `000003FF` |  |  |
| `+0x0A0` | `FFFFFFFF` |  |  |
| `+0x0A4` | `00FFFFFF` |  |  |

### D.15 Sweep totals

| Sweep | Result |
|---|---|
| block 62 | 6 bits change the received samples (4 of 4), 8 left the range once and did not repeat, 58 no change, 0 stop the firmware, 56 do not hold |
| block 63 | 4 bits change the received samples (4 of 4), 8 left the range once and did not repeat, 36 no change, 0 stop the firmware, 80 do not hold |
| block 64 | 7 bits change the received samples (4 of 4), 12 left the range once and did not repeat, 61 no change, 0 stop the firmware, 48 do not hold |
| block 65 | 7 bits change the received samples (4 of 4), 3 left the range once and did not repeat, 14 no change, 0 stop the firmware, 104 do not hold |
| block 66 | 8 bits change the received samples (4 of 4), 2 left the range once and did not repeat, 62 no change, 0 stop the firmware, 56 do not hold |
| block 67 | 5 bits change the received samples (4 of 4), 38 left the range once and did not repeat, 413 no change, 0 stop the firmware, 56 do not hold |
| block 69 | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 72 no change, 0 stop the firmware, 56 do not hold |
| block 6a | 14 bits change the received samples (4 of 4), 1 left the range once and did not repeat, 35 no change, 0 stop the firmware, 72 do not hold |
| block 6b | 0 bits change the received samples (4 of 4), 13 left the range once and did not repeat, 75 no change, 0 stop the firmware, 40 do not hold |
| block 6d | 0 bits change the received samples (4 of 4), 11 left the range once and did not repeat, 81 no change, 0 stop the firmware, 32 do not hold |
| block 61 | 5 bits change the received samples (4 of 4), 2 left the range once and did not repeat, 46 no change, 3 stop the firmware, 72 do not hold |
| fe +0x000..+0x03c | 0 bits change the received samples (4 of 4), 37 left the range once and did not repeat, 407 no change, 0 stop the firmware, 68 do not hold |
| fe +0x040..+0x07c | 36 bits change the received samples (4 of 4), 50 left the range once and did not repeat, 362 no change, 0 stop the firmware, 64 do not hold |
| fe +0x080..+0x0bc | 4 bits change the received samples (4 of 4), 32 left the range once and did not repeat, 219 no change, 0 stop the firmware, 257 do not hold |
| fe +0x0c0..+0x0fc | 0 bits change the received samples (4 of 4), 45 left the range once and did not repeat, 273 no change, 0 stop the firmware, 194 do not hold |
| fe +0x100..+0x13c | 8 bits change the received samples (4 of 4), 21 left the range once and did not repeat, 106 no change, 0 stop the firmware, 377 do not hold |
| fe +0x140..+0x17c | 0 bits change the received samples (4 of 4), 12 left the range once and did not repeat, 54 no change, 0 stop the firmware, 446 do not hold |
| fe +0x180..+0x1bc | 0 bits change the received samples (4 of 4), 65 left the range once and did not repeat, 447 no change, 0 stop the firmware, 0 do not hold |
| fe +0x1c0..+0x1fc | 0 bits change the received samples (4 of 4), 25 left the range once and did not repeat, 229 no change, 0 stop the firmware, 258 do not hold |
| rf +0x000..+0x03c | 5 bits change the received samples (4 of 4), 76 left the range once and did not repeat, 393 no change, 0 stop the firmware, 38 do not hold |
| rf +0x040..+0x07c | 2 bits change the received samples (4 of 4), 20 left the range once and did not repeat, 351 no change, 0 stop the firmware, 139 do not hold |
| rf +0x080..+0x0bc | 3 bits change the received samples (4 of 4), 26 left the range once and did not repeat, 322 no change, 0 stop the firmware, 161 do not hold |
| rf +0x0c0..+0x0fc | 1 bits change the received samples (4 of 4), 50 left the range once and did not repeat, 399 no change, 0 stop the firmware, 62 do not hold |
| rf +0x100..+0x13c | 5 bits change the received samples (4 of 4), 43 left the range once and did not repeat, 354 no change, 0 stop the firmware, 110 do not hold |
| rf +0x140..+0x17c | 0 bits change the received samples (4 of 4), 20 left the range once and did not repeat, 185 no change, 0 stop the firmware, 307 do not hold |
| rf +0x180..+0x1bc | 1 bits change the received samples (4 of 4), 39 left the range once and did not repeat, 201 no change, 0 stop the firmware, 271 do not hold |
| rf +0x1c0..+0x1fc | 0 bits change the received samples (4 of 4), 5 left the range once and did not repeat, 48 no change, 0 stop the firmware, 459 do not hold |
| rf +0x200..+0x23c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x240..+0x27c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x280..+0x2bc | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x2c0..+0x2fc | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x300..+0x33c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x340..+0x37c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x380..+0x3bc | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x3c0..+0x3fc | 0 bits change the received samples (4 of 4), 7 left the range once and did not repeat, 21 no change, 0 stop the firmware, 484 do not hold |
