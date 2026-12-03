# ESP32 Series Radio Register Reference

**Analog and RF register map for ESP32-C3, ESP32-S3, ESP32-C6, ESP32-C5 and ESP32-S31**

An esp-open-radio document, by Simantic. Preliminary. Not an Espressif publication.

## Contents

1. [About this document](#1-about-this-document)
2. [Introduction](#2-introduction)
3. [Conventions](#3-conventions)
4. [ESP32-C3](#4-esp32-c3): access conditions, analog registers, memory-mapped blocks, Bluetooth LE baseband core, open items
5. [ESP32-S3](#5-esp32-s3): analog and RF blocks, Bluetooth LE baseband core, Wi-Fi MAC block
6. [ESP32-C6](#6-esp32-c6): analog bus, Bluetooth register block, Wi-Fi MAC block
7. [ESP32-C5](#7-esp32-c5): analog bus, Bluetooth register block, Wi-Fi MAC block
8. [ESP32-S31](#8-esp32-s31): analog bus, modem window, Wi-Fi MAC block, open items
9. [Reproducing the measurements](#9-reproducing-the-measurements): the tools and their commands
10. [Sources and revision history](#10-sources-and-revision-history)

## 1. About this document

This reference describes the radio registers of five Espressif chips, the analog and RF blocks on all five and the
Bluetooth LE baseband core on the ESP32-C3: how each block is reached,
which control powers it, what it holds at reset and which bits can be written. These registers are not covered by the
vendor's datasheets or technical reference manuals; the radio is normally driven by a closed library.

It is written for people who want to work on the radio directly: firmware engineers building an open Bluetooth LE
controller, people modelling these chips in a simulator, and anyone who needs to know what the hardware does rather than
what a library does with it.

| Chip | Board measured | Silicon revision | Coverage in this revision |
|---|---|---|---|
| ESP32-C3 | QFN32 devkit | v0.4 | analog bus, power controls, defaults, writable bits, memory-mapped radio pages, Bluetooth LE baseband core |
| ESP32-S3 | QFN56 devkit | v0.2 | as the C3, including the Bluetooth LE baseband core |
| ESP32-C6 | QFN40 devkit | v0.2 | analog bus (which blocks answer; no values yet), Bluetooth register block, Wi-Fi MAC block |
| ESP32-C5 | devkit | v1.0 | analog bus and power controls; synthesiser blocks not reached |
| ESP32-S31 | Korvo-1 V1.1 | v0.0 | analog bus, power controls, writable bits, modem window layout |

Each chip is described from one board at one silicon revision. Behaviour can differ on other revisions.

## 2. Introduction

### 2.1 The project

esp-open-radio is an open Bluetooth LE controller for ESP chips, ESP32-C3 first. Espressif's controller and its radio
bring-up ("PHY") library are closed binaries. The project replaces them with open code that drives the radio registers
directly, under the stock NimBLE host. This document is the hardware reference that work rests on.

### 2.2 The radio, in brief

On every chip here the radio has the same three parts:

- **Analog blocks**, a few dozen 8-bit registers each, behind an internal I2C-style master. They hold the synthesiser,
  the transmit and receive front ends and their bias settings. A block answers only when its power control is on and its
  select bit is chosen.
- **Memory-mapped radio blocks**: the RF front end and the baseband, ordinary 32-bit registers that need their clocks on.
- **Power and clock controls** in the chip's low-power domain, which gate both of the above.

The five chips fall into two families. The ESP32-C3 and ESP32-S3 share one layout, down to identical reset values in most
blocks. The ESP32-C6, ESP32-C5 and ESP32-S31 share another, with the analog master inside the modem window and the power
controls in the PMU. The analog block numbers are the same in both families.

### 2.3 How it was measured

Everything in this document comes from two sources only:

1. **Published names.** Register and field names in capitals are from ESP-IDF's public headers.
2. **Our own reads and writes on our own boards.** Most of it from a host computer over USB with the chip in download
   mode and no firmware running (`tools/phy_poke.py`); the rest from firmware written for this project. Section 9 shows
   the tools and the exact commands.

No vendor binary was disassembled, and nothing in this document describes what the vendor's library does: not the
registers it uses, not the values it writes, not the state it leaves behind.

### 2.4 What this document is not

It is not a description of the vendor's calibration algorithm, and it does not yet say what most bits mean. It records
behaviour: reachability, reset state, writability. Each chapter ends with the open items for that chip.

## 3. Conventions

| Term | Meaning |
|---|---|
| `0x62`, block 0x62 | an analog block, by its address on the internal analog bus |
| select bit | the bit that routes the analog master to one block |
| Default | the value after the block's power control is switched off and on |
| Writable bits | the mask that held `ff` and then `00` when written from the host |
| `MEASURED` | observed on the board named in section 1 |
| `GUESS` | an interpretation that has not been tested |
| E176, E178 ... E184 | entries in the project's measurement log (section 9) |

Register values are hexadecimal bytes unless a width is shown. Bit 0 is the least significant bit.

## 4. ESP32-C3

### 4.1 Access conditions

| Thing | Condition (MEASURED) |
|---|---|
| Analog block | its power bit set in `RTC_CNTL_ANA_CONF` (`0x60008034`), its select bit cleared in `ANA_CONFIG_REG` (`0x6000e044`), then a command to `0x6000e004`: block, register << 8, data << 16; `0x04000000` read, `0x01000000` write; bit 25 busy; byte read in [23:16] |
| Reset an analog block to defaults | clear its power bit and set it again (deep sleep also does it; a chip reset does not) |
| Front end `0x60006000` | nothing: answers in download mode |
| RF `0x6001c000`, `0x6001d000` | system clock on the PLL (`SYSTEM_SYSCLK_CONF` `SOC_CLK_SEL` = 1) and any one bit of `SYSTEM_WIFI_CLK_EN` set once since reset |
| BLE core `0x60031000` | not reached from download mode; firmware reaches it after `blecore_bringup()` |

Analog blocks that exist: 0x61 and 0x69 (any select bit), 0x62 (11), 0x63 (9), 0x64 (8), 0x65 (16), 0x66 BBPLL (17, published), 0x67
(10), 0x6a (13), 0x6b (12), 0x6d (14). Ids 0x60, 0x68, 0x6c, 0x6e, 0x6f do not answer. Select bit 15 selects nothing found.
What `RTC_CNTL_OPTIONS0` `BB_I2C_FORCE_PU` gates is not found: no block needs it to answer.

### 4.2 Analog registers

"Default" is after a power-bit reset. "Writable bits" is the mask that held `ff` then `00` when written from the host;
"not tested" means the register has only been read.

#### Block 0x62 (select bit 11, power: `PLL_I2C_PU`, status registers change between reads)

| Reg | Default | Bits 7..0 | Writable bits |
|---|---|---|---|
| 0 | `70` | `0111 0000` | `ff` |
| 1 | `00` | `0000 0000` | `ff` |
| 2 | `18` | `0001 1000` | `ff` |
| 3 | `71` | `0111 0001` | `ff` |
| 4 | `2c` | `0010 1100` | `ff` |
| 5 | `7f` | `0111 1111` | `00` |
| 6 | `04` | `0000 0100` | `00` |
| 7 | `04` | `0000 0100` | `00` |
| 8 | `80` | `1000 0000` | `ff` |
| 9 | `f0` | `1111 0000` | `ff` |
| 10 | `a0` | `1010 0000` | `ff` |
| 11 | `24` | `0010 0100` | `ff` |
| 12 | `04` | `0000 0100` | `00` |

#### Block 0x63 (select bit 9, power: `PLL_I2C_PU`, repeats every 32 registers)

| Reg | Default | Bits 7..0 | Writable bits |
|---|---|---|---|
| 0 | `37` | `0011 0111` | `ff` |
| 1 | `a3` | `1010 0011` | `ff` |
| 2 | `00` | `0000 0000` | `ff` |
| 3 | `29` | `0010 1001` | `ff` |
| 4 | `66` | `0110 0110` | `ff` |
| 5 | `66` | `0110 0110` | `ff` |

#### Block 0x64 (select bit 8, power: `RFRX_PBUS_PU`, repeats every 32 registers)

| Reg | Default | Bits 7..0 | Writable bits |
|---|---|---|---|
| 4 | `48` | `0100 1000` | `ff` |
| 5 | `12` | `0001 0010` | `ff` |
| 6 | `10` | `0001 0000` | `ff` |
| 7 | `48` | `0100 1000` | `ff` |
| 8 | `84` | `1000 0100` | `ff` |
| 9 | `00` | `0000 0000` | `ff` |
| 10 | `ff` | `1111 1111` | `ff` |

#### Block 0x65 (select bit 16, power: `CKGEN_I2C_PU`, repeats every 32 registers)

| Reg | Default | Bits 7..0 | Writable bits |
|---|---|---|---|
| 0 | `63` | `0110 0011` | not tested |
| 1 | `88` | `1000 1000` | not tested |
| 2 | `10` | `0001 0000` | not tested |

#### Block 0x67 (select bit 10, power: `none needed`, repeats every 64 registers)

| Reg | Default | Bits 7..0 | Writable bits |
|---|---|---|---|
| 0 | `00` | `0000 0000` | not tested |
| 2 | `2a` | `0010 1010` | not tested |
| 3 | `f4` | `1111 0100` | not tested |
| 4 | `10` | `0001 0000` | not tested |
| 5 | `10` | `0001 0000` | not tested |
| 6 | `10` | `0001 0000` | not tested |
| 7 | `10` | `0001 0000` | not tested |
| 8 | `10` | `0001 0000` | not tested |
| 9 | `10` | `0001 0000` | not tested |
| 10 | `10` | `0001 0000` | not tested |
| 11 | `10` | `0001 0000` | not tested |
| 12 | `10` | `0001 0000` | not tested |
| 13 | `10` | `0001 0000` | not tested |
| 14 | `10` | `0001 0000` | not tested |
| 15 | `10` | `0001 0000` | not tested |
| 16 | `10` | `0001 0000` | not tested |
| 17 | `10` | `0001 0000` | not tested |
| 18 | `10` | `0001 0000` | not tested |
| 19 | `10` | `0001 0000` | not tested |
| 20 | `1e` | `0001 1110` | not tested |
| 21 | `1e` | `0001 1110` | not tested |
| 22 | `1e` | `0001 1110` | not tested |
| 23 | `1e` | `0001 1110` | not tested |
| 24 | `1e` | `0001 1110` | not tested |
| 25 | `1e` | `0001 1110` | not tested |
| 26 | `1e` | `0001 1110` | not tested |
| 27 | `1e` | `0001 1110` | not tested |
| 28 | `1e` | `0001 1110` | not tested |
| 29 | `1e` | `0001 1110` | not tested |
| 30 | `1e` | `0001 1110` | not tested |
| 31 | `1e` | `0001 1110` | not tested |
| 36 | `?` | not tested |
| 37 | `?` | not tested |
| 40 | `?` | not tested |
| 41 | `?` | not tested |
| 44 | `?` | not tested |
| 45 | `?` | not tested |
| 48 | `?` | not tested |
| 49 | `?` | not tested |
| 52 | `?` | not tested |
| 53 | `?` | not tested |
| 54 | `?` | not tested |
| 55 | `?` | not tested |
| 56 | `?` | not tested |

#### Block 0x6b (select bit 12, power: `TXRF_I2C_PU`, repeats every 32 registers)

| Reg | Default | Bits 7..0 | Writable bits |
|---|---|---|---|
| 1 | `68` | `0110 1000` | `ff` |
| 2 | `36` | `0011 0110` | `ff` |
| 3 | `ab` | `1010 1011` | `ff` |
| 4 | `08` | `0000 1000` | `ff` |
| 5 | `78` | `0111 1000` | `ff` |
| 6 | `a8` | `1010 1000` | `ff` |
| 7 | `59` | `0101 1001` | `ff` |
| 8 | `04` | `0000 0100` | `ff` |
| 9 | `00` | `0000 0000` | `ff` |
| 10 | `d8` | `1101 1000` | `ff` |
| 11 | `07` | `0000 0111` | `ff` |

Block 0x67 has 64 registers; this table stops at 31.

### 4.3 Memory-mapped blocks

| Block | Size seen | Words non-zero when cold |
|---|---|---|
| Front end `0x60006000` | 128 words, repeated every `0x200` | 41 |
| RF `0x6001c000` (the published `NRX` base is `+0xc00`) | whole page, no repeat | 193 |
| `0x6001d000` (published `BB` base) | up to `+0x3fc` | 34 |
| Bluetooth baseband `0x60011000` | whole page | 552 |
| `0x60033000` | whole page | 78 |
| `0x60035000` | whole page | 56 |
| Analog-I2C master page `0x6000e000` | 256 words, repeated every `0x400` | 20 |
| Front end 2 `0x60005000` (published base) | reads zero everywhere | 0 |

Every word's cold value is in the raw sweep, `reference/e180-host-sweeps.txt`.

### 4.4 Bluetooth LE baseband core

The link layer's hardware on the ESP32-C3 is a baseband core at `0x60031000`. It is not driven a packet at a time: software
describes a radio event in shared memory, gives the core a start time, and the core runs the event (transmit, receive,
access-address match, CRC, whitening) and raises an interrupt. The ESP32-S3 rev v0.2 carries the same core at the same
address (measured for the controller, not re-measured for this document).

The register layout below `+0x0b0` follows the RivieraWaves RW-BLE core as documented in public datasheets of other
licensees of that core; `docs/rw-ble-registers.md` in the repository transcribes it at bitfield level. Everything marked
`MEASURED` was established on the ESP32-C3 by our own firmware and differs from, or is absent from, those datasheets.

#### Identification and control

| Offset | Name | Access | Description |
|---|---|---|---|
| `+0x000` | `RWBLECNTL` | R/W | core control (public layout) |
| `+0x004` | `VERSION` | RO | reads `0x09001b00` on the C3 and the S3 (`MEASURED`); the documented parts report an older type |
| `+0x008` | `RWBLECONF` | RO | configuration (public layout) |
| `+0x060` | `ERRORTYPESTAT` | RO | error status. `MEASURED`: bits 4 and 22 on an exchange-memory access error; bit 21 then bit 9 when an event reaches the air with an unmapped memory block |

#### Interrupts

One CPU interrupt source (`ETS_RWBLE_INTR_SOURCE`). `INTCNTL` enables, `INTSTAT` and `INTRAWSTAT` report, `INTACK` clears.

| Offset | Name | Access |
|---|---|---|
| `+0x00c` | `INTCNTL` | R/W |
| `+0x010` | `INTSTAT` | RO |
| `+0x014` | `INTRAWSTAT` | RO |
| `+0x018` | `INTACK` | W |

| Bit | Meaning on the C3 (`MEASURED`) |
|---|---|
| 2 | packet received |
| 5 | event end |
| 9 | connection event interrupt |
| 11 | event timer: rises at the half-slot written to `EVTNEXT` |

#### Timebase

`MEASURED`, and not what the public datasheets describe (a 625 us slot counter and a 1 us up-counter).

| Offset | Name | Field | Description |
|---|---|---|---|
| `+0x01c` | `BASETIMECNT` | [26:0] | half-slot counter; one count is 312.5 us (312.5054 us measured against the system timer over 5 s) |
| | | [31] | sample request: write 1 to capture both counters; clears itself |
| `+0x020` | `FINETIMECNT` | [9:0] | position inside the half-slot, in units of 0.5 us; counts down from 624 to 0 |

#### Event scheduling

`MEASURED`. An event is described in exchange memory and started through these registers. The core refuses an event whose
start time has passed: it reports a skip and does not run it late.

| Offset | Name | Description |
|---|---|---|
| `+0x0ec` | `EVTNEXT` | half-slot at which interrupt bit 11 rises |
| `+0x100` | `EVTPROG` | write a scheduler slot number with bit 31 set to start it; the low nibble reads back the current slot |
| `+0x2cc` | `SEQSTATE` | event sequencer state: high byte non-zero while an event runs |
| `+0x2d8` | `EVTHANDSHAKE` | the core sets bit 21 at the timer fire and bit 15 at event end; software acknowledges with bit 0 |

Three further registers are written by the controller around every event and are not understood: `+0x0f0`, `+0x32c` and
`+0x38c`. Their function is an open item.

#### Exchange memory

The memory the core shares with software is ordinary SRAM reached through a table of mapping registers. An offset in exchange
memory is fixed; the RAM behind it is chosen by software. There are 56 pages of 1 KB.

| Offset | Count | Description (`MEASURED`) |
|---|---|---|
| `+0x204` | 48 words | mapping entries 0 to 47 |
| `+0x2e0` | 8 words | mapping entries 48 to 55 |
| `+0x2c4` | 1 word | valid bits for entries 0 to 31; an entry is used only when its bit is set |
| `+0x2c8` | 1 word | valid bits for entries 32 to 63 |

A mapping entry is `(exchange-memory offset >> 2) << 18 | ((RAM address - 0x3fc00000) >> 2) & 0x3ffff`, so the RAM must lie in
the first megabyte above `0x3fc00000`.

Structures the open controller places in exchange memory. The offsets of the first two are the core's; the rest are this
controller's own allocation.

| Exchange-memory offset | Contents |
|---|---|
| `0x0000` | exchange table, 16 bytes per scheduler slot |
| `0x0100` | channel table, 40 entries |
| `0x1000` | receive descriptors, 10 of 20 bytes |
| `0x1400` | transmit descriptors, 14 bytes each |
| `0x2400`, `0x2440` | advertising data, scan response data |
| `0x3000` | transmit buffers, 256 bytes apart |
| `0x7800` | receive buffers, nine of 1024 bytes; a descriptor's data pointer is its buffer + 5 |

Each link is described by a control structure of about 90 bytes (access address, channel, hop, channel map, keys, window
widening, transmit descriptors). There are 8; the first serves advertising, scanning and initiating. Their field layout is in
the controller source (`components/blecore`) and is not reproduced here.

### 4.5 Open items

1. **Writes to any memory-mapped radio word.** Which bits of the front-end and RF words are writable, and what they do. Nothing
   has been written there from our side.
2. **The front-end words `+0x104` / `+0x110`.** They look like an indirect port (a command word and a busy or data word);
   what it addresses is unknown.
3. **Block 0x62**: what makes the synthesiser act on a new setting, and what status registers 5, 6, 7 and 12 report.
4. **Blocks 0x65 and 0x67**: read only so far. The purpose of 0x65 is unknown.
5. **Block 0x67 registers 32 to 63**, and what the RF and baseband words do: they have cold values here and nothing else.
6. **`0x60011000`, `0x60033000`, `0x60035000`**: cold values only. Which of these belong to the radio and which to the link
   layer's core is not sorted.
7. **Behaviour under a running radio.** Everything here is at rest: no transmit, no receive, no channel change, no temperature
   change, one board.
8. **The BLE core from the host.** What download mode lacks for `0x60031000` to answer.
9. **The pulse that froze the board in E176.**
10. **Baseband core registers `+0x0f0`, `+0x32c`, `+0x38c`**, and every register above `+0x0b0` not listed in 4.4.

## 5. ESP32-S3

Host only (E181, E208 to E210; raw output `reference/e181-s3-host.txt`). Every value in this section was read after a
power-on reset (a reset through the board's UART bridge, which restores the analog blocks) or follows from our own writes:
none is state left by an application.

**The S3's radio is reached exactly as the C3's.** Same analog-I2C words, same four power bits in `RTC_CNTL_ANA_CONF`, same
clear-and-set reset of a block, same page addresses.

| Block | Select bit | C3 | Power-on default, four power bits set (registers 0 to 12) | Same as C3 default? |
|---|---|---|---|---|
| 0x61 | any | any | `0f 02 08 49 52 00 80 0f 53`; reads zero before the power bits are set | not compared |
| 0x62 | 11 | 11 | `70 00 18 71 2c 7f 04 05 80 f0 a0 24 04` | yes, writable registers byte for byte |
| 0x63 | 9 | 9 | `37 a3 00 29 66 66` | yes |
| 0x64 | 8 | 8 | `00 00 00 00 48 12 10 48 84 00 ff` | yes |
| 0x65 | 16 | 16 | `63 88 10` | yes |
| 0x66 BBPLL | 17 | 17 | `18 25 50 08 6b 80 63 00 c1 92 03` | not compared |
| 0x67 | 10 | 10 | not reset by any power bit. Power-on: `00 00 2a f4`, sixteen `10`, sixteen `1e`, sixteen `90`, `00 00 55 55 aa 00 00 00 00 00 00 00` | yes, registers 0 to 35 |
| 0x69 | 18 | any | `00 60 11 00 60 11 2f 00 05` | published (`I2C_SAR_M`); not compared |
| 0x6a | 13 | 13 | `77 77 58 82 1c 11 10 73` | not compared |
| 0x6b | 12 | 12 | `00 68 36 ab 08 78 a8 59 04 00 d8 07` | yes |
| 0x6d | 14 | 14 | `f0 04 80 04 98 18 98 18 1f 0f 00 04 16 4e 80` | not compared |

Writable bits, written `ff` then `00` and restored:

| Block | Fully writable | Not writable |
|---|---|---|
| 0x62 | registers 0 to 4, 8 to 11 | 5, 6, 7, 12: live status; they move while the other registers are written (0x62.5 follows 0x62.1) |
| 0x63 | 0 to 5 | 6 |
| 0x64 | 0, 1, 3 | 2 |
| 0x6b | 1 to 11 | 0 |

Blocks 0x6b and 0x67 are plain storage at rest: no bit of 0x6b registers 1 to 11 or 0x67 registers 0 to 3, 28 to 31, 52 to 56
changes a front-end word or an analog status register (E209).

Register counts: 0x63, 0x65, 0x6b repeat every 32, 0x67 every 64, as on the C3.

Memory-mapped pages, read with the system clock on the PLL and `SYSTEM_WIFI_CLK_EN` = `ffffffff` (the RF page reads zero with
the PLL alone; whether the PLL is needed at all was not separated on this chip):

| Page | Non-zero words, S3 | C3 | Same address | Same value |
|---|---|---|---|---|
| Front end `0x60006000` (repeats every `0x200`) | 41 | 41 | 41 | 41 |
| RF `0x6001c000` | 193 | 193 | 193 | 163 |
| `0x6001d000` | 35 | 34 | 34 | 29 |
| Bluetooth baseband `0x60011000` | 552 | 552 | 552 | 536 |
| `0x60033000` | 76 | 78 | 76 | 75 |
| `0x60035000` | 52 | 56 | 52 | 44 |
| `0x60005000` | 0 | 0 | | |

The words at the end of each quarter of the RF page (`+0x3fc`, `+0x7fc`, `+0xb84`, `+0xffc`) and `0x6001d3fc` differ between the
chips and look like revision stamps (`GUESS`). The S3 column is from power-on (E210). The C3 column was read after an
application and a chip reset: on the S3 such a reset leaves application state in 18 words (`0x6001c050`, `0x6001d090`, four in
`0x60033000`, twelve in `0x60035000`), so the C3's counts for the last two pages may include a few such words.

Front-end words written from the host (E208, E209; nothing follows them while the radio paths are idle):

| Word | Default | Bits that hold | Measured |
|---|---|---|---|
| `+0x040` | `00000000` | 31:0 | no front-end, RF or analog register follows any bit |
| `+0x07c` | `c0000000` | all but 15:14 | |
| `+0x0c8` | | 20:0 | reads back as written; does not change what `+0x0cc` reads |
| `+0x0cc` | | 31:0 | reads back as written |
| `+0x104` | `5ffe0000` | 31:0 | any of bits 14:1 set makes `+0x110` bit 31 read one |
| `+0x110` | `00000050` | 29:0 | bit 30 set by the first write to `+0x104`, bit 31 as above |
| `+0x140` | `08000000` | 28:0 | no word follows any bit |
| `+0x144` | `00000000` | not measured | no word follows any bit; `+0x15c`, `+0x160`, `+0x164`, `+0x174` stay zero |

**Synthesiser tuning loop, started by our own writes** (`MEASURED`, E208; after the cold start, no firmware):

| Step | Write | What the chip does |
|---|---|---|
| at rest | none | the code in use, `0x62.5`, sits at `7f` (top of range) |
| start | `0x63.3` bit 1 set | `0x62.5` settles by itself in `4f`..`5f` from any start value written to `0x62.1`; `0x62.12` alternates `00` / `04` / `08` |
| hold | `0x62.0` bit 7 set | `0x62.5` reads `50` steadily |
| force a code | `0x62.2` bit 7 set, code in its low bits | `0x62.6` bits 3:0 show the code's low four bits |

Nothing was measured on air, so whether the held code is right for a channel is not known.

### 5.1 Bluetooth LE baseband core

`MEASURED` on this board by the project's own firmware (log entries E162 and E169), not from the host.

- The core is at `0x60031000`, the C3's address, and `VERSION` (`+0x004`) reads `0x09001b00`, the C3's value.
- It reads all zero until the Wi-Fi/Bluetooth power domain is released (`RTC_CNTL_DIG_PWC` and `DIG_ISO` force bits cleared)
  and the module clocks are enabled, as on the C3.
- The open controller written for the C3 runs on it: advertising on all three channels, and connections as peripheral and as
  central, with the same exchange-memory mapping registers and event registers as in section 4.4.
- One difference found: the S3's headers define no Bluetooth low-power clock divider registers, so that step of the C3
  bring-up is left out. Whether the S3's low-power clock is then correct has not been measured.

Everything in section 4.4 therefore applies to the S3 at this revision, with that one caveat.

### 5.2 Wi-Fi MAC block

`MEASURED` from the host (E204, raw output `reference/e204-s3-wifi-mac-*.txt`), base `0x60033000`, with `SYSCON_WIFI_CLK_EN_REG` (`0x60026014`) written all ones.
The headers publish none of its registers. The board had run vendor Wi-Fi firmware before the test and a chip reset does
not clear this block, so no value found in it is given here: only what our own writes did.

| Function | Where | What was measured |
|---|---|---|
| Transmit slot n (0..7) | two words `+0xccc`, `+0xcd0`, each + 8 x n | masks `ff3fffff`, `ffffffff` |
| Slot trigger | bit 21 of `+0xcd0` + 8 x n | sets bit 23 - n of `+0xca8`; bits 0 to 29 each tried alone |
| Slot status and clear | `+0xca8` bits 23:16, clear `+0xca4` | `+0xcac` does not clear |
| Interrupt group | raw `+0xc38`, enable `+0xc34`, masked `+0xc3c`, clear `+0xc40` | `1fa8ffff` writable; bit 19 raised by a slot trigger; `+0xc30` has the same mask and did not gate the masked word |
| Other raw-interrupt sources | `+0xc50` (bit 3), slot 1's trigger (bit 26) | function unknown |
| Running counter | `+0xd4c` | changes between two reads |

The transmit-slot and interrupt layout is older than the C6's and matches neither it nor the original-ESP32 offsets published by esp32-open-mac. The receive side does match the ESP32: the RX descriptor list base/next/last at `+0x088`/`+0x08c`/`+0x090` (the C6 has them 4 lower), the `+0x084` reload strobe, and the address filters at `+0x000`/`+0x040` with masks at `+0x020`/`+0x024` (enable bit 16) and ACK enable `+0x064` are at the ESP32 offsets on the S3 and C3 (blob MMIO scan; on the C3, esp32-open-mac with only the base address changed receives beacons in the simulator sim, simantic-dev/esp32-open-mac#2). The mechanism (trigger bit 21, interrupt bit 19, reversed status bits, write-one-to-clear neighbours) is the same on all four chips measured.

**From our own firmware** (`MEASURED`, E206; `fw/poke`, raw output `reference/e206-s3-fw-*.txt`):

| Function | Where | What was measured |
|---|---|---|
| Running timer | `+0xd4c` | about 1 MHz by command timing; written all ones, `+0xd48` zeroes it |
| Receive-list base | `+0x088`, 20 bits | the first write after a reset is copied into `+0x08c` (next); later writes are not |
| Receive-list reset | `+0xc00` bit 4 | zeroes `+0x08c`; no other bit of the word does |
| Receive control | `+0x084` bits 31:29 | writable; setting them with a descriptor list loaded and the vendor PHY enabled received nothing |
| Slot flags | `+0xd80` bits 27:20 | slot n's first word (`+0xccc` + 8 x n) non-zero clears bit 27 - n; slots 5 to 7 also show a 10-bit field in `+0xd78` |
| Other followers | `+0x174` + `0x24` x n (n = 0..7), `+0x2b4`, `+0xc50` | each of the eight sets `fff00000` in the word `0x10` above it; `+0x2b4` copies into `+0x2b0`; `+0xc50` changes ten words at once |

**Slot configuration** (`MEASURED`, E207): bits 11:0 of `+0xccc` + 8 x n, any one set, make the trigger stay pending (no status bit, no interrupt 19) for at least 1 s, with or without the vendor PHY enabled; bits 27:24 clear the slot's flag; no other bit of the slot's words changes what a trigger does.

**Writable bits** (243 words; every other word of the 4 KB block accepts nothing):

| Offset | Writable | Offset | Writable | Offset | Writable | Offset | Writable |
|---|---|---|---|---|---|---|---|
| `+0x000` | `ffffffff` | `+0x134` | `0003ffff` | `+0x258` | `ffffffff` | `+0xc50` | `ffffc000` |
| `+0x004` | `07ffffff` | `+0x138` | `0003ffff` | `+0x25c` | `000fefff` | `+0xc54` | `ffffffff` |
| `+0x008` | `ffffffff` | `+0x13c` | `ffffffff` | `+0x260` | `ffffffff` | `+0xc5c` | `000fffff` |
| `+0x00c` | `07ffffff` | `+0x140` | `ffffffff` | `+0x264` | `ffffffff` | `+0xc60` | `000fffff` |
| `+0x010` | `ffffffff` | `+0x144` | `ffffffff` | `+0x270` | `00000fff` | `+0xc64` | `fff0ffff` |
| `+0x014` | `07ffffff` | `+0x148` | `ffffffff` | `+0x274` | `c000f01f` | `+0xc6c` | `ffffffff` |
| `+0x018` | `ffffffff` | `+0x14c` | `ffffffff` | `+0x278` | `0003ffff` | `+0xc70` | `8000ffff` |
| `+0x01c` | `07ffffff` | `+0x150` | `ffffffff` | `+0x27c` | `ffffffff` | `+0xc74` | `000003fb` |
| `+0x020` | `ffffffff` | `+0x154` | `ffffffff` | `+0x280` | `000fefff` | `+0xc78` | `00000003` |
| `+0x024` | `0001ffff` | `+0x158` | `ffffffff` | `+0x284` | `ffffffff` | `+0xc7c` | `ffffffff` |
| `+0x028` | `ffffffff` | `+0x15c` | `ffffffff` | `+0x288` | `ffffffff` | `+0xc80` | `ffffffff` |
| `+0x02c` | `0001ffff` | `+0x160` | `ffffffff` | `+0x2a8` | `0000003f` | `+0xc84` | `ffffffff` |
| `+0x030` | `ffffffff` | `+0x164` | `ffffffff` | `+0x2ac` | `000000ff` | `+0xc88` | `ffffffff` |
| `+0x034` | `0001ffff` | `+0x168` | `ffffffff` | `+0x2b8` | `00000002` | `+0xc8c` | `ffffffff` |
| `+0x038` | `ffffffff` | `+0x16c` | `ffffffff` | `+0x310` | `000000ff` | `+0xc90` | `ffffffff` |
| `+0x03c` | `0001ffff` | `+0x170` | `ffffffff` | `+0x3f8` | `0fffffff` | `+0xc94` | `000000ff` |
| `+0x040` | `ffffffff` | `+0x174` | `00000fff` | `+0x400` | `ff80000f` | `+0xc98` | `ffffffff` |
| `+0x044` | `0000ffff` | `+0x178` | `c000f01f` | `+0x404` | `00ffffff` | `+0xc9c` | `00000001` |
| `+0x048` | `ffffffff` | `+0x17c` | `0003ffff` | `+0x408` | `00ffffff` | `+0xca0` | `07ff17ff` |
| `+0x04c` | `0000ffff` | `+0x180` | `ffffffff` | `+0x40c` | `ffffffff` | `+0xca8` | `00ff07ff` |
| `+0x050` | `ffffffff` | `+0x184` | `000fefff` | `+0x410` | `00ffffff` | `+0xcb0` | `000007ff` |
| `+0x054` | `0000ffff` | `+0x188` | `ffffffff` | `+0x414` | `00ffffff` | `+0xcb4` | `f0000000` |
| `+0x058` | `ffffffff` | `+0x18c` | `ffffffff` | `+0x418` | `ffffffff` | `+0xcb8` | `ffdfffff` |
| `+0x05c` | `0000ffff` | `+0x198` | `00000fff` | `+0x41c` | `80000fff` | `+0xcbc` | `f0000000` |
| `+0x060` | `ffffffff` | `+0x19c` | `c000f01f` | `+0x420` | `80000fff` | `+0xcc0` | `ffdfffff` |
| `+0x064` | `0001ffff` | `+0x1a0` | `0003ffff` | `+0x424` | `80000fff` | `+0xcc4` | `f0000000` |
| `+0x068` | `ffffffff` | `+0x1a4` | `ffffffff` | `+0x428` | `80000fff` | `+0xcc8` | `ffdfffff` |
| `+0x06c` | `0001ffff` | `+0x1a8` | `000fefff` | `+0x42c` | `80000fff` | `+0xccc` | `ff3fffff` |
| `+0x070` | `ffffffff` | `+0x1ac` | `ffffffff` | `+0x430` | `80000fff` | `+0xcd0` | `ffffffff` |
| `+0x074` | `0001ffff` | `+0x1b0` | `ffffffff` | `+0x444` | `0000000f` | `+0xcd4` | `ff3fffff` |
| `+0x078` | `ffffffff` | `+0x1bc` | `00000fff` | `+0x448` | `8000ffff` | `+0xcd8` | `ffffffff` |
| `+0x07c` | `0001ffff` | `+0x1c0` | `c000f01f` | `+0x44c` | `0000000f` | `+0xcdc` | `ff3fffff` |
| `+0x080` | `100000ff` | `+0x1c4` | `0003ffff` | `+0x7f8` | `0fffffff` | `+0xce0` | `ffffffff` |
| `+0x084` | `e0000000` | `+0x1c8` | `ffffffff` | `+0x800` | `ffffffff` | `+0xce4` | `ff3fffff` |
| `+0x088` | `000fffff` | `+0x1cc` | `000fefff` | `+0x804` | `ffffffff` | `+0xce8` | `ffffffff` |
| `+0x09c` | `7ffcffff` | `+0x1d0` | `ffffffff` | `+0x808` | `ffffffff` | `+0xcec` | `ff3fffff` |
| `+0x0a0` | `ffff0007` | `+0x1d4` | `ffffffff` | `+0x80c` | `ffffffff` | `+0xcf0` | `ffffffff` |
| `+0x0a4` | `fffffff0` | `+0x1e0` | `00000fff` | `+0x810` | `ffffffff` | `+0xcf4` | `ff3fffff` |
| `+0x0d8` | `0003ffff` | `+0x1e4` | `c000f01f` | `+0x814` | `ffffffff` | `+0xcf8` | `ffffffff` |
| `+0x0dc` | `0003ffff` | `+0x1e8` | `0003ffff` | `+0x818` | `ffffffff` | `+0xcfc` | `ff3fffff` |
| `+0x0e0` | `0003ffff` | `+0x1ec` | `ffffffff` | `+0x81c` | `ffffffff` | `+0xd00` | `ffffffff` |
| `+0x0e4` | `0003ffff` | `+0x1f0` | `000fefff` | `+0x820` | `ffffffff` | `+0xd04` | `ff3fffff` |
| `+0x0e8` | `0000ffff` | `+0x1f4` | `ffffffff` | `+0x824` | `ffffffff` | `+0xd08` | `ffffffff` |
| `+0x0ec` | `0000ffff` | `+0x1f8` | `ffffffff` | `+0x828` | `ffffffff` | `+0xd10` | `ffffffff` |
| `+0x0f0` | `0000ffff` | `+0x204` | `00000fff` | `+0x82c` | `ffffffff` | `+0xd18` | `00003f3f` |
| `+0x0f4` | `0000ffff` | `+0x208` | `c000f01f` | `+0x840` | `0000007f` | `+0xd1c` | `00000001` |
| `+0x0f8` | `0000ffff` | `+0x20c` | `0003ffff` | `+0xbf8` | `0fffffff` | `+0xd20` | `ffffffff` |
| `+0x0fc` | `0000ffff` | `+0x210` | `ffffffff` | `+0xc00` | `ffffffff` | `+0xd24` | `00000001` |
| `+0x100` | `ffff0fff` | `+0x214` | `000fefff` | `+0xc04` | `0000ffff` | `+0xd28` | `ffffffff` |
| `+0x104` | `ffff0fff` | `+0x218` | `ffffffff` | `+0xc10` | `c0000fff` | `+0xd44` | `000001f0` |
| `+0x108` | `ffff0fff` | `+0x21c` | `ffffffff` | `+0xc14` | `80000fff` | `+0xd48` | `c0000000` |
| `+0x10c` | `ffff0fff` | `+0x228` | `00000fff` | `+0xc18` | `80000fff` | `+0xd4c` | `00000246` |
| `+0x110` | `ffffffff` | `+0x22c` | `c000f01f` | `+0xc1c` | `000007ff` | `+0xd5c` | `fffbffff` |
| `+0x114` | `000000ff` | `+0x230` | `0003ffff` | `+0xc20` | `000007ff` | `+0xd64` | `8ff8bfff` |
| `+0x118` | `8ff00000` | `+0x234` | `ffffffff` | `+0xc24` | `000007ff` | `+0xd88` | `0000003f` |
| `+0x11c` | `00003fff` | `+0x238` | `000fefff` | `+0xc30` | `1fa8ffff` | `+0xd8c` | `bfffbfff` |
| `+0x120` | `0003ffff` | `+0x23c` | `ffffffff` | `+0xc34` | `1fa8ffff` | `+0xd90` | `01ffffff` |
| `+0x124` | `0003ffff` | `+0x240` | `ffffffff` | `+0xc38` | `1fa8ffff` | `+0xd94` | `ffffffff` |
| `+0x128` | `0003ffff` | `+0x24c` | `00000fff` | `+0xc44` | `ffffffff` | `+0xd98` | `c000ffff` |
| `+0x12c` | `0003ffff` | `+0x250` | `c000f01f` | `+0xc48` | `000000ff` | `+0xff8` | `0fffffff` |
| `+0x130` | `0003ffff` | `+0x254` | `0003ffff` | `+0xc4c` | `ffffffff` |  |  |


### 5.3 Open items

Everything in the C3's open items, and also: the C3's pages from power-on for a clean word-by-word comparison, whether the synthesiser code the loop holds (5, E208) is right for a
channel, and the registers of 0x6b, 0x67 and the front-end trigger words with a radio path running.

## 6. ESP32-C6

The analog blocks were read with the board as its own application had left it, so no register values are listed: what a
block holds after a vendor library ran is not a property of the chip. Defaults are to be measured after a power-on reset
(as done for the S3). Read only, except the analog-I2C master's own clock and select words, restored afterwards.

| Thing | Condition (MEASURED) |
|---|---|
| Analog-I2C master `0x600af800` | `MODEM_LPCON_CLK_CONF` bit 2 (set already in download mode) is not enough: its words read zero until `MODEM_LPCON_CLK_CONF_FORCE_ON` bit 2 (`0x600af01c`) is set |
| Analog block | `I2C_ANA_MST_ANA_CONF1` (`0x600af81c`) written as `00ffffff` with the block's bit clear, command to **`I2C1_CTRL`** (`0x600af804`), same word layout as the published code, no read flag. Nothing answers on `I2C0_CTRL` |

| Block | Select bit | Published? |
|---|---|---|
| 0x61 | 8 | yes |
| 0x62 | 5 | no |
| 0x63 | 4 | no |
| 0x66 | 7 | yes |
| 0x67 | 2 | no |
| 0x69 | 9 | yes |
| 0x6a | 6 | yes |
| 0x6b | 3 | no |
| 0x6d | 10 | yes |

The five published select bits all match, which is the check on the method. The four unpublished blocks carry the same ids as on
the C3. Block 0x62 has more registers than the C3's (at least 19). Blocks 0x64 and 0x65 did not answer in this state.

### 6.1 Open items

### 6.2 Bluetooth register block

`MEASURED` (E198), silicon revision v0.2, from the host and from our own firmware (`fw/poke`).

- **The block is at `0x600a2000`..`0x600a2fff`**, the same place as on the C5 and the S31.
- **It cannot be reached from the host.** In download mode it reads all zero with `CLK_BT_APB_FO` and `CLK_BT_FO`
  (`0x600a9818` bits 17, 18), with `CLK_BT_APB_EN` and `CLK_BT_EN` (`0x600a9814` bits 17, 18), with the clock power-state
  word `0x600a980c` set as the firmware has it, and with every bit of the six modem clock words set. No block of the
  window stops the loader.
- **It appears under our firmware** after ESP-IDF's open-source `modem_clock_module_enable(PERIPH_BT_MODULE)`. The clock
  words then read `0x600a9804` = `0x7e600000`, `0x600a980c` = `0x64646400`, `0x600a9814` = `0x00060000`. What the firmware's
  start-up provides that download mode lacks has not been found.
- **Its first words are the C3's**: `321e0f00 f5787001 1e080000`; the C3 reads `321e0f00 f5787000 1e080000` at
  `0x60011000`. Against the C5's block: 426 offsets are non-zero on both, 124 hold the same value.
- **Three parts**, as on the C5:

| Part | Range | Date word | Writable words |
|---|---|---|---|
| A | `+0x000`..`+0x1ff`, mirrored up to `+0x7ff` | none found | 72 |
| B | `+0x800`..`+0xbff` | `0x02201240` at `+0xbfc` | 196 |
| C | `+0xc00`..`+0xcff`, mirrored up to `+0xfff` | none found | 17 |

- **A 1 MHz timer runs at `0x600ad000`** once the Bluetooth module's clocks are on: 1 000 071 counts per second against
  the host's clock over 5 s. Nothing in the Bluetooth block itself counts.
- **Couplings** (each of the block's writable bits toggled alone, whole block compared; mirrors left out). Only six:

| Bit | What follows |
|---|---|
| `+0x058` bit 0 | `+0x06c` bits 19:16 go to `f`; part C `+0xc38` bit 31 sets |
| `+0x084` bit 10, bit 12 | the same bit of `+0x08c` sets |
| `+0x0fc` bit 23, bit 24 | bit 11, bit 12 of `+0x080` set |
| `+0x840` bit 23 (part B) | part A `+0x070` bits 31:28 read `d` |

Which part is the link layer's core is not established. `GUESS`: part C or part B; part A matches the C3's radio-side
block.

Registers of each part that hold or accept a value (each written all ones, all zeros, restored):

**Part A**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x000` | `0x321e0f00` | `0xffffffff` | 31:0 |
| `+0x004` | `0xf5787001` | `0xffffffff` | 31:0 |
| `+0x008` | `0x1e080000` | `0xffffffff` | 31:0 |
| `+0x00c` | `0x0199aea8` | `0xfffffffc` | 31:2 |
| `+0x010` | `0x78000b40` | `0xffe01ffc` | 31:21, 12:2 |
| `+0x014` | `0x00180010` | `0x00ff00ff` | 23:16, 7:0 |
| `+0x018` | `0x16101000` | `0xffffffff` | 31:0 |
| `+0x01c` | `0x00001100` | `0x00003fe0` | 13:5 |
| `+0x020` | `0x21c15545` | `0xffffffff` | 31:0 |
| `+0x024` | `0xa800001e` | `0xfc00003f` | 31:26, 5:0 |
| `+0x028` | `0x200000b8` | `0xe0000fff` | 31:29, 11:0 |
| `+0x02c` | `0x2f0fdfdc` | `0x3ffffffe` | 29:1 |
| `+0x030` | `0x00077144` | `0x000fffff` | 19:0 |
| `+0x034` | `0x55550000` | `0xffff0000` | 31:16 |
| `+0x038` | `0x01862a80` | `0xffffff80` | 31:7 |
| `+0x03c` | `0x03060e28` | `0xffffffff` | 31:0 |
| `+0x040` | `0x40180200` | `0xffffff00` | 31:8 |
| `+0x044` | `0x00008320` | `0xfffffff0` | 31:4 |
| `+0x04c` | `0xc3390200` | `0xffffffff` | 31:0 |
| `+0x050` | `0x711e0248` | `0xffffffff` | 31:0 |
| `+0x054` | `0x81f4fd0a` | `0xffffffff` | 31:0 |
| `+0x058` | `0x1b01400c` | `0xffffffff` | 31:0 |
| `+0x05c` | `0x20000000` | `0xffc00000` | 31:22 |
| `+0x060` | `0x04000000` | `0xfc000000` | 31:26 |
| `+0x064` | `0x1030c304` | `0xfffffffc` | 31:2 |
| `+0x068` | `0x0909c840` | `0xfffffff0` | 31:4 |
| `+0x06c` | `0x00004000` | `0x00000000` | none |
| `+0x070` | `0x0000000a` | `0x00000000` | none |
| `+0x078` | `0x8e89bed6` | `0x00000000` | none |
| `+0x084` | `0x00000000` | `0x000fffff` | 19:0 |
| `+0x088` | `0x00001c00` | `0x00000000` | none |
| `+0x094` | `0x80000000` | `0x80000000` | 31 |
| `+0x098` | `0x00000000` | `0xffff8000` | 31:15 |
| `+0x09c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x0a0` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x0a4` | `0xf4830300` | `0xffffff80` | 31:7 |
| `+0x0a8` | `0xfa000000` | `0xff000000` | 31:24 |
| `+0x0ac` | `0x00000000` | `0xffffff00` | 31:8 |
| `+0x0b0` | `0x000000a3` | `0x00000000` | none |
| `+0x0b4` | `0x00000000` | `0x000000ff` | 7:0 |
| `+0x0b8` | `0x1ae50188` | `0xffffffff` | 31:0 |
| `+0x0bc` | `0x107f4000` | `0xffffc000` | 31:14 |
| `+0x0c0` | `0x001c441c` | `0x003fffff` | 21:0 |
| `+0x0c4` | `0x1d07e2c4` | `0xffffffff` | 31:0 |
| `+0x0c8` | `0x00000008` | `0x000000ff` | 7:0 |
| `+0x0d4` | `0x20000000` | `0x01e00000` | 24:21 |
| `+0x0dc` | `0x02000000` | `0xffffe000` | 31:13 |
| `+0x0e0` | `0x0000000c` | `0xfffffffc` | 31:2 |
| `+0x0e4` | `0x10192aa8` | `0xfffffffc` | 31:2 |
| `+0x0e8` | `0xaa9cd400` | `0xfffffc00` | 31:10 |
| `+0x0ec` | `0xfbdfec00` | `0xfffffc00` | 31:10 |
| `+0x0f0` | `0x00000500` | `0xffffff00` | 31:8 |
| `+0x0f4` | `0x55b54ffa` | `0xffffffff` | 31:0 |
| `+0x0f8` | `0x821ce020` | `0xffffffe0` | 31:5 |
| `+0x0fc` | `0x8e000000` | `0xffff8000` | 31:15 |
| `+0x100` | `0x55400000` | `0xffc00000` | 31:22 |
| `+0x104` | `0x08080000` | `0xffffc000` | 31:14 |
| `+0x108` | `0x08080000` | `0xffffc000` | 31:14 |
| `+0x10c` | `0x00000000` | `0xffffff80` | 31:7 |
| `+0x114` | `0x00000000` | `0x0000000f` | 3:0 |
| `+0x118` | `0x00000000` | `0xffffc000` | 31:14 |
| `+0x11c` | `0x00c35000` | `0xffffff00` | 31:8 |
| `+0x120` | `0xff3caf00` | `0xffffff00` | 31:8 |
| `+0x124` | `0x00808000` | `0xffffff00` | 31:8 |
| `+0x128` | `0x20202020` | `0xffffffff` | 31:0 |
| `+0x12c` | `0x20202020` | `0xffffffff` | 31:0 |
| `+0x130` | `0x00000001` | `0xffffffff` | 31:0 |
| `+0x134` | `0x00020003` | `0xffffffff` | 31:0 |
| `+0x138` | `0x00040005` | `0xffffffff` | 31:0 |
| `+0x13c` | `0x00060007` | `0xffffffff` | 31:0 |
| `+0x140` | `0x00080009` | `0xffffffff` | 31:0 |
| `+0x144` | `0x000a000b` | `0xffffffff` | 31:0 |
| `+0x148` | `0x000c000d` | `0xffffffff` | 31:0 |
| `+0x14c` | `0x000e000f` | `0xffffffff` | 31:0 |
| `+0x150` | `0x80080000` | `0xffff8000` | 31:15 |
| `+0x154` | `0x20200000` | `0xffff0000` | 31:16 |
| `+0x158` | `0x02206080` | `0x3fffffff` | 29:0 |

**Part B**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x800` | `0x0008cfff` | `0x000fffff` | 19:0 |
| `+0x804` | `0x10060201` | `0xffffffff` | 31:0 |
| `+0x808` | `0x00804020` | `0x00ffffff` | 23:0 |
| `+0x820` | `0x03c6be89` | `0xffffbfb9` | 31:15, 13:7, 5:3, 0 |
| `+0x824` | `0x02640801` | `0x0fffffff` | 27:0 |
| `+0x828` | `0x02e057b8` | `0x0fffffff` | 27:0 |
| `+0x82c` | `0x0103a045` | `0x03ffffff` | 25:0 |
| `+0x840` | `0x303a89c2` | `0xffbfffff` | 31:23, 21:0 |
| `+0x844` | `0x00000000` | `0x1fffffff` | 28:0 |
| `+0x848` | `0x60600000` | `0xffff0000` | 31:16 |
| `+0x84c` | `0xfd780800` | `0xffffffff` | 31:0 |
| `+0x850` | `0x00194000` | `0x0fffc000` | 27:14 |
| `+0x854` | `0x3200010b` | `0x3ffe01ff` | 29:17, 8:0 |
| `+0x858` | `0x10203040` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0x85c` | `0x08112727` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0x860` | `0x2bd8d0c9` | `0xffffffff` | 31:0 |
| `+0x864` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x868` | `0x606008a2` | `0xffff7fff` | 31:16, 14:0 |
| `+0x86c` | `0x08000000` | `0xff000000` | 31:24 |
| `+0x880` | `0x266311f0` | `0xffffffff` | 31:0 |
| `+0x884` | `0xf80369f6` | `0xff03ffff` | 31:24, 17:0 |
| `+0x888` | `0xbfa385ce` | `0xffffffff` | 31:0 |
| `+0x88c` | `0x3f8fedc2` | `0x3fffffff` | 29:0 |
| `+0x890` | `0xa6a6a6a6` | `0xffffffff` | 31:0 |
| `+0x894` | `0xea753e61` | `0xffffffff` | 31:0 |
| `+0x898` | `0x00000bd4` | `0x001fffff` | 20:0 |
| `+0x89c` | `0x0017a9d4` | `0x00ffffff` | 23:0 |
| `+0x8a0` | `0x12aa1801` | `0xffffffff` | 31:0 |
| `+0x8a8` | `0x0043d1b4` | `0x007fffff` | 22:0 |
| `+0x8ac` | `0x55100000` | `0x7ff80000` | 30:19 |
| `+0x8b0` | `0xea750420` | `0xfffffff0` | 31:4 |
| `+0x8b4` | `0xea7504a6` | `0xffffffff` | 31:0 |
| `+0x8b8` | `0x000aa740` | `0x000fffc0` | 19:6 |
| `+0x8bc` | `0x80000140` | `0x800001e0` | 31, 8:5 |
| `+0x8c0` | `0x9e6aa100` | `0xffffffe0` | 31:5 |
| `+0x8c4` | `0x9e6aa000` | `0xfffffc00` | 31:10 |
| `+0x8c8` | `0xfd337eb0` | `0xfffffff0` | 31:4 |
| `+0x8cc` | `0xa0f141e0` | `0xfffffff0` | 31:4 |
| `+0x8d0` | `0x5078a0f0` | `0xfffffff0` | 31:4 |
| `+0x8d4` | `0x1401f420` | `0xffffffe0` | 31:5 |
| `+0x8d8` | `0xf0000000` | `0xf0000000` | 31:28 |
| `+0x8dc` | `0x05552490` | `0xfffffffc` | 31:2 |
| `+0x8e0` | `0x0e0e0e0e` | `0xffffffff` | 31:0 |
| `+0x8e4` | `0x0ef2f2f2` | `0xffffffff` | 31:0 |
| `+0x8e8` | `0xf2f20c00` | `0xfffffc00` | 31:10 |
| `+0x8ec` | `0x0e0ef2f2` | `0xffffffff` | 31:0 |
| `+0x8f0` | `0x9b9b4000` | `0xfffffc00` | 31:10 |
| `+0x8f4` | `0x6a128000` | `0xfffff000` | 31:12 |
| `+0x8fc` | `0x02201240` | `0x3fffffff` | 29:0 |
| `+0x900` | `0x0008cfff` | `0x000fffff` | 19:0 |
| `+0x904` | `0x10060201` | `0xffffffff` | 31:0 |
| `+0x908` | `0x00804020` | `0x00ffffff` | 23:0 |
| `+0x920` | `0x03c6be89` | `0xffffbfb9` | 31:15, 13:7, 5:3, 0 |
| `+0x924` | `0x02640801` | `0x0fffffff` | 27:0 |
| `+0x928` | `0x02e057b8` | `0x0fffffff` | 27:0 |
| `+0x92c` | `0x0103a045` | `0x03ffffff` | 25:0 |
| `+0x940` | `0x303a89c2` | `0xffbfffff` | 31:23, 21:0 |
| `+0x944` | `0x00000000` | `0x1fffffff` | 28:0 |
| `+0x948` | `0x60600000` | `0xffff0000` | 31:16 |
| `+0x94c` | `0xfd780800` | `0xffffffff` | 31:0 |
| `+0x950` | `0x00194000` | `0x0fffc000` | 27:14 |
| `+0x954` | `0x3200010b` | `0x3ffe01ff` | 29:17, 8:0 |
| `+0x958` | `0x10203040` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0x95c` | `0x08112727` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0x960` | `0x2bd8d0c9` | `0xffffffff` | 31:0 |
| `+0x964` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x968` | `0x606008a2` | `0xffff7fff` | 31:16, 14:0 |
| `+0x96c` | `0x08000000` | `0xff000000` | 31:24 |
| `+0x980` | `0x266311f0` | `0xffffffff` | 31:0 |
| `+0x984` | `0xf80369f6` | `0xff03ffff` | 31:24, 17:0 |
| `+0x988` | `0xbfa385ce` | `0xffffffff` | 31:0 |
| `+0x98c` | `0x3f8fedc2` | `0x3fffffff` | 29:0 |
| `+0x990` | `0xa6a6a6a6` | `0xffffffff` | 31:0 |
| `+0x994` | `0xea753e61` | `0xffffffff` | 31:0 |
| `+0x998` | `0x00000bd4` | `0x001fffff` | 20:0 |
| `+0x99c` | `0x0017a9d4` | `0x00ffffff` | 23:0 |
| `+0x9a0` | `0x12aa1801` | `0xffffffff` | 31:0 |
| `+0x9a8` | `0x0043d1b4` | `0x007fffff` | 22:0 |
| `+0x9ac` | `0x55100000` | `0x7ff80000` | 30:19 |
| `+0x9b0` | `0xea750420` | `0xfffffff0` | 31:4 |
| `+0x9b4` | `0xea7504a6` | `0xffffffff` | 31:0 |
| `+0x9b8` | `0x000aa740` | `0x000fffc0` | 19:6 |
| `+0x9bc` | `0x80000140` | `0x800001e0` | 31, 8:5 |
| `+0x9c0` | `0x9e6aa100` | `0xffffffe0` | 31:5 |
| `+0x9c4` | `0x9e6aa000` | `0xfffffc00` | 31:10 |
| `+0x9c8` | `0xfd337eb0` | `0xfffffff0` | 31:4 |
| `+0x9cc` | `0xa0f141e0` | `0xfffffff0` | 31:4 |
| `+0x9d0` | `0x5078a0f0` | `0xfffffff0` | 31:4 |
| `+0x9d4` | `0x1401f420` | `0xffffffe0` | 31:5 |
| `+0x9d8` | `0xf0000000` | `0xf0000000` | 31:28 |
| `+0x9dc` | `0x05552490` | `0xfffffffc` | 31:2 |
| `+0x9e0` | `0x0e0e0e0e` | `0xffffffff` | 31:0 |
| `+0x9e4` | `0x0ef2f2f2` | `0xffffffff` | 31:0 |
| `+0x9e8` | `0xf2f20c00` | `0xfffffc00` | 31:10 |
| `+0x9ec` | `0x0e0ef2f2` | `0xffffffff` | 31:0 |
| `+0x9f0` | `0x9b9b4000` | `0xfffffc00` | 31:10 |
| `+0x9f4` | `0x6a128000` | `0xfffff000` | 31:12 |
| `+0x9fc` | `0x02201240` | `0x3fffffff` | 29:0 |
| `+0xa00` | `0x0008cfff` | `0x000fffff` | 19:0 |
| `+0xa04` | `0x10060201` | `0xffffffff` | 31:0 |
| `+0xa08` | `0x00804020` | `0x00ffffff` | 23:0 |
| `+0xa20` | `0x03c6be89` | `0xffffbfb9` | 31:15, 13:7, 5:3, 0 |
| `+0xa24` | `0x02640801` | `0x0fffffff` | 27:0 |
| `+0xa28` | `0x02e057b8` | `0x0fffffff` | 27:0 |
| `+0xa2c` | `0x0103a045` | `0x03ffffff` | 25:0 |
| `+0xa40` | `0x303a89c2` | `0xffbfffff` | 31:23, 21:0 |
| `+0xa44` | `0x00000000` | `0x1fffffff` | 28:0 |
| `+0xa48` | `0x60600000` | `0xffff0000` | 31:16 |
| `+0xa4c` | `0xfd780800` | `0xffffffff` | 31:0 |
| `+0xa50` | `0x00194000` | `0x0fffc000` | 27:14 |
| `+0xa54` | `0x3200010b` | `0x3ffe01ff` | 29:17, 8:0 |
| `+0xa58` | `0x10203040` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0xa5c` | `0x08112727` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0xa60` | `0x2bd8d0c9` | `0xffffffff` | 31:0 |
| `+0xa64` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xa68` | `0x606008a2` | `0xffff7fff` | 31:16, 14:0 |
| `+0xa6c` | `0x08000000` | `0xff000000` | 31:24 |
| `+0xa80` | `0x266311f0` | `0xffffffff` | 31:0 |
| `+0xa84` | `0xf80369f6` | `0xff03ffff` | 31:24, 17:0 |
| `+0xa88` | `0xbfa385ce` | `0xffffffff` | 31:0 |
| `+0xa8c` | `0x3f8fedc2` | `0x3fffffff` | 29:0 |
| `+0xa90` | `0xa6a6a6a6` | `0xffffffff` | 31:0 |
| `+0xa94` | `0xea753e61` | `0xffffffff` | 31:0 |
| `+0xa98` | `0x00000bd4` | `0x001fffff` | 20:0 |
| `+0xa9c` | `0x0017a9d4` | `0x00ffffff` | 23:0 |
| `+0xaa0` | `0x12aa1801` | `0xffffffff` | 31:0 |
| `+0xaa8` | `0x0043d1b4` | `0x007fffff` | 22:0 |
| `+0xaac` | `0x55100000` | `0x7ff80000` | 30:19 |
| `+0xab0` | `0xea750420` | `0xfffffff0` | 31:4 |
| `+0xab4` | `0xea7504a6` | `0xffffffff` | 31:0 |
| `+0xab8` | `0x000aa740` | `0x000fffc0` | 19:6 |
| `+0xabc` | `0x80000140` | `0x800001e0` | 31, 8:5 |
| `+0xac0` | `0x9e6aa100` | `0xffffffe0` | 31:5 |
| `+0xac4` | `0x9e6aa000` | `0xfffffc00` | 31:10 |
| `+0xac8` | `0xfd337eb0` | `0xfffffff0` | 31:4 |
| `+0xacc` | `0xa0f141e0` | `0xfffffff0` | 31:4 |
| `+0xad0` | `0x5078a0f0` | `0xfffffff0` | 31:4 |
| `+0xad4` | `0x1401f420` | `0xffffffe0` | 31:5 |
| `+0xad8` | `0xf0000000` | `0xf0000000` | 31:28 |
| `+0xadc` | `0x05552490` | `0xfffffffc` | 31:2 |
| `+0xae0` | `0x0e0e0e0e` | `0xffffffff` | 31:0 |
| `+0xae4` | `0x0ef2f2f2` | `0xffffffff` | 31:0 |
| `+0xae8` | `0xf2f20c00` | `0xfffffc00` | 31:10 |
| `+0xaec` | `0x0e0ef2f2` | `0xffffffff` | 31:0 |
| `+0xaf0` | `0x9b9b4000` | `0xfffffc00` | 31:10 |
| `+0xaf4` | `0x6a128000` | `0xfffff000` | 31:12 |
| `+0xafc` | `0x02201240` | `0x3fffffff` | 29:0 |
| `+0xb00` | `0x0008cfff` | `0x000fffff` | 19:0 |
| `+0xb04` | `0x10060201` | `0xffffffff` | 31:0 |
| `+0xb08` | `0x00804020` | `0x00ffffff` | 23:0 |
| `+0xb20` | `0x03c6be89` | `0xffffbfb9` | 31:15, 13:7, 5:3, 0 |
| `+0xb24` | `0x02640801` | `0x0fffffff` | 27:0 |
| `+0xb28` | `0x02e057b8` | `0x0fffffff` | 27:0 |
| `+0xb2c` | `0x0103a045` | `0x03ffffff` | 25:0 |
| `+0xb40` | `0x303a89c2` | `0xffbfffff` | 31:23, 21:0 |
| `+0xb44` | `0x00000000` | `0x1fffffff` | 28:0 |
| `+0xb48` | `0x60600000` | `0xffff0000` | 31:16 |
| `+0xb4c` | `0xfd780800` | `0xffffffff` | 31:0 |
| `+0xb50` | `0x00194000` | `0x0fffc000` | 27:14 |
| `+0xb54` | `0x3200010b` | `0x3ffe01ff` | 29:17, 8:0 |
| `+0xb58` | `0x10203040` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0xb5c` | `0x08112727` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0xb60` | `0x2bd8d0c9` | `0xffffffff` | 31:0 |
| `+0xb64` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xb68` | `0x606008a2` | `0xffff7fff` | 31:16, 14:0 |
| `+0xb6c` | `0x08000000` | `0xff000000` | 31:24 |
| `+0xb80` | `0x266311f0` | `0xffffffff` | 31:0 |
| `+0xb84` | `0xf80369f6` | `0xff03ffff` | 31:24, 17:0 |
| `+0xb88` | `0xbfa385ce` | `0xffffffff` | 31:0 |
| `+0xb8c` | `0x3f8fedc2` | `0x3fffffff` | 29:0 |
| `+0xb90` | `0xa6a6a6a6` | `0xffffffff` | 31:0 |
| `+0xb94` | `0xea753e61` | `0xffffffff` | 31:0 |
| `+0xb98` | `0x00000bd4` | `0x001fffff` | 20:0 |
| `+0xb9c` | `0x0017a9d4` | `0x00ffffff` | 23:0 |
| `+0xba0` | `0x12aa1801` | `0xffffffff` | 31:0 |
| `+0xba8` | `0x0043d1b4` | `0x007fffff` | 22:0 |
| `+0xbac` | `0x55100000` | `0x7ff80000` | 30:19 |
| `+0xbb0` | `0xea750420` | `0xfffffff0` | 31:4 |
| `+0xbb4` | `0xea7504a6` | `0xffffffff` | 31:0 |
| `+0xbb8` | `0x000aa740` | `0x000fffc0` | 19:6 |
| `+0xbbc` | `0x80000140` | `0x800001e0` | 31, 8:5 |
| `+0xbc0` | `0x9e6aa100` | `0xffffffe0` | 31:5 |
| `+0xbc4` | `0x9e6aa000` | `0xfffffc00` | 31:10 |
| `+0xbc8` | `0xfd337eb0` | `0xfffffff0` | 31:4 |
| `+0xbcc` | `0xa0f141e0` | `0xfffffff0` | 31:4 |
| `+0xbd0` | `0x5078a0f0` | `0xfffffff0` | 31:4 |
| `+0xbd4` | `0x1401f420` | `0xffffffe0` | 31:5 |
| `+0xbd8` | `0xf0000000` | `0xf0000000` | 31:28 |
| `+0xbdc` | `0x05552490` | `0xfffffffc` | 31:2 |
| `+0xbe0` | `0x0e0e0e0e` | `0xffffffff` | 31:0 |
| `+0xbe4` | `0x0ef2f2f2` | `0xffffffff` | 31:0 |
| `+0xbe8` | `0xf2f20c00` | `0xfffffc00` | 31:10 |
| `+0xbec` | `0x0e0ef2f2` | `0xffffffff` | 31:0 |
| `+0xbf0` | `0x9b9b4000` | `0xfffffc00` | 31:10 |
| `+0xbf4` | `0x6a128000` | `0xfffff000` | 31:12 |
| `+0xbfc` | `0x02201240` | `0x3fffffff` | 29:0 |

**Part C**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0xc00` | `0x0199a000` | `0xfffff000` | 31:12 |
| `+0xc04` | `0x13884e94` | `0xfffffffc` | 31:2 |
| `+0xc08` | `0x1b581388` | `0xffffffff` | 31:0 |
| `+0xc0c` | `0x5a1b4d03` | `0xffffff1f` | 31:8, 4:0 |
| `+0xc10` | `0xd6d4b143` | `0xffffffff` | 31:0 |
| `+0xc14` | `0x767b0006` | `0xfffffffe` | 31:1 |
| `+0xc18` | `0xfc000313` | `0xffffffff` | 31:0 |
| `+0xc1c` | `0x9a620000` | `0x9fffffff` | 31, 28:0 |
| `+0xc20` | `0x00753000` | `0xffffff00` | 31:8 |
| `+0xc24` | `0xff8ad000` | `0xffffff00` | 31:8 |
| `+0xc28` | `0x9a620000` | `0xdfffffff` | 31:30, 28:0 |
| `+0xc2c` | `0x00753000` | `0xffffffff` | 31:0 |
| `+0xc30` | `0xff8ad000` | `0xffffff00` | 31:8 |
| `+0xc34` | `0xf9bfc300` | `0xffffff00` | 31:8 |
| `+0xc38` | `0x0001e001` | `0x00000000` | none |
| `+0xc3c` | `0x00000003` | `0x00000000` | none |
| `+0xc44` | `0x00000000` | `0xffff0000` | 31:16 |
| `+0xc48` | `0xa7200000` | `0xffe00000` | 31:21 |
| `+0xcf8` | `0x02206170` | `0x3fffffff` | 29:0 |

### 6.3 Wi-Fi MAC block

`MEASURED` from the host (E203, raw output `reference/e203-c6-wifi-mac-*.txt`), base `0x600a4000`, with `MODEM_SYSCON_CLK_CONF1_FORCE_ON` (`0x600a9818`) bits 16:0 set.
The headers publish none of its registers. The board had run vendor Wi-Fi firmware before the test and a chip reset does
not clear this block, so no value found in it is given here: only what our own writes did.

| Function | Where | What was measured |
|---|---|---|
| Transmit slot n (0..7) | `+0xcf0`..`+0xcfc`, each + `0x10` x n | as the C5 (section 7.3) |
| Slot trigger | bit 21 of `+0xcfc` + `0x10` x n | sets bit 23 - n of `+0xcb0` |
| Slot status and clear | `+0xcb0` bits 23:16, clear `+0xcac` | as the C5 |
| Interrupt group 1 | raw `+0xc44`, enable `+0xc40`, masked `+0xc48`, clear `+0xc4c` | as the C5, bit for bit |
| Interrupt group 2 | raw `+0xc30`, enable `+0xc2c`, masked `+0xc34`, clear `+0xc38` | 15 bits (`00007fff`) |
| Other raw-interrupt sources | `+0xde4` (bit 27), `+0xdec` (bit 28) | function unknown |
| Counter | `+0xe28` | reads zero and stands still in download mode |

Unlike the Bluetooth block (section 6.2), this block answers from the host.

**From our own firmware** (`MEASURED`, E206; `fw/poke`, raw output `reference/e206-c6-fw-*.txt`):

| Function | Where | What was measured |
|---|---|---|
| Running timer | `+0xe20` | about 1 MHz by command timing; `+0xe1c` zeroes it (from the host, E203, the block shows no running word) |
| Receive-list base | `+0x084`, 20 bits (plus bits 23:20 kept) | the first write after a reset is copied into `+0x088`; later writes are not |
| Receive-list reset | `+0xc00` bit 4 | zeroes `+0x088` |
| Slot flags | `+0xe4c` bits 27:20 | slot n's third word (`+0xcf8` + `0x10` x n) non-zero clears bit 27 - n; slots 5 to 7 show a 10-bit field in `+0xe44` |
| Eight 20-bit pairs | `+0xd74` + 8 x n -> `+0xd70` + 8 x n | written all ones, the word below reads `000fffff` |
| Other followers | `+0x558`/`+0x55c`, `+0xe80`/`+0xe84`, `+0xc5c` | two pairs where bit 31 moves to the other word; `+0xc5c` changes ten words at once |

**With the PHY receiving** (`MEASURED`, E207; vendor PHY put in receive on channel 1 by ESP-IDF's public RF test calls, no stack):

| Function | Where | What was measured |
|---|---|---|
| Traffic interrupts | `+0xc44` bits 2, 3, 4, 5, 9, 10, 14 | set by themselves within milliseconds of a clear while the PHY receives; never with the PHY idle |
| Receive control | `+0x080` | bits 0 and 29 are strobes (read back zero); bits 31, 30, 28, 27, 11:1 hold |
| Loading the receive list | `+0x070`, `+0x07c`, `+0x080` all ones, base in `+0x084` | the base appears in `+0x088`; any one of the three left out, it does not. No frame was stored: descriptors and buffers unchanged after 3 s |
| Slot configuration | `+0xcf8` + `0x10` x n, bits 11:0 | non-zero: the trigger stays pending (no status, no interrupt 19), also with the PHY receiving |

**Writable bits** (318 words; every other word of the 4 KB block accepts nothing):

| Offset | Writable | Offset | Writable | Offset | Writable | Offset | Writable |
|---|---|---|---|---|---|---|---|
| `+0x000` | `ffffffff` | `+0x190` | `ffffffff` | `+0x414` | `00ffffff` | `+0xc7c` | `ff82ffff` |
| `+0x004` | `ffffffff` | `+0x198` | `ffffffff` | `+0x418` | `00ffffff` | `+0xc80` | `fc3fffff` |
| `+0x008` | `ffffffff` | `+0x19c` | `00000fff` | `+0x41c` | `00ffffff` | `+0xc84` | `ffffffff` |
| `+0x00c` | `ffffffff` | `+0x1a0` | `c000f01f` | `+0x420` | `00ffffff` | `+0xc88` | `00000003` |
| `+0x010` | `ffffffff` | `+0x1a4` | `01ffffff` | `+0x424` | `00ffffff` | `+0xc8c` | `ffffffff` |
| `+0x014` | `ffffffff` | `+0x1a8` | `ffffffff` | `+0x428` | `00ffffff` | `+0xc90` | `3fffffff` |
| `+0x018` | `ffffffff` | `+0x1b0` | `00000fff` | `+0x42c` | `00ffffff` | `+0xc94` | `8000ffff` |
| `+0x01c` | `ffffffff` | `+0x1b8` | `ffffffff` | `+0x430` | `ffffffff` | `+0xc98` | `03fffdff` |
| `+0x020` | `ffe3ffff` | `+0x1c0` | `ffffffff` | `+0x434` | `ffffffff` | `+0xc9c` | `00000003` |
| `+0x024` | `ffffffff` | `+0x1c4` | `00000fff` | `+0x438` | `ffffffff` | `+0xca0` | `3fffffff` |
| `+0x028` | `00ffffff` | `+0x1c8` | `c000f01f` | `+0x43c` | `00ffffff` | `+0xca4` | `000000ff` |
| `+0x02c` | `ffe3ffff` | `+0x1cc` | `01ffffff` | `+0x440` | `00ffffff` | `+0xca8` | `07ff17ff` |
| `+0x030` | `ffffffff` | `+0x1d0` | `ffffffff` | `+0x444` | `00ffffff` | `+0xcb0` | `00ff07ff` |
| `+0x034` | `00ffffff` | `+0x1d8` | `00000fff` | `+0x448` | `ffffffff` | `+0xcb8` | `000007ff` |
| `+0x038` | `007fffff` | `+0x1e0` | `ffffffff` | `+0x44c` | `00ffffff` | `+0xcbc` | `e000001f` |
| `+0x03c` | `00ffffff` | `+0x1e8` | `ffffffff` | `+0x450` | `00ffffff` | `+0xcc8` | `f0c00000` |
| `+0x048` | `00000ffc` | `+0x1ec` | `00000fff` | `+0x454` | `ffffffff` | `+0xccc` | `efdfffff` |
| `+0x04c` | `ffffffff` | `+0x1f0` | `c000f01f` | `+0x458` | `0fffffff` | `+0xcd8` | `f0c00000` |
| `+0x050` | `ffffffff` | `+0x1f4` | `01ffffff` | `+0x468` | `00ffffff` | `+0xcdc` | `efdfffff` |
| `+0x054` | `ffffffff` | `+0x1f8` | `ffffffff` | `+0x46c` | `00ffffff` | `+0xce8` | `f0c00000` |
| `+0x058` | `ffffffff` | `+0x200` | `00000fff` | `+0x470` | `00ffffff` | `+0xcec` | `efdfffff` |
| `+0x05c` | `ffffffff` | `+0x208` | `ffffffff` | `+0x474` | `fc000000` | `+0xcf0` | `ffffffff` |
| `+0x060` | `0001ffff` | `+0x210` | `ffffffff` | `+0x47c` | `0001ffff` | `+0xcf4` | `003ffffe` |
| `+0x064` | `ffffffff` | `+0x214` | `00000fff` | `+0x480` | `ffff8000` | `+0xcf8` | `ffffffff` |
| `+0x068` | `0001ffff` | `+0x218` | `c000f01f` | `+0x484` | `ffffffff` | `+0xcfc` | `ffffffff` |
| `+0x06c` | `ffffffff` | `+0x21c` | `01ffffff` | `+0x488` | `ffffffff` | `+0xd00` | `ffffffff` |
| `+0x070` | `0001ffff` | `+0x220` | `ffffffff` | `+0x48c` | `ffffffff` | `+0xd04` | `003ffffe` |
| `+0x074` | `ffffffff` | `+0x228` | `00000fff` | `+0x490` | `ffffffff` | `+0xd08` | `ffffffff` |
| `+0x078` | `0001ffff` | `+0x230` | `ffffffff` | `+0x494` | `ffffffff` | `+0xd0c` | `ffffffff` |
| `+0x07c` | `100000ff` | `+0x238` | `ffffffff` | `+0x498` | `ffffffff` | `+0xd10` | `ffffffff` |
| `+0x080` | `f8000fff` | `+0x23c` | `00000fff` | `+0x49c` | `ffffffff` | `+0xd14` | `003ffffe` |
| `+0x084` | `00ffffff` | `+0x240` | `c000f01f` | `+0x4a0` | `ffffffff` | `+0xd18` | `ffffffff` |
| `+0x098` | `ffffffff` | `+0x244` | `01ffffff` | `+0x4a4` | `ffffffff` | `+0xd1c` | `ffffffff` |
| `+0x09c` | `0000000c` | `+0x248` | `ffffffff` | `+0x4a8` | `03ffffff` | `+0xd20` | `ffffffff` |
| `+0x0a0` | `ff9fe7ff` | `+0x250` | `00000fff` | `+0x4ac` | `0000ffff` | `+0xd24` | `003ffffe` |
| `+0x0a4` | `fffffff0` | `+0x258` | `ffffffff` | `+0x4b0` | `3fffffff` | `+0xd28` | `ffffffff` |
| `+0x0d8` | `000fffff` | `+0x260` | `ffffffff` | `+0x4b4` | `0fffffff` | `+0xd2c` | `ffffffff` |
| `+0x0dc` | `000fffff` | `+0x264` | `00000fff` | `+0x4b8` | `ffffffff` | `+0xd30` | `ffffffff` |
| `+0x0e0` | `000fffff` | `+0x268` | `c000f01f` | `+0x4bc` | `7fffffff` | `+0xd34` | `003ffffe` |
| `+0x0e4` | `000fffff` | `+0x26c` | `01ffffff` | `+0x4c0` | `00000fff` | `+0xd38` | `ffffffff` |
| `+0x0e8` | `0007ffff` | `+0x270` | `ffffffff` | `+0x54c` | `0000000f` | `+0xd3c` | `ffffffff` |
| `+0x0ec` | `0007ffff` | `+0x278` | `00000fff` | `+0x550` | `8000ffff` | `+0xd40` | `ffffffff` |
| `+0x0f0` | `0007ffff` | `+0x280` | `ffffffff` | `+0x554` | `0000000f` | `+0xd44` | `003ffffe` |
| `+0x0f4` | `0007ffff` | `+0x288` | `ffffffff` | `+0x7f8` | `0fffffff` | `+0xd48` | `ffffffff` |
| `+0x0f8` | `ffff0fff` | `+0x28c` | `00000fff` | `+0x800` | `ffffffff` | `+0xd4c` | `ffffffff` |
| `+0x0fc` | `ffff0fff` | `+0x290` | `c000f01f` | `+0x804` | `ffffffff` | `+0xd50` | `ffffffff` |
| `+0x100` | `ffff0fff` | `+0x294` | `01ffffff` | `+0x808` | `ffffffff` | `+0xd54` | `003ffffe` |
| `+0x104` | `ffff0fff` | `+0x298` | `ffffffff` | `+0x80c` | `ffffffff` | `+0xd58` | `ffffffff` |
| `+0x108` | `0000007f` | `+0x2a0` | `00000fff` | `+0x810` | `ffffffff` | `+0xd5c` | `ffffffff` |
| `+0x10c` | `ffffffff` | `+0x2a8` | `ffffffff` | `+0x814` | `ffffffff` | `+0xd60` | `ffffffff` |
| `+0x110` | `000000ff` | `+0x2b0` | `ffffffff` | `+0x818` | `ffffffff` | `+0xd64` | `003ffffe` |
| `+0x114` | `8ff00000` | `+0x2cc` | `0000003f` | `+0x81c` | `ffffffff` | `+0xd68` | `ffffffff` |
| `+0x118` | `000003ff` | `+0x2d0` | `ffffffff` | `+0x820` | `ffffffff` | `+0xd6c` | `ffffffff` |
| `+0x11c` | `00003fff` | `+0x2d4` | `ffffffff` | `+0x824` | `ffffffff` | `+0xdb0` | `001fffff` |
| `+0x120` | `0002ffff` | `+0x2e0` | `0000ffff` | `+0x828` | `ffffffff` | `+0xdb4` | `007fffff` |
| `+0x124` | `0002ffff` | `+0x2e8` | `0000ffff` | `+0x82c` | `ffffffff` | `+0xdb8` | `007803ff` |
| `+0x128` | `0002ffff` | `+0x2f0` | `0000ffff` | `+0x840` | `000000ff` | `+0xdbc` | `007803ff` |
| `+0x12c` | `0002ffff` | `+0x2f8` | `00000fff` | `+0xbf8` | `0fffffff` | `+0xdc0` | `007803ff` |
| `+0x130` | `0002ffff` | `+0x2fc` | `000000ff` | `+0xc00` | `ffffffff` | `+0xdc4` | `007803ff` |
| `+0x134` | `0002ffff` | `+0x304` | `ffffffff` | `+0xc10` | `ffdc0fff` | `+0xdcc` | `ffffffff` |
| `+0x138` | `0002ffff` | `+0x308` | `00000002` | `+0xc14` | `f9feffff` | `+0xdd0` | `ffffffff` |
| `+0x13c` | `ffffffff` | `+0x318` | `0001fc00` | `+0xc18` | `0000ffff` | `+0xdd4` | `003fffff` |
| `+0x140` | `ffffffff` | `+0x31c` | `0001fc00` | `+0xc1c` | `c0000fff` | `+0xdd8` | `0003ffff` |
| `+0x144` | `ffffffff` | `+0x320` | `0001fc00` | `+0xc20` | `80000fff` | `+0xde0` | `01ffffff` |
| `+0x148` | `ffffffff` | `+0x324` | `0001fc00` | `+0xc24` | `80000fff` | `+0xde8` | `ffffffff` |
| `+0x14c` | `ffffffff` | `+0x328` | `0001fc00` | `+0xc28` | `00007fff` | `+0xdf0` | `ffffffff` |
| `+0x150` | `ffffffff` | `+0x32c` | `0001fc00` | `+0xc2c` | `00007fff` | `+0xdf4` | `00ffffff` |
| `+0x154` | `ffffffff` | `+0x330` | `0001fc00` | `+0xc30` | `00007fff` | `+0xdf8` | `0000fc00` |
| `+0x158` | `ffffffff` | `+0x334` | `0001fc00` | `+0xc3c` | `1fb8ffff` | `+0xe14` | `ffffffff` |
| `+0x15c` | `ffffffff` | `+0x338` | `0001fc00` | `+0xc40` | `1fb8ffff` | `+0xe18` | `007ff800` |
| `+0x160` | `ffffffff` | `+0x33c` | `0001fc00` | `+0xc44` | `1fb8ffff` | `+0xe1c` | `c0000000` |
| `+0x164` | `ffffffff` | `+0x344` | `007f0000` | `+0xc50` | `ffffffff` | `+0xe30` | `000001ff` |
| `+0x168` | `ffffffff` | `+0x34c` | `0001fc00` | `+0xc54` | `7fffffff` | `+0xe58` | `0000003f` |
| `+0x16c` | `ffffffff` | `+0x3a4` | `0000000f` | `+0xc58` | `7fffffff` | `+0xe5c` | `ffffffff` |
| `+0x170` | `ffffffff` | `+0x3f8` | `0fffffff` | `+0xc5c` | `fffffffc` | `+0xe60` | `c000ffff` |
| `+0x174` | `00000fff` | `+0x400` | `ffffffff` | `+0xc60` | `ffffffff` | `+0xe78` | `00000400` |
| `+0x178` | `c000f01f` | `+0x404` | `ffffffff` | `+0xc68` | `000fffff` | `+0xe8c` | `003fc03f` |
| `+0x17c` | `01ffffff` | `+0x408` | `00ffffff` | `+0xc6c` | `000fffff` | `+0xff8` | `0fffffff` |
| `+0x180` | `ffffffff` | `+0x40c` | `00ffffff` | `+0xc70` | `fff0f00f` |  |  |
| `+0x188` | `00000fff` | `+0x410` | `00ffffff` | `+0xc78` | `00ffffff` |  |  |


## 7. ESP32-C5

Host only (E182, raw output `reference/e182-c5-host.txt`). Dual-band chip; the board's application had not left the radio
powered (`PMU_RF_PWC` read `0c000000`).

**Two analog masters.**

| Master | Condition (MEASURED) | Reaches |
|---|---|---|
| Published `LP_I2C_ANA_MST` `0x600b2400` | `LPPERI_CLK_EN` bit 29 set (clear in download mode: without it the busy bit never clears). One `DEVICE_EN` bit set per block, `ANA_CONF1` bit 8 clear, byte read in `I2C0_DATA` | 0x67 (bit 0), 0x66 (5), 0x61 (6), 0x69 (7), 0x6d (8). No RF block under any power bit |
| Modem-side master `0x600af800` (`DR_REG_I2C_ANA_MST_BASE` in the published modem `reg_base.h`; its registers are not described) | `MODEM_LPCON` clock enable and force-on bit 2; `ANA_CONF1` `0x600af81c` with one bit clear; command to `0x600af804` | all of the above and the RF blocks |

| Block | Select bit | C6 | Power bit of `PMU_RF_PWC` (`0x600b0158`) that makes it answer | Registers when first powered by us |
|---|---|---|---|---|
| 0x61 | 8 | 8 | none needed | not listed: read after an application had run |
| 0x63 | 4 | 4 | `XPD_PLL_I2C` (31) | not listed: it may have been left powered by the application |
| 0x66 BBPLL | 7 | 7 | none needed | not listed: read after an application had run |
| 0x67 | 2 | 2 | none needed | not listed: read after an application had run |
| 0x69 | 9 | 9 | none needed | not listed: read after an application had run |
| 0x6a | 6 | 6 | none needed | not listed: read after an application had run |
| 0x6b | 3 | 3 | `XPD_TXRF_I2C` (28) | `00 02 36 bb bb aa aa 00 00 07 18 3c 88 88 4c 80 a8 29 80 06 3d 82` |
| 0x6d | 10 | 10 | none needed | not listed: read after an application had run |
| 0x6e | 11 | not seen | `XPD_TC5G_I2C` (24) | `03 35 77 57 45 03 00 51 77 07 01 00 44 25 22 04 51 07 04 51 07 04 51 07` |

Every select bit the C5 shares with the C6 is the same. Block 0x6e is new and belongs to the 5 GHz side by its power bit.

**Not answering.** No block id answers as 0x62 (the synthesiser on the other chips; select bit 5 on the C6). With all power
bits on, select bits 5 and 12 read `00` for every block id where an empty select reads `ff`: something is on those two selects
and is not responding. `GUESS`: the 2.4 GHz and 5 GHz synthesisers, waiting for a power or reset control not yet found.
`XPD_CKGEN_I2C`, `XPD_RFRX_PBUS`, `XPD_RX5G_I2C` and `XPD_CKGEN5G` made no new block answer.

### 7.1 Open items

### 7.2 Bluetooth register block

`MEASURED` from the host (E199), silicon revision v1.0, download mode.

- **The block is at `0x600a2000`..`0x600a2fff`**, the same place in the modem window as on the S31 (`0x20102000`).
  It reads all zero until `MODEM_SYSCON_CLK_BT_APB_FO` (`0x600a9c08` bit 7) is set; that bit alone is enough.
  `CLK_BTBB_FO` and `CLK_BTMAC_FO` (bits 5 and 6) alone or together show nothing. Unlike the S31, a read without the
  clock returns zero and does not stop the loader.
- **Its first words are the S31's**: `321e0f01 f5787001`. Of the 154 offsets that are non-zero on both chips in the
  parts the S31 capture covers, 74 hold the same value.
- **Three parts**, told apart by their date words and the period at which they repeat:

| Part | Range | Date word | Repeats every | Writable words |
|---|---|---|---|---|
| A | `+0x000`..`+0x1ff`, mirrored up to `+0x7ff` | `0x02412050` at `+0x1fc` | `0x200` | 84 |
| B | `+0x800`..`+0x9ff`, mirrored up to `+0xbff` | `0x02401220` at `+0x908` | `0x200` | 51 |
| C | `+0xc00`..`+0xcff`, mirrored up to `+0xfff` | `0x02411070` at `+0xcf8` | `0x100` | 17 |

- Part A is the counterpart of the C3's block at `0x60011000` (same leading words). Parts B and C have no counterpart
  identified. `GUESS`: one of them is the link layer's core.
- **Nothing counts** with every modem clock on: no word of the block, of `0x600a8400`, `0x600ac000` or `0x600ad000`
  differed between two reads.
- **Side effects of the write test**: `+0x0b0` read `0xa30000a3` afterwards (zero before) and `+0xc3c` read `0x00000003`.

**From our own firmware** (`MEASURED`, E200; `fw/poke` over the chip's USB serial/JTAG port, after ESP-IDF's open-source
`modem_clock_module_enable(PERIPH_BT_MODULE)`):

- **Counters that run** (each 1 KB block of the modem window compared across 100 ms):

| Address | Block | Rate seen |
|---|---|---|
| `0x600ad800` (again at `0x600adc00`) | unnamed; the C6 has its 1 MHz timer at `0x600ad000` | about 1.2 million counts in the 100 ms window plus command time |
| `0x600a4e28` | Wi-Fi MAC block `+0xe28` (the S31's MAC timer is at `+0xe2c`) | about the same |
| `0x600a30bc` | `IEEE802154_REG_BASE` `+0x0bc` | 160 counts |
| `0x600af480` (again every `0x100`) | `MODEM_LPCON` area | about 95 000 counts |

  Exact rates have not been timed against the host on this chip. Nothing in the Bluetooth block counts.
- **Couplings**: each of 3686 writable bits of parts A, B and C toggled alone. Eight effects, six of them the C6's:
  `+0x058` bit 0 (`+0x06c` bits 19:16 and part C `+0xc38` bit 31), `+0x058` bit 1 (`+0x070` bit 3 clears), `+0x084`
  bits 5, 10, 12 (the same bit of `+0x08c`), `+0x0fc` bits 23, 24 (`+0x080` bits 11, 12). The C5 and the C6 therefore
  share this block's design.
- **The vendor PHY bring-up for Bluetooth returns** when called alone after the clock step. With the radio on, the same
  four counters run and no word of the Bluetooth block changes by itself.

Registers of each part that hold or accept a value (each written all ones, all zeros, restored):

**Part A**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x000` | `0x321e0f01` | `0xffffffff` | 31:0 |
| `+0x004` | `0xf5787001` | `0xffff7fef` | 31:16, 14:5, 3:0 |
| `+0x008` | `0x00000000` | `0xe003ffff` | 31:29, 17:0 |
| `+0x00c` | `0x0199a1a8` | `0xfffffffd` | 31:2, 0 |
| `+0x010` | `0x3f0067e1` | `0xffe1ffff` | 31:21, 16:0 |
| `+0x014` | `0x00180010` | `0x00ff00ff` | 23:16, 7:0 |
| `+0x018` | `0x16102801` | `0xffffffff` | 31:0 |
| `+0x01c` | `0x00001100` | `0x00003fe0` | 13:5 |
| `+0x020` | `0x00000051` | `0x0000007f` | 6:0 |
| `+0x024` | `0x287d8a9e` | `0xffffffff` | 31:0 |
| `+0x028` | `0x00133444` | `0x00ffffff` | 23:0 |
| `+0x02c` | `0xc6e6e789` | `0xffffffff` | 31:0 |
| `+0x030` | `0x15086143` | `0xffffffff` | 31:0 |
| `+0x034` | `0x50665665` | `0xffffffff` | 31:0 |
| `+0x038` | `0x56200000` | `0x7fffffff` | 30:0 |
| `+0x03c` | `0x64664555` | `0xffffffff` | 31:0 |
| `+0x040` | `0x62800002` | `0xffffffff` | 31:0 |
| `+0x044` | `0x81a4a4a4` | `0xffffffff` | 31:0 |
| `+0x048` | `0x540c00a4` | `0x7ffc00ff` | 30:18, 7:0 |
| `+0x04c` | `0x73390206` | `0xffffffff` | 31:0 |
| `+0x050` | `0x54de0000` | `0xffffffff` | 31:0 |
| `+0x054` | `0x81f47d14` | `0xffff7fff` | 31:16, 14:0 |
| `+0x058` | `0x1b00c3bc` | `0xfff0ffff` | 31:20, 15:0 |
| `+0x05c` | `0x20000000` | `0xffc00000` | 31:22 |
| `+0x060` | `0x10208280` | `0xffffffc0` | 31:6 |
| `+0x064` | `0x0c518608` | `0xfffffffc` | 31:2 |
| `+0x068` | `0x04d9e060` | `0xfffff7f0` | 31:12, 10:4 |
| `+0x06c` | `0x00004000` | `0x00000000` | none |
| `+0x070` | `0x0000000a` | `0x00000000` | none |
| `+0x078` | `0x8e89bed6` | `0x00000000` | none |
| `+0x084` | `0x00000000` | `0x000fffff` | 19:0 |
| `+0x088` | `0x00001420` | `0x00000000` | none |
| `+0x094` | `0x80000000` | `0x80000000` | 31 |
| `+0x098` | `0x00000000` | `0xffff8000` | 31:15 |
| `+0x0a4` | `0xf4830300` | `0xffffffc0` | 31:6 |
| `+0x0a8` | `0xfac10000` | `0xffff0000` | 31:16 |
| `+0x0ac` | `0x00000000` | `0xfff00000` | 31:20 |
| `+0x0b0` | `0xa30000a3` | `0x00000000` | none |
| `+0x0b4` | `0x00000000` | `0x00000001` | 0 |
| `+0x0b8` | `0x0b834fb1` | `0xffffffff` | 31:0 |
| `+0x0bc` | `0xc60f4000` | `0xffffc000` | 31:14 |
| `+0x0c0` | `0x00000001` | `0x003fffff` | 21:0 |
| `+0x0c4` | `0x1d07e2c4` | `0xffffffff` | 31:0 |
| `+0x0c8` | `0x00000008` | `0x000000ff` | 7:0 |
| `+0x0d4` | `0x20000000` | `0x01e00000` | 24:21 |
| `+0x0dc` | `0x02000000` | `0xffffe000` | 31:13 |
| `+0x0e0` | `0x000428b8` | `0xfffffffc` | 31:2 |
| `+0x0e4` | `0x4db1ec60` | `0xfffffffc` | 31:2 |
| `+0x0e8` | `0x9cd9c000` | `0xfffffc00` | 31:10 |
| `+0x0ec` | `0xec5f1c00` | `0xfffffc00` | 31:10 |
| `+0x0f0` | `0x000e6900` | `0xffffff00` | 31:8 |
| `+0x0f4` | `0x962d3f8f` | `0xffffffff` | 31:0 |
| `+0x0f8` | `0x8234f0c0` | `0xffffffe0` | 31:5 |
| `+0x0fc` | `0x8c0000a6` | `0xffff80ff` | 31:15, 7:0 |
| `+0x100` | `0x517857c0` | `0xffffffc0` | 31:6 |
| `+0x104` | `0x08080000` | `0xffffc000` | 31:14 |
| `+0x108` | `0x08080000` | `0xffffc000` | 31:14 |
| `+0x10c` | `0x00000000` | `0xfffff840` | 31:11, 6 |
| `+0x114` | `0x008aa680` | `0x0fffffff` | 27:0 |
| `+0x118` | `0x80000000` | `0xffffe000` | 31:13 |
| `+0x11c` | `0x00c35000` | `0xffffff00` | 31:8 |
| `+0x120` | `0xff3caf00` | `0xffffff00` | 31:8 |
| `+0x124` | `0x00240680` | `0xffffffc0` | 31:6 |
| `+0x128` | `0x14140909` | `0xffffffff` | 31:0 |
| `+0x12c` | `0x05050e0e` | `0xffffffff` | 31:0 |
| `+0x130` | `0x00000001` | `0xffffffff` | 31:0 |
| `+0x134` | `0x00020003` | `0xffffffff` | 31:0 |
| `+0x138` | `0x00040005` | `0xffffffff` | 31:0 |
| `+0x13c` | `0x00060007` | `0xffffffff` | 31:0 |
| `+0x140` | `0x00080009` | `0xffffffff` | 31:0 |
| `+0x144` | `0x000a000b` | `0xffffffff` | 31:0 |
| `+0x148` | `0x000c000d` | `0xffffffff` | 31:0 |
| `+0x14c` | `0x000e000f` | `0xffffffff` | 31:0 |
| `+0x150` | `0x80080000` | `0xffff8000` | 31:15 |
| `+0x154` | `0x0e040c04` | `0xffffffff` | 31:0 |
| `+0x158` | `0x05050c09` | `0xffffffff` | 31:0 |
| `+0x15c` | `0x04cce808` | `0xfffffff8` | 31:3 |
| `+0x160` | `0x0c040904` | `0xffffffff` | 31:0 |
| `+0x164` | `0x48040000` | `0xfc0fc00f` | 31:26, 19:14, 3:0 |
| `+0x168` | `0xff000000` | `0x00000000` | none |
| `+0x16c` | `0x7f7f8080` | `0x00000000` | none |
| `+0x170` | `0x00040000` | `0xffffffff` | 31:0 |
| `+0x174` | `0x0ea60000` | `0xfffffb00` | 31:11, 9:8 |
| `+0x178` | `0x01770000` | `0xfffff000` | 31:12 |
| `+0x17c` | `0x000007f0` | `0x00000000` | none |
| `+0x180` | `0x12a20141` | `0xfffffffd` | 31:2, 0 |
| `+0x184` | `0x00000000` | `0xffffc000` | 31:14 |
| `+0x188` | `0x000000aa` | `0x000000ff` | 7:0 |
| `+0x1c0` | `0x04000100` | `0xffffff00` | 31:8 |
| `+0x1c4` | `0x0c100000` | `0xfff80000` | 31:19 |
| `+0x1c8` | `0x01884040` | `0x01ffffff` | 24:0 |
| `+0x1fc` | `0x02412050` | `0x3fffffff` | 29:0 |

**Part B**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x800` | `0x000edfff` | `0x000fffff` | 19:0 |
| `+0x804` | `0x10060201` | `0xffffffff` | 31:0 |
| `+0x808` | `0x00804020` | `0x00ffffff` | 23:0 |
| `+0x820` | `0x000000ed` | `0x200001ff` | 29, 8:0 |
| `+0x824` | `0x00608101` | `0x0fffffff` | 27:0 |
| `+0x828` | `0x00600012` | `0x0fffffff` | 27:0 |
| `+0x82c` | `0x59038045` | `0xffff8fff` | 31:15, 11:0 |
| `+0x840` | `0x303a804c` | `0xffbfe07f` | 31:23, 21:13, 6:0 |
| `+0x844` | `0x00000c99` | `0x1fffffff` | 28:0 |
| `+0x848` | `0x60600000` | `0xffff0000` | 31:16 |
| `+0x84c` | `0x08700800` | `0xffffffff` | 31:0 |
| `+0x850` | `0x00194000` | `0x0fffc000` | 27:14 |
| `+0x854` | `0x32000109` | `0x3ffc01fd` | 29:18, 8:2, 0 |
| `+0x858` | `0x10203040` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0x85c` | `0x08112727` | `0x7f7f7f7f` | 30:24, 22:16, 14:8, 6:0 |
| `+0x860` | `0x2bd8c4c9` | `0xffffffff` | 31:0 |
| `+0x864` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x868` | `0x60603ab4` | `0xffff7fff` | 31:16, 14:0 |
| `+0x86c` | `0x0f000000` | `0xff000000` | 31:24 |
| `+0x880` | `0x224211f0` | `0xffffffff` | 31:0 |
| `+0x884` | `0xf4000000` | `0xff000000` | 31:24 |
| `+0x888` | `0xc0040000` | `0xe0040000` | 31:29, 18 |
| `+0x88c` | `0x3f800000` | `0x3ff00000` | 29:20 |
| `+0x894` | `0x00750000` | `0x007fc000` | 22:14 |
| `+0x898` | `0x3a8019d4` | `0x3fffffff` | 29:0 |
| `+0x8a0` | `0x249c2001` | `0x3fffffff` | 29:0 |
| `+0x8a8` | `0x00003887` | `0x0001ffff` | 16:0 |
| `+0x8ac` | `0x00e2ab48` | `0x00ffffff` | 23:0 |
| `+0x8b0` | `0xea630007` | `0xffffe7ff` | 31:13, 10:0 |
| `+0x8b4` | `0xe3001500` | `0xff803f00` | 31:23, 13:8 |
| `+0x8b8` | `0x00088740` | `0x000fffc0` | 19:6 |
| `+0x8bc` | `0x800000a0` | `0x800001e0` | 31, 8:5 |
| `+0x8c0` | `0x9c752940` | `0xffffffe0` | 31:5 |
| `+0x8c4` | `0x9ca7bc00` | `0xfffffc00` | 31:10 |
| `+0x8c8` | `0xfdb4deb0` | `0xfffffff0` | 31:4 |
| `+0x8cc` | `0xa0f141e0` | `0xfffffff0` | 31:4 |
| `+0x8d0` | `0x3c74e140` | `0xfffffff0` | 31:4 |
| `+0x8d4` | `0x2609c420` | `0xffffffe0` | 31:5 |
| `+0x8d8` | `0xf0000000` | `0xf0000000` | 31:28 |
| `+0x8dc` | `0xfd540000` | `0xfffe0000` | 31:17 |
| `+0x8e0` | `0x140e0e0f` | `0xffffffff` | 31:0 |
| `+0x8e4` | `0x1eecf2f2` | `0xffffffff` | 31:0 |
| `+0x8e8` | `0xf1e20c00` | `0xfffffc00` | 31:10 |
| `+0x8ec` | `0x2d28d3d8` | `0xffffffff` | 31:0 |
| `+0x8f0` | `0xa6a641c0` | `0xffffffc0` | 31:6 |
| `+0x8f4` | `0x42885180` | `0xffffff80` | 31:7 |
| `+0x8f8` | `0x30580c30` | `0xfffffffc` | 31:2 |
| `+0x8fc` | `0x00800000` | `0x00800000` | 23 |
| `+0x900` | `0x6668a000` | `0xfffff000` | 31:12 |
| `+0x904` | `0x00000000` | `0xfffffffc` | 31:2 |
| `+0x908` | `0x02401220` | `0x1fffffff` | 28:0 |

**Part C**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0xc00` | `0x0052e008` | `0xfffff03f` | 31:12, 5:0 |
| `+0xc04` | `0x0bb84684` | `0xfffffffc` | 31:2 |
| `+0xc08` | `0x17700bb8` | `0xffffffff` | 31:0 |
| `+0xc0c` | `0x5a1e7200` | `0xffffff1f` | 31:8, 4:0 |
| `+0xc10` | `0xf254d143` | `0xffffffff` | 31:0 |
| `+0xc14` | `0x767b0000` | `0xfffffffe` | 31:1 |
| `+0xc18` | `0xfc0007a6` | `0xffffffff` | 31:0 |
| `+0xc1c` | `0x9bea0000` | `0x9fffffff` | 31, 28:0 |
| `+0xc20` | `0x07a12000` | `0xffffff00` | 31:8 |
| `+0xc24` | `0xf85edf00` | `0xffffff00` | 31:8 |
| `+0xc28` | `0xda620000` | `0xdfffffff` | 31:30, 28:0 |
| `+0xc2c` | `0x07a120f1` | `0xffffffff` | 31:0 |
| `+0xc30` | `0xf85edfa3` | `0xffffffff` | 31:0 |
| `+0xc34` | `0x7e1fda00` | `0xffffff00` | 31:8 |
| `+0xc38` | `0x0001e001` | `0x00000000` | none |
| `+0xc3c` | `0x00000003` | `0x00000000` | none |
| `+0xc44` | `0x00000000` | `0xffff0000` | 31:16 |
| `+0xc48` | `0x28600000` | `0xffe00000` | 31:21 |
| `+0xcf8` | `0x02411070` | `0x1fffffff` | 28:0 |

The synthesiser blocks (see above); defaults versus first-powered values (the blocks were powered once, not cycled);
writable bits; every memory-mapped radio block (addresses not published). The released
simulator has no C5. The board was left with `LPPERI_CLK_EN` bit 29 set; `PMU_RF_PWC` was written back to `0c000000`.

### 7.3 Wi-Fi MAC block

`MEASURED` from the host (E202, raw output `reference/e202-c5-wifi-mac-*.txt`), base `0x600a4000`, with `MODEM_SYSCON_CLK_CONF_FORCE_ON` (`0x600a9c08`) bits 2:0 set.
The headers publish none of its registers. The board had run vendor Wi-Fi firmware before the test and a chip reset does
not clear this block, so no value found in it is given here: only what our own writes did.

| Function | Where | What was measured |
|---|---|---|
| Transmit slot n (0..7) | four words `+0xcf0`, `+0xcf4`, `+0xcf8`, `+0xcfc`, each + `0x10` x n | masks `ffffffff`, `003ffffe`, `ffffffff`, `efdfffff`: the S31's slot (section 8.2) 4 bytes lower |
| Slot trigger | bit 21 of `+0xcfc` + `0x10` x n | sets bit 23 - n of `+0xcb0`; no other bit of the word does |
| Slot status and clear | `+0xcb0` bits 23:16, clear `+0xcac` | writing the set bits to `+0xcac` clears them; `+0xcb4` does not |
| Interrupt group 1 | raw `+0xc44`, enable `+0xc40`, masked `+0xc48`, clear `+0xc4c` | `1fb8ffff` writable; masked = raw AND enable; bit 19 is raised by a slot trigger and cleared through `+0xc4c` only |
| Interrupt group 2 | raw `+0xc30`, enable `+0xc2c`, masked `+0xc34`, clear `+0xc38` | 16 bits |
| Other raw-interrupt sources | `+0xc54` (bit 26), `+0xc5c` (bit 3), `+0xdec` (bit 27), `+0xdf4` (bit 28) | written all ones; function unknown |
| Running counter | `+0xe28` | changes between two reads in download mode (the S31's `+0xe2c`, 1 MHz there; rate not measured here) |

Against the S31: 322 writable words sit at the same offset; from about `+0xc9c` up, the C5's word at X is the S31's word at X + 4. What is known about the S31's slot words (section 8.2: the length-like field, the pending behaviour) has not been repeated on the C5.

**From our own firmware** (`MEASURED`, E206; `fw/poke`, raw output `reference/e206-c5-fw-*.txt`):

| Function | Where | What was measured |
|---|---|---|
| Running timer | `+0xe28` | about 1 MHz by command timing; `+0xe24` zeroes it |
| Receive-list base | `+0x084`, 20 bits | every write is mirrored in `+0x090`; `+0x088` did not load (the C6's does) |
| Receive-list reset | `+0xc00` bit 4 | zeroes `+0x090`, and the whole word written all ones cleared the pointer words earlier firmware had left |
| Slot flags | `+0xe54` bits 27:20 | as the C6's `+0xe4c`; the 10-bit fields are in `+0xe4c` |
| Eight 20-bit pairs | `+0xd74` + 8 x n -> `+0xd70` + 8 x n | as the C6 |
| Other followers | `+0x56c`/`+0x570`, `+0xe88`/`+0xe8c`, `+0xc5c`, `+0x35c` | as the C6, 4 to 8 bytes higher; `+0x35c` moves three counters at `+0xe40` |

**Slot configuration** (`MEASURED`, E207): bits 11:0 of `+0xcf8` + `0x10` x n, any one set, make the trigger stay pending (no status bit, no interrupt 19) for at least 1 s, with or without the vendor PHY enabled; bits 27:24 clear the slot's flag; no other bit of the slot's words changes what a trigger does.

**Writable bits** (337 words; every other word of the 4 KB block accepts nothing):

| Offset | Writable | Offset | Writable | Offset | Writable | Offset | Writable |
|---|---|---|---|---|---|---|---|
| `+0x000` | `ffffffff` | `+0x1ac` | `00000fff` | `+0x440` | `3fffffff` | `+0xca8` | `07ff17ff` |
| `+0x004` | `ffffffff` | `+0x1b4` | `ffffffff` | `+0x444` | `3fffffff` | `+0xcb0` | `00ff07ff` |
| `+0x008` | `ffffffff` | `+0x1bc` | `ffffffff` | `+0x448` | `3fffffff` | `+0xcb8` | `000007ff` |
| `+0x00c` | `ffffffff` | `+0x1c0` | `c000f01b` | `+0x44c` | `00ffffff` | `+0xcbc` | `e000001f` |
| `+0x010` | `ffffffff` | `+0x1c4` | `01ffffff` | `+0x450` | `00ffffff` | `+0xcc8` | `f0c00000` |
| `+0x014` | `ffffffff` | `+0x1c8` | `ffffffff` | `+0x454` | `ffffffff` | `+0xccc` | `efdfffff` |
| `+0x018` | `ffffffff` | `+0x1d0` | `00000fff` | `+0x458` | `00ffffff` | `+0xcd8` | `f0c00000` |
| `+0x01c` | `ffffffff` | `+0x1d8` | `ffffffff` | `+0x45c` | `00ffffff` | `+0xcdc` | `efdfffff` |
| `+0x020` | `ffe7ffff` | `+0x1e0` | `ffffffff` | `+0x460` | `ffffffff` | `+0xce4` | `00000004` |
| `+0x024` | `ffffffff` | `+0x1e4` | `c000f01b` | `+0x464` | `07ffffff` | `+0xce8` | `f0c00000` |
| `+0x028` | `00ffffff` | `+0x1e8` | `01ffffff` | `+0x474` | `00ffffff` | `+0xcec` | `efdfffff` |
| `+0x02c` | `ffe3ffff` | `+0x1ec` | `ffffffff` | `+0x478` | `00ffffff` | `+0xcf0` | `ffffffff` |
| `+0x030` | `ffffffff` | `+0x1f4` | `00000fff` | `+0x47c` | `00ffffff` | `+0xcf4` | `003ffffe` |
| `+0x034` | `00ffffff` | `+0x1fc` | `ffffffff` | `+0x480` | `fc000000` | `+0xcf8` | `ffffffff` |
| `+0x038` | `007fffff` | `+0x204` | `ffffffff` | `+0x488` | `003fffff` | `+0xcfc` | `ffffffff` |
| `+0x03c` | `00ffffff` | `+0x208` | `c000f01b` | `+0x48c` | `ffffffff` | `+0xd00` | `ffffffff` |
| `+0x048` | `00001ffe` | `+0x20c` | `01ffffff` | `+0x490` | `fffc0000` | `+0xd04` | `003ffffe` |
| `+0x04c` | `ffffffff` | `+0x210` | `ffffffff` | `+0x494` | `ffff8000` | `+0xd08` | `ffffffff` |
| `+0x050` | `ffffffff` | `+0x218` | `00000fff` | `+0x498` | `ffffffff` | `+0xd0c` | `ffffffff` |
| `+0x054` | `ffffffff` | `+0x220` | `ffffffff` | `+0x49c` | `ffffffff` | `+0xd10` | `ffffffff` |
| `+0x058` | `ffffffff` | `+0x228` | `ffffffff` | `+0x4a0` | `ffffffff` | `+0xd14` | `003ffffe` |
| `+0x05c` | `ffffffff` | `+0x22c` | `c000f01b` | `+0x4a4` | `ffffffff` | `+0xd18` | `ffffffff` |
| `+0x060` | `0001ffff` | `+0x230` | `01ffffff` | `+0x4a8` | `ffffffff` | `+0xd1c` | `ffffffff` |
| `+0x064` | `ffffffff` | `+0x234` | `ffffffff` | `+0x4ac` | `ffffffff` | `+0xd20` | `ffffffff` |
| `+0x068` | `0001ffff` | `+0x23c` | `00000fff` | `+0x4b0` | `ffffffff` | `+0xd24` | `003ffffe` |
| `+0x06c` | `ffffffff` | `+0x244` | `ffffffff` | `+0x4b4` | `ffffffff` | `+0xd28` | `ffffffff` |
| `+0x070` | `0001ffff` | `+0x24c` | `ffffffff` | `+0x4b8` | `ffffffff` | `+0xd2c` | `ffffffff` |
| `+0x074` | `ffffffff` | `+0x250` | `c000f01b` | `+0x4bc` | `03ffffff` | `+0xd30` | `ffffffff` |
| `+0x078` | `0001ffff` | `+0x254` | `01ffffff` | `+0x4c0` | `0000ffff` | `+0xd34` | `003ffffe` |
| `+0x07c` | `100000ff` | `+0x258` | `ffffffff` | `+0x4c4` | `3fffffff` | `+0xd38` | `ffffffff` |
| `+0x080` | `f803f7fe` | `+0x260` | `00000fff` | `+0x4c8` | `0fffffff` | `+0xd3c` | `ffffffff` |
| `+0x084` | `00ffffff` | `+0x268` | `ffffffff` | `+0x4cc` | `ffffffff` | `+0xd40` | `ffffffff` |
| `+0x098` | `ffffffff` | `+0x270` | `ffffffff` | `+0x4d0` | `7fffffff` | `+0xd44` | `003ffffe` |
| `+0x09c` | `0000000c` | `+0x274` | `c000f01b` | `+0x4d4` | `00000fff` | `+0xd48` | `ffffffff` |
| `+0x0a0` | `ff9fe7ff` | `+0x278` | `01ffffff` | `+0x560` | `0000000f` | `+0xd4c` | `ffffffff` |
| `+0x0a4` | `fffffff8` | `+0x27c` | `ffffffff` | `+0x564` | `8000ffff` | `+0xd50` | `ffffffff` |
| `+0x0d8` | `000fffff` | `+0x284` | `00000fff` | `+0x568` | `0000003f` | `+0xd54` | `003ffffe` |
| `+0x0dc` | `000fffff` | `+0x28c` | `ffffffff` | `+0x7f8` | `0fffffff` | `+0xd58` | `ffffffff` |
| `+0x0e0` | `000fffff` | `+0x294` | `ffffffff` | `+0x800` | `ffffffff` | `+0xd5c` | `ffffffff` |
| `+0x0e4` | `000fffff` | `+0x2b0` | `0000007f` | `+0x804` | `ffffffff` | `+0xd60` | `ffffffff` |
| `+0x0e8` | `07ffffff` | `+0x2b4` | `ffffffff` | `+0x808` | `ffffffff` | `+0xd64` | `003ffffe` |
| `+0x0ec` | `07ffffff` | `+0x2b8` | `ffffffff` | `+0x80c` | `ffffffff` | `+0xd68` | `ffffffff` |
| `+0x0f0` | `07ffffff` | `+0x2bc` | `3fffffff` | `+0x810` | `ffffffff` | `+0xd6c` | `ffffffff` |
| `+0x0f4` | `07ffffff` | `+0x2c0` | `000000fc` | `+0x814` | `ffffffff` | `+0xdb0` | `001fffff` |
| `+0x0f8` | `0000ffff` | `+0x2c8` | `0000ffff` | `+0x818` | `ffffffff` | `+0xdb4` | `007fffff` |
| `+0x0fc` | `ffff0fff` | `+0x2d0` | `0000ffff` | `+0x81c` | `ffffffff` | `+0xdb8` | `007803ff` |
| `+0x100` | `ffff0fff` | `+0x2d8` | `0000ffff` | `+0x820` | `ffffffff` | `+0xdbc` | `007803ff` |
| `+0x104` | `ffff0fff` | `+0x2e0` | `0000ffff` | `+0x824` | `ffffffff` | `+0xdc0` | `007803ff` |
| `+0x108` | `ffff0fff` | `+0x2e8` | `0000ffff` | `+0x828` | `ffffffff` | `+0xdc4` | `007803ff` |
| `+0x10c` | `00000001` | `+0x2f0` | `0000ffff` | `+0x82c` | `ffffffff` | `+0xdcc` | `ffffffff` |
| `+0x110` | `ffffffff` | `+0x2f8` | `00000fff` | `+0x840` | `000000ff` | `+0xdd0` | `ffffffff` |
| `+0x114` | `000000ff` | `+0x2fc` | `000000ff` | `+0xbf8` | `0fffffff` | `+0xdd4` | `003fffff` |
| `+0x118` | `8ff00000` | `+0x304` | `ffffffff` | `+0xc00` | `ffffffff` | `+0xdd8` | `0003ffff` |
| `+0x11c` | `00003e7f` | `+0x308` | `00000002` | `+0xc10` | `ffdc0fff` | `+0xde0` | `ffffffff` |
| `+0x120` | `00003fff` | `+0x318` | `0003fc00` | `+0xc14` | `f9feffff` | `+0xde4` | `fffff801` |
| `+0x124` | `0002ffff` | `+0x31c` | `0003fc00` | `+0xc18` | `0000ffff` | `+0xde8` | `0fc03fff` |
| `+0x128` | `0002ffff` | `+0x320` | `0003fc00` | `+0xc1c` | `c0000fff` | `+0xdf0` | `ffffffff` |
| `+0x12c` | `0002ffff` | `+0x324` | `0003fc00` | `+0xc20` | `80000fff` | `+0xdf8` | `ffffffff` |
| `+0x130` | `0002ffff` | `+0x328` | `0003fc00` | `+0xc24` | `80000fff` | `+0xdfc` | `00ffffff` |
| `+0x134` | `0002ffff` | `+0x32c` | `0003fc00` | `+0xc28` | `0000ffff` | `+0xe00` | `0000fc00` |
| `+0x138` | `0002ffff` | `+0x330` | `0003fc00` | `+0xc2c` | `0000ffff` | `+0xe1c` | `ffffffff` |
| `+0x13c` | `0002ffff` | `+0x334` | `0003fc00` | `+0xc30` | `0000ffff` | `+0xe20` | `007ff800` |
| `+0x140` | `ffffffff` | `+0x338` | `0003fc00` | `+0xc3c` | `1fb8ffff` | `+0xe24` | `c0000000` |
| `+0x144` | `ffffffff` | `+0x33c` | `0003fc00` | `+0xc40` | `1fb8ffff` | `+0xe28` | `00000218` |
| `+0x148` | `ffffffff` | `+0x348` | `00ff0000` | `+0xc44` | `1fb8ffff` | `+0xe38` | `000001ff` |
| `+0x14c` | `ffffffff` | `+0x350` | `0003fc00` | `+0xc50` | `ffffffff` | `+0xe60` | `0000ffff` |
| `+0x150` | `ffffffff` | `+0x354` | `0003fc00` | `+0xc54` | `7fffffff` | `+0xe64` | `ffffffff` |
| `+0x154` | `ffffffff` | `+0x3b0` | `0000003f` | `+0xc58` | `7fffffff` | `+0xe68` | `c000ffff` |
| `+0x158` | `ffffffff` | `+0x3f8` | `0fffffff` | `+0xc5c` | `fffffffc` | `+0xe80` | `00000400` |
| `+0x15c` | `ffffffff` | `+0x400` | `ffffffff` | `+0xc60` | `ffffffff` | `+0xe94` | `003fc03f` |
| `+0x160` | `ffffffff` | `+0x404` | `ffffffff` | `+0xc68` | `000fffff` | `+0xe98` | `ffffffff` |
| `+0x164` | `ffffffff` | `+0x408` | `00ffffff` | `+0xc6c` | `000fffff` | `+0xe9c` | `000001f1` |
| `+0x168` | `ffffffff` | `+0x40c` | `00ffffff` | `+0xc70` | `fff00000` | `+0xea0` | `c000f3fb` |
| `+0x16c` | `ffffffff` | `+0x410` | `00ffffff` | `+0xc78` | `1fffffff` | `+0xea4` | `01ffffff` |
| `+0x170` | `ffffffff` | `+0x414` | `00ffffff` | `+0xc7c` | `ff86ffff` | `+0xea8` | `ffffffff` |
| `+0x174` | `ffffffff` | `+0x418` | `00ffffff` | `+0xc80` | `fc1fffff` | `+0xeac` | `00000fff` |
| `+0x178` | `c000f01b` | `+0x41c` | `00ffffff` | `+0xc84` | `ffffffff` | `+0xeb0` | `ffffffff` |
| `+0x17c` | `01ffffff` | `+0x420` | `00ffffff` | `+0xc88` | `00020003` | `+0xeb4` | `ffffffff` |
| `+0x180` | `ffffffff` | `+0x424` | `00ffffff` | `+0xc8c` | `ffffffff` | `+0xeb8` | `01ffffff` |
| `+0x188` | `00000fff` | `+0x428` | `00ffffff` | `+0xc90` | `3fffffff` | `+0xebc` | `3fffffff` |
| `+0x190` | `ffffffff` | `+0x42c` | `00ffffff` | `+0xc94` | `8000ffff` | `+0xec0` | `ffffffff` |
| `+0x198` | `ffffffff` | `+0x430` | `ffffffff` | `+0xc98` | `03ffffff` | `+0xff8` | `0fffffff` |
| `+0x19c` | `c000f01b` | `+0x434` | `ffffffff` | `+0xc9c` | `00000003` |  |  |
| `+0x1a0` | `01ffffff` | `+0x438` | `ffffffff` | `+0xca0` | `3fffffff` |  |  |
| `+0x1a4` | `ffffffff` | `+0x43c` | `3fffffff` | `+0xca4` | `000000ff` |  |  |


## 8. ESP32-S31

Host only (E183, raw output `reference/e183-s31-host.txt`), over the Korvo-1's UART bridge. Silicon revision v0.0. The RF
power word read zero as found, so the values below are what the blocks hold when first powered; a power cycle of the blocks
gave the same bytes.

**Two analog masters, as on the C5.** The published `LP_I2C_ANA_MST` (`0x20813000`) completes transactions without any clock
step. The modem-side master is at `0x2010f800` (`MODEM_LPCON` + `0x800`, the same offset as on the C6 and C5; the base is
published as `DR_REG_I2C_ANA_MST_BASE`, its registers are not) and reads zero until `MODEM_LPCON_CLK_CONF_FORCE_ON` bit 2 is set. Blocks answer through its second command
word (`0x2010f804`), `ANA_CONF1` `0x2010f81c` written with one bit clear.

| Block | Select bit | C6 / C5 | Power bit of `PMU_RF_PWC` (`0x20704184`) | Registers when first powered |
|---|---|---|---|---|
| 0x61 | 8 | 8 | none needed | `1f 02 08 49 5c 00 80 2f 33 7f 20` |
| 0x62 | 5 | 5 | bit 16 | `70 00 60 61 ac 40 00 03 00 f0 a0 24 02 10 89 30 00 3f 40 1f 1f` |
| 0x63 | 4 | 4 | bit 16 | `5b ab 00 3b f3 33 22` |
| 0x66 BBPLL | 7 | 7 | none needed | `18 25 50 08 63 80 63 00 c2 96 03` |
| 0x67 | 2 | 2 | none needed | `00 00 2a f4 10 10 ... 10 1e 1e ... 1e`: the C3's power-on bytes |
| 0x6a | 6 | 6 | none needed | `77 77 1a 07` |
| 0x6b | 3 | 3 | bit 18 | `00 02 36 bb bb aa aa 00 00 07 18 3c 88 88 4c 80 a8 29 80 06 1d 82` |
| 0x6d | 15 | 10 | none needed | `f0 04 80 04 98 18 98 18 1f 0f 00 04 16 4e 80` |

`PMU_RF_PWC` is published as one 16-bit field (`XPD_RF_CIRCUIT`, bits 31 to 16) with no bit names. Set one at a time: bit 16
makes 0x62 and 0x63 answer, bit 18 makes 0x6b answer, the other fourteen make no block answer: every block id `0x60`..`0x6f` was read under every select with all sixteen bits set, and with each bit alone (E188). An unpowered block
reads `00`, not `ff`. Block 0x69 did not answer on any select.

Writable bits, written `ff` then `00` and restored:

| Block | Fully writable | Not writable |
|---|---|---|
| 0x62 | registers 0 to 4, 8 to 11, 13, 15 | 5, 6, 7, 12, 14: status; they move while other registers of the block are written |
| 0x63 | 0 to 6 | 7 |
| 0x6b | 1 to 15 | 0 |

Register counts: 0x62, 0x63, 0x6b repeat every 32. Registers 16 to 20 of 0x62 and 16 to 21 of 0x6b were not write-tested.

#### Registers bit by bit, and what each bit moves

`MEASURED` from the host (E186), power bits 16 and 18 set, every modem clock on. Each register was inverted, then each
bit changed alone; an effect is listed only when the other register read the new value on three reads with the bit
changed and the old value on three reads before and three after. `a→b` is the other register's byte. Observed: every
register of 0x61, 0x62, 0x63, 0x66, 0x6a, 0x6b, 0x6d and the first 64 words of `0x2010a000` and `0x20102000`.
No bit moved a register outside 0x62, 0x63 and 0x6b, and none moved a memory-mapped word.

**Block 0x62**

| Reg | Default | Bits 7..0 | Writable bits | Effect of changing one bit |
|---|---|---|---|---|
| 0 | `70` | `0111 0000` | `ff` | [5] 1→0: `62.5` 3c→00, `62.6` 00→20, `62.7` 03→04, `62.12` 02→0a, `62.18` 40→00 |
| 1 | `00` | `0000 0000` | `ff` | none seen |
| 2 | `60` | `0110 0000` | `ff` | none seen |
| 3 | `61` | `0110 0001` | `ff` | [6] 1→0: `62.12` 02→00, `62.14` 89→00, `63.0` 5b→00, `63.1` ab→00, `63.3` 3b→00, `63.4` f3→00, `63.5` 33→00, `63.6` 22→00 |
| 4 | `ac` | `1010 1100` | `ff` | none seen |
| 5 | `40` | `0100 0000` | `00` | none seen |
| 6 | `00` | `0000 0000` | `00` | none seen |
| 7 | `03` | `0000 0011` | `00` | none seen |
| 8 | `00` | `0000 0000` | `ff` | none seen |
| 9 | `f0` | `1111 0000` | `ff` | none seen |
| 10 | `a0` | `1010 0000` | `ff` | none seen |
| 11 | `24` | `0010 0100` | `ff` | [6] 0→1: `62.5` 40→00, `62.7` 03→07, `62.12` 02→0a |
| 12 | `02` | `0000 0010` | `00` | none seen |
| 13 | `10` | `0001 0000` | `ff` | none seen |
| 14 | `89` | `1000 1001` | `00` | none seen |
| 15 | `30` | `0011 0000` | `ff` | [5] 1→0: `62.14` 89→10<br>[6] 0→1: `62.14` 89→10 |
| 16 | `00` | `0000 0000` | not tested | [5] 0→1: `62.18` 40→00 |
| 17 | `3f` | `0011 1111` | not tested | none seen |
| 18 | `40` | `0100 0000` | not tested | none seen |
| 19 | `1f` | `0001 1111` | not tested | [6] 0→1: `62.17` 3f→1f, `62.18` 40→00 |
| 20 | `1f` | `0001 1111` | not tested | [6] 0→1: `62.18` 40→00 |

**Block 0x63**

| Reg | Default | Bits 7..0 | Writable bits | Effect of changing one bit |
|---|---|---|---|---|
| 0 | `5b` | `0101 1011` | `ff` | [1] 1→0: `62.12` 02→06<br>[2] 0→1: `62.12` 02→06<br>[3] 1→0: `62.12` 02→06 |
| 1 | `ab` | `1010 1011` | `ff` | [0] 1→0: `62.12` 02→06<br>[1] 1→0: `62.12` 02→0a |
| 2 | `00` | `0000 0000` | `ff` | [0] 0→1: `62.12` 02→0a |
| 3 | `3b` | `0011 1011` | `ff` | [0] 1→0: `62.12` 02→06<br>[1] 1→0: `62.12` 02→06<br>[2] 0→1: `62.12` 02→0a<br>[3] 1→0: `62.12` 02→06<br>[4] 1→0: `62.12` 02→06<br>[5] 1→0: `62.12` 02→06<br>[6] 0→1: `62.12` 02→0a<br>[7] 0→1: `62.12` 02→0a |
| 4 | `f3` | `1111 0011` | `ff` | [6] 1→0: `62.12` 02→06<br>[7] 1→0: `62.12` 02→06 |
| 5 | `33` | `0011 0011` | `ff` | none seen |
| 6 | `22` | `0010 0010` | `ff` | none seen |
| 7 | `00` | `0000 0000` | `00` | none seen |

**Block 0x6b**

| Reg | Default | Bits 7..0 | Writable bits | Effect of changing one bit |
|---|---|---|---|---|
| 0 | `00` | `0000 0000` | `00` | none seen |
| 1 | `02` | `0000 0010` | `ff` | none seen |
| 2 | `36` | `0011 0110` | `ff` | none seen |
| 3 | `bb` | `1011 1011` | `ff` | none seen |
| 4 | `bb` | `1011 1011` | `ff` | none seen |
| 5 | `aa` | `1010 1010` | `ff` | none seen |
| 6 | `aa` | `1010 1010` | `ff` | none seen |
| 7 | `00` | `0000 0000` | `ff` | none seen |
| 8 | `00` | `0000 0000` | `ff` | none seen |
| 9 | `07` | `0000 0111` | `ff` | none seen |
| 10 | `18` | `0001 1000` | `ff` | none seen |
| 11 | `3c` | `0011 1100` | `ff` | none seen |
| 12 | `88` | `1000 1000` | `ff` | none seen |
| 13 | `88` | `1000 1000` | `ff` | none seen |
| 14 | `4c` | `0100 1100` | `ff` | none seen |
| 15 | `80` | `1000 0000` | `ff` | none seen |
| 16 | `a8` | `1010 1000` | not tested | none seen |
| 17 | `29` | `0010 1001` | not tested | none seen |
| 18 | `80` | `1000 0000` | not tested | [0] 0→1: `6b.20` 1f→60 |
| 19 | `06` | `0000 0110` | not tested | none seen |
| 20 | `1f` | `0001 1111` | not tested | none seen |
| 21 | `82` | `1000 0010` | not tested | none seen |

What the effects say:

- **`0x62` register 3 bit 6 switches block 0x63.** Cleared, every register of 0x63 reads `00`, the value of an unpowered
  block, and `0x62` register 14 reads `00`.
- **`0x62` registers 5, 6, 7, 12, 14, 17, 18 and `0x6b` register 20 are outputs.** They are the only registers any bit moved.
- **`0x62` register 12 bits 3:2 follow block 0x63's settings.** Sixteen bits across `0x63` registers 0 to 4 take it from `02`
  to `06` or `0a`. `GUESS`: a comparison result of the synthesiser that 0x63 configures.
- **`0x62` register 0 bit 5 and register 11 bit 6 both take register 5 to `00`** and change 7 and 12. `GUESS`: they stop or
  restart the circuit whose result register 5 holds.
- Register 5 of 0x62 read two values (`3c`, `40`) at rest during the test: it is a live result, not a latched one.

Not shown by this test: anything that needs a second register set first, and anything whose only effect is on air.

#### Value sweeps: forced codes and their read-back

`MEASURED` from the host (E187), same conditions. Each writable register of 0x62 and 0x63 was stepped through 32 values
(`00` to `f8` in steps of 8) while the output registers were read twice per step. The low three bits were not stepped.

| Control | Select | Code | Output | What was read |
|---|---|---|---|---|
| `0x62` reg 2 | bit 7 set | bits 5:0 | `0x62` reg 6 | reg 6 reads the code written, for every code `00`..`3f`; with bit 7 clear reg 6 keeps the last code forced (`00` if none since power-up) |
| `0x62` reg 15 | bits 6:5 not `01` | bits 4:0 | `0x62` reg 14 | reg 14 reads the code written, for every code `00`..`1f`; with bits 6:5 = `01` (the default) it reads `89` whatever the code |
| `0x62` reg 19 | bit 6 set | bits 5:0 | `0x62` reg 17 | reg 17 reads the code written, for every code `00`..`3f`; with bit 6 clear it reads `3f` whatever the code |

So three of the output registers show either the block's own result or a code forced from a control register, chosen by a
select field. `GUESS`: these are the three calibration results of the synthesiser, each with a manual override.

Other things the sweeps show:

- **`0x62` reg 18 bit 6** reads 1 only while none of `0x62` reg 16 bit 5, reg 19 bit 6 and reg 20 bit 6 is set.
- **`0x62` reg 12 bits 3:2 is a three-level result** (`0`, `1`, `2`) that switches at thresholds, and the thresholds
  depend on the other settings. Stepped one value at a time (E188), with reg 2's last forced code `3e`:
  `0x63` reg 3 gives `0` at `00`, `1` from `01` to `39`, `0` at `3a`, `2` from `3b` up;
  `0x63` reg 4 gives `0` up to `0c` and `2` from `0d` up.
  With `0x63` reg 3 at its default `3b`, reg 2's forced code gives `0` for codes `00` to `0d` and `2` from `0e` up.
  With `0x63` reg 3 at `08`..`38` the result is `1` for every code, at `40` and above `2` for every code, and at `00` it
  flickers between `0` and `2` from one code to the next.
  The same code threshold read `18` in the coarser E187 run, so it is not fixed between runs.
  `GUESS`: a comparator output, the feedback for setting those codes; the flicker is the comparator at its threshold.
- **`0x62` reg 0 bits 7:5**: `011` gives reg 5 = `38` and reg 12 = `06`; `101` and `111` give reg 5 = `3c` and reg 12 = `02`;
  every other value gives reg 5 = `00` and reg 12 = `0a`.
- **Block 0x6b**: stepping each of its registers 1 to 21 through 32 values changed no other register of the block.
  The only coupling seen in 0x6b is register 18 bit 0 on register 20.
- **`0x62` reg 3 bits 7:6**: `00` gives reg 6 = `38`, reg 12 = `00`, reg 14 = `00`; `01` gives reg 5 = `38`, reg 12 = `06`,
  reg 14 = `89`; `10` gives reg 12 = `00`, reg 14 = `00`; `11` (the default) gives reg 5 = `40`, reg 12 = `02`, reg 14 = `89`.
- **`0x62` reg 7** read `02`, `03`, `01`, `00` on four successive steps of reg 0 (`a0` to `b8`) and differed between the
  two reads on two steps: it is live while reg 0 bit 5 is set and bit 6 clear.
- Stepping `0x62` regs 1, 4, 8, 9, 10 and `0x63` regs 0, 1, 2, 5, 6 changed no output.

**Against the other chips.** Block 0x62 has the C3's layout with more registers: the same writable set 0 to 4 and 8 to 11 and
the same status registers 5, 6, 7, 12, and registers 9 to 11 hold the C3's defaults `f0 a0 24`. Block 0x6b is the C5's byte
for byte except register 20. Block 0x67 holds the C3's power-on bytes.

**What this says about the C5.** On the S31 an unpowered block reads `00`. The C5's selects 5 and 12 read `00` with every named
power bit on, so they are most likely blocks still unpowered (`GUESS`); the C5's power word has unnamed bits that were not tried.

### 8.1 Modem window

`0x20100000` to `0x2010ffff`, one board, download mode (E184, `reference/e184-s31-modem-window.txt`). A read of a block whose
clock is off stops the chip answering, so the window was first probed one 1 KB block at a time. As found, 16 of the 64 blocks
do not answer. With `MODEM_SYSCON_CLK_CONF`, `CLK_CONF_FORCE_ON`, `CLK_CONF1` and the `MODEM_LPCON` clock words all set, every
block answers except `0x2010b000`.

| Range | Published base name | Answers as found | Non-zero words at rest (clocks on) | Last word of blocks (looks like a date stamp) |
|---|---|---|---|---|
| `0x20100000`..`0x20101fff` | `FE` | yes | 420 | `02509230`, `02508110` |
| `0x20102000`..`0x20102fff` | none | no | 404 | `02508210`, `02506170` |
| `0x20103000`..`0x20103fff` | none here (IEEE 802.15.4 in the SoC headers) | yes | 38 | |
| `0x20104000`..`0x20104fff` | `WIFI_MAC` | yes | 116 | |
| `0x20105000`..`0x201063ff` | none | no | every word non-zero: memory, not registers | |
| `0x20107000`..`0x20107fff` | `WIFI_BB` | no | 291 | `02509040`, `02411260`, `02506240`, `02507010` |
| `0x20108000`..`0x201083ff` | `WIFI_BB_BRX` | no | 32 | |
| `0x20108400`..`0x20109bff` | `MODEM_TIMER`, `MODEM_ETM`, `DATADUMP`, `WIDGETS` | yes | 157 | `02509010`, `02202221` |
| `0x20109c00` | `MODEM_SYSCON` | yes | (clock words) | |
| `0x2010a000`..`0x2010afff` | none | yes | 16 | `02507080`, `02505150` |
| `0x2010b000`..`0x2010b3ff` | none | no, with or without clocks | | |
| `0x2010d000`..`0x2010dfff` | `MODEM_PWR` | yes | 140 | `02501210` |
| `0x2010f000`, `0x2010f800`, `0x2010fc00` | `MODEM_LPCON`, `I2C_ANA_MST`, its memory | yes; `0x2010fc00` only with the master's clock forced on | | `02411290` |

The headers name no Bluetooth block. Two register ranges are unnamed:

- **`0x20102000`..`0x20102fff`** is the counterpart of the block at `0x60011000` on the C3 and S3. Its first words read
  `321e0f01 f5787001 02680000 0199a1a8`; the C3 and the S3 read `321e0f00 f5787000 1e080000 0199aea8` at `0x60011000`.
  It answers only with `MODEM_SYSCON_CLK_BT_APB_FO` set (below), so it is the Bluetooth register block. It has two parts:
  `+0x000`..`+0x1ff` (date word `02508210` at `+0x1fc`) and `+0x400`..`+0x4ff` (date word `02506170` at `+0x4fc`).
  The first part is the one that matches the C3's block. What the second part is has not been established.
- **`0x2010a000`..`0x2010afff`** is almost empty at rest (16 non-zero words). `+0x004` reads zero, so it does not identify
  itself the way the C3's core does.

Registers of `0x2010a000` that hold or accept a value, in `+0x000`..`+0x0fc` and `+0x880`..`+0x8bc`, with every modem
clock enabled and the RF power word as found (`MEASURED` from the host, log entry E185; each word was written all ones, then
all zeros, then restored):

| Offset | Default | Writable bits | Bit ranges |
| --- | --- | --- | --- |
| `+0x008` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0x00c` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0x010` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0x014` | `0x00000000` | `0x00000003` | 1:0 |
| `+0x018` | `0x00000000` | `0x6fffffff` | 30:29, 27:0 |
| `+0x01c` | `0x00000000` | `0xfffff000` | 31:12 |
| `+0x020` | `0x00000000` | `0x07feffff` | 26:17, 15:0 |
| `+0x028` | `0x007000c8` | `0x0fffffff` | 27:0 |
| `+0x02c` | `0x14140000` | `0xffffffff` | 31:0 |
| `+0x030` | `0x001c0624` | `0x001fffff` | 20:0 |
| `+0x034` | `0x00000000` | `0x000001ff` | 8:0 |
| `+0x038` | `0x00000000` | `0x07feffff` | 26:17, 15:0 |
| `+0x048` | `0x00000000` | `0x0001ffff` | 16:0 |
| `+0x04c` | `0x00000000` | `0xe001ffff` | 31:29, 16:0 |
| `+0x054` | `0x00000000` | `0x000002ff` | 9, 7:0 |
| `+0x058` | `0x0001ffff` | `0x83ffffff` | 31, 25:0 |
| `+0x060` | `0x00000000` | `0x80000000` | 31 |
| `+0x064` | `0x07ff2710` | `0xffffffff` | 31:0 |
| `+0x068` | `0x07ff2710` | `0xffffffff` | 31:0 |
| `+0x06c` | `0x000f001e` | `0xffffffff` | 31:0 |
| `+0x070` | `0x00004311` | `0x0000ffff` | 15:0 |
| `+0x078` | `0x0000ffff` | `0x0001ffff` | 16:0 |
| `+0x07c` | `0xbfeff000` | `0xfffff000` | 31:12 |
| `+0x080` | `0x0028c822` | `0x03ffffff` | 25:0 |
| `+0x084` | `0x00000000` | `0x00000003` | 1:0 |
| `+0x0f4` | `0x00000000` | `0x00000001` | 0 |
| `+0x880` | `0x0000ffff` | `0x0000ffff` | 15:0 |
| `+0x884` | `0x0000002e` | `0x000000ff` | 7:0 |
| `+0x8a8` | `0x00ff0000` | `0x00000000` | none |

No word in these ranges changes between two reads, so no counter runs at rest. After the test `+0x03c` read `0x00008000`
where it read zero before. The cause is `+0x074`: it reads zero and holds nothing, but writing it all ones sets bit 15 of
`+0x03c`, which then stays set (E186). `+0x074` is a command register and `+0x03c` a status register. All other words read zero and accept nothing.

**Clock bits that gate the blocks** (`MEASURED`, E188). From all clocks on, each set bit of the five clock words was cleared
alone and one word of each block read; then, from the state the chip is found in, each bit below was set alone.

| Clock bit (published name) | Blocks that need it | Enough on its own |
|---|---|---|
| `0x20109c08` bit 7, `MODEM_SYSCON_CLK_BT_APB_FO` | `0x20102000`..`0x20102fff` | yes |
| `0x20109c08` bit 2, `MODEM_SYSCON_CLK_WIFI_APB_FO` | `0x20105000`..`0x201063ff`, `0x20107000`..`0x201083ff` | yes |
| `0x2010f01c` bit 2, `MODEM_LPCON_CLK_I2C_MST_FO` | `0x2010fc00` (the analog master's memory) | not tested alone |

No other single bit stops a block answering. `0x2010a000` answers in every state tried, so no clock bit found gates it.
The command bit of `0x2010a000` is `+0x074` bit 0: written alone it sets `+0x03c` bit 15; no other bit of `+0x074` does.

**The link layer's core on the S31 has not been identified.** The candidates are now the second part of `0x20102000`
and `0x2010a000`. The S31 uses a different controller generation from the C3
and S3, so a different core is expected. `GUESS`: `0x2010a000`. The test is to run a Bluetooth LE application and see
which block of the window becomes live.

### 8.2 Wi-Fi MAC block

`MEASURED` from the host (E189, raw output `reference/e189-s31-wifi-mac.txt`). The headers publish the block's base,
`DR_REG_WIFI_MAC_BASE` = `0x20104000`, and none of its registers. It answers in the state the chip is found in.
With every modem clock on and the RF power word at zero, each of its 1024 words was read twice, then written all ones,
all zeros and restored.

- **341 words accept writes** and 14 more hold a value and accept none. The rest read zero and accept nothing.
- **Nothing counts at rest**: no word differed between the two reads, so no MAC timer runs in this state.
- **Two words changed during the test** and did not return: `+0xc44` read `0x00080000` and `+0xcb4` read `0x00ff0000`
  afterwards (both zero before). Which write caused each has not been traced.
- The block's date word is at `+0xff8` (`0x02508270`) and is itself writable in bits 27:0.

#### First functions, checked against the open-source description of the original ESP32

The esp32-open-mac project publishes register names for the Wi-Fi MAC of the original ESP32 and the ESP32-S2
(`esp-pacs`, `esp-wifi-hal`; MIT / Apache-2.0). It covers no other chip. Its descriptions are used here as claims to test,
and a function is listed only when this board showed it (`MEASURED`, E190).

| Their description (original ESP32) | On the S31 | What was measured |
|---|---|---|
| Interrupt status `+0xc48`, clear `+0xc4c` | status `+0xc44`, clear `+0xc4c` | bit 19 of `+0xc44` is raised by the trigger of any of the eight slots; writing that bit to `+0xc4c` clears it; `+0xc4c` reads zero; writing it to `+0xc44` or `+0xc48` does not clear it |
| Five transmit slots, configured at descending addresses | eight slot words, `+0xd00` + `0x10` x n | writing bit 21 of slot word n sets one bit of `+0xcb4`: slot 0 sets bit 23, slot 7 bit 16, so the bit order is the reverse of the address order |
| Slot status with a separate clear register below it (`+0xcbc`/`+0xcc0`, `+0xcc4`/`+0xcc8`) | status `+0xcb4` bits 23:16, clear `+0xcb0` | writing the set bits to `+0xcb0` clears `+0xcb4`; `+0xcb8` and `+0xcbc` do not |
| Receive control `+0x084`, receive list `+0x088`..`+0x090` | not at these offsets | `+0x088`..`+0x094` hold nothing and accept nothing on the S31 |

So the S31's MAC has the same kinds of register as the original ESP32's (an interrupt status with a clear, numbered
transmit slots, a slot status with a clear) but not the same offsets or slot count. An offset from the open-source
description cannot be carried over; each one has to be found on the chip.
The RF power word was zero during the test, so nothing was transmitted: which condition the slot status reports
(done, error or timeout) is not established.

**Registers that follow other registers** (`MEASURED`, E191). Every writable word was written all ones and all 1024 words
of the block read back:

| Written | Word that changed | Change |
|---|---|---|
| `+0x000` or `+0x004` | `+0x3b8` | bit 24 clears (`01c00128` to `00c00128`) |
| `+0x568` | `+0xe5c` | bit 16 sets |
| `+0xc78` | `+0x09c` | bit 1 sets |
| `+0xd68` | `+0x534` | bits 22:16 set |
| `+0xdb8` | `+0x530` | bit 13 sets |
| slot words `+0xd00` + `0x10` x n | `+0xcb4`, `+0xc44` | as in the table above |

**Two interrupt groups, each with a raw word, an enable word and a masked word** (`MEASURED`, E192). A word that no single
write moved turned out to need two:

| Raw status | Enable | Masked status (read only) | Clear | Bits |
|---|---|---|---|---|
| `+0xc44` | `+0xc40` | `+0xc48` | `+0xc4c` | `0x1fb8ffff` |
| `+0xc30` | `+0xc2c` | `+0xc34` | not found | `0x0000ffff` |

The masked word reads the bits set in both the raw word and the enable word, and zero if either is zero. The raw words take
a direct write, which is how this was seen from the host. The second group's clear register has not been looked for.

**With our own firmware on the chip** (`MEASURED`, E193 and E194; `fw/poke`, a register command server built on ESP-IDF's
open start-up code with no Wi-Fi or Bluetooth stack):

- **Microsecond timer at `+0xe2c`.** It reads zero and stands still until the Wi-Fi module's modem clocks are enabled
  (`modem_clock_module_enable(PERIPH_WIFI_MODULE)`), then counts up at 999 986 counts per second measured against the host's
  clock over 10 s, so 1 MHz. It does not need the PHY.
- **The vendor PHY bring-up returns.** `esp_phy_enable(PHY_MODEM_WIFI)`, called alone after the clock step, returns (PHY
  library version 100). On the C3 the same call alone never returns. What the call leaves in the registers is not
  recorded here.
- **No single bit starts reception.** With the radio on, every writable word outside the transmit slots was written all
  ones for 30 ms while the whole block was watched for anything changing. Nothing but the timer changed. So reception
  needs more than one register set, which fits a receive list that must be given a buffer before it is enabled.

**Registers that copy another register's value** (`MEASURED`, E195; radio on, every one of 7067 writable bits outside the
transmit slots toggled alone, whole block compared before and after):

| Written | Follower (read only) | Behaviour |
|---|---|---|
| `+0x304`, 32 bits | `+0x300` | reads the value of `+0x304`, bit for bit; setting bit 4 of `+0xc00` makes it read zero |
| `+0x2c8`, `+0x2d0`, `+0x2d8`, `+0x2e0`, `+0x2e8`, `+0x2f0`, 16 bits each | the word 4 below each | reads the value written |
| `+0x2f8`, 12 bits | `+0x2f4` | reads the value written |

`+0x304` / `+0x300` behaves as the base and current pointer of a descriptor list would, and it is the only 32-bit pair
that does. `GUESS`: the receive list. The seven 16-bit pairs sit where the original ESP32's open-source description has
its statistics counters; `GUESS`: counters with a preset.

Other single-bit effects seen in that run: clearing bit 6 of `+0xc00` (set by default) changes `+0xe38`, `+0xe58` and
`+0xe60`; bit 31 of `+0x020` or of `+0x02c` sets bit 26 of `+0x52c`. `+0xe60` bit 3 moves by itself.

**Transmit slot, first structure** (`MEASURED`, E197; radio on, a Pico 2 W in monitor mode listening). A slot is four
words ending in its trigger word; slot 0 is `+0xcf4`..`+0xd00`.

| Word of slot 0 | Writable bits | What was measured |
|---|---|---|
| `+0xcf4` | 31:0 | holds a 32-bit value; no effect on the trigger seen |
| `+0xcf8` | 21:1 | holds 21 bits: a RAM address written to it keeps only its low bits |
| `+0xcfc` | 31:0 | bits 11:0: with any of them set, the trigger no longer reports at once (below). Bit 23: the trigger also raises interrupt bit 26 and clears `+0xe44` and `+0xe48` |
| `+0xd00` | 31:0 | bit 21 is the trigger |

- **With `+0xcfc` bits 11:0 zero**, the trigger sets the slot's status bit in `+0xcb4` and interrupt bit 19 at once,
  radio on or off. `GUESS`: bits 11:0 are the frame length and a zero-length frame is refused.
- **With bits 11:0 non-zero**, the trigger sets neither. After one second the slot has still not reported; interrupt
  bit 26 is raised instead. Slot 1 behaves the same with its own word (`+0xd0c`).
- **Nothing was transmitted.** With a 41-byte beacon and a descriptor in RAM and the trigger fired 20 times per channel,
  the sniffer heard no frame carrying this board's address on channels 1 to 13. The slot is waiting for something not
  yet supplied.

**Reception has not been made to work** (E196). A descriptor in RAM in the layout the open-source project gives for the
original ESP32 (owner bit and size, data pointer, next pointer), its address written to `+0x304`, then each of 1388
writable bits of `+0x000`..`+0x0fc`, `+0x300`..`+0x33c` and `+0xc00`..`+0xc1c` toggled for 150 ms: no byte of the buffer
changed. What is not known at this point: whether the PHY is tuned to a channel with traffic and has its receiver on,
whether the S31's descriptor has that layout, and whether more than one bit is needed.

The function of the other registers is not known. The table below is where each can be reached and what it will hold.

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x000` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x004` | `0x80000000` | `0xffffffff` | 31:0 |
| `+0x008` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x00c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x010` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x014` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x018` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x01c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x020` | `0x18000000` | `0xffefffff` | 31:21, 19:0 |
| `+0x024` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x028` | `0x00000000` | `0x00ffffff` | 23:0 |
| `+0x02c` | `0x18000000` | `0xffe7ffff` | 31:21, 18:0 |
| `+0x030` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x034` | `0x00000000` | `0x00ffffff` | 23:0 |
| `+0x038` | `0x003fe800` | `0x007fffff` | 22:0 |
| `+0x03c` | `0x00000000` | `0x00ffffff` | 23:0 |
| `+0x048` | `0x00002250` | `0x00003ff8` | 13:3 |
| `+0x04c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x050` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x054` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x058` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x05c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x060` | `0x00010000` | `0x0001ffff` | 16:0 |
| `+0x064` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x068` | `0x00000000` | `0x0001ffff` | 16:0 |
| `+0x06c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x070` | `0x00000000` | `0x0001ffff` | 16:0 |
| `+0x074` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x078` | `0x00000000` | `0x0001ffff` | 16:0 |
| `+0x07c` | `0x1000000c` | `0x100000ff` | 28, 7:0 |
| `+0x080` | `0x8005b000` | `0xf807ffff` | 31:27, 18:0 |
| `+0x084` | `0x00800000` | `0x00ffffff` | 23:0 |
| `+0x098` | `0x00280100` | `0xffffffff` | 31:0 |
| `+0x09c` | `0x00000000` | `0x0000000c` | 3:2 |
| `+0x0a0` | `0x3a064000` | `0xff9fe7ff` | 31:23, 20:13, 10:0 |
| `+0x0a4` | `0x00000188` | `0xfffffff8` | 31:3 |
| `+0x0d8` | `0x0001e7c0` | `0x000fffff` | 19:0 |
| `+0x0dc` | `0x0001e7c0` | `0x000fffff` | 19:0 |
| `+0x0e0` | `0x0001e7c0` | `0x000fffff` | 19:0 |
| `+0x0e4` | `0x0001e7c0` | `0x000fffff` | 19:0 |
| `+0x0e8` | `0x07860000` | `0x07ffffff` | 26:0 |
| `+0x0ec` | `0x07860000` | `0x07ffffff` | 26:0 |
| `+0x0f0` | `0x07860000` | `0x07ffffff` | 26:0 |
| `+0x0f4` | `0x07860000` | `0x07ffffff` | 26:0 |
| `+0x0f8` | `0x0000ffff` | `0x0000ffff` | 15:0 |
| `+0x0fc` | `0x87800000` | `0xffff0fff` | 31:16, 11:0 |
| `+0x100` | `0x87800000` | `0xffff0fff` | 31:16, 11:0 |
| `+0x104` | `0x87800000` | `0xffff0fff` | 31:16, 11:0 |
| `+0x108` | `0x87800000` | `0xffff0fff` | 31:16, 11:0 |
| `+0x10c` | `0x00000000` | `0x00000001` | 0 |
| `+0x110` | `0xa0180820` | `0xffffffff` | 31:0 |
| `+0x114` | `0x000000ff` | `0x000000ff` | 7:0 |
| `+0x118` | `0x00e00000` | `0x8ff00000` | 31, 27:20 |
| `+0x11c` | `0x0000387f` | `0x00003e7f` | 13:9, 6:0 |
| `+0x120` | `0x00000000` | `0x00003fff` | 13:0 |
| `+0x124` | `0x00000000` | `0x0002ffff` | 17, 15:0 |
| `+0x128` | `0x00000000` | `0x0002ffff` | 17, 15:0 |
| `+0x12c` | `0x00000000` | `0x0002ffff` | 17, 15:0 |
| `+0x130` | `0x00000000` | `0x0002ffff` | 17, 15:0 |
| `+0x134` | `0x00000000` | `0x0002ffff` | 17, 15:0 |
| `+0x138` | `0x00000000` | `0x0002ffff` | 17, 15:0 |
| `+0x13c` | `0x00000000` | `0x0002ffff` | 17, 15:0 |
| `+0x140` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x144` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x148` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x14c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x150` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x154` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x158` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x15c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x160` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x164` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x168` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x16c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x170` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x174` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x178` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x17c` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x180` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x188` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x190` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x198` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x19c` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x1a0` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x1a4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x1ac` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x1b4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x1bc` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x1c0` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x1c4` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x1c8` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x1d0` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x1d8` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x1e0` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x1e4` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x1e8` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x1ec` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x1f4` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x1fc` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x204` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x208` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x20c` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x210` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x218` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x220` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x228` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x22c` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x230` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x234` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x23c` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x244` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x24c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x250` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x254` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x258` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x260` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x268` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x270` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x274` | `0x00000000` | `0xc000f01b` | 31:30, 15:12, 4:3, 1:0 |
| `+0x278` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0x27c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x284` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x28c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x294` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x2b0` | `0x00000060` | `0x0000007f` | 6:0 |
| `+0x2b4` | `0xfefe0646` | `0xffffffff` | 31:0 |
| `+0x2b8` | `0x0fe3f8fe` | `0xffffffff` | 31:0 |
| `+0x2bc` | `0x0fe3f8fe` | `0x3fffffff` | 29:0 |
| `+0x2c0` | `0x00000000` | `0x000000fc` | 7:2 |
| `+0x2c8` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0x2d0` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0x2d8` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0x2e0` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0x2e8` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0x2f0` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0x2f8` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0x2fc` | `0x00000000` | `0x000000ff` | 7:0 |
| `+0x304` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x308` | `0x00000002` | `0x00000002` | 1 |
| `+0x318` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x31c` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x320` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x324` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x328` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x32c` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x330` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x334` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x338` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x33c` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x348` | `0x00000000` | `0x00ff0000` | 23:16 |
| `+0x350` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x354` | `0x00000000` | `0x0003fc00` | 17:10 |
| `+0x3b0` | `0x00000008` | `0x0000003f` | 5:0 |
| `+0x3b8` | `0x01c00128` | `0x00000000` | none |
| `+0x3c8` | `0x80000000` | `0x00000000` | none |
| `+0x3f8` | `0x02509240` | `0x0fffffff` | 27:0 |
| `+0x400` | `0xc1c93730` | `0xffffffff` | 31:0 |
| `+0x404` | `0x80808080` | `0xffffffff` | 31:0 |
| `+0x408` | `0x00001414` | `0x00ffffff` | 23:0 |
| `+0x40c` | `0x00011414` | `0x00ffffff` | 23:0 |
| `+0x410` | `0x00051414` | `0x00ffffff` | 23:0 |
| `+0x414` | `0x00091111` | `0x00ffffff` | 23:0 |
| `+0x418` | `0x000a1212` | `0x00ffffff` | 23:0 |
| `+0x41c` | `0x000b1212` | `0x00ffffff` | 23:0 |
| `+0x420` | `0x00401212` | `0x00ffffff` | 23:0 |
| `+0x424` | `0x00801212` | `0x00ffffff` | 23:0 |
| `+0x428` | `0x00811212` | `0x00ffffff` | 23:0 |
| `+0x42c` | `0x00411212` | `0x00ffffff` | 23:0 |
| `+0x430` | `0x11121212` | `0xffffffff` | 31:0 |
| `+0x434` | `0x0d0f1011` | `0xffffffff` | 31:0 |
| `+0x438` | `0x0d0d0d0d` | `0xffffffff` | 31:0 |
| `+0x43c` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0x440` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0x444` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0x448` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0x44c` | `0x00090a0b` | `0x00ffffff` | 23:0 |
| `+0x450` | `0x00050100` | `0x00ffffff` | 23:0 |
| `+0x454` | `0x11111110` | `0xffffffff` | 31:0 |
| `+0x458` | `0x00090a0b` | `0x00ffffff` | 23:0 |
| `+0x45c` | `0x00050100` | `0x00ffffff` | 23:0 |
| `+0x460` | `0x11111110` | `0xffffffff` | 31:0 |
| `+0x464` | `0x00804020` | `0x07ffffff` | 26:0 |
| `+0x474` | `0x00000000` | `0x00ffffff` | 23:0 |
| `+0x478` | `0x00000000` | `0x00ffffff` | 23:0 |
| `+0x47c` | `0x00000000` | `0x00ffffff` | 23:0 |
| `+0x480` | `0x00000000` | `0xfc000000` | 31:26 |
| `+0x488` | `0x002a0000` | `0x003fffff` | 21:0 |
| `+0x48c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x490` | `0x00000000` | `0x0ffffc0f` | 27:10, 3:0 |
| `+0x494` | `0x00000000` | `0xffff8000` | 31:15 |
| `+0x498` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x49c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4a0` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4a4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4a8` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4ac` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4b0` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4b4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4b8` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4bc` | `0x00000000` | `0x03ffffff` | 25:0 |
| `+0x4c0` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0x4c4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4c8` | `0x00000000` | `0x1fffffff` | 28:0 |
| `+0x4cc` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x4d0` | `0x00000000` | `0x7fffffff` | 30:0 |
| `+0x4d4` | `0x00000000` | `0x1fffffff` | 28:0 |
| `+0x4d8` | `0x00000000` | `0x003fffff` | 21:0 |
| `+0x4dc` | `0x00000000` | `0x000fffff` | 19:0 |
| `+0x4e0` | `0x00200000` | `0x00000000` | none |
| `+0x4e4` | `0x00000800` | `0x00000000` | none |
| `+0x4e8` | `0x00008000` | `0x00000000` | none |
| `+0x530` | `0x0010c001` | `0x00000000` | none |
| `+0x538` | `0x00000001` | `0x00000000` | none |
| `+0x540` | `0x000f0075` | `0x00000000` | none |
| `+0x55c` | `0x00000400` | `0x00000000` | none |
| `+0x568` | `0x00000000` | `0x0000000f` | 3:0 |
| `+0x56c` | `0x00000000` | `0x8000ffff` | 31, 15:0 |
| `+0x570` | `0x00000008` | `0x0000003f` | 5:0 |
| `+0x578` | `0x80000000` | `0x00000000` | none |
| `+0x7f8` | `0x02508270` | `0x0fffffff` | 27:0 |
| `+0x800` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x804` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x808` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x80c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x810` | `0x003fffc0` | `0xffffffff` | 31:0 |
| `+0x814` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x818` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x81c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x820` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x824` | `0xd8000000` | `0xffffffff` | 31:0 |
| `+0x828` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x82c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0x834` | `0x00080000` | `0x00000000` | none |
| `+0x840` | `0x00000000` | `0x000000ff` | 7:0 |
| `+0xbf8` | `0x02508270` | `0x0fffffff` | 27:0 |
| `+0xc00` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xc10` | `0xf7c40000` | `0xffdc0fff` | 31:22, 20:18, 11:0 |
| `+0xc14` | `0x10000000` | `0xf9feffff` | 31:27, 24:17, 15:0 |
| `+0xc18` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0xc1c` | `0xc0000157` | `0xc0000fff` | 31:30, 11:0 |
| `+0xc20` | `0x80000157` | `0x80000fff` | 31, 11:0 |
| `+0xc24` | `0x000000f0` | `0x80000fff` | 31, 11:0 |
| `+0xc28` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0xc2c` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0xc30` | `0x00001000` | `0x0000ffff` | 15:0 |
| `+0xc3c` | `0x00000000` | `0x1fb8ffff` | 28:23, 21:19, 15:0 |
| `+0xc40` | `0x00000000` | `0x1fb8ffff` | 28:23, 21:19, 15:0 |
| `+0xc44` | `0x00000000` | `0x1fb8ffff` | 28:23, 21:19, 15:0 |
| `+0xc50` | `0x09102020` | `0xffffffff` | 31:0 |
| `+0xc54` | `0x2ea9d800` | `0x7fffffff` | 30:0 |
| `+0xc58` | `0x0bd2356d` | `0x7fffffff` | 30:0 |
| `+0xc5c` | `0x00000000` | `0xfffffffc` | 31:2 |
| `+0xc60` | `0x0fff2710` | `0xffffffff` | 31:0 |
| `+0xc68` | `0x0007ffff` | `0x000fffff` | 19:0 |
| `+0xc6c` | `0x00000000` | `0x000fffff` | 19:0 |
| `+0xc70` | `0x2f000000` | `0xfff00000` | 31:20 |
| `+0xc78` | `0x069096c8` | `0x1fffffff` | 28:0 |
| `+0xc7c` | `0x10823800` | `0xff86ffff` | 31:23, 18:17, 15:0 |
| `+0xc80` | `0xf8010c80` | `0xfc1fffff` | 31:26, 20:0 |
| `+0xc84` | `0x0e7c0000` | `0xffffffff` | 31:0 |
| `+0xc88` | `0x0002001c` | `0x00020003` | 17, 1:0 |
| `+0xc8c` | `0xa3c81d2c` | `0xffffffff` | 31:0 |
| `+0xc90` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0xc94` | `0x00002020` | `0x8000ffff` | 31, 15:0 |
| `+0xc98` | `0x00000010` | `0x03ffffff` | 25:0 |
| `+0xc9c` | `0x00012104` | `0x003fffff` | 21:0 |
| `+0xca0` | `0x00000000` | `0x00000003` | 1:0 |
| `+0xca4` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0xca8` | `0x00000060` | `0x000000ff` | 7:0 |
| `+0xcac` | `0x00000000` | `0x07ff17ff` | 26:16, 12, 10:0 |
| `+0xcb4` | `0x00000000` | `0x00ff07ff` | 23:16, 10:0 |
| `+0xcbc` | `0x00000000` | `0x000007ff` | 10:0 |
| `+0xcc0` | `0xa0000000` | `0xe000001f` | 31:29, 4:0 |
| `+0xccc` | `0x00000000` | `0xf0c00000` | 31:28, 23:22 |
| `+0xcd0` | `0x00000000` | `0xefdfffff` | 31:29, 27:22, 20:0 |
| `+0xcdc` | `0x00000000` | `0xf0c00000` | 31:28, 23:22 |
| `+0xce0` | `0x00000000` | `0xefdfffff` | 31:29, 27:22, 20:0 |
| `+0xce8` | `0x00000000` | `0x00000004` | 2 |
| `+0xcec` | `0x00000000` | `0xf0c00000` | 31:28, 23:22 |
| `+0xcf0` | `0x00000000` | `0xefdfffff` | 31:29, 27:22, 20:0 |
| `+0xcf4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xcf8` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xcfc` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd00` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd04` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd08` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xd0c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd10` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd14` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd18` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xd1c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd20` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd24` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd28` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xd2c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd30` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd34` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd38` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xd3c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd40` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd44` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd48` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xd4c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd50` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd54` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd58` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xd5c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd60` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd64` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd68` | `0x00000000` | `0x003ffffe` | 21:1 |
| `+0xd6c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xd70` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xdb4` | `0x00000000` | `0x001fffff` | 20:0 |
| `+0xdb8` | `0x00000000` | `0x007fffff` | 22:0 |
| `+0xdbc` | `0x00040000` | `0x007803ff` | 22:19, 9:0 |
| `+0xdc0` | `0x00040000` | `0x007803ff` | 22:19, 9:0 |
| `+0xdc4` | `0x00040000` | `0x007803ff` | 22:19, 9:0 |
| `+0xdc8` | `0x00040000` | `0x007803ff` | 22:19, 9:0 |
| `+0xdd0` | `0x01234567` | `0xffffffff` | 31:0 |
| `+0xdd4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xdd8` | `0x00000000` | `0x003fffff` | 21:0 |
| `+0xddc` | `0x00000041` | `0x0003ffff` | 17:0 |
| `+0xde4` | `0x6903e950` | `0xffffffff` | 31:0 |
| `+0xde8` | `0x06032001` | `0xfffff801` | 31:11, 0 |
| `+0xdec` | `0x300447d0` | `0x00003fff` | 13:0 |
| `+0xdf0` | `0x00000000` | `0x00000001` | 0 |
| `+0xdf4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xdf8` | `0x00000000` | `0x00000001` | 0 |
| `+0xdfc` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xe00` | `0x00004000` | `0x00ffffff` | 23:0 |
| `+0xe04` | `0x00000000` | `0x0000fc00` | 15:10 |
| `+0xe20` | `0x14c00000` | `0xffffffff` | 31:0 |
| `+0xe24` | `0x00626000` | `0x007ff800` | 22:11 |
| `+0xe28` | `0x40000000` | `0xc0000000` | 31:30 |
| `+0xe3c` | `0x00000000` | `0x000001ff` | 8:0 |
| `+0xe5c` | `0x0f000000` | `0x00000000` | none |
| `+0xe60` | `0xc0110020` | `0x00000000` | none |
| `+0xe64` | `0x00000000` | `0x0000ffff` | 15:0 |
| `+0xe68` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xe6c` | `0x00000000` | `0xc000ffff` | 31:30, 15:0 |
| `+0xe84` | `0x00000000` | `0x00000400` | 10 |
| `+0xe90` | `0x80000000` | `0x00000000` | none |
| `+0xe98` | `0x0000000f` | `0x003fc03f` | 21:14, 5:0 |
| `+0xe9c` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xea0` | `0x00000000` | `0x000001f1` | 8:4, 0 |
| `+0xea4` | `0x00000000` | `0xc000f3fb` | 31:30, 15:12, 9:3, 1:0 |
| `+0xea8` | `0x00000000` | `0x01ffffff` | 24:0 |
| `+0xeac` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xeb0` | `0x00000000` | `0x00000fff` | 11:0 |
| `+0xeb4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xeb8` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xebc` | `0x01000373` | `0x01ffffff` | 24:0 |
| `+0xec0` | `0x00000000` | `0x3fffffff` | 29:0 |
| `+0xec4` | `0x00000000` | `0xffffffff` | 31:0 |
| `+0xff8` | `0x02508270` | `0x0fffffff` | 27:0 |

### 8.3 Open items

The function of every Wi-Fi MAC register, and the Wi-Fi baseband blocks (`0x20107000`, `0x20108000`), which have only been read. What the other fourteen power bits do (they power no analog block); which block of the modem window is the link layer's core; what the forced codes tune, which needs an on-air or frequency measurement;
the Bluetooth Classic side; blocks 0x64, 0x65, 0x69 and 0x6e (none
answered). The released simulator has no S31 radio.

## 9. Reproducing the measurements

Every number in this document can be taken again with two small programs from the esp-open-radio repository. Nothing else
is needed: no debugger, no vendor tool beyond the serial loader that ships in every chip's ROM.

### 9.1 From the host: `tools/phy_poke.py`

The chip is held in download mode, where its ROM answers "read this word" and "write this word" over the serial port.
The tool is about 200 lines of Python on top of `esptool`'s `read_reg` and `write_reg`; each line it prints is one
question to the silicon and the answer.

```
python tools/phy_poke.py PORT COMMAND [ARGS] [-- COMMAND [ARGS] ...]
```

| Command | What it does |
|---|---|
| `r ADDR...` | read words |
| `w ADDR VALUE [MASK]` | write a word (only the masked bits if a mask is given) and read it back |
| `page BASE [N]` | read a run of words; print the non-zero ones and the period at which the page repeats |
| `masks BASE [N]` | per word: read twice, write all ones, all zeros, restore; print default, writable bits, and anything that moved |
| `sweep BLOCK REG LO-HI[/STEP] OR OBS...` | write a range of values to one analog register and print observer registers three times after each |
| `follow BASE WLO-WHI OLO-OHI [VALUE]` | which words follow which: zero every word of the write range, then write each alone and print the words of the observe range that moved (offsets in hex) |
| `bits ADDR MASK PROBE...` | set each bit of a word alone and read the probe addresses, to see what the bit switches on |
| `scan` | every analog block id under every select bit; print the ones that answer |
| `probe BLOCK...` | the first registers of a block under every select bit, raw |
| `pu NAME...` | set RF power bits by name |
| `dump BLOCK...` | registers 0 to 15 of an analog block |
| `wr BLOCK REG VALUE` | write one analog register |
| `rwmask BLOCK REG...` | writable bits of analog registers, with side effects inside the block |
| `effects W ... O ... M ...` | cause and effect: change each register, then each bit, and report which observed registers follow |
| `btclk` | set the chip's published Bluetooth clock force-on bits |
| `window [btclk]` | the modem window one 1 KB block at a time, reconnecting after a block that stops the loader |
| `reset` | leave download mode |

The whole analog-bus transaction, as the tool does it (C3 form):

```python
def ana(block, reg, sel, data=None):
    w(0x6000e044, r(0x6000e044) & ~(1 << sel))            # clear the block's select bit
    w(0x6000e004, block | reg << 8 | (data or 0) << 16
                  | (0x01000000 if data is not None else 0x04000000))
    while r(0x6000e004) & 1 << 25: pass                   # busy
    return r(0x6000e004) >> 16 & 0xff                     # the byte read
```

Examples, each the command behind a table in this document:

```
# S31: which analog blocks exist, RF power word all on
python tools/phy_poke.py /dev/cu.usbserial-310 w 20704184 ffff0000 -- scan
# S31: defaults and writable bits of the Wi-Fi MAC block
python tools/phy_poke.py /dev/cu.usbserial-310 w 20109c08 ffffffff -- masks 20104000 1024
# S31: what each bit of blocks 0x62 and 0x63 moves
python tools/phy_poke.py /dev/cu.usbserial-310 w 20704184 00050000 -- effects W 62:0-20 63:0-7 O 62:0-20 63:0-7 6b:0-21
```

### 9.2 On the chip: `fw/poke` and `tools/fw_poke.py`

The host link manages about 190 register operations a second and cannot keep the radio on. `fw/poke` is a firmware
image of about 80 lines, built for the S31, C6 and C5: it reads one command per line from the console UART and executes it on the chip.
It is built on ESP-IDF's open start-up code, links the vendor PHY library and no Wi-Fi or Bluetooth stack.

| Command | What it does |
|---|---|
| `r ADDR N` | read N words |
| `w ADDR VALUE` | write a word, reply with what it reads back |
| `d ADDR N MS` | read N words, wait, read again; reply with the words that changed by themselves |
| `t ADDR VALUE BASE N MS` | snapshot N words at BASE, write VALUE to ADDR, wait, compare, restore; reply with the words that followed |
| `b` | address of a 4 KB buffer in RAM, for experiments that need the hardware to be given memory |
| `m [b]` | enable the modem clocks of the Wi-Fi module, or with `b` the Bluetooth module |
| `p [b]` | call the PHY bring-up for Wi-Fi, or with `b` for Bluetooth |

```
idf.py --preview set-target esp32s31 && idf.py build flash        # in fw/poke
python tools/fw_poke.py /dev/cu.usbserial-310 m 'd 20104000 400 500'   # which Wi-Fi MAC words run by themselves
python tools/fw_poke.py /dev/cu.usbserial-310 m 't 20104304 2f012d2c 20104000 400 0'   # what follows +0x304
```

**The radio with no stack.** `fw/poke` also wraps ESP-IDF's public RF test calls (`esp_phy_cert_test.h`): `x i` initialises,
`x r CHAN RATE` puts the PHY in receive, `x t CHAN RATE LEN NUM` sends NUM test packets, `x s` stops, `x g` prints the
receive counters. This is the vendor PHY library, used to get a known radio state under our own register experiments; what
it writes is not recorded. Example (E207): `fw_poke.py PORT_A m 'x i' 'x r 1 0'`, then `fw_poke.py PORT_B m 'x i' 'x t 1 0 100 200'`,
then `x s` and `x g` on A.

### 9.3 Reading a result

Each log entry in `docs/measured-behaviour.md` names the board, its silicon revision, the conditions and the raw output
file under `docs/reference/`. A table row in this document can be traced to a line of that output. If your board gives a
different answer, that is a finding: please open an issue with the chip revision and the output.

## 10. Sources and revision history

The measurement log is `docs/measured-behaviour.md` in the esp-open-radio repository, entries E176 and E178 to E210, with raw
captures under `docs/reference/`. The C3's memory-mapped pages are listed word by word in
`docs/reference/e180-host-sweeps.txt`.

Third-party source, used only for claims that were then tested on the chip: the esp32-open-mac project's `esp-pacs` and
`esp-wifi-hal` repositories (register names for the original ESP32's Wi-Fi MAC).

| Date | Change |
|---|---|
| 2026-12-01 | First issue: ESP32-C3, ESP32-S3, ESP32-C6, ESP32-C5, ESP32-S31 |
