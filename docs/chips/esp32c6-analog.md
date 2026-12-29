# ESP32-C6 Analog Register Reference

**Analog bus, power bits, nine analog blocks and the synthesiser search**

An esp-open-radio document, by Simantic. Measured on one board. Not an Espressif publication.

## Contents

1. [Overview and scope](#1-overview-and-scope)
2. [System integration](#2-system-integration): blocks, memory map, bus, power bits, resets, dependencies
3. [Always-on blocks](#3-always-on-blocks): 0x61, 0x66, 0x6A, 0x6D, 0x67, and the SAR ADC block 0x69
4. [Synthesiser blocks 0x62 and 0x63](#4-synthesiser-blocks-0x62-and-0x63): enable, status, the search, forced codes
5. [Block 0x6B](#5-block-0x6b)
6. [Programming sequences](#6-programming-sequences), with a complete example
7. [Bench verification](#7-bench-verification)
- [Appendix A: Evidence index](#appendix-a-evidence-index)
- [Appendix B: Files](#appendix-b-files)
- [Appendix C: Glossary](#appendix-c-glossary)
- [Appendix D: Every register](#appendix-d-every-register)

## 1. Overview and scope

This document describes the analog side of the ESP32-C6 as far as it has been measured from the register side: the
internal bus that reaches the analog blocks, the power bits that switch them, every register of the nine blocks that
answer, and the search that tunes the radio's synthesiser. The vendor publishes names for five of the nine blocks and
for a part of their registers. It publishes nothing for the four blocks of the radio (0x62, 0x63, 0x67, 0x6B).

All but two sections were done from a host computer with the chip in download mode: no firmware ran, and nothing was
written to flash. That is also their limit: they say what each register holds and what follows it inside the chip,
not what it does to a carrier. Sections 4.8 and 5 add that for the synthesiser and for block 0x6B. For those the
chip ran firmware with the vendor's bring-up, sent a tone, and a second board measured its frequency and level (E247).

To start: Section 6.6 is a complete program that brings up the bus, powers the blocks, runs a synthesiser search and
forces a code. Appendix D lists every register.

### 1.1 Status summary

**Table 1-1: What has been measured**

| Subject | Result | Section | Confidence |
|---|---|---|---|
| Analog bus from the host | Answers on every connection with three clock writes | 2.3, 6.1 | MEASURED |
| Which power bit switches which block | All six bits of `PMU_RF_PWC` [31:26], nine blocks | 2.5 | MEASURED |
| Block 0x69 needs its power before its reset is released | Its registers read their reset values only in that order, 20 of 20 against 0 of 12 | 2.5 | MEASURED |
| Blocks 0x64 and 0x65 | No answer under any of 32 power settings, 2 masters, 24 select bits | 2.1 | MEASURED |
| Register map of nine blocks | 144 registers read; 807 bits hold a write, in 105 registers | Appendix D | MEASURED |
| Reset values | Every one of the 105 writable registers returns to the same value after a reset | 2.6 | MEASURED |
| What follows each writable bit at rest | 807 bits inverted alone, 153 observers | Appendix D | MEASURED |
| Two bits that make other blocks stop answering | `0x61.0` [0] and `0x6A.2` [3] | 2.7 | MEASURED |
| Synthesiser enable | `0x62.0` [5], with a start condition on bits [7:6] | 4.2 | MEASURED |
| Synthesiser search | Started by our own writes; result in `0x62.5`; 200 runs | 4.4 | MEASURED |
| What sets the search result | A 4-bit field of `0x63.3` moves it over the whole range | 4.5 | MEASURED |
| Carrier frequency against the registers | 60 MHz x (N + word / 65536), word in `0x63.4` and `0x63.5`; N = 40 below 2460 MHz; coarse code `0x62.1`; loop holds over 42 MHz | 4.8 | MEASURED (with the vendor's bring-up running) |
| Blocks 0x6B and 0x67 against a transmitted tone | 12 bits of 0x6B and 2 of 0x67 change its level; none its frequency | 5 | MEASURED (with the vendor's bring-up running) |
| A carrier from our own writes alone, the channel's integer part, receive | none | n/a | NOT MEASURED |

### 1.2 What this document does not replace

> [!WARNING]
> A radio that works still needs the vendor's PHY bring-up (`esp_phy_enable()`, in a closed library). This document
> opens the registers that bring-up writes to. It does not yet give the values a working radio needs, and the project
> does not copy them: a value that vendor code wrote is the vendor's choice, not a property of the chip.

**Table 1-2: What is and is not recorded here**

| Kind of value | Recorded | Reason |
|---|---|---|
| A register's value after a reset, where the reset was shown to restore it | yes | A property of the chip (Section 2.6) |
| What the chip does after one of our own writes | yes | Our own measurement |
| A status register's reading in download mode | yes, marked "status" | Produced by the chip, not written by anyone |
| Any value read after an application or the vendor's bring-up ran | no | The vendor's choice |

The mask ROM runs before download mode and is vendor code. Whether it writes an analog register was not measured. The
reset values of three blocks published for both chips (0x66, 0x69, 0x6D) agree with those read on the ESP32-S3
straight after power-on in all but two writable registers (Section 3.2), so they are taken as the chip's own.

### 1.3 Conventions

- **Register names.** An analog register is written block, a dot, and the register number in decimal: `0x62.5` is
  register 5 of block 0x62. Names in capitals (`PMU_RF_PWC`, `I2C_ANA_MST_ANA_CONF1`, `IR_RESETB`) are the vendor's
  published names, from ESP-IDF v5.4.4. Words such as "synthesiser" for a block without a published name are this
  project's reading of its behaviour.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Register contents are two hexadecimal digits in code type (`a4`). Addresses and masks carry a `0x` prefix.
- **Cold start.** `PMU_RF_PWC` bits [31:26] cleared, then bits [31:27] set, then bit [26] set (Section 6.3). Most
  measurements begin with one.
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 1-3: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 7.1 |
| PUBLISHED | Taken from a published ESP-IDF header or source file, named where it is used |
| INFERRED | Concluded from measurements or from published names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour that a reader would not expect |

## 2. System integration

### 2.1 Blocks

The analog blocks are not memory mapped. A small bus master in the modem's low-power domain reaches them: each block
has an 8-bit id, 8-bit registers, and one select bit in the master.

**Table 2-1: Analog blocks**

| Block | Select bit | Power bit of `PMU_RF_PWC` | Registers in use | Writable registers | Published name | Subject |
|---|---|---|---|---|---|---|
| 0x61 | [8] | none (always on) | 0 to 10 | 8 | `I2C_ULP`, `I2C_BOD` | Low-power bias calibration, brown-out detector |
| 0x62 | [5] | [31] | 0 to 18 | 12 | none | Synthesiser (Section 4) |
| 0x63 | [4] | [31] | 0 to 6 | 7 | none | Synthesiser (Section 4) |
| 0x66 | [7] | none | 0 to 10 | 9 | `I2C_BBPLL` | System PLL |
| 0x67 | [2] | none | 0 to 31 | 32 | none | A table of 32 bytes |
| 0x69 | [9] | [27], reset [26] | 0 to 7 | 8 | `I2C_SAR_ADC` | SAR ADC and temperature sensor |
| 0x6A | [6] | none | 0 to 3 | 4 | `I2C_BIAS` | Bias |
| 0x6B | [3] | [28] | 0 to 15 | 13 | none | Not known; powered by the transmit power bit |
| 0x6D | [10] | none | 0 to 14 | 12 | `I2C_DIG_REG` | Digital regulators |

Select bits of the five published blocks are PUBLISHED (`components/esp_rom/patches/esp_rom_hp_regi2c_esp32c6.c`) and
agree with what was measured; those of the other four are MEASURED (E180). The registers of every block repeat every
32 register numbers (MEASURED, 256 registers read per block).

Blocks 0x64 and 0x65 exist on the ESP32-C3 and the ESP32-S3. On this chip they did not answer: 32 values of
`PMU_RF_PWC` [31:27], each followed by bit [26], on both masters, under each of 24 select bits, registers 0 and 1 read
only `00` or `ff` (MEASURED, 3072 transactions per block).

### 2.2 Memory map

**Table 2-2: Addresses used in this document**

| Address | Name | Contents | Confidence |
|---|---|---|---|
| `0x600AF010` | `MODEM_LPCON_I2C_MST_CLK_CONF` | [0] `CLK_I2C_MST_SEL_160M`, the master's clock select | PUBLISHED; effect MEASURED |
| `0x600AF018` | `MODEM_LPCON_CLK_CONF` | [2] `CLK_I2C_MST_EN`, the master's clock enable | PUBLISHED; effect MEASURED |
| `0x600AF01C` | `MODEM_LPCON_CLK_CONF_FORCE_ON` | [2] `CLK_I2C_MST_FO`, the master's clock forced on | PUBLISHED; effect MEASURED |
| `0x600AF024` | `MODEM_LPCON_RST_CONF` | [2] `RST_I2C_MST`, the master's reset | PUBLISHED; effect MEASURED |
| `0x600AF800` | `I2C_ANA_MST_I2C0_CTRL` | Command word of the first master. Nothing answers on it | MEASURED |
| `0x600AF804` | `I2C_ANA_MST_I2C1_CTRL` | Command word of the second master. Every block answers here | MEASURED |
| `0x600AF818` | `I2C_ANA_MST_ANA_CONF0` | [23:0] hold a write; [31:24] read only, status (Table 2-3) | MEASURED |
| `0x600AF81C` | `I2C_ANA_MST_ANA_CONF1` | Block select: all ones in [23:0] with the block's bit clear | PUBLISHED; MEASURED |
| `0x600AF820` | `I2C_ANA_MST_ANA_CONF2` | Reads `0x00000004`. Published code reads a master select from it | PUBLISHED; not written here |
| `0x600B0154` | `PMU_RF_PWC` | [31:26] power and reset bits of the radio's analog blocks (Table 2-5) | PUBLISHED; effect MEASURED |

**Table 2-3: Status bits of `I2C_ANA_MST_ANA_CONF0`**

| Bit | Reads | What moves it | Confidence |
|---|---|---|---|
| [24] | 1 | Nothing tried. Published as `I2C_MST_BBPLL_CAL_DONE` | PUBLISHED name; value MEASURED |
| [27] | 1 with the synthesiser enabled, 0 otherwise | Power bit [31] and `0x62.0` [6:5] (Section 4.2). No other bit of 0x62 or 0x63 | MEASURED |
| [29] | 1 | Nothing tried moved it: no power bit, no analog bit | MEASURED |
| [31:30], [28], [26:25] | 0 | Nothing tried moved them | MEASURED |

At rest the word reads `0x2900E408` with the radio blocks powered and `0x2100E408` without. Bits [2] and [3] are
published as the stop and start of the PLL's calibration (Section 3.2).

### 2.3 Clock and reset of the bus master

**Table 2-4: What the master needs before the first transaction**

| Step | Write | Without it | Confidence |
|---|---|---|---|
| 1 | `MODEM_LPCON_CLK_CONF` [2] = 1 | Set already in download mode | MEASURED (E180) |
| 2 | `MODEM_LPCON_CLK_CONF_FORCE_ON` [2] = 1 | The master's words read zero | MEASURED (E180) |
| 3 | `MODEM_LPCON_I2C_MST_CLK_CONF` [0] = 1 | The first transaction never ends on 8 of 12 connections | MEASURED (E243) |

> [!WARNING]
> **HW QUIRK.** Without step 3 the bus works on about one connection in three, and every word that can be read is
> the same on a connection that works and one that does not (E243). With it, 12 of 12 connections answer. The same
> bit is set by ESP-IDF's published `regi2c_ctrl_ll_master_configure_clock()`.

A transaction that did not end is recovered by step 3 followed by a reset of the master, `MODEM_LPCON_RST_CONF` [2]
set and cleared: 14 of 14 (MEASURED, E243).

### 2.4 A transaction

1. Write `I2C_ANA_MST_ANA_CONF1` = `0x00FFFFFF` with the block's select bit clear.
2. Write `I2C_ANA_MST_I2C1_CTRL` = block id | register << 8 for a read, and | data << 16 | 1 << 24 for a write.
3. Read `I2C_ANA_MST_I2C1_CTRL` until bit [25] reads 0. For a read, the byte is in [23:16].

The word layout is PUBLISHED (the same source file); that the second master is the one that answers, and that a read
needs no flag, are MEASURED. From the host one transaction takes two to three serial exchanges.

### 2.5 Power bits

**Table 2-5: `PMU_RF_PWC` (`0x600B0154`), bits [31:26]**

| Bit | Published name | Blocks that answer only with it | Other effect seen | Confidence |
|---|---|---|---|---|
| [31] | `XPD_PLL_I2C` | 0x62, 0x63 | `I2C_ANA_MST_ANA_CONF0` [27] reads 1 | MEASURED |
| [30] | `XPD_CKGEN_I2C` | none | none | MEASURED |
| [29] | `XPD_RFRX_PBUS` | none | none | MEASURED |
| [28] | `XPD_TXRF_I2C` | 0x6B | none | MEASURED |
| [27] | `XPD_PERIF_I2C` | 0x69, together with [26] | With [27] alone 0x69 reads `ff` | MEASURED |
| [26] | `PERIF_I2C_RSTB` | 0x69, together with [27] | With [26] alone 0x69 reads `00` | MEASURED |

The word reads `0x08000000` after a reset. Blocks 0x61, 0x66, 0x67, 0x6A and 0x6D answer with all six bits clear.
Blocks 0x62, 0x63 and 0x6B read `00` in every register while not powered, and lose what was written to them: each
cold start returns them to their reset values.

> [!WARNING]
> **HW QUIRK.** Block 0x69 comes up with its reset values only when bit [27] is set before bit [26]. With both set
> in one write, or [26] first, its registers read other values that differ from run to run.

**Table 2-6: Block 0x69 against the order of bits [27] and [26]** (4 runs each, MEASURED)

| Order | Registers 0 to 7 |
|---|---|
| [27], then [26] | `00 60 11 00 60 11 2f 00`, 4 of 4 |
| [31:27], then [26] | the same, 4 of 4 |
| [27], [26], [26] cleared, [26] set | the same, 4 of 4 |
| both in one write, then [26] cleared and set | the same, 4 of 4 |
| [27], then [26], then [31:28] | the same, 4 of 4 |
| [27] and [26] in one write | `00 20 00 00 48 08 04 00` three times, `00 20 00 00 40 08 06 00` once |
| [26], then [27] | `00 20 00 00` then `48`, `68` or `40`, then `08` or `00`, `04`, `04` |
| [31:26] in one write | `00 20 00 00` then `48`, `40` or `08`, then `08 04 00` |

Bit [26] is a reset that is active when clear, as its published name says: clearing and setting it with the power on
brings the reset values back.

### 2.6 What a reset restores

A reset through the board's UART bridge (the EN pin) returns every writable analog register to one value.

**Table 2-7: Reset test** (one run, MEASURED)

| Block | Registers written | Changed how | Read back as written | Read the first value again after the reset |
|---|---|---|---|---|
| 0x61 | 8 | one bit each | 8 | 8 |
| 0x62 | 12 | every writable bit inverted | 12 | 12 |
| 0x63 | 7 | every writable bit inverted | 7 | 7 |
| 0x66 | 9 | one bit each | 9 | 9 |
| 0x67 | 32 | every writable bit inverted | 32 | 32 |
| 0x69 | 8 | every writable bit inverted | 8 | 8 |
| 0x6A | 4 | one bit each | 4 | 4 |
| 0x6B | 13 | every writable bit inverted | 13 | 13 |
| 0x6D | 12 | one bit each | 12 | 12 |

So the reset values of Appendix D are the chip's, whatever ran before the reset. Blocks 0x62, 0x63, 0x69 and 0x6B
are also restored by their power bits alone. Three connections in a row read the same value in every register
except the status registers `0x61.4` (`52`, `53`) and `0x61.9` (`54`, `55`).

In the supply, PLL and bias blocks only one bit per register was changed for this test, so as not to move a supply
far. A reset that restores one bit of a register is taken to restore the register (INFERRED).

### 2.7 Blocks that depend on other blocks

> [!WARNING]
> **HW QUIRK.** Two bits outside the synthesiser make blocks stop answering: every register of the block reads `ff`
> while the bit is in that state, and writes to the block are lost.

**Table 2-8: Bits that stop a block answering** (3 of 3 each, MEASURED)

| Bit | State | Blocks that read `ff` | Also |
|---|---|---|---|
| `0x61.0` [0], published `IR_RESETB` | 0 | 0x63, 0x6A | `0x61.3` reads `40`, `0x61.4` `80`, `0x62.12` `08`, `0x66.8` `50` |
| `0x6A.2` [3] | 0 | 0x63 | `0x62.12` reads `08` |

Both blocks answer again when the bit is set. INFERRED: block 0x61 produces a bias that 0x6A and 0x63 need, and
`0x6A.2` [3] gates what 0x6A passes on to the synthesiser.

**Table 2-9: Other couplings between blocks** (3 of 3 each, MEASURED)

| Bit | State | What follows |
|---|---|---|
| `0x61.8` [5] | 0 | `0x62.12` reads `04`; afterwards `0x6B.14` reads `00` until the next cold start |
| `0x6A.0` [7] | 1 | `0x62.12` reads `04` |
| `0x6A.2` [4] | 0 | `0x62.12` reads `05` or `01` |
| `0x62.0` [5] | 0 | `I2C_ANA_MST_ANA_CONF0` [27] reads 0 |

`0x62.12` is the synthesiser's status register (Section 4.3). No bit of 0x66, 0x67, 0x69, 0x6B or 0x6D moved a
register of another block.

### 2.8 Writes that end the connection

Five writes ended the serial connection to the chip. A reset brought it back each time, with every register at its
reset value.

**Table 2-10: Writes that end the connection** (MEASURED)

| Write | Runs | Published name |
|---|---|---|
| `0x61.5` [0] set | 3 of 3 | lowest bit of `BOD_THRESHOLD` |
| `0x61.5` [4] set | 3 of 3 | none |
| `0x61.8` [1] cleared | 3 of 3 | none |
| `0x61.5` [6] set with `0x61.6` = `f0` | 2 of 2 | `IR_FORCE_CODE` with `EXT_CODE` |
| `0x61.5` [6] set with `0x61.6` = `ff` | 2 of 2 | the same |

INFERRED: each resets the chip or stops its clock. Which was not measured. No bit of any other block ended the
connection, among them every bit of the PLL block: `PCR_SYSCLK_CONF` reads `0x28000200` in download mode, and its
published clock select field [17:16] is then 0, the crystal.

## 3. Always-on blocks

These five answer with every power bit clear. Their registers are listed in Appendix D with the published field
names. This section holds what was measured beyond the table.

### 3.1 Block 0x61: low-power bias and brown-out detector

Published names: `regi2c_lp_bias.h` (`I2C_ULP`) and `regi2c_brownout.h` (`I2C_BOD`).

**Table 3-1: The calibration of block 0x61** (MEASURED)

| Step | Observed | Runs |
|---|---|---|
| At rest | `0x61.3` = `49`: `O_DONE_FLAG` [0] and `BG_O_DONE_FLAG` [3] set, and bit [6]. `0x61.4` (`OCODE`) steady | 100 reads |
| `0x61.0` [0] (`IR_RESETB`) cleared | `0x61.3` = `40`, `0x61.4` = `80`; blocks 0x63 and 0x6A read `ff` | 20 of 20 |
| Set again | Done flags back and a new `OCODE` at the first read, 27 ms later | 20 of 20 |
| `OCODE` after that | `52` 7 times, `53` 11 times, `54` twice | 20 |
| `0x61.0` [1] cleared and set again | `OCODE` reads `91` afterwards; `8d`, `8e`, `90`, `91` after four runs of the register map, which inverts that bit | 1; 4 |
| `0x61.5` [6] (`IR_FORCE_CODE`) set, `0x61.6` (`EXT_CODE`) `00` to `e0` | `OCODE` does not change | 5 values |

`OCODE` is the result of a calibration that runs by itself when the block leaves reset, and it differs by a few
counts from run to run. A forced code does not show in `OCODE`; what it does was not measured, apart from Table 2-10.
`0x61.9` is a second read-only register (`54` to `56`); `0x61.7` [5] cleared makes it read `20`.

### 3.2 Block 0x66: the system PLL

Published names: `regi2c_bbpll.h`. Reset values `18 25 50 08 63 80 63`, `0x66.9` = `96`, `0x66.10` = `03`. The
ESP32-S3 reads the same after power-on except `0x66.4` (`6b`) and `0x66.9` (`92`) (E178).

**Table 3-2: The PLL's status register `0x66.8`** (MEASURED)

| Condition | `0x66.8` | In the published fields |
|---|---|---|
| At rest | `c2`, 100 of 100 reads | `OR_LOCK` and `OR_CAL_END` set, `OR_CAL_CAP` = 2 |
| `0x66.1` [4] (`IR_CAL_ENX_CAP`) set | `42` | lock lost, cap 2 |
| `0x66.2` [0] set (`OC_REF_DIV` 0 to 1) | `cc` | locked, cap 12 |
| `0x66.2` [1], [2] or [3] set | `6f` | not locked, `OR_CAL_OVF` set, cap 15 |
| After `0x66.2` was restored | `4e` | not locked; `c2` again after a reset |
| After `0x66.1` was restored | `c2`, or `c1` once | locked |
| `0x61.0` [0] cleared | `50` | not locked, `OR_CAL_UDF` set |

The published start and stop of the calibration (`I2C_ANA_MST_ANA_CONF0` [3] and [2]) changed nothing in `0x66.8` or
in bit [24] of that word: 10 cycles, then neither bit, then both (MEASURED). INFERRED: the PLL was already calibrated
and locked, and a new calibration needs more than these two bits. The published sequence in
`components/esp_hw_support/port/esp32c6/rtc_clk.c` was not run.

### 3.3 Block 0x6A: bias

Published: one field, `DREG_1P1_PVT` in `0x6A.1` [3:0] (`regi2c_bias.h`), not written here. Reset values
`77 77 1a 07`. Three of its bits reach the synthesiser (Tables 2-8 and 2-9).

### 3.4 Block 0x6D: digital regulators

Published names: `regi2c_dig_reg.h`. Reset values `f0 04 80 04 98 18 98 18 1f 0f`, `0x6D.13` = `4e`, `0x6D.14` =
`80`: the same as the ESP32-S3 after power-on in every writable register (E178).

Thirty bits of this block and of `0x6A.1` are published as a regulator's voltage code or its power switch. They were
not written (Appendix D, "not written (supply)"). Every other bit holds a write. `0x6D.11` and `0x6D.12` are status:
`04` and `16` after a reset, `05` and `00` after `0x6D.9` was written and restored.

### 3.5 Block 0x67: a table

Thirty-two registers that each hold all eight bits. Reset values: `00 00 2a f4`, sixteen times `10`, twelve times
`1e`. No register of any block follows any of its 256 bits at rest (MEASURED). On the ESP32-S3 the same block is
written by the bring-up in the stretch that follows the first synthesiser calibration
(`docs/open-phy-calibration.md`). What reads the table, and when, is NOT MEASURED.

### 3.6 Block 0x69: SAR ADC

Published names: `regi2c_saradc.h`. Reset values `00 60 11 00 60 11 2f 00`, the same as the ESP32-S3. All 64 bits
hold; nothing follows them at rest. Power and reset order: Section 2.5. The published
`regi2c_ctrl_ll_i2c_saradc_enable()` sets two more bits (`ANA_I2C_SAR_FORCE_PD` clear, `ANA_I2C_SAR_FORCE_PU` set);
the block answered the same with and without them (scratch run, 4 combinations, not in the raw files).

## 4. Synthesiser blocks 0x62 and 0x63

Both are powered by `PMU_RF_PWC` [31], published as `XPD_PLL_I2C`, and both carry the ids the ESP32-C3 and ESP32-S3
use for the radio's synthesiser. The role names below are this project's.

### 4.1 Registers

**Table 4-1: Block 0x62**

| Register | Reset | Access | Role | Confidence |
|---|---|---|---|---|
| `0x62.0` | `70` | R/W | Enable and search trigger (4.2, 4.4) | MEASURED |
| `0x62.1` | `00` | R/W | No effect seen at rest or on the search (16 values). With a carrier running: the oscillator's coarse code (4.8) | MEASURED |
| `0x62.2` | `18` | R/W | Forced code A: [7] enable, [3:0] code (4.6) | MEASURED |
| `0x62.3` | `61` | R/W | [6] must be 1 for a code; [1] lowers the search result (4.5) | MEASURED |
| `0x62.4` | `2c` | R/W | [5] cleared: `0x62.12` reads `02`. No effect on the search | MEASURED |
| `0x62.5` | `a4` | RO | The code in use | MEASURED; role INFERRED |
| `0x62.6` | `0c` | RO | Shows forced code A; `08` when disabled | MEASURED |
| `0x62.7` | `03` | RO | Status (4.3) | MEASURED |
| `0x62.8` to `0x62.10` | `80 f0 a0` | R/W | No effect seen at rest or on the search | MEASURED |
| `0x62.11` | `24` | R/W | [6] set: code `00`, no search | MEASURED |
| `0x62.12` | `00` | RO | Status (4.3) | MEASURED |
| `0x62.13` | `00` | RO | Read `00` in every run | MEASURED |
| `0x62.14` | `85` | RO | Shows forced code B | MEASURED |
| `0x62.15` | `30` | R/W | Forced code B: [6:5] mode, [4:0] code. [6:5] = 00: no search | MEASURED |
| `0x62.16` | `07` | R/W | [0] cleared: `0x62.17` reads `00` | MEASURED |
| `0x62.17` | `ff` | RO | Shows forced code C; `20` when disabled | MEASURED |
| `0x62.18` | `60` | R/W | Forced code C: [6] cleared, [5:0] code | MEASURED |
| `0x62.19` to `0x62.31` | `00` | none | Hold nothing | MEASURED |

**Table 4-2: Block 0x63**

| Register | Reset | Access | Role | Confidence |
|---|---|---|---|---|
| `0x63.0` | `5b` | R/W | [1] must be 1 for a code; [3:2] other than `10`: some searches end on `be` | MEASURED |
| `0x63.1` | `ab` | R/W | [0] cleared: the search gives `5f`. [1:0] = `01`: code `00` | MEASURED |
| `0x63.2` | `00` | R/W | [0] set: code `00` | MEASURED |
| `0x63.3` | `08` | R/W | [7:4] must be 0 for a code; [3:0] sets the search result (4.5) | MEASURED |
| `0x63.4` | `dd` | R/W | Moves `0x62.12` at rest. Search: `be` or `b8` once each in 32 runs. High byte of the frequency word, 234.375 kHz a step (4.8) | MEASURED |
| `0x63.5` | `dd` | R/W | Low byte of the frequency word, 915.5 Hz a step (4.8) | MEASURED |
| `0x63.6` | `07` | R/W | No effect seen, at rest, on the search or on a running carrier | MEASURED |
| `0x63.7` | `00` | none | Holds nothing | MEASURED |

### 4.2 Enable

`0x62.0` [5] is the enable. When it is clear the synthesiser is off, whatever the other bits are.

**Table 4-3: Disabled and enabled readings**

| Register | Disabled | Enabled, at rest |
|---|---|---|
| `0x62.5` | `00` | `a4` (now and then `a3`) |
| `0x62.6` | `08` | `0c` |
| `0x62.7` | `04` | `03` |
| `0x62.12` | `09` | `00` |
| `0x62.17` | `20` | `ff` |
| `I2C_ANA_MST_ANA_CONF0` [27] | 0 | 1 |

**Table 4-4: `0x62.0` bits [7:5], from three starting states** (3 runs each after a cold start, 72 runs, MEASURED)

| [7:5] written | From disabled (`10`) | From the reset value (`70`) | From `b0` |
|---|---|---|---|
| `000`, `010`, `100`, `110` | disabled | disabled | disabled |
| `001` | stays disabled | stays enabled | enabled |
| `011` | enabled | enabled | enabled |
| `101` | half enabled | half enabled | half enabled |
| `111` | enabled | enabled | enabled |

"Half enabled" (`b0`): `0x62.5` reads `a4`, but `0x62.17` reads `20`, `0x62.7` reads `00`, `01` or `03`, and
`I2C_ANA_MST_ANA_CONF0` [27] reads 0 in 6 of 9 runs.

> [!NOTE]
> **HW QUIRK.** Bit [5] alone does not start a disabled synthesiser: it needs bit [6] or bit [7] with it. Once
> enabled, it stays enabled with bit [5] alone.

`a4` at rest is a preset, not a result: it is the same after every cold start (8 of 8, E243) and with a pause of up to
3 s after one.

### 4.3 Status registers

**Table 4-5: `0x62.12`** (MEASURED)

| Reads | When |
|---|---|
| `00` | Enabled, at rest |
| `04` | After a search (200 of 200). At rest with one of `0x63.0` [1], [2], [3], `0x63.1` [0], `0x63.4` [4], [6], [7], `0x61.8` [5], `0x6A.0` [7] changed |
| `08` | At rest with `0x63.1` [1], `0x63.2` [0], any bit of `0x63.3`, `0x63.4` [5], `0x62.11` [6] or `0x6A.2` [3] changed, or `0x61.0` [0] clear |
| `09` | Disabled |
| `05` | While forced code A is on (`0x62.2` [7]); with `0x6A.2` [4] clear |
| `02` | `0x62.4` [5] clear |
| `01` | `0x62.8` = `ff` (E243) |

E243 also read `04` with `0x63.1` [5] or `0x63.4` [2], [3] inverted. E245 did not.

INFERRED: bits [3] and [2] are two comparator outputs, high and low, and bit [0] says a code is forced or absent.

**Table 4-6: `0x62.7`** (MEASURED)

| Reads | When |
|---|---|
| `03` | Enabled, at rest and after a search (200 of 200) |
| `04` | Disabled |
| `07` | `0x62.11` [6] set |
| `00`, `01` | Half enabled (`0x62.0` = `b0`) |

### 4.4 The search

Writing `0x62.0` from a value with bit [5] clear to `e0` starts a search. The result is in `0x62.5` at the first read
afterwards and stays there.

**Table 4-7: Conditions for a search** (MEASURED)

| Condition | Evidence |
|---|---|
| The value before has bit [5] clear | 16 of 16 such values searched, 3 runs each; 16 of 16 values with bit [5] set did not (`a4`) |
| The value written is `e0`: bits [7:5] = `111`, bits [4:0] = 0 | `e1` to `e7`: `a4`, 6 of 6 each. `e8`, `f0`, `f8`: `a4` (E243) |
| `0x62.15` [6:5] is not `00` | 64 values with `00`: `a4` or `a5`. 192 others: a search |
| `0x62.3` [6], `0x63.0` [1] set; `0x63.1` [1:0] = `11`; `0x63.2` [0], `0x62.11` [6], `0x63.3` [7:4] clear | Otherwise the code reads `00` or `5f` (4.5) |

**Table 4-8: The search with reset values**

| Measurement | Result | Runs | Confidence |
|---|---|---|---|
| Result after a cold start | `84` 93 times, `82` 65, `88` 42 | 200 | MEASURED |
| Status after it | `0x62.6` = `0c`, `0x62.7` = `03`, `0x62.12` = `04`, `0x62.13` = `00`, `0x62.14` = `85`, `0x62.17` = `ff` | 200 of 200 | MEASURED |
| Time | Finished at the first read, 14 ms after the trigger write | 6 | MEASURED |
| The result afterwards | The same in 200 reads; kept when `0x62.0` is written back to `70` | 1; 3 | MEASURED |
| Again without a cold start | `84` 27 times, `82` 25, `88` 8 | 60 | MEASURED |
| A pause of 0, 0.01, 0.1, 1 or 3 s before the trigger | The same three codes | 10 each | MEASURED |
| Modem clock words forced on (`0x600A9814`, `0x600A9818` = `0x00FFFFFF`) | `84` 16 times, `82` 10, `88` 4 | 30 | MEASURED |

The three results are `1000 0010`, `1000 0100` and `1000 1000`: one bit of the low four set, never two, never none.
INFERRED: the search ends on a last step that noise decides, and does not track afterwards. Why the low bits come
out one-hot is not known.

### 4.5 What sets the result

Each row is a search after a cold start with one register changed. Registers not listed did not move the result: 16
values of each, two searches per value (`0x62.1`, `0x62.2`, `0x62.4`, `0x62.8`, `0x62.9`, `0x62.10`, `0x62.16`,
`0x62.18`, `0x63.5`, `0x63.6`).

**Table 4-9: `0x63.3` [3:0], with [7:4] = 0** (2 searches per value, MEASURED)

| [3:0] | Result | [3:0] | Result |
|---|---|---|---|
| `0` | `00` | `8` (reset) | `82`, `84` or `88` |
| `1` | `a0`, `88` | `9` | `81` |
| `2` | `5f` | `a` | `6f` |
| `3` | `55` | `b` | `56` |
| `4` | `2b` | `c` | `40` |
| `5` | `06` | `d` | `2b` |
| `6` | `e3` | `e` | `17` |
| `7` | `84`, `c2` | `f` | `04` |

With [3] set, each step of [2:0] lowers the result by 0x12 to 0x19, from `81` down to `04`. Any value with one of
[7:4] set gives `00` (240 values, 2 searches each). INFERRED: the search is a closed loop. It settles where a measured
quantity meets a target, and this field moves the target or the quantity over the whole range of the code.

**Table 4-10: Other bits that move the result** (MEASURED)

| Bit | Change | Result | Runs |
|---|---|---|---|
| `0x63.1` [0] | cleared | `5f`, whatever [7:2] | 128 values, 2 each |
| `0x63.1` [1:0] | `01` | `00` | 64 values, 2 each |
| `0x63.0` [1] | cleared | `00` | 128 values, 2 each |
| `0x63.0` [3:2] | not `10` | `82`, `84` or `88`, and `be` or `bf` in 56 of 192 searches (0 of 64 with `10`) | 96 values, 2 each |
| `0x63.2` [0] | set | `00` | 128 values, 2 each |
| `0x62.3` [6] | cleared | `00`; `0x62.14` reads `00` | 128 values, 2 each |
| `0x62.3` [1] | set | `7a` to `7e` | 64 values, 2 each |
| `0x62.3` [5] with [1] | set | mostly `7a`, `7b`, against `7d`, `7e` with [5] clear | 32 values each, 2 each |
| `0x62.11` [6] | set | `00` | 128 values, 2 each |
| `0x62.15` [6:5] | `00` | no search: `a4`, `a5` | 64 values, 2 each |

**Table 4-11: Two changes together** (4 searches each, MEASURED)

| Change | Alone | With `0x63.3` [1] | With `0x63.3` [2] | With `0x63.1` [0] cleared |
|---|---|---|---|---|
| `0x63.3` [1] set | `6f` | n/a | `17` | `5f` |
| `0x63.3` [2] set | `40` | `17` | n/a | `5f` |
| `0x62.3` [1] set | `7a` to `7d` | `65` to `6a` | `3e` to `42` | `5f` |
| `0x62.15` [5] cleared | `a4`, `a5` | `6f` | `40` | `5f` |

`0x62.3` [1] lowers the result by 5 to 10 wherever the `0x63.3` field puts it. `0x63.1` [0] cleared gives `5f`
against everything: INFERRED, a fixed code and not a search result.

### 4.6 Forced codes

**Table 4-12: Three forced codes** (every value, MEASURED, E243)

| Write | Read back in | Otherwise reads |
|---|---|---|
| `0x62.2` [7] set, code in [3:0] | `0x62.6` [3:0]; `0x62.6` keeps the last one when [7] is cleared. `0x62.12` reads `05` meanwhile | `0c` |
| `0x62.15` [6:5] not `01`, code in [4:0] | `0x62.14` [4:0] | `85` |
| `0x62.18` [6] cleared, code in [5:0] | `0x62.17` [5:0] | `ff` |

`0x62.16` [0] cleared makes `0x62.17` read `00`. What each code tunes is NOT MEASURED. The ESP32-S31 has the same
three and a fourth in `0x62.19` (E188).

### 4.7 Not measured

- A carrier from the search of Section 4.4, so whether its result is right for a channel. With the vendor's bring-up
  the carrier and the frequency word are measured (Section 4.8).
- The search with the vendor's bring-up values in the other registers. Those values are not recorded by this project.
- Why the result is one of three codes, and what the low four bits of the code are.
- `0x63.3` [3:0] at rest, beyond `0x62.12` reading `08`.

### 4.8 Frequency, measured with a second board (E247)

For this section the chip ran firmware (`fw/poke`): the vendor PHY library was started by ESP-IDF's public RF test
call and sent a single tone on a Wi-Fi channel, 20 dB below full power. An ESP32-S3 a hand's width away received it with
its own receive test and its sample capture, which gives the tone's distance from the S3's carrier to a fraction of a
kHz (method and its checks: E247 in the measurement record, `docs/reference/e247-method.txt`). Each register of `0x62`
and `0x63` was then written by us through the bus of Section 2.4, from firmware, with the tone running. A carrier that
left the S3's passband was looked for by moving the S3 through Wi-Fi channels 1 to 14. Every figure is MEASURED unless
marked. What the vendor's call had put in a register is not given: a single-bit result says "inverted", and its shift
is given without sign.

**Table 4-13: The frequency word**

| Register | Bits | Weight | Measured |
|---|---|---|---|
| `0x63.4` | [7:0] | 234.375 kHz for the lowest bit, 30 MHz for the highest | single bits [0] to [6]: 234.3, 468.7, 937.4, 1875.0, 3749.9, 7499.9, 14999.8 kHz. Our codes `28` to `DC`, every fifth: 1171.8 to 1171.9 kHz per five codes |
| `0x63.5` | [7:0] | 915.5 Hz for the lowest bit, 117.2 kHz for the highest | single bits [1] to [7]: 1.9, 3.7, 7.3, 14.7, 29.3, 58.6, 117.2 kHz. Our codes `00` to `FF`, every seventeenth: 15.6 kHz per step, 233.6 kHz over 255 codes |

The two registers are one 16-bit binary fraction, `0x63.4` the high byte; a higher word is a higher frequency:

    carrier = 60 MHz x (N + word / 65536)

- **Checked in absolute terms.** With the word written `8000` by us, the carrier was at 2429.970 MHz after the tone
  call for channels 1, 3 and 6, seen from six to eight S3 channels that agree within 0.4 kHz. That is 60 MHz x 40.5,
  less the 30 kHz by which this board's crystal stood below the S3's that hour. So N = 40 for the lower part of the band.
- **N above 2460 MHz** is NOT MEASURED: after the tone call for channel 9 the carrier with our word was near 2430.2 MHz
  and not locked, and after the calls for channels 11, 13 and 14 no steady carrier was found. Where N is held is NOT MEASURED.
- **60 MHz** is three halves of the 40 MHz crystal. The ESP32-S3 has the same word in the same two registers with a unit
  of 30 MHz (`docs/chips/esp32s3-analog.md`, Section 3.6). INFERRED: a fractional divider locks the oscillator to the crystal.
- **The loop holds.** The first capture after a write, a few milliseconds later, reads the new frequency, and the five
  after it agree within 0.0 to 0.3 kHz.

**Table 4-14: How far the loop follows** (coarse state as the tone call for channel 5, 2432 MHz, left it)

| What was changed | Locked | Outside that |
|---|---|---|
| The word | from `2800` (2409.4 MHz) to `DC00` (2451.6 MHz): 42 MHz without touching anything else | below, the carrier stays between 2409.4 and 2410 MHz and wanders by 17 to 760 kHz between captures; above, it sits 7 to 10 MHz lower than asked and wanders by 0.1 to 9 MHz |
| The coarse code `0x62.1`, our codes, every fourth | `A4` to `B8`: the offset stays within 0.3 kHz | `A0` 8.0 MHz higher and `9C` 14.2 MHz higher, `BC` 9.4 MHz lower, none locked (wander 31 to 80 kHz); no tone in the passband for the other codes |

So `0x62.1` is the oscillator's coarse code: about 1.6 MHz a step, lower for a higher code (INFERRED from the unlocked
carrier). Section 4.1 found no effect of this register at rest or on the search; it acts on a running oscillator. With
the loop locked it changes nothing that can be measured. The codes that lock are a property of this board at this
temperature.

**Table 4-15: Single bits, inverted alone** (152 bits of registers 0 to 4, 8 to 11, 15, 16 and 18 of `0x62` and 0 to 6
of `0x63`; the 114 not listed moved the carrier by less than 1 kHz and its level by less than 2 dB)

| Bit | Carrier |
|---|---|
| `0x63.4` [6:0], `0x63.5` [7:0] | moves by the bit's weight (Table 4-13), locked |
| `0x62.0` [5] | gone: not found between 2400 and 2496 MHz. The enable of Section 4.2 |
| `0x62.1` [7:4] | gone (the coarse code, moved by 16 or more) |
| `0x62.2` [4], `0x62.3` [6], `0x62.16` [0], [1], [3] | gone |
| `0x63.0` [2], [3], `0x63.2` [0], `0x63.3` [6], [7], `0x63.4` [7] | gone |
| `0x63.0` [1] | 24.0 MHz away, seen from three channels that agree within 5 kHz |
| `0x63.1` [1] | 18.6 MHz away, not locked (wanders by 480 kHz), 14 dB lower |
| `0x63.3` [0] to [5] | 14.4 to 19.5 MHz away, not locked (wanders by 450 to 1170 kHz), 9 to 24 dB lower |

Every bit came back within 1 kHz when restored. Several rows match what Section 4.5 found on the search: `0x62.3` [6]
and `0x63.0` [1] "must be 1 for a code", `0x63.2` [0] set gives code `00`.

- **`0x63.3` [3:0], our values.** Of the sixteen, only `8`, the reset value, keeps the carrier where it was. The
  others put it 9 to 14 MHz away, wandering by 84 to 1730 kHz. So the field that moves the search result over the whole
  code range (Table 4-9) is not a tuning input: any other value takes a running loop out of lock.
- **The three forced codes** (Section 4.6) do not move a locked carrier: `0x62.2` with [7] set and every code in
  [3:0], and every single bit of `0x62.15` and `0x62.18`, changed it by less than 0.2 kHz and 0.2 dB.
- **`0x63.0` [3]**, which on the ESP32-S3 switches the fraction off, takes the carrier away on this chip.

NOT MEASURED: where N is held and its value above 2460 MHz; the oscillator's own frequency; a carrier from our own
search of Section 4.4, with no vendor call; the word during receive; another temperature or a second board.

## 5. Block 0x6B

Powered by `PMU_RF_PWC` [28], published as `XPD_TXRF_I2C`, so INFERRED to belong to the transmitter. Reset values
`00 02 36 ab 0c 07 98 48 80 00 a8 29 80 06 3f 82`.

- Registers 1 to 8, 10 to 13 and 15 hold all eight bits. Registers 0 and 9 read `00` and hold nothing. Register 14
  is status.
- `0x6B.12` [0] set makes `0x6B.14` read `60` in place of `3f`. No other bit of the block moves anything at rest
  (104 bits, 153 observers, MEASURED).
- `0x6B.14` reads `00` after `0x61.8` [5] was cleared once, until the next cold start.
- On the ESP32-S3, registers 1, 2 and 9 of the same block take the results of the bring-up's second calibration, and
  changing them does nothing to received samples (E244). On this chip register 9 holds nothing.

**Against a transmitted tone (E247, MEASURED).** With the tone of Section 4.8 running, each bit of registers 0 to 15
of this block and of the 32 registers of block 0x67 was inverted alone and restored (360 bits listed). The measure is
the gain index the S3's receiver settles at: it rises when the tone gets weaker. One step of that index is worth
about 1.2 dB here (the tone call's own backoff, published as 0.25 dB a unit, stepped from 14 to 28 dB moved the index
from 40.0 to 51.4). No bit of either block moved the tone's frequency (all under 0.2 kHz).

**Table 5-1: Bits that change the level of a transmitted tone** (index steps of the receiver; positive is a weaker tone)

| Bit inverted | Index | About | Bit inverted | Index | About |
|---|---|---|---|---|---|
| `0x67.0` [6] | +8.6 | 10 dB weaker | `0x6B.3` [7] | +2.0 | 2.4 dB weaker |
| `0x6B.3` [3] | +3.4 | 4 dB weaker | `0x6B.7` [7] | +1.7 | 2 dB weaker |
| `0x6B.4` [2] | +3.3 | 4 dB weaker | `0x6B.2` [7] | +1.6 | 2 dB weaker |
| `0x6B.11` [0] | -2.7 | 3 dB stronger | `0x6B.4` [3] | -1.5 | 2 dB stronger |
| `0x6B.6` [1] | -2.4 | 3 dB stronger | `0x6B.7` [2], `0x6B.6` [4], `0x67.2` [5] | +1.1 to +1.2 | 1.4 dB weaker |
| `0x6B.6` [5] | +2.2 | 2.6 dB weaker | `0x6B.6` [6] | -1.0 | 1.2 dB stronger |

The other 92 holding bits of 0x6B and 254 of 0x67 moved the index by less than one step. So block 0x6B is on the
transmit path, as its power bit says, and its bits are gain or bias, not tuning. `0x67.0` [6] is the bit the ESP32-S3's
bring-up uses as a mode switch of its third calibration (E209); here it takes 10 dB off the tone. Whether an effect
belongs to setting or to clearing a bit is not recorded, and one pass was made. NOT MEASURED: spectrum, harmonics or
modulation quality; anything with a packet in place of a tone.

## 6. Programming sequences

All of these were run from the host, through the serial loader's read and write commands.

### 6.1 Bus bring-up

1. `MODEM_LPCON_CLK_CONF` (`0x600AF018`) |= 1 << 2.
2. `MODEM_LPCON_CLK_CONF_FORCE_ON` (`0x600AF01C`) |= 1 << 2.
3. `MODEM_LPCON_I2C_MST_CLK_CONF` (`0x600AF010`) |= 1.

If a transaction does not end: step 3, then `MODEM_LPCON_RST_CONF` (`0x600AF024`) [2] set and cleared.

### 6.2 Read or write one register

Section 2.4. Always on `I2C_ANA_MST_I2C1_CTRL`.

### 6.3 Power the radio's analog blocks (a cold start)

1. `PMU_RF_PWC` [31:26] = 0.
2. `PMU_RF_PWC` [31:27] = `11111`.
3. `PMU_RF_PWC` [26] = 1.

All nine blocks answer after it with their reset values. Step 3 must come after step 2 (Section 2.5).

### 6.4 Run one synthesiser search

1. A cold start, or any state with the reset values in 0x62 and 0x63.
2. `0x62.0` = `10` (disabled).
3. `0x62.0` = `e0`.
4. Read `0x62.5`: `82`, `84` or `88`. `0x62.12` reads `04`.
5. Optional: `0x62.0` = `70`. The code stays.

To place the result elsewhere, write `0x63.3` [3:0] before step 2 (Table 4-9).

### 6.5 Force a code

`0x62.2` = `80` | code: `0x62.6` reads the code. Write `0x62.2` = `18` to end it; `0x62.6` keeps the code until the
next cold start.

### 6.6 Complete example

`tools/trace/e245_example.py`, esptool only. It ran three times on three connections (Section 7.2).

```python
import sys, esptool

LPCON, MST, PMU_RF_PWC = 0x600AF000, 0x600AF800, 0x600B0154
SELECT = {0x61: 8, 0x62: 5, 0x63: 4, 0x66: 7, 0x67: 2, 0x69: 9, 0x6A: 6, 0x6B: 3, 0x6D: 10}   # bit of ANA_CONF1 to clear

esp = esptool.get_default_connected_device([sys.argv[1]], port=sys.argv[1], connect_attempts=3, initial_baud=115200, chip="esp32c6")
r, w = esp.read_reg, esp.write_reg

# 6.1 Bus bring-up: clock enable, clock force-on, 160 MHz clock select
w(LPCON + 0x18, r(LPCON + 0x18) | 1 << 2)
w(LPCON + 0x1C, r(LPCON + 0x1C) | 1 << 2)
w(LPCON + 0x10, r(LPCON + 0x10) | 1)

def ana(block, reg, data=None):
    """6.2 One transaction on the second master (I2C1_CTRL). Returns the byte read."""
    w(MST + 0x1C, 0x00FFFFFF & ~(1 << SELECT[block]))
    w(MST + 0x04, block | reg << 8 | (0 if data is None else data << 16 | 1 << 24))
    for _ in range(20):
        v = r(MST + 0x04)
        if not v & 1 << 25: return v >> 16 & 0xFF
    raise TimeoutError("the transaction did not end: reset the master (MODEM_LPCON_RST_CONF bit 2) and try again")

# 6.3 Power: off, then bits 31:27, then bit 26 (the reset of block 0x69, released after its power)
keep = r(PMU_RF_PWC) & 0x03FFFFFF
for v in (0, 0xF8000000, 0xFC000000): w(PMU_RF_PWC, keep | v)

print("0x62:", " ".join(f"{ana(0x62, i):02x}" for i in range(19)))
print("0x63:", " ".join(f"{ana(0x63, i):02x}" for i in range(7)))
print("code in use at rest, 0x62.5:", f"{ana(0x62, 5):02x}")

# 6.4 One search: disable (bit 5 clear), then enable with bits 7:5 = 111 and bits 4:0 = 0
ana(0x62, 0, 0x10); ana(0x62, 0, 0xE0)
print("code after the search:", f"{ana(0x62, 5):02x}", " status 0x62.12:", f"{ana(0x62, 12):02x}")
ana(0x62, 0, 0x70)
print("0x62.0 back at its reset value, code:", f"{ana(0x62, 5):02x}")

# 6.5 A forced code: bit 7 of 0x62.2 with the code in bits 3:0; 0x62.6 shows it
ana(0x62, 2, 0x80 | 0x5)
print("forced 5, 0x62.6:", f"{ana(0x62, 6):02x}")
ana(0x62, 2, 0x18)

w(PMU_RF_PWC, keep | 0x08000000)   # as the reset leaves it
```

Output of one run:

```
0x62: 70 00 18 61 2c a4 0c 03 80 f0 a0 24 00 00 85 30 07 ff 60
0x63: 5b ab 00 08 dd dd 07
code in use at rest, 0x62.5: a4
code after the search: 84  status 0x62.12: 04
0x62.0 back at its reset value, code: 84
forced 5, 0x62.6: 05
```

## 7. Bench verification

### 7.1 Test setup

**Table 7-1: Device under test**

| Item | Value |
|---|---|
| Device | ESP32-C6 devkit, silicon revision v0.2, 40 MHz crystal, one board |
| State | Download mode, entered by a reset through the board's UART bridge. No firmware ran. Flash not written |
| Host | esptool's `read_reg` and `write_reg` at 115200 baud, through `tools/phy_poke.py` and `tools/trace/e245_*.py` |
| Antenna, receiver | None used. Nothing was measured on air |
| Dates | 2026-12-28 and 2026-12-29 |
| On air (Sections 4.8 and 5 only, E247) | The same board running `fw/poke` (ESP-IDF v5.4.4): `m`, `x i`, `x o 5 50`, a tone on Wi-Fi channel 5 at 20 dB backoff. Receiver: an ESP32-S3 rev v0.2 a hand's width away, vendor receive test on channel 6, 16380 samples at 80 MS/s per capture. `tools/trace/e247_freq.py` |

### 7.2 Results

**Table 7-2: Results**

| Test | Result | Evidence |
|---|---|---|
| Bus answers on a fresh connection with the three clock writes | 12 of 12; 6 of 6 again; every connection of E245 | E243, E245 |
| Power bits against blocks | Table 2-5, one pass of 13 power settings | E245 |
| Block 0x69 against the order of its two bits | Reset values 20 of 20 in the right order, 0 of 12 otherwise | E245 |
| Blocks 0x64, 0x65 | 0 of 3072 transactions each | E245 |
| Each bit inverted alone and read back | 807 bits hold; 30 not written; 3 ended the connection | E245 |
| Reset restores the writable registers | 105 of 105 | E245 |
| Couplings at rest | 807 bits, each against 153 observers; a candidate confirmed 3 of 3 on and off | E245 |
| Enable decode of `0x62.0` | 72 runs, the three runs of each case alike except the half-enabled one | E245 |
| Search with reset values | 200 of 200 end on `82`, `84` or `88` | E245 |
| Search against register values | 7 registers at all 256 values, 10 at 16 values, 2 searches each | E245 |
| The example of Section 6.6 | 3 of 3 runs; search results `84`, `84`, `82` | E245 |
| Frequency word against a second board | Single bits within 0.2 kHz of binary weights; two code sweeps; absolute check on three channels | E247 |
| Synthesiser bits against a running carrier | 152 bits, one pass; 38 move or remove the carrier | E247 |
| Blocks 0x6B and 0x67 against a transmitted tone | 360 bits, one pass; 14 change the level by one index step or more | E247 |

### 7.3 Not measured

- On air, beyond Sections 4.8 and 5: a received sample, a packet, the spectrum of what is sent, and any carrier that
  does not come from the vendor's bring-up.
- The memory-mapped side of the radio's analog part on this chip (the front end that the ESP32-S3 has at
  `0x60006000`). Its registers read zero from the host.
- The 30 bits published as regulator voltage codes and power switches. They were left alone on purpose.
- Whether the mask ROM writes any analog register before download mode.
- Which of reset, brown-out or clock loss ends the connection in Table 2-10.
- A new calibration of the system PLL, and what the forced code of block 0x61 does.
- Blocks 0x64 and 0x65 in a state that makes them answer, if there is one.
- A second board, another silicon revision, temperature.
- Two bits changed together, apart from Table 4-11.

## Appendix A: Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did
not measure.

| Entry | Subject | Sections |
|---|---|---|
| E180 | The bus from the host; select bits of the four unpublished blocks | 2.1, 2.3 |
| E243 | Clock select of the master; power bits [31] and [28]; first synthesiser search; forced codes | 2.3, 4.4, 4.6 |
| E245 | Everything else in this document | all |
| E178, E208, E209 | The same blocks on the ESP32-S3, for comparison | 3.2, 3.4, 3.6 |
| E188 | The same synthesiser decode on the ESP32-S31 | 4.6 |
| E244 | Block 0x6B on the ESP32-S3 with the receiver running | 5 |
| E247 | Carrier frequency against the synthesiser registers, and blocks 0x6B and 0x67 against a transmitted tone, with an ESP32-S3 as receiver | 4.8, 5 |

## Appendix B: Files

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| `tools/trace/e245_survey.py` | Power bits, register map, couplings, reset test, blocks 0x61 and 0x66 |
| `tools/trace/e245_synth.py` | The synthesiser: enable, search, sweeps |
| `tools/trace/e245_example.py` | The example of Section 6.6 |
| `tools/trace/e245_tables.py` | Writes Appendix D from the raw files |
| `docs/reference/e245-c6-power.txt` | Power bits, the order test of block 0x69, blocks 0x64 and 0x65 |
| `docs/reference/e245-c6-map.txt` | Every bit of every register inverted alone |
| `docs/reference/e245-c6-fresh-restore.txt` | Every register after three resets; the reset test |
| `docs/reference/e245-c6-couple.txt` | What follows each writable bit |
| `docs/reference/e245-c6-ulp-pll.txt` | Blocks 0x61 and 0x66 with their published bits; the master's words |
| `docs/reference/e245-c6-synth.txt` | Enable decode, 200 searches, sweeps, pairs, timing |
| `docs/reference/e245-c6-example.txt` | Three runs of the example |
| `docs/reference/e243-c6-*.txt` | E243 |
| `tools/trace/e247_freq.py` | The two-board measurement: method check, single bits, code sweeps, absolute check, level |
| `docs/reference/e247-method.txt`, `e247-level.txt` | The method's checks; what one step of the S3's gain index is worth |
| `docs/reference/e247-c6-bits.txt`, `e247-c6-word.txt`, `e247-c6-abs.txt`, `e247-c6-coarse.txt` | Synthesiser registers against the carrier |
| `docs/reference/e247-c6-tx.txt` | Blocks 0x6B and 0x67 against the tone's level |
| `fw/poke` | The firmware of Sections 4.8 and 5; command `i` is the bus transaction of Section 2.4 |

Published sources used for names, all in ESP-IDF v5.4.4: `components/soc/esp32c6/include/soc/regi2c_bbpll.h`,
`regi2c_bias.h`, `regi2c_brownout.h`, `regi2c_defs.h`, `regi2c_dig_reg.h`, `regi2c_lp_bias.h`, `regi2c_saradc.h`;
`components/soc/esp32c6/register/soc/pmu_reg.h`, `i2c_ana_mst_reg.h`; `components/soc/esp32c6/include/modem/modem_lpcon_reg.h`;
`components/hal/esp32c6/include/hal/regi2c_ctrl_ll.h`; `components/esp_rom/patches/esp_rom_hp_regi2c_esp32c6.c`.

## Appendix C: Glossary

| Term | Meaning |
|---|---|
| Analog bus | The internal bus between the master at `0x600AF800` and the analog blocks |
| Block | One device on that bus, with an 8-bit id |
| Code | A digital setting of an analog quantity, here mostly the synthesiser's tuning setting in `0x62.5` |
| Cold start | The power sequence of Section 6.3 |
| Forced code | A code written by hand in place of one the chip found |
| Holds | A bit that reads back what was written, both ways |
| Observer | A register or word read to see whether a change elsewhere moved it |
| Search | The synthesiser's own procedure that ends with a code in `0x62.5` |
| Select bit | The bit of `I2C_ANA_MST_ANA_CONF1` that is cleared to address a block |
| Status | A read-only register whose value the chip produces |

## Appendix D: Every register

Written by `tools/trace/e245_tables.py` from the raw files. One line per register; registers in a row that are alike
share a line.

- **Reset**: the value after a reset and a cold start, on three connections. Two values: it differed between them.
  "(status)": read only, produced by the chip.
- **Holds a write**: the bits that read back inverted when inverted alone, and were then restored.
- **Other bits**: read only; not written because published as a supply's voltage code or switch; or ended the
  connection when inverted (Section 2.8).
- **What follows it at rest**: every other register of the nine blocks and nine memory-mapped words were read with
  each bit inverted. "[5] = 0: ..." is what read differently with bit 5 at 0, three times of three. "Nothing" is not
  proof that a bit does nothing: the radio was not running.

### D.1 Block 0x61, low-power bias and brown-out detector (`I2C_ULP`, `I2C_BOD`)

Registers 0 to 10; the others up to 15 read `00` and hold nothing. Field names: `regi2c_lp_bias.h, regi2c_brownout.h`.

**Table D-1: Block 0x61**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x61.0` | `1f` | `0xFF` | none | `IR_RESETB` [0], `IR_FORCE_XPD_CK` [2], `IR_FORCE_XPD_IPH` [4], `IR_DISABLE_WATCHDOG_CK` [6] | [0] = 0: `0x61.3` `49` to `40`, `0x61.4` `54` to `80`, `0x62.12` `00` to `08`, `0x66.8` `c2` to `50`, block `0x63` reads `ff`, block `0x6A` reads `ff`; stays after the register is restored: `0x61.4` `54` to `4d`, `0x66.8` `c2` to `c1` |
| `0x61.1` | `02` | `0xFF` | none | none | nothing |
| `0x61.2` | `08` | `0xFF` | none | none | nothing |
| `0x61.3` | `49` (status) | `0x00` | read only `0xFF` | `O_DONE_FLAG` [0], `BG_O_DONE_FLAG` [3] | n/a |
| `0x61.4` | `52`, `53` (status) | `0x00` | read only `0xFF` | `OCODE` [7:0] | n/a |
| `0x61.5` | `00` | `0xEE` | ends the connection `0x11` | `BOD_THRESHOLD` [2:0], `IR_FORCE_CODE` [6] | nothing |
| `0x61.6` | `80` | `0xFF` | none | `EXT_CODE` [7:0] | nothing |
| `0x61.7` | `2f` | `0xFF` | none | none | [5] = 0: `0x61.9` `54` to `20`; stays after the register is restored: `0x61.9` `54` to `55` |
| `0x61.8` | `33` | `0xFD` | ends the connection `0x02` | none | [5] = 0: `0x62.12` `00` to `04`; stays after the register is restored: `0x61.9` `55` to `56`, `0x6B.14` `3f` to `00` |
| `0x61.9` | `54`, `55` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x61.10` | `20` | `0xFF` | none | none | nothing |

### D.2 Block 0x62, synthesiser, first block

Registers 0 to 18; the others up to 23 read `00` and hold nothing. No published names.

**Table D-2: Block 0x62**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x62.0` | `70` | `0xFF` | none | none | [5] = 0: `0x62.5` `a4` to `00`, `0x62.6` `0c` to `08`, `0x62.7` `03` to `04`, `0x62.12` `00` to `09`, `0x62.17` `ff` to `20`, `0x600AF818` `2900e408` to `2100e408`; stays after the register is restored: `0x62.5` `a4` to `a3` |
| `0x62.1` | `00` | `0xFF` | none | none | nothing |
| `0x62.2` | `18` | `0xFF` | none | none | stays after the register is restored: `0x62.6` `0c` to `08`, `0x62.12` `00` to `05` |
| `0x62.3` | `61` | `0xFF` | none | none | [6] = 0: `0x62.14` `85` to `00`; stays after the register is restored: `0x62.5` `a4` to `a3` |
| `0x62.4` | `2c` | `0xFF` | none | none | [5] = 0: `0x62.12` `00` to `02` |
| `0x62.5` | `a4` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x62.6` | `0c` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x62.7` | `03` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x62.8` | `80` | `0xFF` | none | none | nothing |
| `0x62.9` | `f0` | `0xFF` | none | none | nothing |
| `0x62.10` | `a0` | `0xFF` | none | none | nothing |
| `0x62.11` | `24` | `0xFF` | none | none | [6] = 1: `0x62.5` `a4` to `00`, `0x62.7` `03` to `07`, `0x62.12` `00` to `08`; stays after the register is restored: `0x62.5` `a4` to `a3` |
| `0x62.12` to `0x62.13` | `00` | `0x00` | read only `0xFF` | none | n/a |
| `0x62.14` | `85` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x62.15` | `30` | `0xFF` | none | none | [5] = 0: `0x62.14` `85` to `10`; [6] = 1: `0x62.14` `85` to `10`; stays after the register is restored: `0x62.5` `a4` to `a3` |
| `0x62.16` | `07` | `0xFF` | none | none | [0] = 0: `0x62.17` `ff` to `00` |
| `0x62.17` | `ff` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x62.18` | `60` | `0xFF` | none | none | [6] = 0: `0x62.17` `ff` to `20` |

### D.3 Block 0x63, synthesiser, second block

Registers 0 to 6; the others up to 7 read `00` and hold nothing. No published names.

**Table D-3: Block 0x63**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x63.0` | `5b` | `0xFF` | none | none | [1] = 0: `0x62.12` `00` to `04`; [2] = 1: `0x62.12` `00` to `04`; [3] = 0: `0x62.12` `00` to `04` |
| `0x63.1` | `ab` | `0xFF` | none | none | [0] = 0: `0x62.12` `00` to `04`; [1] = 0: `0x62.12` `00` to `08` |
| `0x63.2` | `00` | `0xFF` | none | none | [0] = 1: `0x62.12` `00` to `08` |
| `0x63.3` | `08` | `0xFF` | none | none | [0] = 1: `0x62.12` `00` to `08`; [1] = 1: `0x62.12` `00` to `08`; [2] = 1: `0x62.12` `00` to `08`; [3] = 0: `0x62.12` `00` to `08`; [4] = 1: `0x62.12` `00` to `08`; [5] = 1: `0x62.12` `00` to `08`; [6] = 1: `0x62.12` `00` to `08`; [7] = 1: `0x62.12` `00` to `08` |
| `0x63.4` | `dd` | `0xFF` | none | none | [4] = 0: `0x62.12` `00` to `04`; [5] = 1: `0x62.12` `00` to `08`; [6] = 0: `0x62.12` `00` to `04`; [7] = 0: `0x62.12` `00` to `04` |
| `0x63.5` | `dd` | `0xFF` | none | none | nothing |
| `0x63.6` | `07` | `0xFF` | none | none | nothing |

### D.4 Block 0x66, system PLL (`I2C_BBPLL`)

Registers 0 to 10; the others up to 15 read `00` and hold nothing. Field names: `regi2c_bbpll.h`.

**Table D-4: Block 0x66**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x66.0` | `18` | `0xFF` | none | `IR_CAL_DELAY` [3:0], `IR_CAL_CK_DIV` [7:4] | nothing |
| `0x66.1` | `25` | `0xFF` | none | `IR_CAL_EXT_CAP` [3:0], `IR_CAL_ENX_CAP` [4], `IR_CAL_RSTB` [5], `IR_CAL_START` [6], `IR_CAL_UNSTOP` [7] | [4] = 1: `0x66.8` `c1` to `42`; stays after the register is restored: `0x66.8` `c1` to `c2` |
| `0x66.2` | `50` | `0xFF` | none | `OC_REF_DIV` [3:0], `OC_DCHGP` [6:4], `OC_ENB_FCAL` [7] | [0] = 1: `0x66.8` `c2` to `cc`; [1] = 1: `0x66.8` `c2` to `6f`; [2] = 1: `0x66.8` `c2` to `6f`; [3] = 1: `0x66.8` `c2` to `6f`; stays after the register is restored: `0x66.8` `c2` to `4e` |
| `0x66.3` | `08` | `0xFF` | none | `OC_DIV_7_0` [7:0] | nothing |
| `0x66.4` | `63` | `0xFF` | none | `RSTB_DIV_ADC` [0], `MODE_HF` [1], `DIV_ADC` [3:2], `DIV_DAC` [4], `DIV_CPU` [5], `OC_ENB_VCON` [6], `OC_TSCHGP` [7] | nothing |
| `0x66.5` | `80` | `0xFF` | none | `OC_DR1` [2:0], `OC_DR3` [6:4], `EN_USB` [7] | nothing |
| `0x66.6` | `63` | `0xFF` | none | `OC_DCUR` [2:0], `INC_CUR` [3], `OC_DHREF_SEL` [5:4], `OC_DLREF_SEL` [7:6] | nothing |
| `0x66.7` | `00` | `0x00` | read only `0xFF` | none | n/a |
| `0x66.8` | `c2` (status) | `0x00` | read only `0xFF` | `OR_CAL_CAP` [3:0], `OR_CAL_UDF` [4], `OR_CAL_OVF` [5], `OR_CAL_END` [6], `OR_LOCK` [7] | n/a |
| `0x66.9` | `96` | `0xFF` | none | `OC_VCO_DBIAS` [1:0], `BBADC_DELAY2` [3:2], `BBADC_DVDD` [5:4], `BBADC_DREF` [7:6] | nothing |
| `0x66.10` | `03` | `0xFF` | none | `BBADC_DCUR` [1:0], `BBADC_INPUT_SHORT` [2], `ENT_PLL` [3], `DTEST` [5:4], `ENT_ADC` [7:6] | nothing |

### D.5 Block 0x67, table of 32 bytes

Registers 0 to 31; the others up to 31 read `00` and hold nothing. No published names.

**Table D-5: Block 0x67**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x67.0` to `0x67.1` | `00` | `0xFF` | none | none | nothing |
| `0x67.2` | `2a` | `0xFF` | none | none | nothing |
| `0x67.3` | `f4` | `0xFF` | none | none | nothing |
| `0x67.4` to `0x67.19` | `10` | `0xFF` | none | none | nothing |
| `0x67.20` to `0x67.31` | `1e` | `0xFF` | none | none | nothing |

### D.6 Block 0x69, SAR ADC (`I2C_SAR_ADC`)

Registers 0 to 7; the others up to 7 read `00` and hold nothing. Field names: `regi2c_saradc.h`.

**Table D-6: Block 0x69**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x69.0` | `00` | `0xFF` | none | `SAR1_INITIAL_CODE_LOW` [7:0] | nothing |
| `0x69.1` | `60` | `0xFF` | none | `SAR1_INITIAL_CODE_HIGH` [3:0] | nothing |
| `0x69.2` | `11` | `0xFF` | none | `SAR1_SAMPLE_CYCLE` [2:0], `SAR1_DREF` [6:4] | nothing |
| `0x69.3` | `00` | `0xFF` | none | `SAR2_INITIAL_CODE_LOW` [7:0] | nothing |
| `0x69.4` | `60` | `0xFF` | none | `SAR2_INITIAL_CODE_HIGH` [3:0] | nothing |
| `0x69.5` | `11` | `0xFF` | none | `SAR2_DREF` [6:4] | nothing |
| `0x69.6` | `2f` | `0xFF` | none | `TSENS_DAC` [3:0] | nothing |
| `0x69.7` | `00` | `0xFF` | none | `DTEST_RTC` [1:0], `ENT_TSENS` [2], `ENT_RTC` [3], `SAR1_ENCAL_REF` [4], `SAR1_ENCAL_GND` [5], `SAR2_ENCAL_REF` [6], `SAR2_ENCAL_GND` [7] | nothing |

### D.7 Block 0x6A, bias (`I2C_BIAS`)

Registers 0 to 3; the others up to 7 read `00` and hold nothing. Field names: `regi2c_bias.h`.

**Table D-7: Block 0x6A**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x6A.0` | `77` | `0xFF` | none | none | [7] = 1: `0x62.12` `00` to `04` |
| `0x6A.1` | `77` | `0xF0` | not written (supply) `0x0F` | `DREG_1P1_PVT` [3:0] | nothing |
| `0x6A.2` | `1a` | `0xFF` | none | none | [3] = 0: `0x62.12` `00` to `08`, block `0x63` reads `ff`; [4] = 0: `0x62.12` `00` to `05` |
| `0x6A.3` | `07` | `0xFF` | none | none | nothing |

### D.8 Block 0x6B, on the transmit power bit

Registers 0 to 15; the others up to 15 read `00` and hold nothing. No published names.

**Table D-8: Block 0x6B**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x6B.0` | `00` | `0x00` | read only `0xFF` | none | n/a |
| `0x6B.1` | `02` | `0xFF` | none | none | nothing |
| `0x6B.2` | `36` | `0xFF` | none | none | nothing |
| `0x6B.3` | `ab` | `0xFF` | none | none | nothing |
| `0x6B.4` | `0c` | `0xFF` | none | none | nothing |
| `0x6B.5` | `07` | `0xFF` | none | none | nothing |
| `0x6B.6` | `98` | `0xFF` | none | none | nothing |
| `0x6B.7` | `48` | `0xFF` | none | none | nothing |
| `0x6B.8` | `80` | `0xFF` | none | none | nothing |
| `0x6B.9` | `00` | `0x00` | read only `0xFF` | none | n/a |
| `0x6B.10` | `a8` | `0xFF` | none | none | nothing |
| `0x6B.11` | `29` | `0xFF` | none | none | nothing |
| `0x6B.12` | `80` | `0xFF` | none | none | [0] = 1: `0x6B.14` `3f` to `60` |
| `0x6B.13` | `06` | `0xFF` | none | none | nothing |
| `0x6B.14` | `3f` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x6B.15` | `82` | `0xFF` | none | none | nothing |

### D.9 Block 0x6D, digital regulators (`I2C_DIG_REG`)

Registers 0 to 14; the others up to 15 read `00` and hold nothing. Field names: `regi2c_dig_reg.h`.

**Table D-9: Block 0x6D**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x6D.0` | `f0` | `0xFF` | none | none | nothing |
| `0x6D.1` | `04` | `0xFF` | none | none | nothing |
| `0x6D.2` | `80` | `0xFF` | none | none | nothing |
| `0x6D.3` | `04` | `0xFF` | none | none | nothing |
| `0x6D.4` | `98` | `0x60` | not written (supply) `0x9F` | `EXT_RTC_DREG` [4:0], `ENX_RTC_DREG` [7] | nothing |
| `0x6D.5` | `18` | `0x60` | not written (supply) `0x9F` | `EXT_RTC_DREG_SLEEP` [4:0], `ENIF_RTC_DREG` [7] | nothing |
| `0x6D.6` | `98` | `0x60` | not written (supply) `0x9F` | `EXT_DIG_DREG` [4:0], `ENX_DIG_DREG` [7] | nothing |
| `0x6D.7` | `18` | `0x60` | not written (supply) `0x9F` | `EXT_DIG_DREG_SLEEP` [4:0], `ENIF_DIG_DREG` [7] | nothing |
| `0x6D.8` | `1f` | `0xFF` | none | none | nothing |
| `0x6D.9` | `0f` | `0xFF` | none | `OR_EN_CONT_CAL` [7] | stays after the register is restored: `0x6D.11` `04` to `05`, `0x6D.12` `16` to `00` |
| `0x6D.10` | `00` | `0x00` | read only `0xFF` | none | n/a |
| `0x6D.11` | `04` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x6D.12` | `16` (status) | `0x00` | read only `0xFF` | none | n/a |
| `0x6D.13` | `4e` | `0xF3` | not written (supply) `0x0C` | `XPD_RTC_REG` [2], `XPD_DIG_REG` [3] | nothing |
| `0x6D.14` | `80` | `0xFF` | none | `SCK_DCAP` [7:0] | nothing |
