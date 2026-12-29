# ESP32 Series Radio Register Reference

**Analog, RF, Bluetooth and Wi-Fi registers of the ESP32-C3, ESP32-S3, ESP32-C6, ESP32-C5 and ESP32-S31**

By Ahnaf Shahriar, Simantic. An esp-open-radio document. Not an Espressif publication.

## Contents

1. [About this document](#1-about-this-document)
2. [Introduction](#2-introduction)
3. [Conventions](#3-conventions)

**First radio: ESP32-C3 and ESP32-S3**

4. [ESP32-C3](#4-esp32-c3): access conditions, analog registers, memory-mapped blocks, Bluetooth LE baseband core, open items
5. [ESP32-S3](#5-esp32-s3): analog and RF blocks, Bluetooth LE baseband core, Wi-Fi MAC block

**Second radio: ESP32-C6, ESP32-C5 and ESP32-S31**

6. [ESP32-C6](#6-esp32-c6): analog bus, Bluetooth register block, Wi-Fi MAC block
7. [ESP32-C5](#7-esp32-c5): analog bus, Bluetooth register block, Wi-Fi MAC block, [Bluetooth programming sequences](#76-bluetooth-subsystem-blocks-registers-and-programming-sequences)
8. [ESP32-S31](#8-esp32-s31): analog bus, modem window, Bluetooth MAC, Wi-Fi MAC block, open items

**Reference**

9. [Reproducing the measurements](#9-reproducing-the-measurements): the tools and their commands
10. [Sources and revision history](#10-sources-and-revision-history)

[Appendix A: Register lists](#appendix-a-register-lists)

## 1. About this document

This reference describes the radio registers of five Espressif chips, the analog and RF blocks on all five and the
Bluetooth blocks as far as each has been measured: how each block is reached,
which control powers it, what it holds at reset and which bits can be written. These registers are not covered by the
vendor's datasheets or technical reference manuals; the radio is normally driven by a closed library.

It is written for people who want to work on the radio directly: firmware engineers building an open Bluetooth LE
controller, people modelling these chips in a simulator, and anyone who needs to know what the hardware does rather than
what a library does with it.

**Table 1-1: Chips, boards and coverage**

| Chip | Board measured | Silicon revision | Coverage in this revision |
|---|---|---|---|
| ESP32-C3 | QFN32 devkit | v0.4 | analog bus, power controls, defaults, writable bits, memory-mapped radio pages, Bluetooth LE baseband core |
| ESP32-S3 | QFN56 devkit | v0.2 | as the C3, including the Bluetooth LE baseband core |
| ESP32-C6 | QFN40 devkit | v0.2 | analog bus (which blocks answer; no values yet), Bluetooth register block, Wi-Fi MAC block |
| ESP32-C5 | devkit | v1.0 | analog bus and power controls (synthesiser blocks not reached), Bluetooth register block, Wi-Fi MAC block. Bluetooth MAC, baseband and timer with programming sequences (Section 7.6) |
| ESP32-S31 | Korvo-1 V1.1 | v0.0 | analog bus, power controls, writable bits, modem window layout, Bluetooth MAC (link layer core), Wi-Fi MAC block |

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

![Figure 2-1: Where the radio registers sit on the two chip families](assets/radio-families.svg)

**Figure 2-1: Where the radio registers sit on the two chip families**

The five chips fall into two families. The ESP32-C3 and ESP32-S3 share one layout, down to identical reset values in most
blocks. The ESP32-C6, ESP32-C5 and ESP32-S31 share another, with the analog master inside the modem window and the power
controls in the PMU. The analog block numbers are the same in both families.

### 2.3 How it was measured

Everything in this document comes from three sources:

1. **Published names.** Register and field names in capitals are from ESP-IDF's public headers.
2. **Our own reads and writes on our own boards.** Most of it from a host computer over USB with the chip in download
   mode and no firmware running (`tools/phy_poke.py`); the rest from firmware written for this project. Section 9 shows
   the tools and the exact commands.

3. **Addresses claimed by the ESP-SDR project** (ESPARGOS/esp-sdr) for the sample capture engine of the S3 and S31, each
   tested by our own writes (E223, E224).

No register here was found by disassembling a vendor binary. The samples of the capture engine were taken with the vendor's
receive test running, and the sections say so.

### 2.4 What this document is not

It is not a description of the vendor's calibration algorithm, and it does not yet say what most bits mean. It records
behaviour: reachability, reset state, writability. Each chapter ends with the open items for that chip.

## 3. Conventions

**Table 3-1: Terms and confidence tags**

| Term | Meaning |
|---|---|
| `0x62`, block 0x62 | an analog block, by its address on the internal analog bus |
| select bit | the bit that routes the analog master to one block |
| Default | the value after the block's power control is switched off and on |
| Writable bits | the mask that held `ff` and then `00` when written from the host |
| MEASURED | observed on the board named in section 1 |
| INFERRED | concluded from measurements or from published names, not observed directly |
| GUESS | an interpretation that has not been tested |
| NOT MEASURED | open; nothing should be assumed |
| HW QUIRK | a measured behaviour a reader would not expect |
| E176, E178 ... E210 | entries in the project's measurement log (Section 10) |

Addresses and register values are hexadecimal with a `0x` prefix; byte dumps are plain hexadecimal bytes. Bits are written `[msb:lsb]` or `[n]`; bit 0 is the least significant. Every table is numbered by chapter.

## 4. ESP32-C3

### 4.1 Access and power conditions

**Table 4-1: Access conditions per block**

| Block / Address | Condition for access | Confidence |
|---|---|---|
| Analog blocks | Power bit set in `RTC_CNTL_ANA_CONF` (`0x60008034`), select bit cleared in `ANA_CONFIG_REG` (`0x6000E044`), then a command to `0x6000E004` (Table 4-2) | MEASURED |
| Front end `0x60006000` | None. Answers in download mode | MEASURED |
| RF `0x6001C000`, `0x6001D000` | System clock on the PLL (`SYSTEM_SYSCLK_CONF` `SOC_CLK_SEL` = 1) and any one bit of `SYSTEM_WIFI_CLK_EN` set once since reset | MEASURED |
| BLE core `0x60031000` | Not reached from download mode. Firmware reaches it after `blecore_bringup()` | MEASURED |

**Table 4-2: Analog command word (`0x6000E004`)**

| Field | Bits | Description | Confidence |
|---|---|---|---|
| Block | [7:0] | Analog block number | MEASURED |
| Register | [15:8] | Register number << 8 | MEASURED |
| Data | [23:16] | Data << 16. The byte read is returned in [23:16] | MEASURED |
| Read | [26] | `0x04000000` | MEASURED |
| Write | [24] | `0x01000000` | MEASURED |
| Busy | [25] | Busy flag | MEASURED |

To reset an analog block to defaults, clear its power bit and set it again (MEASURED).

> [!WARNING]
> **HW QUIRK.** A chip reset does not reset an analog block to defaults. A power-bit cycle does, and deep sleep also does.

### 4.2 Analog bus blocks

#### 4.2.1 Block inventory

**Table 4-3: Analog blocks that exist**

| Block | Select bit | Power | Register repeat period | Description |
|---|---|---|---|---|
| 0x61 | any | NOT MEASURED |  | Not identified |
| 0x62 | 11 | `PLL_I2C_PU` |  | Status registers change between reads |
| 0x63 | 9 | `PLL_I2C_PU` | 32 | Not identified |
| 0x64 | 8 | `RFRX_PBUS_PU` | 32 | Not identified |
| 0x65 | 16 | `CKGEN_I2C_PU` | 32 | Not identified |
| 0x66 | 17 | NOT MEASURED |  | BBPLL (published) |
| 0x67 | 10 | none needed | 64 | Not identified |
| 0x69 | any | NOT MEASURED |  | Not identified |
| 0x6A | 13 | NOT MEASURED |  | Not identified |
| 0x6B | 12 | `TXRF_I2C_PU` | 32 | Not identified |
| 0x6D | 14 | NOT MEASURED |  | Not identified |

Ids 0x60, 0x68, 0x6C, 0x6E and 0x6F do not answer. Select bit 15 selects nothing found.

> [!NOTE]
> What `RTC_CNTL_OPTIONS0` `BB_I2C_FORCE_PU` gates is not found: no block needs it to answer.

In Table 4-4 to Table 4-9, Reset is the value after a power-bit reset. Writable mask is the mask that held `0xFF` then `0x00` when written from the host. NOT MEASURED in that column means the register has only been read.

#### 4.2.2 Block 0x62

> [!NOTE]
> Status registers of this block change between reads.

**Table 4-4: Block 0x62 registers (select bit 11, power `PLL_I2C_PU`)**

| Register | Reset | Bits [7:0] | Writable mask |
|---|---|---|---|
| 0 | `0x70` | `0111 0000` | `0xFF` |
| 1 | `0x00` | `0000 0000` | `0xFF` |
| 2 | `0x18` | `0001 1000` | `0xFF` |
| 3 | `0x71` | `0111 0001` | `0xFF` |
| 4 | `0x2C` | `0010 1100` | `0xFF` |
| 5 | `0x7F` | `0111 1111` | `0x00` |
| 6 | `0x04` | `0000 0100` | `0x00` |
| 7 | `0x04` | `0000 0100` | `0x00` |
| 8 | `0x80` | `1000 0000` | `0xFF` |
| 9 | `0xF0` | `1111 0000` | `0xFF` |
| 10 | `0xA0` | `1010 0000` | `0xFF` |
| 11 | `0x24` | `0010 0100` | `0xFF` |
| 12 | `0x04` | `0000 0100` | `0x00` |

#### 4.2.3 Block 0x63

**Table 4-5: Block 0x63 registers (select bit 9, power `PLL_I2C_PU`, repeats every 32 registers)**

| Register | Reset | Bits [7:0] | Writable mask |
|---|---|---|---|
| 0 | `0x37` | `0011 0111` | `0xFF` |
| 1 | `0xA3` | `1010 0011` | `0xFF` |
| 2 | `0x00` | `0000 0000` | `0xFF` |
| 3 | `0x29` | `0010 1001` | `0xFF` |
| 4 | `0x66` | `0110 0110` | `0xFF` |
| 5 | `0x66` | `0110 0110` | `0xFF` |

#### 4.2.4 Block 0x64

**Table 4-6: Block 0x64 registers (select bit 8, power `RFRX_PBUS_PU`, repeats every 32 registers)**

| Register | Reset | Bits [7:0] | Writable mask |
|---|---|---|---|
| 4 | `0x48` | `0100 1000` | `0xFF` |
| 5 | `0x12` | `0001 0010` | `0xFF` |
| 6 | `0x10` | `0001 0000` | `0xFF` |
| 7 | `0x48` | `0100 1000` | `0xFF` |
| 8 | `0x84` | `1000 0100` | `0xFF` |
| 9 | `0x00` | `0000 0000` | `0xFF` |
| 10 | `0xFF` | `1111 1111` | `0xFF` |

#### 4.2.5 Block 0x65

**Table 4-7: Block 0x65 registers (select bit 16, power `CKGEN_I2C_PU`, repeats every 32 registers)**

| Register | Reset | Bits [7:0] | Writable mask |
|---|---|---|---|
| 0 | `0x63` | `0110 0011` | NOT MEASURED |
| 1 | `0x88` | `1000 1000` | NOT MEASURED |
| 2 | `0x10` | `0001 0000` | NOT MEASURED |

#### 4.2.6 Block 0x67

**Table 4-8: Block 0x67 registers (select bit 10, power: none needed, repeats every 64 registers)**

| Register | Reset | Bits [7:0] | Writable mask |
|---|---|---|---|
| 0 | `0x00` | `0000 0000` | NOT MEASURED |
| 2 | `0x2A` | `0010 1010` | NOT MEASURED |
| 3 | `0xF4` | `1111 0100` | NOT MEASURED |
| 4 | `0x10` | `0001 0000` | NOT MEASURED |
| 5 | `0x10` | `0001 0000` | NOT MEASURED |
| 6 | `0x10` | `0001 0000` | NOT MEASURED |
| 7 | `0x10` | `0001 0000` | NOT MEASURED |
| 8 | `0x10` | `0001 0000` | NOT MEASURED |
| 9 | `0x10` | `0001 0000` | NOT MEASURED |
| 10 | `0x10` | `0001 0000` | NOT MEASURED |
| 11 | `0x10` | `0001 0000` | NOT MEASURED |
| 12 | `0x10` | `0001 0000` | NOT MEASURED |
| 13 | `0x10` | `0001 0000` | NOT MEASURED |
| 14 | `0x10` | `0001 0000` | NOT MEASURED |
| 15 | `0x10` | `0001 0000` | NOT MEASURED |
| 16 | `0x10` | `0001 0000` | NOT MEASURED |
| 17 | `0x10` | `0001 0000` | NOT MEASURED |
| 18 | `0x10` | `0001 0000` | NOT MEASURED |
| 19 | `0x10` | `0001 0000` | NOT MEASURED |
| 20 | `0x1E` | `0001 1110` | NOT MEASURED |
| 21 | `0x1E` | `0001 1110` | NOT MEASURED |
| 22 | `0x1E` | `0001 1110` | NOT MEASURED |
| 23 | `0x1E` | `0001 1110` | NOT MEASURED |
| 24 | `0x1E` | `0001 1110` | NOT MEASURED |
| 25 | `0x1E` | `0001 1110` | NOT MEASURED |
| 26 | `0x1E` | `0001 1110` | NOT MEASURED |
| 27 | `0x1E` | `0001 1110` | NOT MEASURED |
| 28 | `0x1E` | `0001 1110` | NOT MEASURED |
| 29 | `0x1E` | `0001 1110` | NOT MEASURED |
| 30 | `0x1E` | `0001 1110` | NOT MEASURED |
| 31 | `0x1E` | `0001 1110` | NOT MEASURED |
| 36 | NOT MEASURED |  | NOT MEASURED |
| 37 | NOT MEASURED |  | NOT MEASURED |
| 40 | NOT MEASURED |  | NOT MEASURED |
| 41 | NOT MEASURED |  | NOT MEASURED |
| 44 | NOT MEASURED |  | NOT MEASURED |
| 45 | NOT MEASURED |  | NOT MEASURED |
| 48 | NOT MEASURED |  | NOT MEASURED |
| 49 | NOT MEASURED |  | NOT MEASURED |
| 52 | NOT MEASURED |  | NOT MEASURED |
| 53 | NOT MEASURED |  | NOT MEASURED |
| 54 | NOT MEASURED |  | NOT MEASURED |
| 55 | NOT MEASURED |  | NOT MEASURED |
| 56 | NOT MEASURED |  | NOT MEASURED |

> [!NOTE]
> Block 0x67 has 64 registers. Reset values were read for registers 0 to 31 only (E178); the rows after 31 are registers of interest with no value yet.

#### 4.2.7 Block 0x6B

**Table 4-9: Block 0x6B registers (select bit 12, power `TXRF_I2C_PU`, repeats every 32 registers)**

| Register | Reset | Bits [7:0] | Writable mask |
|---|---|---|---|
| 1 | `0x68` | `0110 1000` | `0xFF` |
| 2 | `0x36` | `0011 0110` | `0xFF` |
| 3 | `0xAB` | `1010 1011` | `0xFF` |
| 4 | `0x08` | `0000 1000` | `0xFF` |
| 5 | `0x78` | `0111 1000` | `0xFF` |
| 6 | `0xA8` | `1010 1000` | `0xFF` |
| 7 | `0x59` | `0101 1001` | `0xFF` |
| 8 | `0x04` | `0000 0100` | `0xFF` |
| 9 | `0x00` | `0000 0000` | `0xFF` |
| 10 | `0xD8` | `1101 1000` | `0xFF` |
| 11 | `0x07` | `0000 0111` | `0xFF` |

### 4.3 Memory-mapped blocks

**Table 4-10: Memory-mapped blocks**

| Block / Address | Size seen | Words non-zero when cold |
|---|---|---|
| Front end `0x60006000` | 128 words, repeated every `0x200` | 41 |
| RF `0x6001C000` (the published `NRX` base is `+0xC00`) | whole page, no repeat | 193 |
| `0x6001D000` (published `BB` base) | up to `+0x3FC` | 34 |
| Bluetooth baseband `0x60011000` | whole page | 552 |
| `0x60033000` | whole page | 78 |
| `0x60035000` | whole page | 56 |
| Analog-I2C master page `0x6000E000` | 256 words, repeated every `0x400` | 20 |
| Front end 2 `0x60005000` (published base) | reads zero everywhere | 0 |

The cold value of every word is in the raw sweep, `docs/reference/e180-host-sweeps.txt`.

### 4.4 Bluetooth LE baseband core

The link layer hardware on the ESP32-C3 is a baseband core at `0x60031000`. It is not driven a packet at a time. Software describes a radio event in shared memory and gives the core a start time. The core runs the event (transmit, receive, access-address match, CRC, whitening) and raises an interrupt. The ESP32-S3 rev v0.2 carries the same core at the same address (measured for the controller, not re-measured for this document).

The register layout below `+0x0B0` follows the RivieraWaves RW-BLE core as documented in public datasheets of other licensees of that core. `docs/rw-ble-registers.md` in the repository transcribes it at bitfield level. Everything marked MEASURED was established on the ESP32-C3 by project firmware and differs from, or is absent from, those datasheets.

#### 4.4.1 Identification and control

**Table 4-11: Identification and control registers**

| Offset | Register | Access | Description | Confidence |
|---|---|---|---|---|
| `+0x000` | `RWBLECNTL` | R/W | Core control (public layout) | INFERRED |
| `+0x004` | `VERSION` | RO | Reads `0x09001B00` on the C3 and the S3. The documented parts report an older type | MEASURED |
| `+0x008` | `RWBLECONF` | RO | Configuration (public layout) | INFERRED |
| `+0x060` | `ERRORTYPESTAT` | RO | Error status. Measured: bits [4] and [22] on an exchange-memory access error; bit [21] then bit [9] when an event reaches the air with an unmapped memory block | MEASURED (bit behaviour) |

#### 4.4.2 Interrupts

The core has one CPU interrupt source (`ETS_RWBLE_INTR_SOURCE`). `INTCNTL` enables, `INTSTAT` and `INTRAWSTAT` report, `INTACK` clears.

**Table 4-12: Interrupt registers**

| Offset | Register | Access |
|---|---|---|
| `+0x00C` | `INTCNTL` | R/W |
| `+0x010` | `INTSTAT` | RO |
| `+0x014` | `INTRAWSTAT` | RO |
| `+0x018` | `INTACK` | W |

**Table 4-13: Interrupt bits on the ESP32-C3**

| Bits | Description | Confidence |
|---|---|---|
| [2] | Packet received | MEASURED |
| [5] | Event end | MEASURED |
| [9] | Connection event interrupt | MEASURED |
| [11] | Event timer: rises at the half-slot written to `EVTNEXT` | MEASURED |

#### 4.4.3 Timebase

The timebase is MEASURED. It differs from the public datasheets, which describe a 625 µs slot counter and a 1 µs up-counter.

**Table 4-14: Timebase registers**

| Offset | Register | Bits | Description | Confidence |
|---|---|---|---|---|
| `+0x01C` | `BASETIMECNT` | [26:0] | Half-slot counter. One count is 312.5 µs (312.5054 µs measured against the system timer over 5 s) | MEASURED |
|  |  | [31] | Sample request: write 1 to capture both counters. Clears itself | MEASURED |
| `+0x020` | `FINETIMECNT` | [9:0] | Position inside the half-slot, in units of 0.5 µs. Counts down from 624 to 0 | MEASURED |

#### 4.4.4 Event scheduling

An event is described in exchange memory and started through the registers in Table 4-15 (MEASURED).

> [!WARNING]
> **HW QUIRK.** The core refuses an event whose start time has passed. It reports a skip and does not run the event late.

**Table 4-15: Event scheduling registers**

| Offset | Register | Description | Confidence |
|---|---|---|---|
| `+0x0EC` | `EVTNEXT` | Half-slot at which interrupt bit [11] rises | MEASURED |
| `+0x100` | `EVTPROG` | Write a scheduler slot number with bit [31] set to start it. The low nibble reads back the current slot | MEASURED |
| `+0x2CC` | `SEQSTATE` | Event sequencer state: high byte non-zero while an event runs | MEASURED |
| `+0x2D8` | `EVTHANDSHAKE` | The core sets bit [21] at the timer fire and bit [15] at event end. Software acknowledges with bit [0] | MEASURED |

> [!NOTE]
> Three further registers are written by the controller around every event and are not understood: `+0x0F0`, `+0x32C` and `+0x38C`. Their function is an open item.

#### 4.4.5 Exchange memory

The memory the core shares with software is ordinary SRAM reached through a table of mapping registers. An offset in exchange memory is fixed; the RAM behind it is chosen by software. There are 56 pages of 1 KB.

**Table 4-16: Exchange-memory mapping registers**

| Offset | Count | Description | Confidence |
|---|---|---|---|
| `+0x204` | 48 words | Mapping entries 0 to 47 | MEASURED |
| `+0x2E0` | 8 words | Mapping entries 48 to 55 | MEASURED |
| `+0x2C4` | 1 word | Valid bits for entries 0 to 31. An entry is used only when its bit is set | MEASURED |
| `+0x2C8` | 1 word | Valid bits for entries 32 to 63 | MEASURED |

A mapping entry has the following form. The RAM must therefore lie in the first megabyte above `0x3FC00000`.

```
(exchange-memory offset >> 2) << 18 | ((RAM address - 0x3FC00000) >> 2) & 0x3FFFF
```

Table 4-17 lists the structures the open controller places in exchange memory. The offsets of the first two are the core's; the rest are this controller's own allocation.

**Table 4-17: Exchange-memory structures of the open controller**

| Exchange-memory offset | Description |
|---|---|
| `0x0000` | Exchange table, 16 bytes per scheduler slot |
| `0x0100` | Channel table, 40 entries |
| `0x1000` | Receive descriptors, 10 of 20 bytes |
| `0x1400` | Transmit descriptors, 14 bytes each |
| `0x2400`, `0x2440` | Advertising data, scan response data |
| `0x3000` | Transmit buffers, 256 bytes apart |
| `0x7800` | Receive buffers, nine of 1024 bytes. A descriptor's data pointer is its buffer + 5 |

Each link is described by a control structure of about 90 bytes (access address, channel, hop, channel map, keys, window widening, transmit descriptors). There are 8; the first serves advertising, scanning and initiating. Their field layout is in the controller source (`components/blecore`) and is not reproduced here.

### 4.5 Open items

> [!WARNING]
> A pulse froze the board (E176). It is an open item.

**Table 4-18: Open items**

| Item | Block | Open question | Evidence |
|---|---|---|---|
| 1 | Memory-mapped radio words | Writes to any word: which bits of the front-end and RF words are writable, and what they do. Nothing has been written there by this project |  |
| 2 | Front-end words `+0x104` / `+0x110` | They look like an indirect port (a command word and a busy or data word). What it addresses is unknown |  |
| 3 | Block 0x62 | What makes the synthesiser act on a new setting, and what status registers 5, 6, 7 and 12 report |  |
| 4 | Blocks 0x65 and 0x67 | Read only so far. The purpose of 0x65 is unknown |  |
| 5 | Block 0x67, RF and baseband words | Registers 32 to 63 of block 0x67, and what the RF and baseband words do: they have cold values here and nothing else |  |
| 6 | `0x60011000`, `0x60033000`, `0x60035000` | Cold values only. Which of these belong to the radio and which to the link layer's core is not sorted |  |
| 7 | All | Behaviour under a running radio. Everything here is at rest: no transmit, no receive, no channel change, no temperature change, one board |  |
| 8 | BLE core from the host | What download mode lacks for `0x60031000` to answer |  |
| 9 |  | The pulse that froze the board | E176 |
| 10 | Baseband core | Registers `+0x0F0`, `+0x32C`, `+0x38C`, and every register above `+0x0B0` not listed in 4.4 |  |

## 5. ESP32-S3

Host measurements only (E181, E208 to E210; raw output `docs/reference/e181-s3-host.txt`), except where a subsection states that
firmware was used. Every value in this section was read after a power-on reset (a reset through the board's UART bridge,
which restores the analog blocks) or follows from writes made during the tests: none is state left by an application.

### 5.1 Access and power conditions

The radio of the S3 is reached exactly as that of the C3: same analog-I2C words, same four power bits in
`RTC_CNTL_ANA_CONF`, same clear-and-set reset of a block, same page addresses.

The memory-mapped pages of Section 5.3 were read with the system clock on the PLL and `SYSTEM_WIFI_CLK_EN` = `0xFFFFFFFF`.

> [!NOTE]
> The RF page reads zero with the PLL alone. Whether the PLL is needed at all was not separated on this chip.

### 5.2 Analog bus blocks

#### 5.2.1 Block map and power-on defaults

The reset values are the power-on defaults with the four power bits set (registers 0 to 12). Confidence: MEASURED.

**Table 5-1: Analog blocks, select bits and power-on defaults**

| Block | Select bit (S3) | Select bit (C3) | Reset (power-on, four power bits set) | Same as C3 default? |
|---|---|---|---|---|
| 0x61 | `ANA_CONFIG` [22] (E246) | any | `0F 02 08 49 52 00 80 0F 53`; reads zero before the power bits are set | not compared |
| 0x62 | 11 | 11 | `70 00 18 71 2C 7F 04 05 80 F0 A0 24 04` | yes, writable registers byte for byte |
| 0x63 | 9 | 9 | `37 A3 00 29 66 66` | yes |
| 0x64 | 8 | 8 | `00 00 00 00 48 12 10 48 84 00 FF` | yes |
| 0x65 | 16 | 16 | `63 88 10` | yes |
| 0x66 BBPLL | 17 | 17 | `18 25 50 08 6B 80 63 00 C1 92 03` | not compared |
| 0x67 | 10 | 10 | Not reset by any power bit. Power-on: `00 00 2A F4`, sixteen `10`, sixteen `1E`, sixteen `90`, `00 00 55 55 AA 00 00 00 00 00 00 00` | yes, registers 0 to 35 |
| 0x69 | 18 | any | `00 60 11 00 60 11 2F 00 05` | published (`I2C_SAR_M`); not compared |
| 0x6A | 13 | 13 | `77 77 58 82 1C 11 10 73` | not compared |
| 0x6B | 12 | 12 | `00 68 36 AB 08 78 A8 59 04 00 D8 07` | yes |
| 0x6D | 14 | 14 | `F0 04 80 04 98 18 98 18 1F 0F 00 04 16 4E 80` | not compared |

As on the C3, the registers of 0x63, 0x65 and 0x6B repeat every 32, and those of 0x67 every 64.

#### 5.2.2 Writable bits

Each register was written `0xFF`, then `0x00`, then restored. Confidence: MEASURED.

**Table 5-2: Writable analog registers**

| Block | Fully writable registers | Registers not writable | Description |
|---|---|---|---|
| 0x62 | 0 to 4, 8 to 11 | 5, 6, 7, 12 | Registers not writable are live status. They move while the other registers are written (0x62.5 follows 0x62.1) |
| 0x63 | 0 to 5 | 6 | |
| 0x64 | 0, 1, 3 | 2 | |
| 0x6B | 1 to 11 | 0 | |

Blocks 0x6B and 0x67 are plain storage at rest: no bit of 0x6B registers 1 to 11, or of 0x67 registers 0 to 3, 28 to 31
and 52 to 56, changes a front-end word or an analog status register (E209).

#### 5.2.3 Synthesiser tuning loop

The loop is started by host writes, after the cold start, with no firmware (MEASURED, E208).

**Table 5-3: Synthesiser tuning loop procedure**

| Step | Register | Value | Purpose and observed behaviour |
|---|---|---|---|
| At rest | none | none | The code in use, `0x62.5`, sits at `0x7F` (top of range) |
| Start | `0x63.3` | bit [1] set | `0x62.5` settles by itself in `0x4F`..`0x5F` from any start value written to `0x62.1`; `0x62.12` alternates `0x00` / `0x04` / `0x08` |
| Hold | `0x62.0` | bit [7] set | `0x62.5` reads `0x50` steadily |
| Force a code | `0x62.2` | bit [7] set, code in its low bits | `0x62.6` bits [3:0] show the low four bits of the code |

> [!NOTE]
> Nothing was measured on air. Whether the held code is right for a channel is NOT MEASURED.

### 5.3 Memory-mapped blocks

#### 5.3.1 Pages and comparison with the ESP32-C3

**Table 5-4: Memory-mapped pages, ESP32-S3 against ESP32-C3**

| Page | Description | Non-zero words, S3 | Non-zero words, C3 | Same address | Same value |
|---|---|---|---|---|---|
| `0x60006000` | Front end (repeats every `0x200`) | 41 | 41 | 41 | 41 |
| `0x6001C000` | RF | 193 | 193 | 193 | 163 |
| `0x6001D000` | Not identified | 35 | 34 | 34 | 29 |
| `0x60011000` | Bluetooth baseband | 552 | 552 | 552 | 536 |
| `0x60033000` | Wi-Fi MAC (Section 5.5) | 76 | 78 | 76 | 75 |
| `0x60035000` | Not identified | 52 | 56 | 52 | 44 |
| `0x60005000` | Not identified | 0 | 0 | none | none |

The words at the end of each quarter of the RF page (`+0x3FC`, `+0x7FC`, `+0xB84`, `+0xFFC`) and `0x6001D3FC` differ
between the chips and look like revision stamps (GUESS).

> [!NOTE]
> The S3 column is from power-on (E210). The C3 column was read after an application and a chip reset. On the S3 such a
> reset leaves application state in 18 words (`0x6001C050`, `0x6001D090`, four in `0x60033000`, twelve in
> `0x60035000`), so the C3 counts for the last two pages may include a few such words.

#### 5.3.2 Front-end words

The words were written from the host (E208, E209). Nothing follows them while the radio paths are idle.

**Table 5-5: Front-end words (page `0x60006000`)**

| Offset | Reset | Bits that hold | Description | Confidence | Evidence |
|---|---|---|---|---|---|
| `+0x040` | `0x00000000` | [31:0] | No front-end, RF or analog register follows any bit | MEASURED | E208, E209 |
| `+0x07C` | `0xC0000000` | all but [15:14] | | MEASURED | E208, E209 |
| `+0x0C8` | | [20:0] | Reads back as written; does not change what `+0x0CC` reads | MEASURED | E208, E209 |
| `+0x0CC` | | [31:0] | Reads back as written | MEASURED | E208, E209 |
| `+0x104` | `0x5FFE0000` | [31:0] | Any of bits [14:1] set makes `+0x110` bit [31] read one | MEASURED | E208, E209 |
| `+0x110` | `0x00000050` | [29:0] | Bit [30] set by the first write to `+0x104`; bit [31] as described for `+0x104` | MEASURED | E208, E209 |
| `+0x140` | `0x08000000` | [28:0] | No word follows any bit | MEASURED | E208, E209 |
| `+0x144` | `0x00000000` | NOT MEASURED | No word follows any bit; `+0x15C`, `+0x160`, `+0x164`, `+0x174` stay zero | MEASURED | E208, E209 |

### 5.4 Bluetooth LE baseband core

MEASURED on this board by the project's own firmware (log entries E162 and E169), not from the host.

- The core is at `0x60031000`, the C3 address, and `VERSION` (`+0x004`) reads `0x09001B00`, the C3 value.
- It reads all zero until the Wi-Fi/Bluetooth power domain is released (`RTC_CNTL_DIG_PWC` and `DIG_ISO` force bits
  cleared) and the module clocks are enabled, as on the C3.
- The open controller written for the C3 runs on it: advertising on all three channels, and connections as peripheral and
  as central, with the same exchange-memory mapping registers and event registers as in section 4.4.
- One difference was found: the S3 headers define no Bluetooth low-power clock divider registers, so that step of the C3
  bring-up is left out.

> [!NOTE]
> Whether the low-power clock of the S3 is correct without that step has not been measured.

Everything in section 4.4 therefore applies to the S3 at this revision, with that one caveat.

### 5.5 Wi-Fi MAC block

Base `0x60033000`.

#### 5.5.1 Access and state conditions

MEASURED from the host (E204, raw output `docs/reference/e204-s3-wifi-mac-*.txt`), with `SYSCON_WIFI_CLK_EN_REG`
(`0x60026014`) written all ones. The headers publish none of the registers of this block.

> [!WARNING]
> The board had run vendor Wi-Fi firmware before the test, and a chip reset does not clear this block. No value found in
> the block is therefore given here, only the effects of writes made during the tests.

#### 5.5.2 Transmit slots and interrupts

**Table 5-6: Transmit slot, interrupt and counter registers (host measurements)**

| Function | Offset / Register | Description | Confidence | Evidence |
|---|---|---|---|---|
| Transmit slot n (0..7) | two words `+0xCCC`, `+0xCD0`, each + 8 × n | Masks `0xFF3FFFFF`, `0xFFFFFFFF` | MEASURED | E204 |
| Slot trigger | bit [21] of `+0xCD0` + 8 × n | Sets bit 23 − n of `+0xCA8`; bits 0 to 29 each tried alone | MEASURED | E204 |
| Slot status and clear | `+0xCA8` bits [23:16], clear `+0xCA4` | `+0xCAC` does not clear | MEASURED | E204 |
| Interrupt group | raw `+0xC38`, enable `+0xC34`, masked `+0xC3C`, clear `+0xC40` | `0x1FA8FFFF` writable; bit [19] raised by a slot trigger; `+0xC30` has the same mask and did not gate the masked word | MEASURED | E204 |
| Other raw-interrupt sources | `+0xC50` (bit [3]), trigger of slot 1 (bit [26]) | Function unknown | MEASURED | E204 |
| Running counter | `+0xD4C` | Changes between two reads | MEASURED | E204 |

The transmit-slot and interrupt layout is older than that of the C6 and matches neither it nor the original-ESP32 offsets
published by esp32-open-mac. The receive side does match the ESP32. The following are at the ESP32 offsets on the S3 and
C3 (blob MMIO scan; on the C3, esp32-open-mac with only the base address changed receives beacons in the simulator):

- the RX descriptor list base/next/last at `+0x088`/`+0x08C`/`+0x090` (the C6 has them 4 lower);
- the `+0x084` reload strobe;
- the address filters at `+0x000`/`+0x040`, with masks at `+0x020`/`+0x024` (enable bit [16]) and ACK enable `+0x064`.

The mechanism (trigger bit [21], interrupt bit [19], reversed status bits, write-one-to-clear neighbours) is the same on
all four chips measured.

#### 5.5.3 Timer, receive list and follower words

Measured from firmware (`fw/poke`, E206; raw output `docs/reference/e206-s3-fw-*.txt`).

**Table 5-7: Timer, receive and follower registers (firmware measurements)**

| Function | Offset / Register | Description | Confidence | Evidence |
|---|---|---|---|---|
| Running timer | `+0xD4C` | About 1 MHz by command timing; written all ones, `+0xD48` zeroes it | MEASURED | E206 |
| Receive-list base | `+0x088`, 20 bits | The first write after a reset is copied into `+0x08C` (next); later writes are not | HW QUIRK | E206 |
| Receive-list reset | `+0xC00` bit [4] | Zeroes `+0x08C`; no other bit of the word does | MEASURED | E206 |
| Receive control | `+0x084` bits [31:29] | Writable; setting them with a descriptor list loaded and the vendor PHY enabled received nothing | MEASURED | E206 |
| Slot flags | `+0xD80` bits [27:20] | A non-zero first word of slot n (`+0xCCC` + 8 × n) clears bit 27 − n; slots 5 to 7 also show a 10-bit field in `+0xD78` | MEASURED | E206 |
| Other followers | `+0x174` + `0x24` × n (n = 0..7), `+0x2B4`, `+0xC50` | Each of the eight sets `0xFFF00000` in the word `0x10` above it; `+0x2B4` copies into `+0x2B0`; `+0xC50` changes ten words at once | MEASURED | E206 |

#### 5.5.4 Slot configuration

MEASURED (E207). The bits below are those of the slot words at `+0xCCC` + 8 × n.

- Bits [11:0] of `+0xCCC` + 8 × n, any one set, make the trigger stay pending (no status bit, no interrupt 19) for at
  least 1 s, with or without the vendor PHY enabled.
- Bits [27:24] clear the flag of the slot.
- No other bit of the slot words changes what a trigger does.

#### 5.5.5 Writable bits

243 words are writable. Every other word of the 4 KB block accepts nothing. Confidence: MEASURED.

The register list is Table A-1 in Appendix A.

#### 5.5.6 Sample capture

The Wi-Fi MAC block can write a run of words into a bank of internal RAM. It runs in download mode with no firmware (E223);
with no radio path on, every word it writes is zero. With the vendor receive test running the words are receiver samples
(E225).

**Table 5-8: Sample capture registers**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| Wi-Fi MAC `+0xD5C` | [14:0] | Number of words to write. 0: writes the whole bank and does not complete | MEASURED |
| | [16:15] | Rate: 0 = 80, 1 = 40, 2 and 3 = 16 words per microsecond | MEASURED |
| | [18] | Set by the hardware when the count is reached. Not writable | MEASURED |
| | [19] | Trigger: written 1 then 0 | MEASURED |
| | [28], [30] | Either set: the trigger writes nothing | MEASURED |
| | [31] | Enable: clear, nothing is written | MEASURED |
| Wi-Fi MAC `+0xD60` | [14:0] | Write index: the number of words written. Read only; 0 once the control word is 0 | MEASURED |
| `0x600C101C` `SENSITIVE_INTERNAL_SRAM_USAGE_3_REG` | [0] | `INTERNAL_SRAM_MAC_DUMP_USAGE`: hands `0x3FCB0000` to the capture | MEASURED |
| | [1] | Hands `0x3FCC0000` to the capture | MEASURED |
| | [2] | Hands `0x3FCD0000` to the capture. Stops the ROM loader | MEASURED |
| | [3] | Stops the ROM loader. Bank `0x3FCE0000` | INFERRED |
| Wi-Fi MAC `+0xD90` | [5:0], [11:6], [17:12], [23:18] | Byte lane written to byte 0, 1, 2, 3 of each word, one of 64 each | MEASURED |
| Sample word, lanes 0, 1, 2, 3 | [9:0], [19:10] | Signed 10-bit pair after the 20 MHz channel filter: I and Q | MEASURED (values); I and Q INFERRED |
| | [27:20] | Steps with the signal level: the gain index | INFERRED |

> [!WARNING]
> **HW QUIRK.** While a bank is handed over, the CPU does not read that RAM. Clear the bit before reading the capture.

### 5.6 Open items

Everything in the open items of the C3, and also:

- the C3 pages from power-on, for a clean word-by-word comparison;
- whether the synthesiser code the loop holds (Section 5.2.3, E208) is right for a channel;
- the registers of 0x6B, 0x67 and the front-end trigger words with a radio path running;
- a capture of a signal of known frequency (Section 5.5.6);
- the receive path on without the vendor library: the digital side comes up from the host with `SYSCON` `WIFI_BB_CFG` and `WIFI_BB_CFG_2` written, the analog side does not yet (E232).

## 6. ESP32-C6

### 6.1 Access and power conditions

#### 6.1.1 Measurement conditions

The analog blocks were read with the board as its own application had left it. No analog register values are listed,
because the content of a block after a vendor library has run is not a property of the chip. All accesses were reads,
except writes to the clock and select words of the analog-I2C master, which were restored afterwards.

> [!NOTE]
> NOT MEASURED: analog block defaults. They are to be measured after a power-on reset (as done for the S3).

#### 6.1.2 Analog-I2C master access

**Table 6-1: Conditions for analog bus access**

| Item | Register | Condition | Confidence |
|---|---|---|---|
| Analog-I2C master clock | `0x600AF800` (master), `0x600AF01C` (`MODEM_LPCON_CLK_CONF_FORCE_ON`) | `MODEM_LPCON_CLK_CONF` bit [2] (set already in download mode) is not sufficient. The master words read zero until `MODEM_LPCON_CLK_CONF_FORCE_ON` bit [2] (`0x600AF01C`) is set | MEASURED |
| Analog block access | `I2C_ANA_MST_ANA_CONF1` (`0x600AF81C`), `I2C1_CTRL` (`0x600AF804`) | `I2C_ANA_MST_ANA_CONF1` is written as `0x00FFFFFF` with the bit of the target block clear. The command goes to **`I2C1_CTRL`**, with the same word layout as the published code and no read flag. Nothing answers on `I2C0_CTRL` | MEASURED |

> [!WARNING]
> **HW QUIRK.** The clock enable bit in `MODEM_LPCON_CLK_CONF` alone leaves the master words reading zero. The force-on
> bit is also required.

### 6.2 Analog bus blocks

**Table 6-2: Analog blocks and select bits**

| Block | Select bit | Published | Confidence |
|---|---|---|---|
| 0x61 | [8] | yes | MEASURED |
| 0x62 | [5] | no | MEASURED |
| 0x63 | [4] | no | MEASURED |
| 0x66 | [7] | yes | MEASURED |
| 0x67 | [2] | no | MEASURED |
| 0x69 | [9] | yes | MEASURED |
| 0x6A | [6] | yes | MEASURED |
| 0x6B | [3] | no | MEASURED |
| 0x6D | [10] | yes | MEASURED |

All five published select bits match the measured ones, which validates the method. The four unpublished blocks carry
the same ids as on the C3. Block 0x62 has more registers than on the C3 (at least 19).

> [!NOTE]
> Blocks 0x64 and 0x65 did not answer in this state.

### 6.3 Memory-mapped timer at 0x600AD000

A 1 MHz timer runs at `0x600AD000` once the clocks of the Bluetooth module are on. The measured rate is
1.000071 MHz against the host clock over 5 s (MEASURED, E198). Nothing in the Bluetooth block itself counts.

### 6.4 Bluetooth register block

Evidence: E198. Silicon revision v0.2. Accessed from the host and from project firmware (`fw/poke`). All entries in
this subsection are MEASURED unless tagged otherwise.

#### 6.4.1 Location and access

- The block is at `0x600A2000`..`0x600A2FFF`, the same place as on the C5 and the S31.
- **The block cannot be reached from the host.** In download mode it reads all zero in each of these cases: with
  `CLK_BT_APB_FO` and `CLK_BT_FO` (`0x600A9818` bits [17], [18]); with `CLK_BT_APB_EN` and `CLK_BT_EN` (`0x600A9814`
  bits [17], [18]); with the clock power-state word `0x600A980C` set as the firmware has it; and with every bit of the
  six modem clock words set. No block of the window stops the loader.
- **The block appears under project firmware** after the ESP-IDF open-source call
  `modem_clock_module_enable(PERIPH_BT_MODULE)`.

**Table 6-3: Modem clock words after `modem_clock_module_enable(PERIPH_BT_MODULE)`**

| Register | Value | Confidence | Evidence |
|---|---|---|---|
| `0x600A9804` | `0x7E600000` | MEASURED | E198 |
| `0x600A980C` | `0x64646400` | MEASURED | E198 |
| `0x600A9814` | `0x00060000` | MEASURED | E198 |

> [!WARNING]
> What the start-up of the firmware provides that download mode lacks has not been found.

#### 6.4.2 Comparison with the C3 and C5

The first words of the block are those of the C3: `321e0f00 f5787001 1e080000`. The C3 reads
`321e0f00 f5787000 1e080000` at `0x60011000`. Against the block of the C5, 426 offsets are non-zero on both and 124
hold the same value.

#### 6.4.3 Parts

The block has three parts, as on the C5.

**Table 6-4: Bluetooth block parts**

| Part | Range | Date word | Writable words | Confidence |
|---|---|---|---|---|
| A | `+0x000`..`+0x1FF`, mirrored up to `+0x7FF` | none found | 72 | MEASURED |
| B | `+0x800`..`+0xBFF` | `0x02201240` at `+0xBFC` | 196 | MEASURED |
| C | `+0xC00`..`+0xCFF`, mirrored up to `+0xFFF` | none found | 17 | MEASURED |

Part B repeats every `0x100`: its 196 writable words are 4 × 49, and the date word reads at `+0x8FC`, `+0x9FC`, `+0xAFC`
and `+0xBFC`. Table 7-18 counts one period (49 words, date word `+0x8FC`).

> [!NOTE]
> Which part is the core of the link layer is not established. GUESS: part C or part B. Part A matches the radio-side
> block of the C3.

#### 6.4.4 Couplings between registers

Each writable bit of the block was toggled alone and the whole block compared, with mirrors left out. Only six
couplings exist.

**Table 6-5: Register couplings**

| Offset | Bits | Effect | Confidence | Evidence |
|---|---|---|---|---|
| `+0x058` | [0] | `+0x06C` bits [19:16] go to `0xF`; part C `+0xC38` bit [31] sets | MEASURED | E198 |
| `+0x084` | [10], [12] | The same bit of `+0x08C` sets | MEASURED | E198 |
| `+0x0FC` | [23], [24] | Bit [11], bit [12] of `+0x080` set | MEASURED | E198 |
| `+0x840` (part B) | [23] | Part A `+0x070` bits [31:28] read `0xD` | MEASURED | E198 |

#### 6.4.5 Register map

The tables list the registers of each part that hold or accept a value. Each register was written with all ones and all
zeros, then restored (E198).

The register list is Table A-2 in Appendix A.

The register list is Table A-3 in Appendix A.

**Table 6-6: Bluetooth block, part C registers**

| Offset | Default | Writable mask | Bits | Confidence |
|---|---|---|---|---|
| `+0xC00` | `0x0199A000` | `0xFFFFF000` | [31:12] | MEASURED |
| `+0xC04` | `0x13884E94` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0xC08` | `0x1B581388` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xC0C` | `0x5A1B4D03` | `0xFFFFFF1F` | [31:8], [4:0] | MEASURED |
| `+0xC10` | `0xD6D4B143` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xC14` | `0x767B0006` | `0xFFFFFFFE` | [31:1] | MEASURED |
| `+0xC18` | `0xFC000313` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xC1C` | `0x9A620000` | `0x9FFFFFFF` | [31], [28:0] | MEASURED |
| `+0xC20` | `0x00753000` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0xC24` | `0xFF8AD000` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0xC28` | `0x9A620000` | `0xDFFFFFFF` | [31:30], [28:0] | MEASURED |
| `+0xC2C` | `0x00753000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xC30` | `0xFF8AD000` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0xC34` | `0xF9BFC300` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0xC38` | `0x0001E001` | `0x00000000` | none | MEASURED |
| `+0xC3C` | `0x00000003` | `0x00000000` | none | MEASURED |
| `+0xC44` | `0x00000000` | `0xFFFF0000` | [31:16] | MEASURED |
| `+0xC48` | `0xA7200000` | `0xFFE00000` | [31:21] | MEASURED |
| `+0xCF8` | `0x02206170` | `0x3FFFFFFF` | [29:0] | MEASURED |

### 6.5 Wi-Fi MAC block

Base address `0x600A4000`. MEASURED from the host (E203, raw output `docs/reference/e203-c6-wifi-mac-*.txt`), with
`MODEM_SYSCON_CLK_CONF1_FORCE_ON` (`0x600A9818`) bits [16:0] set. The headers publish none of its registers. Unlike
the Bluetooth block (section 6.4), this block answers from the host.

> [!WARNING]
> **HW QUIRK.** A chip reset does not clear this block. The board had run vendor Wi-Fi firmware before the test, so no
> value found in the block is given here. Only the effect of writes made in the test is reported.

#### 6.5.1 Transmit, interrupt and counter registers

**Table 6-7: Wi-Fi MAC registers measured from the host**

| Function | Offset / Register | Description | Confidence | Evidence |
|---|---|---|---|---|
| Transmit slot n (0..7) | `+0xCF0`..`+0xCFC`, each + `0x10` x n | As the C5 (section 7.5.2) | MEASURED | E203 |
| Slot trigger | Bit [21] of `+0xCFC` + `0x10` x n | Sets bit [23 - n] of `+0xCB0` | MEASURED | E203 |
| Slot status and clear | `+0xCB0` bits [23:16], clear `+0xCAC` | As the C5 | MEASURED | E203 |
| Interrupt group 1 | Raw `+0xC44`, enable `+0xC40`, masked `+0xC48`, clear `+0xC4C` | As the C5, bit for bit | MEASURED | E203 |
| Interrupt group 2 | Raw `+0xC30`, enable `+0xC2C`, masked `+0xC34`, clear `+0xC38` | 15 bits (`0x00007FFF`) | MEASURED | E203 |
| Other raw-interrupt sources | `+0xDE4` (bit [27]), `+0xDEC` (bit [28]) | Function unknown | MEASURED | E203 |
| Counter | `+0xE28` | Reads zero and stands still in download mode | MEASURED | E203 |

#### 6.5.2 Behaviour under project firmware

MEASURED with project firmware (E206; `fw/poke`, raw output `docs/reference/e206-c6-fw-*.txt`).

**Table 6-8: Wi-Fi MAC behaviour under project firmware**

| Function | Offset / Register | Description | Confidence | Evidence |
|---|---|---|---|---|
| Running timer | `+0xE20` | About 1 MHz by command timing. `+0xE1C` zeroes it. From the host (E203) the block shows no running word | MEASURED | E206 |
| Receive-list base | `+0x084`, 20 bits (plus bits [23:20] kept) | The first write after a reset is copied into `+0x088`; later writes are not | MEASURED | E206 |
| Receive-list reset | `+0xC00` bit [4] | Zeroes `+0x088` | MEASURED | E206 |
| Slot flags | `+0xE4C` bits [27:20] | A non-zero third word of slot n (`+0xCF8` + `0x10` x n) clears bit [27 - n]. Slots 5 to 7 show a 10-bit field in `+0xE44` | MEASURED | E206 |
| Eight 20-bit pairs | `+0xD74` + 8 x n to `+0xD70` + 8 x n | When the first word is written all ones, the word below reads `0x000FFFFF` | MEASURED | E206 |
| Other followers | `+0x558`/`+0x55C`, `+0xE80`/`+0xE84`, `+0xC5C` | Two pairs where bit [31] moves to the other word. `+0xC5C` changes ten words at once | MEASURED | E206 |

#### 6.5.3 Behaviour with the PHY receiving

MEASURED with the vendor PHY put in receive on channel 1 by the public RF test calls of ESP-IDF, with no stack (E207).

**Table 6-9: Wi-Fi MAC behaviour with the PHY receiving**

| Function | Offset / Register | Description | Confidence | Evidence |
|---|---|---|---|---|
| Traffic interrupts | `+0xC44` bits [2], [3], [4], [5], [9], [10], [14] | Set by themselves within milliseconds of a clear while the PHY receives; never with the PHY idle | MEASURED | E207 |
| Receive control | `+0x080` | Bits [0] and [29] are strobes (read back zero). Bits [31], [30], [28], [27], [11:1] hold | MEASURED | E207 |
| Loading the receive list | `+0x070`, `+0x07C`, `+0x080`, `+0x084` | With `+0x070`, `+0x07C` and `+0x080` written all ones and the base in `+0x084`, the base appears in `+0x088`. With any one of the three left out, it does not. No frame was stored: descriptors and buffers were unchanged after 3 s | MEASURED | E207 |
| Slot configuration | `+0xCF8` + `0x10` x n, bits [11:0] | When non-zero, the trigger stays pending (no status, no interrupt 19), also with the PHY receiving | MEASURED | E207 |

#### 6.5.4 Writable bits

318 words are writable. Every other word of the 4 KB block accepts nothing.

The register list is Table A-4 in Appendix A.

### 6.6 Open items

**Table 6-10: Open items**

| Item | Status | Section |
|---|---|---|
| Analog block defaults after a power-on reset | NOT MEASURED | 6.1.1 |
| Blocks 0x64 and 0x65: no answer in the measured state | NOT MEASURED | 6.2 |
| What firmware start-up provides for Bluetooth access that download mode lacks | NOT MEASURED | 6.4.1 |
| Which Bluetooth part is the core of the link layer (GUESS: part C or part B) | NOT MEASURED | 6.4.3 |
| Function of the raw-interrupt sources at `+0xDE4` and `+0xDEC` | NOT MEASURED | 6.5.1 |

## 7. ESP32-C5

Measured from the host only (E182, raw output `docs/reference/e182-c5-host.txt`). The ESP32-C5 is a dual-band chip. The application on the board had not left the radio powered (`PMU_RF_PWC` read `0x0C000000`). Subsections that rest on later measurements state their own conditions.

### 7.1 Access and power conditions

#### 7.1.1 Analog bus masters

The chip has two analog bus masters.

**Table 7-1: Analog bus masters**

| Master | Access condition | Blocks reached | Confidence |
|---|---|---|---|
| Published `LP_I2C_ANA_MST`, `0x600B2400` | `LPPERI_CLK_EN` bit [29] set (clear in download mode: without it the busy bit never clears). One `DEVICE_EN` bit set per block, `ANA_CONF1` bit [8] clear, byte read in `I2C0_DATA` | 0x67 (bit [0]), 0x66 ([5]), 0x61 ([6]), 0x69 ([7]), 0x6D ([8]). No RF block under any power bit | MEASURED |
| Modem-side master `0x600AF800` (`DR_REG_I2C_ANA_MST_BASE` in the published modem `reg_base.h`; its registers are not described) | `MODEM_LPCON` clock enable and force-on bit [2]; `ANA_CONF1` `0x600AF81C` with one bit clear; command to `0x600AF804` | All of the above and the RF blocks | MEASURED |

#### 7.1.2 Board state after the analog bus measurements

The board was left with `LPPERI_CLK_EN` bit [29] set. `PMU_RF_PWC` was written back to `0x0C000000`.

### 7.2 Analog bus blocks

**Table 7-2: Analog blocks, select bits and power bits (E182)**

| Block | Select bit (C5) | Select bit (C6) | Power bit of `PMU_RF_PWC` (`0x600B0158`) required to answer | Register bytes when first powered by the test |
|---|---|---|---|---|
| 0x61 | 8 | 8 | none needed | Not listed: read after an application had run |
| 0x63 | 4 | 4 | `XPD_PLL_I2C` ([31]) | Not listed: it may have been left powered by the application |
| 0x66 BBPLL | 7 | 7 | none needed | Not listed: read after an application had run |
| 0x67 | 2 | 2 | none needed | Not listed: read after an application had run |
| 0x69 | 9 | 9 | none needed | Not listed: read after an application had run |
| 0x6A | 6 | 6 | none needed | Not listed: read after an application had run |
| 0x6B | 3 | 3 | `XPD_TXRF_I2C` ([28]) | `00 02 36 bb bb aa aa 00 00 07 18 3c 88 88 4c 80 a8 29 80 06 3d 82` |
| 0x6D | 10 | 10 | none needed | Not listed: read after an application had run |
| 0x6E | 11 | not seen | `XPD_TC5G_I2C` ([24]) | `03 35 77 57 45 03 00 51 77 07 01 00 44 25 22 04 51 07 04 51 07 04 51 07` |

Every select bit that the C5 shares with the C6 is the same. Block 0x6E is new. By its power bit it belongs to the 5 GHz side.

> [!WARNING]
> No block id answers as 0x62 (the synthesiser on the other chips; select bit [5] on the C6). With all power bits on, select bits [5] and [12] read `0x00` for every block id where an empty select reads `0xFF`. Something is on those two selects and is not responding.
> `GUESS`: the 2.4 GHz and 5 GHz synthesisers, waiting for a power or reset control not yet found.
> `XPD_CKGEN_I2C`, `XPD_RFRX_PBUS`, `XPD_RX5G_I2C` and `XPD_CKGEN5G` made no new block answer.

### 7.3 Memory-mapped blocks: free-running counters

`MEASURED` (E200) with project firmware: `fw/poke` over the USB serial/JTAG port of the chip, after `modem_clock_module_enable(PERIPH_BT_MODULE)` (ESP-IDF open source). Each 1 KB block of the modem window was compared across 100 ms.

**Table 7-3: Counters that run in the modem window**

| Address | Block | Observed count rate |
|---|---|---|
| `0x600AD800` (again at `0x600ADC00`) | Unnamed; the C6 has its 1 MHz timer at `0x600AD000` | About 1.2 million counts in the 100 ms window plus command time |
| `0x600A4E28` | Wi-Fi MAC block `+0xE28` (the S31's MAC timer is at `+0xE2C`) | About the same |
| `0x600A30BC` | `IEEE802154_REG_BASE` `+0x0BC` | 160 counts |
| `0x600AF480` (again every `0x100`) | `MODEM_LPCON` area | About 95 000 counts |

> [!NOTE]
> Exact rates have not been timed against the host on this chip. Nothing in the Bluetooth block counts.

### 7.4 Bluetooth register block

#### 7.4.1 Location and clock

`MEASURED` from the host (E199), silicon revision v1.0, download mode.

- The block is at `0x600A2000`..`0x600A2FFF`, the same place in the modem window as on the S31 (`0x20102000`).
- It reads all zero until `MODEM_SYSCON_CLK_BT_APB_FO` (`0x600A9C08` bit [7]) is set. That bit alone is enough.
- `CLK_BTBB_FO` and `CLK_BTMAC_FO` (bits [5] and [6]), alone or together, show nothing.
- Unlike the S31, a read without the clock returns zero and does not stop the loader.
- The first words are those of the S31: `0x321E0F01 0xF5787001`. Of the 154 offsets that are non-zero on both chips in the parts that the S31 capture covers, 74 hold the same value.

#### 7.4.2 Parts

The block has three parts, told apart by their date words and the period at which they repeat.

**Table 7-4: Parts of the Bluetooth block (E199)**

| Part | Range | Date word | Repeats every | Writable words |
|---|---|---|---|---|
| A | `+0x000`..`+0x1FF`, mirrored up to `+0x7FF` | `0x02412050` at `+0x1FC` | `0x200` | 84 |
| B | `+0x800`..`+0x9FF`, mirrored up to `+0xBFF` | `0x02401220` at `+0x908` | `0x200` | 51 |
| C | `+0xC00`..`+0xCFF`, mirrored up to `+0xFFF` | `0x02411070` at `+0xCF8` | `0x100` | 17 |

Part A is the counterpart of the C3 block at `0x60011000` (same leading words). Parts B and C have no identified counterpart.

> [!NOTE]
> `GUESS`: one of parts B and C is the core of the link layer.

#### 7.4.3 Behaviour

**Counting (E199).** With every modem clock on, nothing counts: no word of the block, of `0x600A8400`, `0x600AC000` or `0x600AD000` differed between two reads.

> [!WARNING]
> Side effects of the write test: `+0x0B0` read `0xA30000A3` afterwards (zero before) and `+0xC3C` read `0x00000003`.

**Couplings (E200).** Each of 3686 writable bits of parts A, B and C was toggled alone. Eight effects were found, six of them those of the C6. The C5 and the C6 therefore share the design of this block.

**Table 7-5: Couplings listed for parts A, B and C**

| Register and bits toggled | Effect | Evidence |
|---|---|---|
| `+0x058` bit [0] | `+0x06C` bits [19:16] and part C `+0xC38` bit [31] | E200 |
| `+0x058` bit [1] | `+0x070` bit [3] clears | E200 |
| `+0x084` bits [5], [10], [12] | The same bit of `+0x08C` | E200 |
| `+0x0FC` bits [23], [24] | `+0x080` bits [11], [12] | E200 |

**Vendor PHY bring-up (E200).** The vendor PHY bring-up for Bluetooth returns when called alone after the clock step. With the radio on, the same four counters run (Section 7.3) and no word of the Bluetooth block changes by itself.

#### 7.4.4 Registers

The following tables list the registers of each part that hold or accept a value (E199). Each was written all ones and all zeros, then restored.

The register list is Table A-5 in Appendix A.

The register list is Table A-6 in Appendix A.

**Table 7-6: Bluetooth block, part C**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0xC00` | `0x0052E008` | `0xFFFFF03F` | [31:12], [5:0] |
| `+0xC04` | `0x0BB84684` | `0xFFFFFFFC` | [31:2] |
| `+0xC08` | `0x17700BB8` | `0xFFFFFFFF` | [31:0] |
| `+0xC0C` | `0x5A1E7200` | `0xFFFFFF1F` | [31:8], [4:0] |
| `+0xC10` | `0xF254D143` | `0xFFFFFFFF` | [31:0] |
| `+0xC14` | `0x767B0000` | `0xFFFFFFFE` | [31:1] |
| `+0xC18` | `0xFC0007A6` | `0xFFFFFFFF` | [31:0] |
| `+0xC1C` | `0x9BEA0000` | `0x9FFFFFFF` | [31], [28:0] |
| `+0xC20` | `0x07A12000` | `0xFFFFFF00` | [31:8] |
| `+0xC24` | `0xF85EDF00` | `0xFFFFFF00` | [31:8] |
| `+0xC28` | `0xDA620000` | `0xDFFFFFFF` | [31:30], [28:0] |
| `+0xC2C` | `0x07A120F1` | `0xFFFFFFFF` | [31:0] |
| `+0xC30` | `0xF85EDFA3` | `0xFFFFFFFF` | [31:0] |
| `+0xC34` | `0x7E1FDA00` | `0xFFFFFF00` | [31:8] |
| `+0xC38` | `0x0001E001` | `0x00000000` | none |
| `+0xC3C` | `0x00000003` | `0x00000000` | none |
| `+0xC44` | `0x00000000` | `0xFFFF0000` | [31:16] |
| `+0xC48` | `0x28600000` | `0xFFE00000` | [31:21] |
| `+0xCF8` | `0x02411070` | `0x1FFFFFFF` | [28:0] |

### 7.5 Wi-Fi MAC block

#### 7.5.1 Access and conditions

`MEASURED` from the host (E202, raw output `docs/reference/e202-c5-wifi-mac-*.txt`), base `0x600A4000`, with `MODEM_SYSCON_CLK_CONF_FORCE_ON` (`0x600A9C08`) bits [2:0] set. The headers publish none of the registers of this block.

> [!WARNING]
> The board had run vendor Wi-Fi firmware before the test, and a chip reset does not clear this block. No value found in the block is given here: only the effect of the test writes.

#### 7.5.2 Transmit slots, interrupts and counter

**Table 7-7: Wi-Fi MAC functions measured from the host (E202)**

| Function | Offset / Register | Description |
|---|---|---|
| Transmit slot n (0..7) | Four words `+0xCF0`, `+0xCF4`, `+0xCF8`, `+0xCFC`, each + `0x10` x n | Masks `0xFFFFFFFF`, `0x003FFFFE`, `0xFFFFFFFF`, `0xEFDFFFFF`: the S31's slot (Section 8.5.3) 4 bytes lower |
| Slot trigger | Bit [21] of `+0xCFC` + `0x10` x n | Sets bit [23 - n] of `+0xCB0`; no other bit of the word does |
| Slot status and clear | `+0xCB0` bits [23:16], clear `+0xCAC` | Writing the set bits to `+0xCAC` clears them; `+0xCB4` does not |
| Interrupt group 1 | Raw `+0xC44`, enable `+0xC40`, masked `+0xC48`, clear `+0xC4C` | `0x1FB8FFFF` writable; masked = raw AND enable; bit [19] is raised by a slot trigger and cleared through `+0xC4C` only |
| Interrupt group 2 | Raw `+0xC30`, enable `+0xC2C`, masked `+0xC34`, clear `+0xC38` | 16 bits |
| Other raw-interrupt sources | `+0xC54` (bit [26]), `+0xC5C` (bit [3]), `+0xDEC` (bit [27]), `+0xDF4` (bit [28]) | Written all ones; function unknown |
| Running counter | `+0xE28` | Changes between two reads in download mode (the S31's `+0xE2C`, 1 MHz there; rate not measured here) |

Against the S31, 322 writable words sit at the same offset. From about `+0xC9C` up, the word of the C5 at X is the word of the S31 at X + 4.

> [!NOTE]
> What is known about the slot words of the S31 (section 8.5.3: the length-like field, the pending behaviour) has not been repeated on the C5.

#### 7.5.3 Timer, receive list and followers

`MEASURED` with project firmware (E206; `fw/poke`, raw output `docs/reference/e206-c5-fw-*.txt`).

**Table 7-8: Wi-Fi MAC functions measured from firmware (E206)**

| Function | Offset / Register | Description |
|---|---|---|
| Running timer | `+0xE28` | About 1 MHz by command timing; `+0xE24` zeroes it |
| Receive-list base | `+0x084`, 20 bits | Every write is mirrored in `+0x090`; `+0x088` did not load (the C6's does) |
| Receive-list reset | `+0xC00` bit [4] | Zeroes `+0x090`, and the whole word written all ones cleared the pointer words earlier firmware had left |
| Slot flags | `+0xE54` bits [27:20] | As the C6's `+0xE4C`; the 10-bit fields are in `+0xE4C` |
| Eight 20-bit pairs | `+0xD74` + 8 x n -> `+0xD70` + 8 x n | As the C6 |
| Other followers | `+0x56C`/`+0x570`, `+0xE88`/`+0xE8C`, `+0xC5C`, `+0x35C` | As the C6, 4 to 8 bytes higher; `+0x35C` moves three counters at `+0xE40` |

#### 7.5.4 Slot configuration

`MEASURED` (E207). The table lists the bits of the slot words that change what a trigger does. No other bit of the words of a slot changes it.

**Table 7-9: Slot configuration bits**

| Offset / Register | Bits | Description | Confidence | Evidence |
|---|---|---|---|---|
| `+0xCF8` + `0x10` x n | [11:0] | Any one bit set makes the trigger stay pending (no status bit, no interrupt 19) for at least 1 s, with or without the vendor PHY enabled | MEASURED | E207 |
| `+0xCF8` + `0x10` x n | [27:24] | Clear the flag of the slot | MEASURED | E207 |

#### 7.5.5 Writable bits

337 words are writable. Every other word of the 4 KB block accepts nothing.

The register list is Table A-7 in Appendix A.

### 7.6 Bluetooth subsystem: blocks, registers and programming sequences

This section covers E212 to E220. The [ESP32-C5 Bluetooth manual](chips/esp32c5.md) is newer and more complete.

#### 7.6.1 Overview and scope

This section describes the Bluetooth LE register blocks of the ESP32-C5 as far as they have been measured: where
they are, how they are clocked and reset, what each known register does, and the register sequences that send and
receive packets. The vendor publishes no reference for these blocks; its controller is a closed library.

No open controller runs on this chip yet. What exists is a polling proof of concept with interrupts masked. The Link
Layer is not implemented.

##### 7.6.1.1 Status summary

**Table 7-10: What has been demonstrated**

| Capability | Result | Section | Confidence |
|---|---|---|---|
| Transmit `ADV_NONCONN_IND` on channels 37, 38, 39 | 54 to 58 of about 60 frames per second received with a good CRC (channel 37) | 7.6.6.2 | MEASURED |
| Receive advertisements on channels 37, 38, 39 | 100 of 100 starts, 99 to 100 with a good CRC | 7.6.6.3 | MEASURED |
| Scannable advertising, response decided by firmware | 36 of 36 scan requests answered; 843 of 843 unwanted responses cancelled | 7.6.6.4 | MEASURED |
| Radio side of a connection (peripheral) | 200 of 200 events received and replied to, in three connections | 7.6.6.5 | MEASURED |
| Link Layer control procedures | none | n/a | NOT IMPLEMENTED |

##### 7.6.1.2 What still depends on vendor calls

> [!WARNING]
> The register writes in this section are the project's own. Three ESP-IDF calls are still required around them, and
> what they set is not yet known at register level.

**Table 7-11: Vendor calls still required**

| Call | Needed for | What is known |
|---|---|---|
| `modem_clock_module_enable(PERIPH_BT_MODULE)` | all access from firmware | Sets the clock enables of Section 7.6.2.3 |
| `esp_phy_enable(PHY_MODEM_BT)` | transmit and receive | Brings up the RF front end. Not characterised at register level here |
| `esp_btbb_enable()` | receive only | Without it nothing is received; transmit works without it. Which BTBB registers it sets is an open question |

##### 7.6.1.3 Conventions

- **Register names.** The vendor publishes no names for these registers. They are written as block prefix plus
  offset: `BTBB+0x1FC`, `BTMAC+0x200`, `BLETMR+0x00`. Names in capitals with a `MODEM_` or `RST_` prefix are the
  vendor's published names.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Hexadecimal carries a `0x` prefix. Times are in µs.
- **Access.** `R/W` read and write, `WO` write-only (reads 0), `RO` read-only, `W0C` holds until written 0.
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 7-12: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 7.6.7.1 |
| INFERRED | Concluded from measurements or from published bit names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour of this board or block that a reader would not expect |

#### 7.6.2 System integration

##### 7.6.2.1 Blocks

![Figure 7-1: Bluetooth subsystem blocks](assets/c5-bt-blocks.svg)

**Figure 7-1: Bluetooth subsystem blocks and their clock, reset and data paths**

##### 7.6.2.2 Memory map

**Table 7-13: Addresses used in this section**

| Address | Block | Contents | Confidence |
|---|---|---|---|
| `0x60010150` | Interrupt matrix | `INTERRUPT_CORE0_INT_STATUS_REG_0`, source status before any CPU enable | MEASURED |
| `0x600A1000`..`0x600A1FFF` | BTMAC | Bluetooth MAC: commands, events, packet format | MEASURED |
| `0x600A2000`..`0x600A2FFF` | BTBB | Bluetooth baseband, parts A, B, C | MEASURED; role INFERRED from bit names |
| `0x600A8400`..`0x600A85FF` | BLETMR | Bluetooth timer, three units | MEASURED; role INFERRED from bit names |
| `0x600A8800` | Modem event matrix | Address only | INFERRED from bit names |
| `0x600A9C08` | MODEM_SYSCON | Clock enables | MEASURED |
| `0x600A9C10` | MODEM_SYSCON | `MODEM_SYSCON_MODEM_RST_CONF`, reset bits | MEASURED |
| `0x600AD000` | Low-power timer | Address only | INFERRED from bit names |
| `0x600AD800` | Tick counter | Free-running counter, Section 7.6.5.2 | MEASURED |
| `0x600AF480` | Counter | Free-running, 48 MHz / 50 | MEASURED |

##### 7.6.2.3 Clocks and resets

**Table 7-14: Clock enables**

| Block | Enable | Behaviour when off | Confidence |
|---|---|---|---|
| BTBB | `MODEM_SYSCON_CLK_BT_APB_FO`, `0x600A9C08[7]`, or the module clock call | Every register returns `0x00000000` | MEASURED |
| BTMAC | The module clock call from firmware | Does not answer from the host loader | MEASURED |
| BLETMR | `MODEM_SYSCON_CLK_BLE_TIMER_EN`, set by the module clock call | Seven registers per 0x200 change when cleared | MEASURED |

**Table 7-15: Reset bits in `MODEM_SYSCON_MODEM_RST_CONF` (`0x600A9C10`)**

| Bit | Name | Restores | Confidence |
|---|---|---|---|
| [15] | `RST_BTMAC_APB` | Every BTMAC register | MEASURED |
| [16] | `RST_BTMAC` | No sampled BTBB register. Effect on BTMAC | NOT MEASURED |
| [17] | `RST_BTBB_APB` | `BTBB+0x000`..`+0x7FF` (48 of 48 sampled) | MEASURED |
| [18] | `RST_BTBB` | `BTBB+0x800`..`+0xFFF` (32 of 32 sampled) | MEASURED |
| [30] | `RST_BLE_TIMER` | Every BLETMR register | MEASURED |

> [!WARNING]
> **HW QUIRK.** A chip reset over USB serial/JTAG into the loader does not restore BTBB: after the stock controller
> had run, 114 of 1024 words differed from the default. Use the reset bits. The state left by `esp_btbb_enable()` also
> survives that reset. Other reset sources (power-on, watchdog, brownout, deep sleep) are NOT MEASURED.

##### 7.6.2.4 Interrupts

`0x60010150` shows each source before any enable in the CPU. None is set at rest.

**Table 7-16: Bluetooth interrupt sources in `0x60010150`**

| Bit | Source | Set by | Confidence |
|---|---|---|---|
| [4] | `BT_MAC` | An enabled pending BTMAC event (Section 7.6.4.1) | MEASURED |
| [5] | `BT_BB` | | NOT MEASURED |
| [7] | `LP_TIMER` | | NOT MEASURED |
| [9] | `BLE_TIMER` | Never seen set (Section 7.6.5.1) | MEASURED |
| [10] | `BLE_SEC` | | NOT MEASURED |

#### 7.6.3 Bluetooth baseband block (BTBB)

`0x600A2000`..`0x600A2FFF`. 546 words hold or accept a value. The default of every word and its writable bits are in
the reference file of Section 7.6.9 (`PAGEW` is the value after the reset bits, `MASK` the writable bits).

##### 7.6.3.1 Parts

The block has three parts, found by where the writable masks repeat and where a date-like word sits.

**Table 7-17: BTBB parts on the ESP32-C5**

| Part | Start | Mask repeats every | Date word | Writable words | Reset bit |
|---|---|---|---|---|---|
| A | `BTBB+0x000` | 0x200, up to `+0x7FF` | `BTBB+0x1FC` | 84 | [17] |
| B | `BTBB+0x800` | 0x200 | `BTBB+0x908` | 51 | [18] |
| C | `BTBB+0xC00` | 0x100 | `BTBB+0xCF8` | 17 | [18] |

##### 7.6.3.2 Comparison with the ESP32-C6 and ESP32-S31

**Table 7-18: The same block on three chips**

| Part | Property | ESP32-C5 | ESP32-C6 | ESP32-S31 |
|---|---|---|---|---|
| A | Repeat period | 0x200 | 0x200 | 0x200; `+0x400`..`+0x7FF` is a separate part |
| A | Date word | `+0x1FC` | `+0x158` | `+0x1FC` |
| A | Writable words | 84 | 72 | not counted |
| B | Repeat period | 0x200 | 0x100 | 0x200 |
| B | Date word | `+0x908` | `+0x8FC` | `+0x908` |
| B | Writable words | 51 | 49 | not counted |
| C | Repeat period | 0x100 | 0x100 | 0x100 |
| C | Date word | `+0xCF8` | `+0xCF8` | `+0xCF8` |
| C | Writable words | 17 | 17 | not counted |

**Table 7-19: Writable masks equal between the ESP32-C5 and ESP32-C6**

| Part | Words writable on both | With the same mask |
|---|---|---|
| A | 70 | 41 |
| B | 50 | 29 |
| C | 17 | 14 |

The part boundaries of the C5 are those of the S31; the first two parts of the C6 are shorter. A driver for these
chips therefore needs one register table per chip, not one shared table.

> [!NOTE]
> The comparison uses writable masks only. The C6 and S31 were read as found, not after their own reset bits, so no
> values are compared.

##### 7.6.3.3 Couplings between registers

Toggling 3686 bits one at a time found eight couplings, where writing one word changes another. Six are identical
to the ESP32-C6's. The list is in the evidence for E200 (Section 7.6.8).

#### 7.6.4 Bluetooth MAC block (BTMAC)

`0x600A1000`..`0x600A1FFF`. 148 writable words, no repeat, no free-running counters. The default of every word and
its writable bits are in the reference file of Section 7.6.9.

##### 7.6.4.1 Commands and events

Commands are write-only bits. Each event has its own register, which reads 1 when the event has happened and holds
until written 0.

**Table 7-20: Command bits**

| Register | Access | Command | Result | Confidence |
|---|---|---|---|---|
| `BTMAC+0x000[0]` | WO | Start transmit | Event `+0x100` | MEASURED |
| `BTMAC+0x004[0]` | WO | Start receive | Event `+0x100` | MEASURED |
| `BTMAC+0x008[0]` | WO | Go: run the packet after a start | Events `+0x104`, then `+0x10C`. Written without a start: event `+0x13C` | MEASURED |
| `BTMAC+0x010[0]` | WO | Disable: end the operation, required before the next start | Event `+0x110`, 8.6 µs later | MEASURED |

**Table 7-21: Event registers**

| Register | Event | Trigger | Clear | Confidence |
|---|---|---|---|---|
| `BTMAC+0x100` | Ready | Either start command; 100.5 µs after it | Write 0 | MEASURED |
| `BTMAC+0x104` | Address | End of preamble and access address, sent or received | Write 0 | MEASURED |
| `BTMAC+0x108` | Payload | The packet has a payload | Write 0 | MEASURED |
| `BTMAC+0x10C` | End | End of the packet | Write 0 | MEASURED |
| `BTMAC+0x110` | Disabled | After `+0x010[0]`, or a start refused by `+0x650` | Write 0 | MEASURED |
| `BTMAC+0x130` | CRC good | A packet arrived with a good CRC | Write 0 | MEASURED |
| `BTMAC+0x13C` | Illegal command | A command was written that the current state cannot take | Write 0 | MEASURED |

**Table 7-22: Interrupt registers**

| Register | Access | Function | Confidence |
|---|---|---|---|
| `BTMAC+0x304` | R/W | Interrupt enable set: a bit written 1 stays set. Bit [0] follows either start; bits [1] and [3] follow `+0x008[0]` after `+0x000[0]` | MEASURED |
| `BTMAC+0x308` | WO | Interrupt enable clear | MEASURED |
| `BTMAC+0x30C` | RO | Enabled events that are pending. Any bit set raises `BT_MAC` (Table 7-16) | MEASURED |

The normal order for one packet is: start, Ready, go, Address, End, disable, Disabled. With `BTMAC+0x200[0]` set the
go step is automatic (Section 7.6.4.2).

##### 7.6.4.2 Packet timeline and the chain register

![Figure 7-2: Packet timeline and turnaround](assets/c5-bt-timeline.svg)

**Figure 7-2: (a) one transmitted packet, (b) scannable advertising through the chain register**

**Table 7-23: Timeline of one packet**

| Interval | Time | Confidence |
|---|---|---|
| Start command to Ready (`+0x100`) | 100.5 µs | MEASURED |
| Go to Address (`+0x104`) | 40.4 µs | MEASURED |
| Go to End (`+0x10C`), empty payload | 80.3 µs | MEASURED |
| Each payload byte | 8 µs | MEASURED |
| Disable to Disabled (`+0x110`) | 8.6 µs | MEASURED |
| Start delay, `BTMAC+0x654[14:10]` | 4 µs per count | MEASURED |
| Gap between two chained transmit packets | 106 to 107 µs | MEASURED |

`BTMAC+0x200` chains the steps in hardware, fast enough for the 150 µs inter-frame space of the Bluetooth Core
Specification in both directions.

**Table 7-24: `BTMAC+0x200` chain register**

| Bits | Field | Access | Description | Confidence |
|---|---|---|---|---|
| [0] | Ready to go | R/W | A start runs through to Address and End without `+0x008[0]` | MEASURED |
| [1] | End to disable | R/W | The block disables itself at the end of a packet | MEASURED |
| [2] | Disabled to transmit | R/W | A transmit start follows the disable | INFERRED |
| [3] | Disabled to receive | R/W | A receive start follows the disable | INFERRED |
| [7:4] | | | | NOT MEASURED |

**Table 7-25: Chain values used**

| Value | Written | Effect |
|---|---|---|
| `0x01` (`0b0001`) | Before a start | One command runs one packet |
| `0x0B` (`0b1011`) | Before a transmit start | Transmit, then receive |
| `0x07` (`0b0111`) | During a receive | A transmit follows whatever is received |
| `0x07` (`0b0111`) | Before a transmit start | The same packet is sent again without end |
| `0x03` (`0b0011`) | During the last packet | The sequence stops after it |

> [!WARNING]
> **HW QUIRK.** The chain does not check what it answers. With `0x07` during a receive, a response follows any
> received packet, and a receive that ends without a packet restarts. Firmware has to decide between the end of the
> request and the start of the response, and rewrite `BTMAC+0x200` (Section 7.6.6.4).

The `0x07` write has to land while the receive is running; how late it may come is NOT MEASURED. The gap from a
received packet to the response, and which register sets it, are also NOT MEASURED; `BTMAC+0x654[14:10]` is a
candidate.

##### 7.6.4.3 Packet buffers and the access address

![Figure 7-3: PDU buffer and access address](assets/c5-bt-pdu-layout.svg)

**Figure 7-3: (a) PDU buffer address and contents, (b) access address across two registers**

The block reads a packet to send from RAM and writes a received packet to RAM:

- Transmit address = `(BTMAC+0x844[31:20] << 20) | BTMAC+0x830[19:0]`
- Receive address = `(BTMAC+0x844[31:20] << 20) | BTMAC+0x834[19:0]`

`BTMAC+0x844` is shared by both directions and resets to `0x3FC00000`. With `BTMAC+0x834` left at 0 a received
packet is written to the start of the megabyte that `+0x844` selects. Alignment requirements are NOT MEASURED.

The buffer holds the header in byte 0, the length in byte 1, then the payload. On receive, whitening is already
removed.

##### 7.6.4.4 Register summary

**Table 7-26: BTMAC registers with a known function**

| Offset | Access | Reset | Function | Section | Confidence |
|---|---|---|---|---|---|
| `+0x000` | WO | n/a | [0] start transmit | 7.6.4.1 | MEASURED |
| `+0x004` | WO | n/a | [0] start receive | 7.6.4.1 | MEASURED |
| `+0x008` | WO | n/a | [0] go | 7.6.4.1 | MEASURED |
| `+0x010` | WO | n/a | [0] disable | 7.6.4.1 | MEASURED |
| `+0x100`..`+0x110` | W0C | | Events: Ready, Address, Payload, End, Disabled | 7.6.4.1 | MEASURED |
| `+0x130` | W0C | | Event: CRC good | 7.6.4.1 | MEASURED |
| `+0x134` | RO | | Reads `0x10` after a start refused by `+0x650` | 7.6.4.5 | MEASURED; meaning NOT MEASURED |
| `+0x13C` | W0C | | Event: illegal command | 7.6.4.1 | MEASURED |
| `+0x200` | R/W | | Chain | 7.6.4.2 | MEASURED, [3:2] INFERRED |
| `+0x304`, `+0x308`, `+0x30C` | R/W, WO, RO | | Interrupt enable set, enable clear, pending | 7.6.4.1 | MEASURED |
| `+0x400` | RO | | 1 when the received CRC was good | 7.6.4.5 | MEASURED |
| `+0x40C` | RO | | CRC as received, first bit on air in bit [23] | 7.6.4.5 | MEASURED |
| `+0x508` | R/W | | [6:0] frequency | 7.6.4.5 | MEASURED |
| `+0x50C` | R/W | | [4:0] output level | 7.6.4.5 | MEASURED |
| `+0x514` | R/W | | Packet format | 7.6.4.5 | INFERRED from timing; confirmed on air |
| `+0x518` | R/W | | Packet format, whitening, bit order | 7.6.4.5 | MEASURED |
| `+0x51C`, `+0x524` | R/W | | Access address | 7.6.4.3 | MEASURED |
| `+0x52C` | R/W | | Selects among several addresses | 7.6.4.5 | MEASURED, not characterised |
| `+0x530` | R/W | | Receive address enables | 7.6.4.5 | MEASURED |
| `+0x534` | R/W | | [1:0] CRC length | 7.6.4.5 | INFERRED from timing; confirmed on air |
| `+0x538` | R/W | `0x00065B` | CRC polynomial | 7.6.4.5 | MEASURED |
| `+0x53C` | R/W | `0x555555` | CRC initial value | 7.6.4.5 | MEASURED |
| `+0x554` | R/W | | Whitening initial value | 7.6.4.5 | MEASURED |
| `+0x650` | R/W | | Start condition | 7.6.4.5 | MEASURED, meaning NOT MEASURED |
| `+0x654` | R/W | | [14:10] start delay | 7.6.4.2 | MEASURED |
| `+0x728` | R/W | | [0] encrypt the payload and add a 4-byte check | 7.6.4.5 | MEASURED, not characterised |
| `+0x800` | R/W | | Reaches the radio; [31] changes what a transmit start does | 7.6.4.5 | MEASURED, not characterised |
| `+0x830`, `+0x834`, `+0x844` | R/W | `+0x844`: `0x3FC00000` | Buffer addresses | 7.6.4.3 | MEASURED |
| `+0x854` | R/W | | [15:0] receive window | 7.6.4.5 | MEASURED |
| `+0x860` | RO | | Receive end status | 7.6.4.5 | MEASURED |

A blank Reset cell means the value is in the reference file of Section 7.6.9 and is not repeated here.

##### 7.6.4.5 Register and field definitions

**Table 7-27: `BTMAC+0x508` frequency and `BTMAC+0x50C` output level**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x508` | [6:0] | Frequency = 2402 MHz + value in MHz. Channels 37, 38, 39: 0, 24, 78. Data channel k: 2 + 2k for k below 11, 4 + 2k from 11 | MEASURED |
| `+0x50C` | [4:0] | Output level. Acts on the front end at a transmit start | MEASURED |

**Table 7-28: Output level against `BTMAC+0x50C`, at the sniffer of Section 7.6.7.1**

| Value | Level at the sniffer |
|---|---|
| `0x00`..`0x0B` | Nothing received |
| `0x0C` | −89 dBm |
| `0x0D` | −87 dBm |
| `0x0E` | −84 dBm |
| `0x0F` | −82 dBm |
| `0x10`..`0x1E` | Nothing received |
| `0x1F` | One frame at −90 dBm |

**Table 7-29: `BTMAC+0x514` packet format**

| Bits | Field | Value for Bluetooth LE | Confidence |
|---|---|---|---|
| [3:0] | Width of the length field, in bits | 8 | INFERRED from timing; confirmed on air |
| [8] | First header byte present | 1 | INFERRED from timing; confirmed on air |
| [25:24] | Preamble | | INFERRED from timing |

**Table 7-30: `BTMAC+0x518` packet format**

| Bits | Field | Value for Bluetooth LE | Confidence |
|---|---|---|---|
| [7:0] | Maximum length | | INFERRED from timing |
| [15:8] | Fixed payload bytes | | INFERRED from timing |
| [18:16] | Access address length less one | 3 | INFERRED from timing; confirmed on air |
| [24] | Bit order: 1 sends each byte most significant bit first | 0 | MEASURED |
| [25] | Whitening enable | 1 | MEASURED |

**Table 7-31: Other transmit and receive fields**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x530` | [0] | Receive enable for the address of `+0x51C` and `+0x524` | MEASURED |
| `+0x530` | [7:1] | Receive enables for seven more addresses | MEASURED, not used |
| `+0x534` | [1:0] | CRC length in bytes: 3 | INFERRED from timing; confirmed on air |
| `+0x538` | | CRC polynomial. The reset value `0x00065B` is the Bluetooth LE polynomial | MEASURED |
| `+0x53C` | | CRC initial value. The reset value `0x555555` is the advertising value; a connection writes its CRCInit | MEASURED |
| `+0x554` | | Whitening initial value: `0x40` + channel index. Channels 37, 38, 39: `0x65`, `0x66`, `0x67` | MEASURED |
| `+0x854` | [15:0] | Receive window, 0.94 µs per count. 0 is no limit | MEASURED |
| `+0x860` | | Receive end status: `0x00` good, `0x10` bad CRC, `0x01` window ran out | MEASURED |

**Table 7-32: `BTMAC+0x650` start condition**

| Condition | Effect | Confidence |
|---|---|---|
| `[31:24] < 4`, or `[9:0] == 0` | Either start command ends at once: `+0x110` = 1, `+0x134` = `0x10` | MEASURED |
| Meaning of the two fields | | NOT MEASURED |

> [!NOTE]
> **HW QUIRK.** A packet whose access address differs in one bit is still received.

#### 7.6.5 Bluetooth timer and other clocks

##### 7.6.5.1 Bluetooth timer (BLETMR)

`0x600A8400`..`0x600A85FF`. 47 writable words, all restored by `RST_BLE_TIMER`. Three identical units at
`BLETMR+0x000`, `+0x070` and `+0x0E0`. Nothing counts at rest. One bit at `BLETMR+0x150` and a date-like word
`0x02210310` at `BLETMR+0x154` end the block.

**Table 7-33: One timer unit (offsets from the unit base)**

| Offset | Bits | Access | Function | Confidence |
|---|---|---|---|---|
| `+0x00` | [0] | WO | Start the counter. After a stop it resumes | MEASURED |
| `+0x04` | [0] | WO | Stop the counter | MEASURED |
| `+0x08` | [0] | | No effect found | MEASURED |
| `+0x0C` | [0] | WO | Clear the counter | MEASURED |
| `+0x10`..`+0x20` | [0] | WO | Five capture strobes. Bit [1] reads 1 once a strobe was taken | MEASURED |
| `+0x28` | [11:0] | R/W | | NOT MEASURED |
| `+0x2C` | [4:0] | | Set through `+0x68`, cleared through `+0x6C` | MEASURED; function NOT MEASURED |
| `+0x34` | [1:0] | R/W | | NOT MEASURED |
| `+0x38` | [1:0] | R/W | Reset 3 | NOT MEASURED |
| `+0x3C` | [15:0] | R/W | Reset `0x1F` | NOT MEASURED |
| `+0x40`..`+0x50` | [31:0] | RO | Captured counter values, one per strobe | MEASURED |

The counter was read by taking a capture. Whether a register reads the running counter directly is NOT MEASURED.

**Table 7-34: Timer characteristics**

| Parameter | Value | Confidence |
|---|---|---|
| Rate | 1.5 MHz (48 MHz / 32), all three units | MEASURED |
| Rate control | None of `+0x28`, `+0x34`, `+0x38`, `+0x3C` changes it | MEASURED |
| Compare | No effect found in 64 settings; `BLE_TIMER` never sets | MEASURED |
| Effect on a BTMAC start | None | MEASURED |

> [!NOTE]
> **Open question.** What divides 48 MHz to 1.5 MHz, whether the rate can be 1 MHz, and how a compare or a timed
> BTMAC start is programmed.

##### 7.6.5.2 Other clocks

**Table 7-35: Free-running counters and neighbouring blocks**

| Address | Description | Confidence |
|---|---|---|
| `0x600AD800` | Counts at crystal / (`MODEM_LPCON_TICK_CONF` target + 1). Target 39: 1.2 MHz (1,199,787 counts in 1000 ms). Target 47: 1.0 MHz. Target 23: 2.0 MHz. Starts at zero when the module clock is enabled. No reset bit of Table 7-15 stops or clears it | MEASURED |
| `0x600AF480` | Counts at 48 MHz / 50 (959,829 counts in 1000 ms) | MEASURED |
| `0x600A8800` | Modem event matrix. `MODEM_SYSCON_CLK_ETM_EN` changes `0x600A88A0` | INFERRED from bit names |
| `0x600AD000` | Low-power timer. `CLK_LP_TIMER_EN` makes five words per 0x80 appear at `0x600AD058` | INFERRED from bit names |

#### 7.6.6 Programming sequences

Each sequence starts from the BTMAC reset default.

##### 7.6.6.1 Initialisation

**Table 7-36: Initialisation**

| Step | Action | Purpose |
|---|---|---|
| 1 | `modem_clock_module_enable(PERIPH_BT_MODULE)` | Clocks for BTBB, BTMAC, BLETMR |
| 2 | `esp_phy_enable(PHY_MODEM_BT)` | RF front end |
| 3 | `esp_btbb_enable()` | Receive only (Table 7-11) |
| 4 | Set then clear `0x600A9C10[15]` | BTMAC to its default |

##### 7.6.6.2 Transmit one packet

Measured with an `ADV_NONCONN_IND` on channels 37, 38 and 39.

**Table 7-37: Transmit**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | `BTMAC+0x844`, `+0x830` | Address of the PDU (Section 7.6.4.3) | Packet to send |
| 2 | `BTMAC+0x200` | `0x01` | One start runs the whole packet |
| 3 | `BTMAC+0x508` | 0, 24 or 78 | Channel 37, 38 or 39 |
| 4 | `BTMAC+0x50C` | `0x0F` | Output level, the loudest value |
| 5 | `BTMAC+0x51C`, `+0x524` | `0x89BED600`, `0x8E` | Access address `0x8E89BED6` |
| 6 | `BTMAC+0x518[25]` | 1 | Whitening on |
| 7 | `BTMAC+0x518[24]` | 0 | Least significant bit first |
| 8 | `BTMAC+0x554` | `0x65`, `0x66` or `0x67` | Whitening initial value for the channel |
| 9 | `BTMAC+0x538`, `+0x53C` | Reset defaults | Advertising CRC |
| 10 | `BTMAC+0x010[0]`, then `+0x000[0]` | 1 | Per packet: disable, then start transmit |

The packet format fields of Tables 7-29 and 7-30 are left at their reset defaults.

##### 7.6.6.3 Receive one packet

**Table 7-38: Receive**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | As Table 7-37 steps 3, 5, 6, 8 | | Channel, access address, whitening |
| 2 | `BTMAC+0x200` | `0x01` | One start runs the whole packet |
| 3 | `BTMAC+0x530[0]` | 1 | Receive enable for the address |
| 4 | `BTMAC+0x844`, `+0x834` | Address of the buffer | Where the packet is written |
| 5 | `BTMAC+0x854[15:0]` | 0, or a window | Receive window |
| 6 | Event registers | 0 | Per packet: clear |
| 7 | `BTMAC+0x004[0]` | 1 | Per packet: start receive |
| 8 | Wait for End (`+0x10C`); read `+0x130`, `+0x400`, `+0x860` | | Result |
| 9 | `BTMAC+0x010[0]` | 1 | Per packet: disable |

##### 7.6.6.4 Scannable advertising: transmit, receive, transmit

**Table 7-39: One advertising event on one channel**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | `BTMAC+0x830` | Address of the `ADV_SCAN_IND` | Packet to send |
| 2 | `BTMAC+0x200` | `0x0B` | Transmit, then receive |
| 3 | `BTMAC+0x000[0]` | 1 | Start |
| 4 | During the receive: `BTMAC+0x830` | Address of the `SCAN_RSP` | Response |
| 5 | During the receive: `BTMAC+0x200` | `0x07` | Arm the response |
| 6 | At the receive End event: check `+0x130` set, PDU type `SCAN_REQ`, AdvA matches | | Decide |
| 7 | If any check fails: `BTMAC+0x200` = `0x01`, then `+0x010[0]` | | Cancel the response before it starts |

Firmware command `a` of `fw/poke` runs this on channels 37, 38 and 39.

##### 7.6.6.5 Connection event (peripheral)

**Table 7-40: Connection setup, from the `CONNECT_IND`**

| Register | Value |
|---|---|
| `BTMAC+0x51C` | Access address bits [23:0] shifted left by 8 |
| `BTMAC+0x524` | Access address bits [31:24] |
| `BTMAC+0x53C` | CRCInit as a 24-bit number |

**Table 7-41: Each connection event**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | `BTMAC+0x508`, `+0x554` | Frequency of data channel k (Table 7-27), `0x40` + k | Channel |
| 2 | `BTMAC+0x830` | Address of the PDU to send | Reply |
| 3 | `BTMAC+0x200` | `0x07` | Receive, then transmit |
| 4 | `BTMAC+0x004[0]` | 1, written 400 µs before the central's packet is due | Start receive |
| 5 | At the End event: finish the header of the reply; `BTMAC+0x200` = `0x03` | | Stop after the reply |

The time the central's packet is due comes from the transmit window of the `CONNECT_IND` for the first event, and
from the CPU cycle count at the last Address event plus the connection interval for later ones. Firmware command `c`
of `fw/poke` runs this. No control PDU is answered.

#### 7.6.7 Bench verification

##### 7.6.7.1 Test setup

**Table 7-42: Device under test and instruments**

| Item | Value |
|---|---|
| Device | ESP32-C5 devkit, silicon revision v1.0, 48 MHz crystal, one board |
| Core revision | Unknown |
| Receiver | nRF Sniffer for Bluetooth LE, on the same USB hub, next to the board |
| Peer for Sections 7.6.6.4 and 7.6.6.5 | The Bluetooth controller of a Mac, scanning actively or as central |
| Firmware | `fw/poke` (project firmware), driven by host scripts in `tools/trace/` |
| Reference firmware | Stock ESP-IDF v6.1 `bleprph` |

##### 7.6.7.2 Results

**Table 7-43: Results**

| Test | Result | Evidence |
|---|---|---|
| Transmit, channel 37 | 54 to 58 of about 60 frames per second with a good CRC, at −82 dBm | E216 |
| Receive, channels 37, 38, 39 | 100 of 100 starts, 99 to 100 good; each also heard by the sniffer | E217 |
| Turnaround, channel 37 | A Mac reported the scan response; 5 of 7 reports carried the response byte | E218 |
| Scannable advertising | 36 of 36 requests answered; 843 of 843 unwanted responses cancelled | E219 |
| Connection events | 200 of 200 in each of three connections, interval 30 ms | E220 |

##### 7.6.7.3 RF level

> [!WARNING]
> **HW QUIRK.** This board transmits and receives about 30 dB low in both directions with the stock controller.
> The project's own advertisement reaches the sniffer at the level of the stock controller's (−82 dBm against −80
> to −86 dBm), which points to the board's RF path and not to a register setting. Until the cause is found, a sniffer
> has to sit next to the board.

**Table 7-44: Levels with the stock controller**

| Measurement | Value |
|---|---|
| Stock `ADV_IND` at the sniffer | −80 to −82 dBm on channel 39, −84 to −86 on 38, −88 to −89 on 37 |
| Strongest advertisement the C5 reports as a scanner | −83 dBm |
| Strongest the sniffer reports in the same room | −52 dBm |

NOT MEASURED: the distance between the two boards, the antenna, conducted power, a second ESP32-C5, and why channel
39 is 8 dB above channel 37.

##### 7.6.7.4 Not measured

- More than one packet per connection event, payloads from the peripheral, control procedures, supervision time-out,
  intervals other than 30 ms.
- A start at a programmed time, and a receive window inside a chain.
- Which BTBB registers `esp_btbb_enable()` sets.
- Bits [7:4] of `BTMAC+0x200`.

#### 7.6.8 Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did
not measure. How each was learned is in `docs/provenance-gen2.md`.

| Entry | Subject | Sections |
|---|---|---|
| E199 | BTBB location, clock, default and writable bits | 7.6.2.3, 7.6.3 |
| E200 | Access from firmware, couplings | 7.6.3.3 |
| E211 | On air with the stock controller | 7.6.7.3 |
| E212 | BTBB reset bits, parts, comparison with C6 and S31 | 7.6.2.3, 7.6.3.1, 7.6.3.2 |
| E213 | BTMAC location, table, command bits | 7.6.4.1, 7.6.4.4 |
| E214 | BLETMR, interrupt registers, every BTMAC bit against a start | 7.6.2.4, 7.6.4.1, 7.6.5 |
| E215 | Packet timeline, format fields, buffer address | 7.6.4.2, 7.6.4.3, 7.6.4.5 |
| E216 | First advertisement | 7.6.4.5, 7.6.6.2 |
| E217 | Receive | 7.6.4.5, 7.6.6.3 |
| E218 | Turnaround through the chain register | 7.6.4.2 |
| E219 | Scannable advertising | 7.6.6.4 |
| E220 | Radio side of a connection | 7.6.6.5 |

#### 7.6.9 Files and open issues

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| `docs/reference/e199-c5-bt-block.txt` | BTBB: default (`PAGEW`) and writable bits (`MASK`) of every word |
| `docs/reference/e212-c5-bt-reset-map.txt` | BTBB reset map |
| `docs/reference/e213-c5-bt-mac-table.txt` | BTMAC: default and writable bits of every word |
| `docs/reference/e214-c5-ble-timer-table.txt` | BLETMR: default and writable bits of every word |
| `tools/trace/e216_adv.py` | Shortest working transmit example |
| `tools/trace/e218_scan.py`, `e219_adv.py`, `e220_conn.py` | Turnaround, scannable advertising, connection |

| Issue | Subject |
|---|---|
| [#81](https://github.com/simantic-dev/esp-open-radio/issues/81), [#82](https://github.com/simantic-dev/esp-open-radio/issues/82) | Bring-up, advertising and connection from open code on this chip |
| [#88](https://github.com/simantic-dev/esp-open-radio/issues/88) | Receive depends on `esp_btbb_enable()` |
| [#89](https://github.com/simantic-dev/esp-open-radio/issues/89) | Turnaround gaps in µs and the register that sets them |
| [#74](https://github.com/simantic-dev/esp-open-radio/issues/74) | The C6 block after its own reset bits |
| [#69](https://github.com/simantic-dev/esp-open-radio/issues/69) | RF level of the bench board |

#### 7.6.10 Glossary

| Term | Meaning |
|---|---|
| AdvA | Advertiser address field of an advertising PDU |
| BTBB, BTMAC, BLETMR | This section's prefixes for the baseband, MAC and timer blocks |
| CRCInit | CRC initial value of a connection, from the `CONNECT_IND` |
| DUT | Device under test |
| PDU | Protocol data unit: header, length and payload of a packet |
| T_IFS | Inter-frame space, 150 µs |
| Whitening | The scrambling Bluetooth LE applies to header, payload and CRC |

### 7.7 Open items

The following are listed as open:

- The synthesiser blocks (Section 7.2).
- Defaults versus first-powered values (the blocks were powered once, not cycled).
- Writable bits.
- Every memory-mapped radio block (addresses not published).

The released simulator has no C5.

## 8. ESP32-S31

### 8.1 Access and power conditions

#### 8.1.1 Test conditions

The analog block data in this section were read from the host only (E183, raw output `docs/reference/e183-s31-host.txt`), over the Korvo-1's UART bridge. Silicon revision v0.0. The RF power word read zero as found. The default values of the analog blocks are therefore what the blocks hold when first powered. A power cycle of the blocks gave the same bytes.

#### 8.1.2 Analog I2C masters

The chip has two analog masters, as on the C5.

**Table 8-1: Analog I2C masters**

| Master | Address | Description | Evidence |
|---|---|---|---|
| `LP_I2C_ANA_MST` (published) | `0x20813000` | Completes transactions without any clock step. | E183 |
| Modem-side master | `0x2010F800` (`MODEM_LPCON` + `0x800`, the same offset as on the C6 and C5) | The base is published as `DR_REG_I2C_ANA_MST_BASE`; its registers are not. Reads zero until `MODEM_LPCON_CLK_CONF_FORCE_ON` bit [2] is set. Blocks answer through its second command word (`0x2010F804`), with `ANA_CONF1` (`0x2010F81C`) written with one bit clear. | E183 |

#### 8.1.3 Analog block power

`PMU_RF_PWC` (`0x20704184`) is published as one 16-bit field (`XPD_RF_CIRCUIT`, bits [31:16]) with no bit names. The bits were set one at a time.

**Table 8-2: Effect of the `PMU_RF_PWC` power bits**

| Bits | Description | Evidence |
|---|---|---|
| [16] | 0x62 and 0x63 answer. | E183, E188 |
| [18] | 0x6B answers. | E183, E188 |
| The other fourteen | No block answers. | E188 |

Every block id 0x60..0x6F was read under every select with all sixteen bits set, and with each bit alone (E188). Block 0x69 did not answer on any select.

> [!NOTE]
> An unpowered block reads `0x00`, not `0xFF`.

#### 8.1.4 Modem window clocks

The modem window is `0x20100000`..`0x2010FFFF`. It was read on one board in download mode (E184, `docs/reference/e184-s31-modem-window.txt`).

> [!WARNING]
> A read of a block whose clock is off stops the chip answering.

For this reason the window was first probed one 1 KB block at a time. As found, 16 of the 64 blocks do not answer. With `MODEM_SYSCON_CLK_CONF`, `CLK_CONF_FORCE_ON`, `CLK_CONF1` and the `MODEM_LPCON` clock words all set, every block answers except `0x2010B000`.

Clock gating was measured as follows (MEASURED, E188). From all clocks on, each set bit of the five clock words was cleared alone and one word of each block read. Then, from the state the chip is found in, each bit below was set alone.

**Table 8-3: Clock bits that gate the modem blocks (MEASURED, E188)**

| Clock bit (published name) | Blocks that need it | Enough on its own |
|---|---|---|
| `0x20109C08` bit [7], `MODEM_SYSCON_CLK_BT_APB_FO` | `0x20102000`..`0x20102FFF` | yes |
| `0x20109C08` bit [2], `MODEM_SYSCON_CLK_WIFI_APB_FO` | `0x20105000`..`0x201063FF`, `0x20107000`..`0x201083FF` | yes |
| `0x2010F01C` bit [2], `MODEM_LPCON_CLK_I2C_MST_FO` | `0x2010FC00` (the analog master's memory) | not tested alone |

No other single bit stops a block answering. `0x2010A000` answers in every state tried, so no clock bit found gates it.

### 8.2 Analog bus blocks

#### 8.2.1 Block summary

**Table 8-4: Analog blocks: selects, power bits and first-powered contents**

| Block | Select bit | Select bit on C6 / C5 | Power bit of `PMU_RF_PWC` (`0x20704184`) | Registers when first powered (hex bytes) | Evidence |
|---|---|---|---|---|---|
| 0x61 | 8 | 8 | none needed | `1f 02 08 49 5c 00 80 2f 33 7f 20` | E183 |
| 0x62 | 5 | 5 | bit [16] | `70 00 60 61 ac 40 00 03 00 f0 a0 24 02 10 89 30 00 3f 40 1f 1f` | E183 |
| 0x63 | 4 | 4 | bit [16] | `5b ab 00 3b f3 33 22` | E183 |
| 0x66 BBPLL | 7 | 7 | none needed | `18 25 50 08 63 80 63 00 c2 96 03` | E183 |
| 0x67 | 2 | 2 | none needed | `00 00 2a f4 10 10 ... 10 1e 1e ... 1e` (the C3's power-on bytes) | E183 |
| 0x6A | 6 | 6 | none needed | `77 77 1a 07` | E183 |
| 0x6B | 3 | 3 | bit [18] | `00 02 36 bb bb aa aa 00 00 07 18 3c 88 88 4c 80 a8 29 80 06 1d 82` | E183 |
| 0x6D | 15 | 10 | none needed | `f0 04 80 04 98 18 98 18 1f 0f 00 04 16 4e 80` | E183 |

#### 8.2.2 Writable bits

Each register was written `0xFF`, then `0x00`, and restored.

**Table 8-5: Writable registers of blocks 0x62, 0x63 and 0x6B**

| Block | Fully writable registers | Registers not writable |
|---|---|---|
| 0x62 | registers 0 to 4, 8 to 11, 13, 15 | 5, 6, 7, 12, 14: status; they move while other registers of the block are written |
| 0x63 | 0 to 6 | 7 |
| 0x6B | 1 to 15 | 0 |

Blocks 0x62, 0x63 and 0x6B repeat every 32 registers. Registers 16 to 20 of 0x62 and 16 to 21 of 0x6B were not write-tested.

#### 8.2.3 Single-bit test method

MEASURED from the host (E186), with power bits [16] and [18] set and every modem clock on. Each register was inverted, then each bit was changed alone. An effect is listed only when the other register read the new value on three reads with the bit changed, and the old value on three reads before and three after. In the tables below, `a→b` is the other register's byte.

The observed set was every register of 0x61, 0x62, 0x63, 0x66, 0x6A, 0x6B, 0x6D and the first 64 words of `0x2010A000` and `0x20102000`. No bit moved a register outside 0x62, 0x63 and 0x6B, and none moved a memory-mapped word.

> [!NOTE]
> This test does not show effects that need a second register set first, or effects that appear only on air.

#### 8.2.4 Block 0x62 registers

**Table 8-6: Block 0x62 registers (MEASURED, E186)**

| Register | Default | Bits [7:0] | Writable bits | Effect of changing one bit |
|---|---|---|---|---|
| 0 | `0x70` | `0111 0000` | `0xFF` | [5] 1→0: `62.5` 0x3C→0x00, `62.6` 0x00→0x20, `62.7` 0x03→0x04, `62.12` 0x02→0x0A, `62.18` 0x40→0x00 |
| 1 | `0x00` | `0000 0000` | `0xFF` | none seen |
| 2 | `0x60` | `0110 0000` | `0xFF` | none seen |
| 3 | `0x61` | `0110 0001` | `0xFF` | [6] 1→0: `62.12` 0x02→0x00, `62.14` 0x89→0x00, `63.0` 0x5B→0x00, `63.1` 0xAB→0x00, `63.3` 0x3B→0x00, `63.4` 0xF3→0x00, `63.5` 0x33→0x00, `63.6` 0x22→0x00 |
| 4 | `0xAC` | `1010 1100` | `0xFF` | none seen |
| 5 | `0x40` | `0100 0000` | `0x00` | none seen |
| 6 | `0x00` | `0000 0000` | `0x00` | none seen |
| 7 | `0x03` | `0000 0011` | `0x00` | none seen |
| 8 | `0x00` | `0000 0000` | `0xFF` | none seen |
| 9 | `0xF0` | `1111 0000` | `0xFF` | none seen |
| 10 | `0xA0` | `1010 0000` | `0xFF` | none seen |
| 11 | `0x24` | `0010 0100` | `0xFF` | [6] 0→1: `62.5` 0x40→0x00, `62.7` 0x03→0x07, `62.12` 0x02→0x0A |
| 12 | `0x02` | `0000 0010` | `0x00` | none seen |
| 13 | `0x10` | `0001 0000` | `0xFF` | none seen |
| 14 | `0x89` | `1000 1001` | `0x00` | none seen |
| 15 | `0x30` | `0011 0000` | `0xFF` | [5] 1→0: `62.14` 0x89→0x10<br>[6] 0→1: `62.14` 0x89→0x10 |
| 16 | `0x00` | `0000 0000` | not tested | [5] 0→1: `62.18` 0x40→0x00 |
| 17 | `0x3F` | `0011 1111` | not tested | none seen |
| 18 | `0x40` | `0100 0000` | not tested | none seen |
| 19 | `0x1F` | `0001 1111` | not tested | [6] 0→1: `62.17` 0x3F→0x1F, `62.18` 0x40→0x00 |
| 20 | `0x1F` | `0001 1111` | not tested | [6] 0→1: `62.18` 0x40→0x00 |

#### 8.2.5 Block 0x63 registers

**Table 8-7: Block 0x63 registers (MEASURED, E186)**

| Register | Default | Bits [7:0] | Writable bits | Effect of changing one bit |
|---|---|---|---|---|
| 0 | `0x5B` | `0101 1011` | `0xFF` | [1] 1→0: `62.12` 0x02→0x06<br>[2] 0→1: `62.12` 0x02→0x06<br>[3] 1→0: `62.12` 0x02→0x06 |
| 1 | `0xAB` | `1010 1011` | `0xFF` | [0] 1→0: `62.12` 0x02→0x06<br>[1] 1→0: `62.12` 0x02→0x0A |
| 2 | `0x00` | `0000 0000` | `0xFF` | [0] 0→1: `62.12` 0x02→0x0A |
| 3 | `0x3B` | `0011 1011` | `0xFF` | [0] 1→0: `62.12` 0x02→0x06<br>[1] 1→0: `62.12` 0x02→0x06<br>[2] 0→1: `62.12` 0x02→0x0A<br>[3] 1→0: `62.12` 0x02→0x06<br>[4] 1→0: `62.12` 0x02→0x06<br>[5] 1→0: `62.12` 0x02→0x06<br>[6] 0→1: `62.12` 0x02→0x0A<br>[7] 0→1: `62.12` 0x02→0x0A |
| 4 | `0xF3` | `1111 0011` | `0xFF` | [6] 1→0: `62.12` 0x02→0x06<br>[7] 1→0: `62.12` 0x02→0x06 |
| 5 | `0x33` | `0011 0011` | `0xFF` | none seen |
| 6 | `0x22` | `0010 0010` | `0xFF` | none seen |
| 7 | `0x00` | `0000 0000` | `0x00` | none seen |

#### 8.2.6 Block 0x6B registers

**Table 8-8: Block 0x6B registers (MEASURED, E186)**

| Register | Default | Bits [7:0] | Writable bits | Effect of changing one bit |
|---|---|---|---|---|
| 0 | `0x00` | `0000 0000` | `0x00` | none seen |
| 1 | `0x02` | `0000 0010` | `0xFF` | none seen |
| 2 | `0x36` | `0011 0110` | `0xFF` | none seen |
| 3 | `0xBB` | `1011 1011` | `0xFF` | none seen |
| 4 | `0xBB` | `1011 1011` | `0xFF` | none seen |
| 5 | `0xAA` | `1010 1010` | `0xFF` | none seen |
| 6 | `0xAA` | `1010 1010` | `0xFF` | none seen |
| 7 | `0x00` | `0000 0000` | `0xFF` | none seen |
| 8 | `0x00` | `0000 0000` | `0xFF` | none seen |
| 9 | `0x07` | `0000 0111` | `0xFF` | none seen |
| 10 | `0x18` | `0001 1000` | `0xFF` | none seen |
| 11 | `0x3C` | `0011 1100` | `0xFF` | none seen |
| 12 | `0x88` | `1000 1000` | `0xFF` | none seen |
| 13 | `0x88` | `1000 1000` | `0xFF` | none seen |
| 14 | `0x4C` | `0100 1100` | `0xFF` | none seen |
| 15 | `0x80` | `1000 0000` | `0xFF` | none seen |
| 16 | `0xA8` | `1010 1000` | not tested | none seen |
| 17 | `0x29` | `0010 1001` | not tested | none seen |
| 18 | `0x80` | `1000 0000` | not tested | [0] 0→1: `6b.20` 0x1F→0x60 |
| 19 | `0x06` | `0000 0110` | not tested | none seen |
| 20 | `0x1F` | `0001 1111` | not tested | none seen |
| 21 | `0x82` | `1000 0010` | not tested | none seen |

#### 8.2.7 Control and output relations

**Table 8-9: Relations between analog registers**

| Register | Description | Confidence | Evidence |
|---|---|---|---|
| `0x62` register 3 bit [6] | Switches block 0x63. When cleared, every register of 0x63 reads `0x00`, the value of an unpowered block, and `0x62` register 14 reads `0x00`. | MEASURED | E186 |
| `0x62` registers 5, 6, 7, 12, 14, 17, 18 and `0x6B` register 20 | Outputs. They are the only registers any bit moved. | MEASURED | E186 |
| `0x62` register 12 bits [3:2] | Follows block 0x63's settings. Sixteen bits across `0x63` registers 0 to 4 take it from `0x02` to `0x06` or `0x0A`. | MEASURED | E186 |
| `0x62` register 12 bits [3:2] | A comparison result of the synthesiser that 0x63 configures. | GUESS | E186 |
| `0x62` register 0 bit [5] and register 11 bit [6] | Both take register 5 to `0x00` and change registers 7 and 12. | MEASURED | E186 |
| `0x62` register 0 bit [5] and register 11 bit [6] | They stop or restart the circuit whose result register 5 holds. | GUESS | E186 |

> [!NOTE]
> Register 5 of 0x62 read two values (`0x3C`, `0x40`) at rest during the test. It is a live result, not a latched one.

#### 8.2.8 Forced codes and read-back

MEASURED from the host (E187), same conditions as Section 8.2.3. Each writable register of 0x62 and 0x63 was stepped through 32 values (`0x00` to `0xF8` in steps of 8) while the output registers were read twice per step. The low three bits were not stepped.

**Table 8-10: Forced codes in block 0x62 (MEASURED, E187)**

| Control register | Select condition | Code field | Output register | Read-back |
|---|---|---|---|---|
| `0x62` reg 2 | bit [7] set | bits [5:0] | `0x62` reg 6 | reg 6 reads the code written, for every code `0x00`..`0x3F`; with bit [7] clear reg 6 keeps the last code forced (`0x00` if none since power-up) |
| `0x62` reg 15 | bits [6:5] not `01b` | bits [4:0] | `0x62` reg 14 | reg 14 reads the code written, for every code `0x00`..`0x1F`; with bits [6:5] = `01b` (the default) it reads `0x89` whatever the code |
| `0x62` reg 19 | bit [6] set | bits [5:0] | `0x62` reg 17 | reg 17 reads the code written, for every code `0x00`..`0x3F`; with bit [6] clear it reads `0x3F` whatever the code |

Three of the output registers therefore show either the block's own result or a code forced from a control register, chosen by a select field. GUESS: these are the three calibration results of the synthesiser, each with a manual override.

#### 8.2.9 Comparator and state behaviour

`0x62` register 18 bit [6] reads 1 only while none of `0x62` register 16 bit [5], register 19 bit [6] and register 20 bit [6] is set.

`0x62` register 12 bits [3:2] is a three-level result (`0`, `1`, `2`) that switches at thresholds. The thresholds depend on the other settings. The values were stepped one at a time (E188), with the last forced code of register 2 at `0x3E`.

**Table 8-11: Thresholds of `0x62` register 12 bits [3:2] (E188)**

| Stepped register | Condition | Result by value | Evidence |
|---|---|---|---|
| `0x63` register 3 | last forced code of `0x62` register 2 = `0x3E` | `0` at `0x00`, `1` from `0x01` to `0x39`, `0` at `0x3A`, `2` from `0x3B` up | E188 |
| `0x63` register 4 | last forced code of `0x62` register 2 = `0x3E` | `0` up to `0x0C` and `2` from `0x0D` up | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at its default `0x3B` | `0` for codes `0x00` to `0x0D` and `2` from `0x0E` up | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at `0x08`..`0x38` | `1` for every code | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at `0x40` and above | `2` for every code | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at `0x00` | flickers between `0` and `2` from one code to the next | E188 |

> [!NOTE]
> The same code threshold read `0x18` in the coarser E187 run, so it is not fixed between runs. GUESS: a comparator output, the feedback for setting those codes; the flicker is the comparator at its threshold.

**Table 8-12: Other sweep results (E187)**

| Register | Value or condition | Result | Evidence |
|---|---|---|---|
| `0x62` register 0 bits [7:5] | `011b` | register 5 = `0x38`, register 12 = `0x06` | E187 |
| `0x62` register 0 bits [7:5] | `101b` and `111b` | register 5 = `0x3C`, register 12 = `0x02` | E187 |
| `0x62` register 0 bits [7:5] | every other value | register 5 = `0x00`, register 12 = `0x0A` | E187 |
| `0x62` register 3 bits [7:6] | `00b` | register 6 = `0x38`, register 12 = `0x00`, register 14 = `0x00` | E187 |
| `0x62` register 3 bits [7:6] | `01b` | register 5 = `0x38`, register 12 = `0x06`, register 14 = `0x89` | E187 |
| `0x62` register 3 bits [7:6] | `10b` | register 12 = `0x00`, register 14 = `0x00` | E187 |
| `0x62` register 3 bits [7:6] | `11b` (the default) | register 5 = `0x40`, register 12 = `0x02`, register 14 = `0x89` | E187 |
| `0x6B` registers 1 to 21 | each stepped through 32 values | No other register of the block changed. The only coupling seen in 0x6B is register 18 bit [0] on register 20. | E187 |
| `0x62` registers 1, 4, 8, 9, 10 and `0x63` registers 0, 1, 2, 5, 6 | stepped | No output changed. | E187 |

> [!NOTE]
> `0x62` register 7 read `0x02`, `0x03`, `0x01`, `0x00` on four successive steps of register 0 (`0xA0` to `0xB8`) and differed between the two reads on two steps. It is live while register 0 bit [5] is set and bit [6] clear.

#### 8.2.10 Comparison with other chips

- Block 0x62 has the C3's layout with more registers: the same writable set 0 to 4 and 8 to 11 and the same status registers 5, 6, 7, 12. Registers 9 to 11 hold the C3's defaults `F0 A0 24`.
- Block 0x6B is the C5's byte for byte except register 20.
- Block 0x67 holds the C3's power-on bytes.

> [!NOTE]
> Implication for the C5: on the S31 an unpowered block reads `0x00`. The C5's selects 5 and 12 read `0x00` with every named power bit on, so they are most likely blocks still unpowered (GUESS). The C5's power word has unnamed bits that were not tried.

### 8.3 Memory-mapped blocks

#### 8.3.1 Modem window map

The access conditions of this window are in Section 8.1.4.

**Table 8-13: Modem window `0x20100000`..`0x2010FFFF` (E184, one board, download mode)**

| Range | Published base name | Answers as found | Non-zero words at rest (clocks on) | Last word of blocks (looks like a date stamp) |
|---|---|---|---|---|
| `0x20100000`..`0x20101FFF` | `FE` | yes | 420 | `0x02509230`, `0x02508110` |
| `0x20102000`..`0x20102FFF` | none | no | 404 | `0x02508210`, `0x02506170` |
| `0x20103000`..`0x20103FFF` | none here (IEEE 802.15.4 in the SoC headers) | yes | 38 |  |
| `0x20104000`..`0x20104FFF` | `WIFI_MAC` | yes | 116 |  |
| `0x20105000`..`0x201063FF` | none | no | every word non-zero: memory, not registers |  |
| `0x20107000`..`0x20107FFF` | `WIFI_BB` | no | 291 | `0x02509040`, `0x02411260`, `0x02506240`, `0x02507010` |
| `0x20108000`..`0x201083FF` | `WIFI_BB_BRX` | no | 32 |  |
| `0x20108400`..`0x20109BFF` | `MODEM_TIMER`, `MODEM_ETM`, `DATADUMP`, `WIDGETS` | yes | 157 | `0x02509010`, `0x02202221` |
| `0x20109C00` | `MODEM_SYSCON` | yes | (clock words) |  |
| `0x2010A000`..`0x2010AFFF` | none | yes | 16 | `0x02507080`, `0x02505150` |
| `0x2010B000`..`0x2010B3FF` | none | no, with or without clocks |  |  |
| `0x2010D000`..`0x2010DFFF` | `MODEM_PWR` | yes | 140 | `0x02501210` |
| `0x2010F000`, `0x2010F800`, `0x2010FC00` | `MODEM_LPCON`, `I2C_ANA_MST`, its memory | yes; `0x2010FC00` only with the master's clock forced on |  | `0x02411290` |

The headers name no Bluetooth block. Two register ranges are unnamed: `0x20102000`..`0x20102FFF` (Section 8.4) and `0x2010A000`..`0x2010AFFF`.

#### 8.3.2 Block 0x2010A000

The range `0x2010A000`..`0x2010AFFF` is almost empty at rest (16 non-zero words). `+0x004` reads zero, so the block does not identify itself the way the C3's core does.

The table below lists the registers that hold or accept a value in `+0x000`..`+0x0FC` and `+0x880`..`+0x8BC`, with every modem clock enabled and the RF power word as found (MEASURED from the host, log entry E185). Each word was written all ones, then all zeros, then restored.

**Table 8-14: Block `0x2010A000` registers (MEASURED, E185)**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x008` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0x00C` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0x010` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0x014` | `0x00000000` | `0x00000003` | [1:0] |
| `+0x018` | `0x00000000` | `0x6FFFFFFF` | [30:29], [27:0] |
| `+0x01C` | `0x00000000` | `0xFFFFF000` | [31:12] |
| `+0x020` | `0x00000000` | `0x07FEFFFF` | [26:17], [15:0] |
| `+0x028` | `0x007000C8` | `0x0FFFFFFF` | [27:0] |
| `+0x02C` | `0x14140000` | `0xFFFFFFFF` | [31:0] |
| `+0x030` | `0x001C0624` | `0x001FFFFF` | [20:0] |
| `+0x034` | `0x00000000` | `0x000001FF` | [8:0] |
| `+0x038` | `0x00000000` | `0x07FEFFFF` | [26:17], [15:0] |
| `+0x048` | `0x00000000` | `0x0001FFFF` | [16:0] |
| `+0x04C` | `0x00000000` | `0xE001FFFF` | [31:29], [16:0] |
| `+0x054` | `0x00000000` | `0x000002FF` | [9], [7:0] |
| `+0x058` | `0x0001FFFF` | `0x83FFFFFF` | [31], [25:0] |
| `+0x060` | `0x00000000` | `0x80000000` | [31] |
| `+0x064` | `0x07FF2710` | `0xFFFFFFFF` | [31:0] |
| `+0x068` | `0x07FF2710` | `0xFFFFFFFF` | [31:0] |
| `+0x06C` | `0x000F001E` | `0xFFFFFFFF` | [31:0] |
| `+0x070` | `0x00004311` | `0x0000FFFF` | [15:0] |
| `+0x078` | `0x0000FFFF` | `0x0001FFFF` | [16:0] |
| `+0x07C` | `0xBFEFF000` | `0xFFFFF000` | [31:12] |
| `+0x080` | `0x0028C822` | `0x03FFFFFF` | [25:0] |
| `+0x084` | `0x00000000` | `0x00000003` | [1:0] |
| `+0x0F4` | `0x00000000` | `0x00000001` | [0] |
| `+0x880` | `0x0000FFFF` | `0x0000FFFF` | [15:0] |
| `+0x884` | `0x0000002E` | `0x000000FF` | [7:0] |
| `+0x8A8` | `0x00FF0000` | `0x00000000` | none |

All other words read zero and accept nothing. No word in these ranges changes between two reads, so no counter runs at rest.

**Table 8-15: Command and status registers of `0x2010A000` (E186, E188)**

| Offset | Bits | Description | Evidence |
|---|---|---|---|
| `+0x074` | [0] | Command register. Reads zero and holds nothing. Writing it all ones sets bit [15] of `+0x03C`. Bit [0] written alone sets `+0x03C` bit [15]; no other bit of `+0x074` does. | E186, E188 |
| `+0x03C` | [15] | Status register. Once set through `+0x074`, the bit stays set. | E186 |

> [!NOTE]
> After the E185 write test, `+0x03C` read `0x00008000` where it read zero before. The cause is the write to `+0x074`.

### 8.4 Bluetooth block

#### 8.4.1 Register block 0x20102000

`0x20102000`..`0x20102FFF` is the counterpart of the block at `0x60011000` on the C3 and S3. It answers only with `MODEM_SYSCON_CLK_BT_APB_FO` set (Section 8.1.4), so it is the Bluetooth register block.

**Table 8-16: First words of the Bluetooth register block**

| Chip | Address | First words | Evidence |
|---|---|---|---|
| S31 | `0x20102000` | `0x321E0F01 0xF5787001 0x02680000 0x0199A1A8` | E184 |
| C3 and S3 | `0x60011000` | `0x321E0F00 0xF5787000 0x1E080000 0x0199AEA8` | E184 |

**Table 8-17: Parts of the Bluetooth register block**

| Offset range | Date word | Description | Evidence |
|---|---|---|---|
| `+0x000`..`+0x1FF` | `0x02508210` at `+0x1FC` | Matches the C3's block. | E184 |
| `+0x400`..`+0x4FF` | `0x02506170` at `+0x4FC` | What this part is has not been established. | E184 |
| `+0x800`..`+0xBFF` | at `+0x908` | Part B of the C5's block (Table 7-18). Words not listed here. | E212 |
| `+0xC00`..`+0xCFF` | at `+0xCF8` | Part C of the C5's block. Words not listed here. | E212 |

#### 8.4.2 Link layer core

The link layer's core is the block at `0x20101000`..`0x20101FFF`, the place of the C5's Bluetooth MAC in the modem window (MEASURED, E234). The packet format words are at the C5's offsets. The command, event and chain words and the upper part of the packet address are not; E234 lists both sets. Packet addresses are given in 4-byte words. Advertising, scan response, receive and connection events run from our own writes to it (E234, E235).

### 8.5 Wi-Fi MAC block

#### 8.5.1 Overview

MEASURED from the host (E189, raw output `docs/reference/e189-s31-wifi-mac.txt`). The headers publish the block's base, `DR_REG_WIFI_MAC_BASE` = `0x20104000`, and none of its registers. It answers in the state the chip is found in. With every modem clock on and the RF power word at zero, each of its 1024 words was read twice, then written all ones, all zeros and restored.

- 341 words accept writes, and 14 more hold a value and accept none. The rest read zero and accept nothing.
- Nothing counts at rest: no word differed between the two reads, so no MAC timer runs in this state.
- The block's date word is at `+0xFF8` (`0x02508270`) and is itself writable in bits [27:0].

> [!WARNING]
> Two words changed during the test and did not return: `+0xC44` read `0x00080000` and `+0xCB4` read `0x00FF0000` afterwards (both zero before). Which write caused each has not been traced.

The function of the other registers is not known. Section 8.5.8 lists where each can be reached and what it will hold.

#### 8.5.2 Interrupts

The block has two interrupt groups, each with a raw word, an enable word and a masked word (MEASURED, E192). A word that no single write moved turned out to need two.

**Table 8-18: Wi-Fi MAC interrupt groups (MEASURED, E192)**

| Group | Raw status | Enable | Masked status (read only) | Clear | Bits |
|---|---|---|---|---|---|
| 1 | `+0xC44` | `+0xC40` | `+0xC48` | `+0xC4C` | `0x1FB8FFFF` |
| 2 | `+0xC30` | `+0xC2C` | `+0xC34` | not found | `0x0000FFFF` |

The masked word reads the bits set in both the raw word and the enable word, and zero if either is zero. The raw words take a direct write, which is how this was seen from the host. The second group's clear register has not been looked for.

#### 8.5.3 Transmit slots

The block has eight slot words at `+0xD00 + 0x10 × n` (MEASURED, E190).

**Table 8-19: Slot trigger, status and clear behaviour (MEASURED, E190)**

| Offset | Bits | Description | Evidence |
|---|---|---|---|
| `+0xD00 + 0x10 × n` | [21] | Writing bit [21] of slot word n sets one bit of `+0xCB4`: slot 0 sets bit [23], slot 7 bit [16]. The bit order is the reverse of the address order. | E190 |
| `+0xCB4` | [23:16] | Slot status. | E190 |
| `+0xCB0` | [23:16] | Slot status clear: writing the set bits to `+0xCB0` clears `+0xCB4`. `+0xCB8` and `+0xCBC` do not. | E190 |
| `+0xC44` | [19] | Raised by the trigger of any of the eight slots. | E190 |
| `+0xC4C` | [19] | Writing that bit to `+0xC4C` clears it. `+0xC4C` reads zero. Writing it to `+0xC44` or `+0xC48` does not clear it. | E190 |

> [!NOTE]
> The RF power word was zero during the E190 test, so nothing was transmitted. Which condition the slot status reports (done, error or timeout) is not established.

A slot is four words ending in its trigger word; slot 0 is `+0xCF4`..`+0xD00`. The first structure was measured with the radio on and a Pico 2 W in monitor mode listening (MEASURED, E197).

**Table 8-20: Transmit slot 0 words (MEASURED, E197)**

| Offset (slot 0) | Writable bits | Description |
|---|---|---|
| `+0xCF4` | [31:0] | holds a 32-bit value; no effect on the trigger seen |
| `+0xCF8` | [21:1] | holds 21 bits: a RAM address written to it keeps only its low bits |
| `+0xCFC` | [31:0] | bits [11:0]: with any of them set, the trigger no longer reports at once (below). Bit [23]: the trigger also raises interrupt bit [26] and clears `+0xE44` and `+0xE48` |
| `+0xD00` | [31:0] | bit [21] is the trigger |

**Table 8-21: Trigger behaviour against `+0xCFC` bits [11:0] (E197)**

| `+0xCFC` bits [11:0] | Behaviour on trigger | Evidence |
|---|---|---|
| zero | The trigger sets the slot's status bit in `+0xCB4` and interrupt bit [19] at once, radio on or off. | E197 |
| non-zero | The trigger sets neither. After one second the slot has still not reported; interrupt bit [26] is raised instead. Slot 1 behaves the same with its own word (`+0xD0C`). | E197 |

GUESS: bits [11:0] are the frame length and a zero-length frame is refused.

> [!WARNING]
> Nothing was transmitted. With a 41-byte beacon and a descriptor in RAM and the trigger fired 20 times per channel, the sniffer heard no frame carrying this board's address on channels 1 to 13. The slot is waiting for something not yet supplied.

#### 8.5.4 Reception

> [!WARNING]
> Reception has not been made to work (E196).

A descriptor was placed in RAM in the layout the open-source project gives for the original ESP32 (owner bit and size, data pointer, next pointer) and its address written to `+0x304`. Then each of 1388 writable bits of `+0x000`..`+0x0FC`, `+0x300`..`+0x33C` and `+0xC00`..`+0xC1C` was toggled for 150 ms. No byte of the buffer changed.

The following are not known at this point: whether the PHY is tuned to a channel with traffic and has its receiver on, whether the S31's descriptor has that layout, and whether more than one bit is needed.

#### 8.5.5 Timer and PHY bring-up

These results were obtained with project firmware on the chip (MEASURED, E193 and E194): `fw/poke`, a register command server built on ESP-IDF's open start-up code with no Wi-Fi or Bluetooth stack.

**Table 8-22: Results with `fw/poke` (MEASURED, E193, E194)**

| Item | Description | Evidence |
|---|---|---|
| Microsecond timer at `+0xE2C` | Reads zero and stands still until the Wi-Fi module's modem clocks are enabled (`modem_clock_module_enable(PERIPH_WIFI_MODULE)`), then counts up at 999.986 kHz measured against the host's clock over 10 s, so 1 MHz. It does not need the PHY. | E193, E194 |
| Vendor PHY bring-up | `esp_phy_enable(PHY_MODEM_WIFI)`, called alone after the clock step, returns (PHY library version 100). On the C3 the same call alone never returns. What the call leaves in the registers is not recorded here. | E193, E194 |
| Start of reception | No single bit starts reception. With the radio on, every writable word outside the transmit slots was written all ones for 30 ms while the whole block was watched for anything changing. Nothing but the timer changed. Reception therefore needs more than one register set, which fits a receive list that must be given a buffer before it is enabled. | E193, E194 |

#### 8.5.6 Registers that depend on other registers

Every writable word was written all ones and all 1024 words of the block were read back (MEASURED, E191).

**Table 8-23: Words changed by a write to another register (MEASURED, E191)**

| Written register | Word that changed | Change |
|---|---|---|
| `+0x000` or `+0x004` | `+0x3B8` | bit [24] clears (`0x01C00128` to `0x00C00128`) |
| `+0x568` | `+0xE5C` | bit [16] sets |
| `+0xC78` | `+0x09C` | bit [1] sets |
| `+0xD68` | `+0x534` | bits [22:16] set |
| `+0xDB8` | `+0x530` | bit [13] sets |
| slot words `+0xD00 + 0x10 × n` | `+0xCB4`, `+0xC44` | as in Section 8.5.3 |

With the radio on, every one of 7067 writable bits outside the transmit slots was toggled alone and the whole block compared before and after (MEASURED, E195).

**Table 8-24: Registers that copy the value of another register (MEASURED, E195)**

| Written register | Follower (read only) | Behaviour |
|---|---|---|
| `+0x304`, 32 bits | `+0x300` | reads the value of `+0x304`, bit for bit; setting bit [4] of `+0xC00` makes it read zero |
| `+0x2C8`, `+0x2D0`, `+0x2D8`, `+0x2E0`, `+0x2E8`, `+0x2F0`, 16 bits each | the word 4 below each | reads the value written |
| `+0x2F8`, 12 bits | `+0x2F4` | reads the value written |

`+0x304` / `+0x300` behaves as the base and current pointer of a descriptor list would, and it is the only 32-bit pair that does. GUESS: the receive list. The seven 16-bit pairs sit where the original ESP32's open-source description has its statistics counters. GUESS: counters with a preset.

**Table 8-25: Other single-bit effects (E195)**

| Offset | Bits | Description | Evidence |
|---|---|---|---|
| `+0xC00` | [6] (set by default) | Clearing it changes `+0xE38`, `+0xE58` and `+0xE60`. | E195 |
| `+0x020` or `+0x02C` | [31] | Sets bit [26] of `+0x52C`. | E195 |
| `+0xE60` | [3] | Moves by itself. | E195 |

#### 8.5.7 Comparison with the original ESP32

The esp32-open-mac project publishes register names for the Wi-Fi MAC of the original ESP32 and the ESP32-S2 (`esp-pacs`, `esp-wifi-hal`; MIT / Apache-2.0). It covers no other chip. Its descriptions are used here as claims to test, and a function is listed only when this board showed it (MEASURED, E190).

**Table 8-26: Original ESP32 descriptions tested on the S31 (MEASURED, E190)**

| Description for the original ESP32 | Location on the S31 | Measured behaviour |
|---|---|---|
| Interrupt status `+0xC48`, clear `+0xC4C` | status `+0xC44`, clear `+0xC4C` | Section 8.5.3 |
| Five transmit slots, configured at descending addresses | eight slot words, `+0xD00 + 0x10 × n` | Section 8.5.3 |
| Slot status with a separate clear register below it (`+0xCBC`/`+0xCC0`, `+0xCC4`/`+0xCC8`) | status `+0xCB4` bits [23:16], clear `+0xCB0` | Section 8.5.3 |
| Receive control `+0x084`, receive list `+0x088`..`+0x090` | not at these offsets | `+0x088`..`+0x094` hold nothing and accept nothing on the S31 |

The S31's MAC has the same kinds of register as the original ESP32's (an interrupt status with a clear, numbered transmit slots, a slot status with a clear) but not the same offsets or slot count. An offset from the open-source description cannot be carried over; each one has to be found on the chip.

#### 8.5.8 Register map

The register list is Table A-8 in Appendix A.

#### 8.5.9 Data dump block

Base `0x20109000`, the published `DR_REG_MODEM_DATADUMP_BASE`; its registers are not published (E224, E227). It needs the
vendor PHY on and the published `MODEM_SYSCON_CLK_DATA_DUMP_EN` and `_FO` bits.

**Table 8-27: Data dump block registers**

| Offset | Writable mask | Description | Confidence |
|---|---|---|---|
| `+0x00` | `0x00000001` | Function | NOT MEASURED |
| `+0x04` | `0xBFFBFFFF` | Reset `0x03C00000`. [14:0] word count, [19] arm, [18] complete (read only). [15] delays the start by 410 us. [16], [21]: the capture does not complete. 80 words per microsecond; no rate field found | MEASURED |
| `+0x08` | `0x01FE0000` | [17] gate: an armed capture starts when it is cleared. [15:0] reads count - 1 and [16] reads 1 when complete | MEASURED |
| `+0x0C` | `0x8FF9FFFF` | Function | NOT MEASURED |
| `+0x10` | `0x8003FFFF` | Function | NOT MEASURED |
| `+0x14` | `0x0000FFFF` | Function | NOT MEASURED |
| `+0x18` | `0x01FFFFFF` | The same 25 bits as the S3's lane select word | GUESS |
| `+0x1C` | none | Reads `0x02202221` | MEASURED |

| `0x20586114` `HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG` | published, [31:0] | [23:16] all set: the capture writes to `0x2F040000`, up to 32767 words. A subset writes word 0 only or nothing | MEASURED |

**Table 8-28: Capture sequence, ESP32-S31**

| Step | Write | Effect |
|---|---|---|
| 1 | `0x20586114` = `0x00FF0000` | Hands `0x2F040000`..`0x2F05FFFF` to the capture |
| 2 | `+0x08` = `0x00020000` | Gate closed |
| 3 | `+0x04` = `0x83C00000` \| n, then with bit [19] set, then without | Armed for n words |
| 4 | `+0x08` = 0 | Capture starts; `+0x04` [18] sets when n words are written |
| 5 | `+0x04` = `0x03C00000`, `0x20586114` = 0 | Released; the CPU reads the words |

> [!NOTE]
> With the vendor receive test running the words are receiver samples at 80 MS/s (E228). The word is the S3's rotated by
> 16 bits: one signed 10-bit sample in [25:16], the other with its low six bits in [31:26] and its top four in [3:0].
> Against tones of known frequency (E229) the first is I and the second -Q, and the capture was centred on 2462 MHz
> whatever channel the vendor receive test was called with: on this chip the call never ran (E231). With the PHY on and no receive call the words are zero.

### 8.6 Open items

**Table 8-29: Open items**

| Item | Description |
|---|---|
| Wi-Fi MAC registers | The function of every Wi-Fi MAC register. |
| Wi-Fi baseband blocks (`0x20107000`, `0x20108000`) | Have only been read. |
| The other fourteen power bits | What they do (they power no analog block). |
| Link layer core | Which block of the modem window is the link layer's core. |
| Forced codes | What they tune; this needs an on-air or frequency measurement. |
| Bluetooth Classic | The Bluetooth Classic side. |
| Blocks 0x64, 0x65, 0x69 and 0x6E | None answered. |
| Simulator support | The released simulator has no S31 radio. |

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

**Table 9-1: `phy_poke.py` commands**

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
    # clear the block's select bit
    w(0x6000e044, r(0x6000e044) & ~(1 << sel))
    op = 0x01000000 if data is not None else 0x04000000
    w(0x6000e004, block | reg << 8 | (data or 0) << 16 | op)
    while r(0x6000e004) & 1 << 25: pass   # busy
    return r(0x6000e004) >> 16 & 0xff     # the byte read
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

**Table 9-2: `fw/poke` commands**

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
# which Wi-Fi MAC words run by themselves
python tools/fw_poke.py /dev/cu.usbserial-310 m 'd 20104000 400 500'
# what follows +0x304
python tools/fw_poke.py /dev/cu.usbserial-310 m 't 20104304 2f012d2c 20104000 400 0'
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

The measurement log is `docs/measured-behaviour.md` in the esp-open-radio repository, entries E176, E178 to E212, E223 to E229, E231 and E232, with raw
captures under `docs/reference/`. The C3's memory-mapped pages are listed word by word in
`docs/reference/e180-host-sweeps.txt`.

Third-party source, used only for claims that were then tested on the chip: the esp32-open-mac project's `esp-pacs` and
`esp-wifi-hal` repositories (register names for the original ESP32's Wi-Fi MAC).

**Table 10-1: Revision history**

| Date | Change |
|---|---|
| 2026-12-28 | v0.1.0. The ESP32-C5 Bluetooth reference, until now a separate document, is Section 7.6; contents grouped by radio |
| 2026-12-01 | First issue: ESP32-C3, ESP32-S3, ESP32-C6, ESP32-C5, ESP32-S31 |
| 2026-12-23 | Reorganised by chip in datasheet form, with numbered tables and confidence tags |
| 2026-12-26 | ESP32-S31 link layer core identified (Section 8.4.2) |
| 2026-12-24 | ESP32-S3 sample capture registers and sample format (Section 5.5.6); ESP32-S31 data dump block (Section 8.5.9) |
| 2026-12-23 | Long register lists moved to Appendix A; cross-references, coverage table and blank cells corrected; a block diagram of the two families added |

## Appendix A: Register lists

The long register lists of Chapters 5 to 8, in chapter order.

**Table A-1: Writable bits of the Wi-Fi MAC block (offsets from `0x60033000`)**

| Offset | Writable bits | Offset | Writable bits | Offset | Writable bits | Offset | Writable bits |
|---|---|---|---|---|---|---|---|
| `+0x000` | `0xFFFFFFFF` | `+0x134` | `0x0003FFFF` | `+0x258` | `0xFFFFFFFF` | `+0xC50` | `0xFFFFC000` |
| `+0x004` | `0x07FFFFFF` | `+0x138` | `0x0003FFFF` | `+0x25C` | `0x000FEFFF` | `+0xC54` | `0xFFFFFFFF` |
| `+0x008` | `0xFFFFFFFF` | `+0x13C` | `0xFFFFFFFF` | `+0x260` | `0xFFFFFFFF` | `+0xC5C` | `0x000FFFFF` |
| `+0x00C` | `0x07FFFFFF` | `+0x140` | `0xFFFFFFFF` | `+0x264` | `0xFFFFFFFF` | `+0xC60` | `0x000FFFFF` |
| `+0x010` | `0xFFFFFFFF` | `+0x144` | `0xFFFFFFFF` | `+0x270` | `0x00000FFF` | `+0xC64` | `0xFFF0FFFF` |
| `+0x014` | `0x07FFFFFF` | `+0x148` | `0xFFFFFFFF` | `+0x274` | `0xC000F01F` | `+0xC6C` | `0xFFFFFFFF` |
| `+0x018` | `0xFFFFFFFF` | `+0x14C` | `0xFFFFFFFF` | `+0x278` | `0x0003FFFF` | `+0xC70` | `0x8000FFFF` |
| `+0x01C` | `0x07FFFFFF` | `+0x150` | `0xFFFFFFFF` | `+0x27C` | `0xFFFFFFFF` | `+0xC74` | `0x000003FB` |
| `+0x020` | `0xFFFFFFFF` | `+0x154` | `0xFFFFFFFF` | `+0x280` | `0x000FEFFF` | `+0xC78` | `0x00000003` |
| `+0x024` | `0x0001FFFF` | `+0x158` | `0xFFFFFFFF` | `+0x284` | `0xFFFFFFFF` | `+0xC7C` | `0xFFFFFFFF` |
| `+0x028` | `0xFFFFFFFF` | `+0x15C` | `0xFFFFFFFF` | `+0x288` | `0xFFFFFFFF` | `+0xC80` | `0xFFFFFFFF` |
| `+0x02C` | `0x0001FFFF` | `+0x160` | `0xFFFFFFFF` | `+0x2A8` | `0x0000003F` | `+0xC84` | `0xFFFFFFFF` |
| `+0x030` | `0xFFFFFFFF` | `+0x164` | `0xFFFFFFFF` | `+0x2AC` | `0x000000FF` | `+0xC88` | `0xFFFFFFFF` |
| `+0x034` | `0x0001FFFF` | `+0x168` | `0xFFFFFFFF` | `+0x2B8` | `0x00000002` | `+0xC8C` | `0xFFFFFFFF` |
| `+0x038` | `0xFFFFFFFF` | `+0x16C` | `0xFFFFFFFF` | `+0x310` | `0x000000FF` | `+0xC90` | `0xFFFFFFFF` |
| `+0x03C` | `0x0001FFFF` | `+0x170` | `0xFFFFFFFF` | `+0x3F8` | `0x0FFFFFFF` | `+0xC94` | `0x000000FF` |
| `+0x040` | `0xFFFFFFFF` | `+0x174` | `0x00000FFF` | `+0x400` | `0xFF80000F` | `+0xC98` | `0xFFFFFFFF` |
| `+0x044` | `0x0000FFFF` | `+0x178` | `0xC000F01F` | `+0x404` | `0x00FFFFFF` | `+0xC9C` | `0x00000001` |
| `+0x048` | `0xFFFFFFFF` | `+0x17C` | `0x0003FFFF` | `+0x408` | `0x00FFFFFF` | `+0xCA0` | `0x07FF17FF` |
| `+0x04C` | `0x0000FFFF` | `+0x180` | `0xFFFFFFFF` | `+0x40C` | `0xFFFFFFFF` | `+0xCA8` | `0x00FF07FF` |
| `+0x050` | `0xFFFFFFFF` | `+0x184` | `0x000FEFFF` | `+0x410` | `0x00FFFFFF` | `+0xCB0` | `0x000007FF` |
| `+0x054` | `0x0000FFFF` | `+0x188` | `0xFFFFFFFF` | `+0x414` | `0x00FFFFFF` | `+0xCB4` | `0xF0000000` |
| `+0x058` | `0xFFFFFFFF` | `+0x18C` | `0xFFFFFFFF` | `+0x418` | `0xFFFFFFFF` | `+0xCB8` | `0xFFDFFFFF` |
| `+0x05C` | `0x0000FFFF` | `+0x198` | `0x00000FFF` | `+0x41C` | `0x80000FFF` | `+0xCBC` | `0xF0000000` |
| `+0x060` | `0xFFFFFFFF` | `+0x19C` | `0xC000F01F` | `+0x420` | `0x80000FFF` | `+0xCC0` | `0xFFDFFFFF` |
| `+0x064` | `0x0001FFFF` | `+0x1A0` | `0x0003FFFF` | `+0x424` | `0x80000FFF` | `+0xCC4` | `0xF0000000` |
| `+0x068` | `0xFFFFFFFF` | `+0x1A4` | `0xFFFFFFFF` | `+0x428` | `0x80000FFF` | `+0xCC8` | `0xFFDFFFFF` |
| `+0x06C` | `0x0001FFFF` | `+0x1A8` | `0x000FEFFF` | `+0x42C` | `0x80000FFF` | `+0xCCC` | `0xFF3FFFFF` |
| `+0x070` | `0xFFFFFFFF` | `+0x1AC` | `0xFFFFFFFF` | `+0x430` | `0x80000FFF` | `+0xCD0` | `0xFFFFFFFF` |
| `+0x074` | `0x0001FFFF` | `+0x1B0` | `0xFFFFFFFF` | `+0x444` | `0x0000000F` | `+0xCD4` | `0xFF3FFFFF` |
| `+0x078` | `0xFFFFFFFF` | `+0x1BC` | `0x00000FFF` | `+0x448` | `0x8000FFFF` | `+0xCD8` | `0xFFFFFFFF` |
| `+0x07C` | `0x0001FFFF` | `+0x1C0` | `0xC000F01F` | `+0x44C` | `0x0000000F` | `+0xCDC` | `0xFF3FFFFF` |
| `+0x080` | `0x100000FF` | `+0x1C4` | `0x0003FFFF` | `+0x7F8` | `0x0FFFFFFF` | `+0xCE0` | `0xFFFFFFFF` |
| `+0x084` | `0xE0000000` | `+0x1C8` | `0xFFFFFFFF` | `+0x800` | `0xFFFFFFFF` | `+0xCE4` | `0xFF3FFFFF` |
| `+0x088` | `0x000FFFFF` | `+0x1CC` | `0x000FEFFF` | `+0x804` | `0xFFFFFFFF` | `+0xCE8` | `0xFFFFFFFF` |
| `+0x09C` | `0x7FFCFFFF` | `+0x1D0` | `0xFFFFFFFF` | `+0x808` | `0xFFFFFFFF` | `+0xCEC` | `0xFF3FFFFF` |
| `+0x0A0` | `0xFFFF0007` | `+0x1D4` | `0xFFFFFFFF` | `+0x80C` | `0xFFFFFFFF` | `+0xCF0` | `0xFFFFFFFF` |
| `+0x0A4` | `0xFFFFFFF0` | `+0x1E0` | `0x00000FFF` | `+0x810` | `0xFFFFFFFF` | `+0xCF4` | `0xFF3FFFFF` |
| `+0x0D8` | `0x0003FFFF` | `+0x1E4` | `0xC000F01F` | `+0x814` | `0xFFFFFFFF` | `+0xCF8` | `0xFFFFFFFF` |
| `+0x0DC` | `0x0003FFFF` | `+0x1E8` | `0x0003FFFF` | `+0x818` | `0xFFFFFFFF` | `+0xCFC` | `0xFF3FFFFF` |
| `+0x0E0` | `0x0003FFFF` | `+0x1EC` | `0xFFFFFFFF` | `+0x81C` | `0xFFFFFFFF` | `+0xD00` | `0xFFFFFFFF` |
| `+0x0E4` | `0x0003FFFF` | `+0x1F0` | `0x000FEFFF` | `+0x820` | `0xFFFFFFFF` | `+0xD04` | `0xFF3FFFFF` |
| `+0x0E8` | `0x0000FFFF` | `+0x1F4` | `0xFFFFFFFF` | `+0x824` | `0xFFFFFFFF` | `+0xD08` | `0xFFFFFFFF` |
| `+0x0EC` | `0x0000FFFF` | `+0x1F8` | `0xFFFFFFFF` | `+0x828` | `0xFFFFFFFF` | `+0xD10` | `0xFFFFFFFF` |
| `+0x0F0` | `0x0000FFFF` | `+0x204` | `0x00000FFF` | `+0x82C` | `0xFFFFFFFF` | `+0xD18` | `0x00003F3F` |
| `+0x0F4` | `0x0000FFFF` | `+0x208` | `0xC000F01F` | `+0x840` | `0x0000007F` | `+0xD1C` | `0x00000001` |
| `+0x0F8` | `0x0000FFFF` | `+0x20C` | `0x0003FFFF` | `+0xBF8` | `0x0FFFFFFF` | `+0xD20` | `0xFFFFFFFF` |
| `+0x0FC` | `0x0000FFFF` | `+0x210` | `0xFFFFFFFF` | `+0xC00` | `0xFFFFFFFF` | `+0xD24` | `0x00000001` |
| `+0x100` | `0xFFFF0FFF` | `+0x214` | `0x000FEFFF` | `+0xC04` | `0x0000FFFF` | `+0xD28` | `0xFFFFFFFF` |
| `+0x104` | `0xFFFF0FFF` | `+0x218` | `0xFFFFFFFF` | `+0xC10` | `0xC0000FFF` | `+0xD44` | `0x000001F0` |
| `+0x108` | `0xFFFF0FFF` | `+0x21C` | `0xFFFFFFFF` | `+0xC14` | `0x80000FFF` | `+0xD48` | `0xC0000000` |
| `+0x10C` | `0xFFFF0FFF` | `+0x228` | `0x00000FFF` | `+0xC18` | `0x80000FFF` | `+0xD4C` | `0x00000246` |
| `+0x110` | `0xFFFFFFFF` | `+0x22C` | `0xC000F01F` | `+0xC1C` | `0x000007FF` | `+0xD5C` | `0xFFFBFFFF` |
| `+0x114` | `0x000000FF` | `+0x230` | `0x0003FFFF` | `+0xC20` | `0x000007FF` | `+0xD64` | `0x8FF8BFFF` |
| `+0x118` | `0x8FF00000` | `+0x234` | `0xFFFFFFFF` | `+0xC24` | `0x000007FF` | `+0xD88` | `0x0000003F` |
| `+0x11C` | `0x00003FFF` | `+0x238` | `0x000FEFFF` | `+0xC30` | `0x1FA8FFFF` | `+0xD8C` | `0xBFFFBFFF` |
| `+0x120` | `0x0003FFFF` | `+0x23C` | `0xFFFFFFFF` | `+0xC34` | `0x1FA8FFFF` | `+0xD90` | `0x01FFFFFF` |
| `+0x124` | `0x0003FFFF` | `+0x240` | `0xFFFFFFFF` | `+0xC38` | `0x1FA8FFFF` | `+0xD94` | `0xFFFFFFFF` |
| `+0x128` | `0x0003FFFF` | `+0x24C` | `0x00000FFF` | `+0xC44` | `0xFFFFFFFF` | `+0xD98` | `0xC000FFFF` |
| `+0x12C` | `0x0003FFFF` | `+0x250` | `0xC000F01F` | `+0xC48` | `0x000000FF` | `+0xFF8` | `0x0FFFFFFF` |
| `+0x130` | `0x0003FFFF` | `+0x254` | `0x0003FFFF` | `+0xC4C` | `0xFFFFFFFF` |  |  |

**Table A-2: Bluetooth block, part A registers**

| Offset | Default | Writable mask | Bits | Confidence |
|---|---|---|---|---|
| `+0x000` | `0x321E0F00` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x004` | `0xF5787001` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x008` | `0x1E080000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x00C` | `0x0199AEA8` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0x010` | `0x78000B40` | `0xFFE01FFC` | [31:21], [12:2] | MEASURED |
| `+0x014` | `0x00180010` | `0x00FF00FF` | [23:16], [7:0] | MEASURED |
| `+0x018` | `0x16101000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x01C` | `0x00001100` | `0x00003FE0` | [13:5] | MEASURED |
| `+0x020` | `0x21C15545` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x024` | `0xA800001E` | `0xFC00003F` | [31:26], [5:0] | MEASURED |
| `+0x028` | `0x200000B8` | `0xE0000FFF` | [31:29], [11:0] | MEASURED |
| `+0x02C` | `0x2F0FDFDC` | `0x3FFFFFFE` | [29:1] | MEASURED |
| `+0x030` | `0x00077144` | `0x000FFFFF` | [19:0] | MEASURED |
| `+0x034` | `0x55550000` | `0xFFFF0000` | [31:16] | MEASURED |
| `+0x038` | `0x01862A80` | `0xFFFFFF80` | [31:7] | MEASURED |
| `+0x03C` | `0x03060E28` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x040` | `0x40180200` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0x044` | `0x00008320` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x04C` | `0xC3390200` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x050` | `0x711E0248` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x054` | `0x81F4FD0A` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x058` | `0x1B01400C` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x05C` | `0x20000000` | `0xFFC00000` | [31:22] | MEASURED |
| `+0x060` | `0x04000000` | `0xFC000000` | [31:26] | MEASURED |
| `+0x064` | `0x1030C304` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0x068` | `0x0909C840` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x06C` | `0x00004000` | `0x00000000` | none | MEASURED |
| `+0x070` | `0x0000000A` | `0x00000000` | none | MEASURED |
| `+0x078` | `0x8E89BED6` | `0x00000000` | none | MEASURED |
| `+0x084` | `0x00000000` | `0x000FFFFF` | [19:0] | MEASURED |
| `+0x088` | `0x00001C00` | `0x00000000` | none | MEASURED |
| `+0x094` | `0x80000000` | `0x80000000` | [31] | MEASURED |
| `+0x098` | `0x00000000` | `0xFFFF8000` | [31:15] | MEASURED |
| `+0x09C` | `0x00000000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x0A0` | `0x00000000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x0A4` | `0xF4830300` | `0xFFFFFF80` | [31:7] | MEASURED |
| `+0x0A8` | `0xFA000000` | `0xFF000000` | [31:24] | MEASURED |
| `+0x0AC` | `0x00000000` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0x0B0` | `0x000000A3` | `0x00000000` | none | MEASURED |
| `+0x0B4` | `0x00000000` | `0x000000FF` | [7:0] | MEASURED |
| `+0x0B8` | `0x1AE50188` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x0BC` | `0x107F4000` | `0xFFFFC000` | [31:14] | MEASURED |
| `+0x0C0` | `0x001C441C` | `0x003FFFFF` | [21:0] | MEASURED |
| `+0x0C4` | `0x1D07E2C4` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x0C8` | `0x00000008` | `0x000000FF` | [7:0] | MEASURED |
| `+0x0D4` | `0x20000000` | `0x01E00000` | [24:21] | MEASURED |
| `+0x0DC` | `0x02000000` | `0xFFFFE000` | [31:13] | MEASURED |
| `+0x0E0` | `0x0000000C` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0x0E4` | `0x10192AA8` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0x0E8` | `0xAA9CD400` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x0EC` | `0xFBDFEC00` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x0F0` | `0x00000500` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0x0F4` | `0x55B54FFA` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x0F8` | `0x821CE020` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0x0FC` | `0x8E000000` | `0xFFFF8000` | [31:15] | MEASURED |
| `+0x100` | `0x55400000` | `0xFFC00000` | [31:22] | MEASURED |
| `+0x104` | `0x08080000` | `0xFFFFC000` | [31:14] | MEASURED |
| `+0x108` | `0x08080000` | `0xFFFFC000` | [31:14] | MEASURED |
| `+0x10C` | `0x00000000` | `0xFFFFFF80` | [31:7] | MEASURED |
| `+0x114` | `0x00000000` | `0x0000000F` | [3:0] | MEASURED |
| `+0x118` | `0x00000000` | `0xFFFFC000` | [31:14] | MEASURED |
| `+0x11C` | `0x00C35000` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0x120` | `0xFF3CAF00` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0x124` | `0x00808000` | `0xFFFFFF00` | [31:8] | MEASURED |
| `+0x128` | `0x20202020` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x12C` | `0x20202020` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x130` | `0x00000001` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x134` | `0x00020003` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x138` | `0x00040005` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x13C` | `0x00060007` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x140` | `0x00080009` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x144` | `0x000A000B` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x148` | `0x000C000D` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x14C` | `0x000E000F` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x150` | `0x80080000` | `0xFFFF8000` | [31:15] | MEASURED |
| `+0x154` | `0x20200000` | `0xFFFF0000` | [31:16] | MEASURED |
| `+0x158` | `0x02206080` | `0x3FFFFFFF` | [29:0] | MEASURED |

**Table A-3: Bluetooth block, part B registers**

| Offset | Default | Writable mask | Bits | Confidence |
|---|---|---|---|---|
| `+0x800` | `0x0008CFFF` | `0x000FFFFF` | [19:0] | MEASURED |
| `+0x804` | `0x10060201` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x808` | `0x00804020` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0x820` | `0x03C6BE89` | `0xFFFFBFB9` | [31:15], [13:7], [5:3], [0] | MEASURED |
| `+0x824` | `0x02640801` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0x828` | `0x02E057B8` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0x82C` | `0x0103A045` | `0x03FFFFFF` | [25:0] | MEASURED |
| `+0x840` | `0x303A89C2` | `0xFFBFFFFF` | [31:23], [21:0] | MEASURED |
| `+0x844` | `0x00000000` | `0x1FFFFFFF` | [28:0] | MEASURED |
| `+0x848` | `0x60600000` | `0xFFFF0000` | [31:16] | MEASURED |
| `+0x84C` | `0xFD780800` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x850` | `0x00194000` | `0x0FFFC000` | [27:14] | MEASURED |
| `+0x854` | `0x3200010B` | `0x3FFE01FF` | [29:17], [8:0] | MEASURED |
| `+0x858` | `0x10203040` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0x85C` | `0x08112727` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0x860` | `0x2BD8D0C9` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x864` | `0x00000000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x868` | `0x606008A2` | `0xFFFF7FFF` | [31:16], [14:0] | MEASURED |
| `+0x86C` | `0x08000000` | `0xFF000000` | [31:24] | MEASURED |
| `+0x880` | `0x266311F0` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x884` | `0xF80369F6` | `0xFF03FFFF` | [31:24], [17:0] | MEASURED |
| `+0x888` | `0xBFA385CE` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x88C` | `0x3F8FEDC2` | `0x3FFFFFFF` | [29:0] | MEASURED |
| `+0x890` | `0xA6A6A6A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x894` | `0xEA753E61` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x898` | `0x00000BD4` | `0x001FFFFF` | [20:0] | MEASURED |
| `+0x89C` | `0x0017A9D4` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0x8A0` | `0x12AA1801` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x8A8` | `0x0043D1B4` | `0x007FFFFF` | [22:0] | MEASURED |
| `+0x8AC` | `0x55100000` | `0x7FF80000` | [30:19] | MEASURED |
| `+0x8B0` | `0xEA750420` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x8B4` | `0xEA7504A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x8B8` | `0x000AA740` | `0x000FFFC0` | [19:6] | MEASURED |
| `+0x8BC` | `0x80000140` | `0x800001E0` | [31], [8:5] | MEASURED |
| `+0x8C0` | `0x9E6AA100` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0x8C4` | `0x9E6AA000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x8C8` | `0xFD337EB0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x8CC` | `0xA0F141E0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x8D0` | `0x5078A0F0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x8D4` | `0x1401F420` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0x8D8` | `0xF0000000` | `0xF0000000` | [31:28] | MEASURED |
| `+0x8DC` | `0x05552490` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0x8E0` | `0x0E0E0E0E` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x8E4` | `0x0EF2F2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x8E8` | `0xF2F20C00` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x8EC` | `0x0E0EF2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x8F0` | `0x9B9B4000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x8F4` | `0x6A128000` | `0xFFFFF000` | [31:12] | MEASURED |
| `+0x8FC` | `0x02201240` | `0x3FFFFFFF` | [29:0] | MEASURED |
| `+0x900` | `0x0008CFFF` | `0x000FFFFF` | [19:0] | MEASURED |
| `+0x904` | `0x10060201` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x908` | `0x00804020` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0x920` | `0x03C6BE89` | `0xFFFFBFB9` | [31:15], [13:7], [5:3], [0] | MEASURED |
| `+0x924` | `0x02640801` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0x928` | `0x02E057B8` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0x92C` | `0x0103A045` | `0x03FFFFFF` | [25:0] | MEASURED |
| `+0x940` | `0x303A89C2` | `0xFFBFFFFF` | [31:23], [21:0] | MEASURED |
| `+0x944` | `0x00000000` | `0x1FFFFFFF` | [28:0] | MEASURED |
| `+0x948` | `0x60600000` | `0xFFFF0000` | [31:16] | MEASURED |
| `+0x94C` | `0xFD780800` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x950` | `0x00194000` | `0x0FFFC000` | [27:14] | MEASURED |
| `+0x954` | `0x3200010B` | `0x3FFE01FF` | [29:17], [8:0] | MEASURED |
| `+0x958` | `0x10203040` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0x95C` | `0x08112727` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0x960` | `0x2BD8D0C9` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x964` | `0x00000000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x968` | `0x606008A2` | `0xFFFF7FFF` | [31:16], [14:0] | MEASURED |
| `+0x96C` | `0x08000000` | `0xFF000000` | [31:24] | MEASURED |
| `+0x980` | `0x266311F0` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x984` | `0xF80369F6` | `0xFF03FFFF` | [31:24], [17:0] | MEASURED |
| `+0x988` | `0xBFA385CE` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x98C` | `0x3F8FEDC2` | `0x3FFFFFFF` | [29:0] | MEASURED |
| `+0x990` | `0xA6A6A6A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x994` | `0xEA753E61` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x998` | `0x00000BD4` | `0x001FFFFF` | [20:0] | MEASURED |
| `+0x99C` | `0x0017A9D4` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0x9A0` | `0x12AA1801` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x9A8` | `0x0043D1B4` | `0x007FFFFF` | [22:0] | MEASURED |
| `+0x9AC` | `0x55100000` | `0x7FF80000` | [30:19] | MEASURED |
| `+0x9B0` | `0xEA750420` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x9B4` | `0xEA7504A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x9B8` | `0x000AA740` | `0x000FFFC0` | [19:6] | MEASURED |
| `+0x9BC` | `0x80000140` | `0x800001E0` | [31], [8:5] | MEASURED |
| `+0x9C0` | `0x9E6AA100` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0x9C4` | `0x9E6AA000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x9C8` | `0xFD337EB0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x9CC` | `0xA0F141E0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x9D0` | `0x5078A0F0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0x9D4` | `0x1401F420` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0x9D8` | `0xF0000000` | `0xF0000000` | [31:28] | MEASURED |
| `+0x9DC` | `0x05552490` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0x9E0` | `0x0E0E0E0E` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x9E4` | `0x0EF2F2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x9E8` | `0xF2F20C00` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x9EC` | `0x0E0EF2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0x9F0` | `0x9B9B4000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0x9F4` | `0x6A128000` | `0xFFFFF000` | [31:12] | MEASURED |
| `+0x9FC` | `0x02201240` | `0x3FFFFFFF` | [29:0] | MEASURED |
| `+0xA00` | `0x0008CFFF` | `0x000FFFFF` | [19:0] | MEASURED |
| `+0xA04` | `0x10060201` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA08` | `0x00804020` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0xA20` | `0x03C6BE89` | `0xFFFFBFB9` | [31:15], [13:7], [5:3], [0] | MEASURED |
| `+0xA24` | `0x02640801` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0xA28` | `0x02E057B8` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0xA2C` | `0x0103A045` | `0x03FFFFFF` | [25:0] | MEASURED |
| `+0xA40` | `0x303A89C2` | `0xFFBFFFFF` | [31:23], [21:0] | MEASURED |
| `+0xA44` | `0x00000000` | `0x1FFFFFFF` | [28:0] | MEASURED |
| `+0xA48` | `0x60600000` | `0xFFFF0000` | [31:16] | MEASURED |
| `+0xA4C` | `0xFD780800` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA50` | `0x00194000` | `0x0FFFC000` | [27:14] | MEASURED |
| `+0xA54` | `0x3200010B` | `0x3FFE01FF` | [29:17], [8:0] | MEASURED |
| `+0xA58` | `0x10203040` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0xA5C` | `0x08112727` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0xA60` | `0x2BD8D0C9` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA64` | `0x00000000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA68` | `0x606008A2` | `0xFFFF7FFF` | [31:16], [14:0] | MEASURED |
| `+0xA6C` | `0x08000000` | `0xFF000000` | [31:24] | MEASURED |
| `+0xA80` | `0x266311F0` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA84` | `0xF80369F6` | `0xFF03FFFF` | [31:24], [17:0] | MEASURED |
| `+0xA88` | `0xBFA385CE` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA8C` | `0x3F8FEDC2` | `0x3FFFFFFF` | [29:0] | MEASURED |
| `+0xA90` | `0xA6A6A6A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA94` | `0xEA753E61` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xA98` | `0x00000BD4` | `0x001FFFFF` | [20:0] | MEASURED |
| `+0xA9C` | `0x0017A9D4` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0xAA0` | `0x12AA1801` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xAA8` | `0x0043D1B4` | `0x007FFFFF` | [22:0] | MEASURED |
| `+0xAAC` | `0x55100000` | `0x7FF80000` | [30:19] | MEASURED |
| `+0xAB0` | `0xEA750420` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xAB4` | `0xEA7504A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xAB8` | `0x000AA740` | `0x000FFFC0` | [19:6] | MEASURED |
| `+0xABC` | `0x80000140` | `0x800001E0` | [31], [8:5] | MEASURED |
| `+0xAC0` | `0x9E6AA100` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0xAC4` | `0x9E6AA000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0xAC8` | `0xFD337EB0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xACC` | `0xA0F141E0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xAD0` | `0x5078A0F0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xAD4` | `0x1401F420` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0xAD8` | `0xF0000000` | `0xF0000000` | [31:28] | MEASURED |
| `+0xADC` | `0x05552490` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0xAE0` | `0x0E0E0E0E` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xAE4` | `0x0EF2F2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xAE8` | `0xF2F20C00` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0xAEC` | `0x0E0EF2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xAF0` | `0x9B9B4000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0xAF4` | `0x6A128000` | `0xFFFFF000` | [31:12] | MEASURED |
| `+0xAFC` | `0x02201240` | `0x3FFFFFFF` | [29:0] | MEASURED |
| `+0xB00` | `0x0008CFFF` | `0x000FFFFF` | [19:0] | MEASURED |
| `+0xB04` | `0x10060201` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB08` | `0x00804020` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0xB20` | `0x03C6BE89` | `0xFFFFBFB9` | [31:15], [13:7], [5:3], [0] | MEASURED |
| `+0xB24` | `0x02640801` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0xB28` | `0x02E057B8` | `0x0FFFFFFF` | [27:0] | MEASURED |
| `+0xB2C` | `0x0103A045` | `0x03FFFFFF` | [25:0] | MEASURED |
| `+0xB40` | `0x303A89C2` | `0xFFBFFFFF` | [31:23], [21:0] | MEASURED |
| `+0xB44` | `0x00000000` | `0x1FFFFFFF` | [28:0] | MEASURED |
| `+0xB48` | `0x60600000` | `0xFFFF0000` | [31:16] | MEASURED |
| `+0xB4C` | `0xFD780800` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB50` | `0x00194000` | `0x0FFFC000` | [27:14] | MEASURED |
| `+0xB54` | `0x3200010B` | `0x3FFE01FF` | [29:17], [8:0] | MEASURED |
| `+0xB58` | `0x10203040` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0xB5C` | `0x08112727` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] | MEASURED |
| `+0xB60` | `0x2BD8D0C9` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB64` | `0x00000000` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB68` | `0x606008A2` | `0xFFFF7FFF` | [31:16], [14:0] | MEASURED |
| `+0xB6C` | `0x08000000` | `0xFF000000` | [31:24] | MEASURED |
| `+0xB80` | `0x266311F0` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB84` | `0xF80369F6` | `0xFF03FFFF` | [31:24], [17:0] | MEASURED |
| `+0xB88` | `0xBFA385CE` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB8C` | `0x3F8FEDC2` | `0x3FFFFFFF` | [29:0] | MEASURED |
| `+0xB90` | `0xA6A6A6A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB94` | `0xEA753E61` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xB98` | `0x00000BD4` | `0x001FFFFF` | [20:0] | MEASURED |
| `+0xB9C` | `0x0017A9D4` | `0x00FFFFFF` | [23:0] | MEASURED |
| `+0xBA0` | `0x12AA1801` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xBA8` | `0x0043D1B4` | `0x007FFFFF` | [22:0] | MEASURED |
| `+0xBAC` | `0x55100000` | `0x7FF80000` | [30:19] | MEASURED |
| `+0xBB0` | `0xEA750420` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xBB4` | `0xEA7504A6` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xBB8` | `0x000AA740` | `0x000FFFC0` | [19:6] | MEASURED |
| `+0xBBC` | `0x80000140` | `0x800001E0` | [31], [8:5] | MEASURED |
| `+0xBC0` | `0x9E6AA100` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0xBC4` | `0x9E6AA000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0xBC8` | `0xFD337EB0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xBCC` | `0xA0F141E0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xBD0` | `0x5078A0F0` | `0xFFFFFFF0` | [31:4] | MEASURED |
| `+0xBD4` | `0x1401F420` | `0xFFFFFFE0` | [31:5] | MEASURED |
| `+0xBD8` | `0xF0000000` | `0xF0000000` | [31:28] | MEASURED |
| `+0xBDC` | `0x05552490` | `0xFFFFFFFC` | [31:2] | MEASURED |
| `+0xBE0` | `0x0E0E0E0E` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xBE4` | `0x0EF2F2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xBE8` | `0xF2F20C00` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0xBEC` | `0x0E0EF2F2` | `0xFFFFFFFF` | [31:0] | MEASURED |
| `+0xBF0` | `0x9B9B4000` | `0xFFFFFC00` | [31:10] | MEASURED |
| `+0xBF4` | `0x6A128000` | `0xFFFFF000` | [31:12] | MEASURED |
| `+0xBFC` | `0x02201240` | `0x3FFFFFFF` | [29:0] | MEASURED |

**Table A-4: Wi-Fi MAC writable masks**

| Offset | Writable mask | Offset | Writable mask | Offset | Writable mask | Offset | Writable mask |
|---|---|---|---|---|---|---|---|
| `+0x000` | `0xFFFFFFFF` | `+0x190` | `0xFFFFFFFF` | `+0x414` | `0x00FFFFFF` | `+0xC7C` | `0xFF82FFFF` |
| `+0x004` | `0xFFFFFFFF` | `+0x198` | `0xFFFFFFFF` | `+0x418` | `0x00FFFFFF` | `+0xC80` | `0xFC3FFFFF` |
| `+0x008` | `0xFFFFFFFF` | `+0x19C` | `0x00000FFF` | `+0x41C` | `0x00FFFFFF` | `+0xC84` | `0xFFFFFFFF` |
| `+0x00C` | `0xFFFFFFFF` | `+0x1A0` | `0xC000F01F` | `+0x420` | `0x00FFFFFF` | `+0xC88` | `0x00000003` |
| `+0x010` | `0xFFFFFFFF` | `+0x1A4` | `0x01FFFFFF` | `+0x424` | `0x00FFFFFF` | `+0xC8C` | `0xFFFFFFFF` |
| `+0x014` | `0xFFFFFFFF` | `+0x1A8` | `0xFFFFFFFF` | `+0x428` | `0x00FFFFFF` | `+0xC90` | `0x3FFFFFFF` |
| `+0x018` | `0xFFFFFFFF` | `+0x1B0` | `0x00000FFF` | `+0x42C` | `0x00FFFFFF` | `+0xC94` | `0x8000FFFF` |
| `+0x01C` | `0xFFFFFFFF` | `+0x1B8` | `0xFFFFFFFF` | `+0x430` | `0xFFFFFFFF` | `+0xC98` | `0x03FFFDFF` |
| `+0x020` | `0xFFE3FFFF` | `+0x1C0` | `0xFFFFFFFF` | `+0x434` | `0xFFFFFFFF` | `+0xC9C` | `0x00000003` |
| `+0x024` | `0xFFFFFFFF` | `+0x1C4` | `0x00000FFF` | `+0x438` | `0xFFFFFFFF` | `+0xCA0` | `0x3FFFFFFF` |
| `+0x028` | `0x00FFFFFF` | `+0x1C8` | `0xC000F01F` | `+0x43C` | `0x00FFFFFF` | `+0xCA4` | `0x000000FF` |
| `+0x02C` | `0xFFE3FFFF` | `+0x1CC` | `0x01FFFFFF` | `+0x440` | `0x00FFFFFF` | `+0xCA8` | `0x07FF17FF` |
| `+0x030` | `0xFFFFFFFF` | `+0x1D0` | `0xFFFFFFFF` | `+0x444` | `0x00FFFFFF` | `+0xCB0` | `0x00FF07FF` |
| `+0x034` | `0x00FFFFFF` | `+0x1D8` | `0x00000FFF` | `+0x448` | `0xFFFFFFFF` | `+0xCB8` | `0x000007FF` |
| `+0x038` | `0x007FFFFF` | `+0x1E0` | `0xFFFFFFFF` | `+0x44C` | `0x00FFFFFF` | `+0xCBC` | `0xE000001F` |
| `+0x03C` | `0x00FFFFFF` | `+0x1E8` | `0xFFFFFFFF` | `+0x450` | `0x00FFFFFF` | `+0xCC8` | `0xF0C00000` |
| `+0x048` | `0x00000FFC` | `+0x1EC` | `0x00000FFF` | `+0x454` | `0xFFFFFFFF` | `+0xCCC` | `0xEFDFFFFF` |
| `+0x04C` | `0xFFFFFFFF` | `+0x1F0` | `0xC000F01F` | `+0x458` | `0x0FFFFFFF` | `+0xCD8` | `0xF0C00000` |
| `+0x050` | `0xFFFFFFFF` | `+0x1F4` | `0x01FFFFFF` | `+0x468` | `0x00FFFFFF` | `+0xCDC` | `0xEFDFFFFF` |
| `+0x054` | `0xFFFFFFFF` | `+0x1F8` | `0xFFFFFFFF` | `+0x46C` | `0x00FFFFFF` | `+0xCE8` | `0xF0C00000` |
| `+0x058` | `0xFFFFFFFF` | `+0x200` | `0x00000FFF` | `+0x470` | `0x00FFFFFF` | `+0xCEC` | `0xEFDFFFFF` |
| `+0x05C` | `0xFFFFFFFF` | `+0x208` | `0xFFFFFFFF` | `+0x474` | `0xFC000000` | `+0xCF0` | `0xFFFFFFFF` |
| `+0x060` | `0x0001FFFF` | `+0x210` | `0xFFFFFFFF` | `+0x47C` | `0x0001FFFF` | `+0xCF4` | `0x003FFFFE` |
| `+0x064` | `0xFFFFFFFF` | `+0x214` | `0x00000FFF` | `+0x480` | `0xFFFF8000` | `+0xCF8` | `0xFFFFFFFF` |
| `+0x068` | `0x0001FFFF` | `+0x218` | `0xC000F01F` | `+0x484` | `0xFFFFFFFF` | `+0xCFC` | `0xFFFFFFFF` |
| `+0x06C` | `0xFFFFFFFF` | `+0x21C` | `0x01FFFFFF` | `+0x488` | `0xFFFFFFFF` | `+0xD00` | `0xFFFFFFFF` |
| `+0x070` | `0x0001FFFF` | `+0x220` | `0xFFFFFFFF` | `+0x48C` | `0xFFFFFFFF` | `+0xD04` | `0x003FFFFE` |
| `+0x074` | `0xFFFFFFFF` | `+0x228` | `0x00000FFF` | `+0x490` | `0xFFFFFFFF` | `+0xD08` | `0xFFFFFFFF` |
| `+0x078` | `0x0001FFFF` | `+0x230` | `0xFFFFFFFF` | `+0x494` | `0xFFFFFFFF` | `+0xD0C` | `0xFFFFFFFF` |
| `+0x07C` | `0x100000FF` | `+0x238` | `0xFFFFFFFF` | `+0x498` | `0xFFFFFFFF` | `+0xD10` | `0xFFFFFFFF` |
| `+0x080` | `0xF8000FFF` | `+0x23C` | `0x00000FFF` | `+0x49C` | `0xFFFFFFFF` | `+0xD14` | `0x003FFFFE` |
| `+0x084` | `0x00FFFFFF` | `+0x240` | `0xC000F01F` | `+0x4A0` | `0xFFFFFFFF` | `+0xD18` | `0xFFFFFFFF` |
| `+0x098` | `0xFFFFFFFF` | `+0x244` | `0x01FFFFFF` | `+0x4A4` | `0xFFFFFFFF` | `+0xD1C` | `0xFFFFFFFF` |
| `+0x09C` | `0x0000000C` | `+0x248` | `0xFFFFFFFF` | `+0x4A8` | `0x03FFFFFF` | `+0xD20` | `0xFFFFFFFF` |
| `+0x0A0` | `0xFF9FE7FF` | `+0x250` | `0x00000FFF` | `+0x4AC` | `0x0000FFFF` | `+0xD24` | `0x003FFFFE` |
| `+0x0A4` | `0xFFFFFFF0` | `+0x258` | `0xFFFFFFFF` | `+0x4B0` | `0x3FFFFFFF` | `+0xD28` | `0xFFFFFFFF` |
| `+0x0D8` | `0x000FFFFF` | `+0x260` | `0xFFFFFFFF` | `+0x4B4` | `0x0FFFFFFF` | `+0xD2C` | `0xFFFFFFFF` |
| `+0x0DC` | `0x000FFFFF` | `+0x264` | `0x00000FFF` | `+0x4B8` | `0xFFFFFFFF` | `+0xD30` | `0xFFFFFFFF` |
| `+0x0E0` | `0x000FFFFF` | `+0x268` | `0xC000F01F` | `+0x4BC` | `0x7FFFFFFF` | `+0xD34` | `0x003FFFFE` |
| `+0x0E4` | `0x000FFFFF` | `+0x26C` | `0x01FFFFFF` | `+0x4C0` | `0x00000FFF` | `+0xD38` | `0xFFFFFFFF` |
| `+0x0E8` | `0x0007FFFF` | `+0x270` | `0xFFFFFFFF` | `+0x54C` | `0x0000000F` | `+0xD3C` | `0xFFFFFFFF` |
| `+0x0EC` | `0x0007FFFF` | `+0x278` | `0x00000FFF` | `+0x550` | `0x8000FFFF` | `+0xD40` | `0xFFFFFFFF` |
| `+0x0F0` | `0x0007FFFF` | `+0x280` | `0xFFFFFFFF` | `+0x554` | `0x0000000F` | `+0xD44` | `0x003FFFFE` |
| `+0x0F4` | `0x0007FFFF` | `+0x288` | `0xFFFFFFFF` | `+0x7F8` | `0x0FFFFFFF` | `+0xD48` | `0xFFFFFFFF` |
| `+0x0F8` | `0xFFFF0FFF` | `+0x28C` | `0x00000FFF` | `+0x800` | `0xFFFFFFFF` | `+0xD4C` | `0xFFFFFFFF` |
| `+0x0FC` | `0xFFFF0FFF` | `+0x290` | `0xC000F01F` | `+0x804` | `0xFFFFFFFF` | `+0xD50` | `0xFFFFFFFF` |
| `+0x100` | `0xFFFF0FFF` | `+0x294` | `0x01FFFFFF` | `+0x808` | `0xFFFFFFFF` | `+0xD54` | `0x003FFFFE` |
| `+0x104` | `0xFFFF0FFF` | `+0x298` | `0xFFFFFFFF` | `+0x80C` | `0xFFFFFFFF` | `+0xD58` | `0xFFFFFFFF` |
| `+0x108` | `0x0000007F` | `+0x2A0` | `0x00000FFF` | `+0x810` | `0xFFFFFFFF` | `+0xD5C` | `0xFFFFFFFF` |
| `+0x10C` | `0xFFFFFFFF` | `+0x2A8` | `0xFFFFFFFF` | `+0x814` | `0xFFFFFFFF` | `+0xD60` | `0xFFFFFFFF` |
| `+0x110` | `0x000000FF` | `+0x2B0` | `0xFFFFFFFF` | `+0x818` | `0xFFFFFFFF` | `+0xD64` | `0x003FFFFE` |
| `+0x114` | `0x8FF00000` | `+0x2CC` | `0x0000003F` | `+0x81C` | `0xFFFFFFFF` | `+0xD68` | `0xFFFFFFFF` |
| `+0x118` | `0x000003FF` | `+0x2D0` | `0xFFFFFFFF` | `+0x820` | `0xFFFFFFFF` | `+0xD6C` | `0xFFFFFFFF` |
| `+0x11C` | `0x00003FFF` | `+0x2D4` | `0xFFFFFFFF` | `+0x824` | `0xFFFFFFFF` | `+0xDB0` | `0x001FFFFF` |
| `+0x120` | `0x0002FFFF` | `+0x2E0` | `0x0000FFFF` | `+0x828` | `0xFFFFFFFF` | `+0xDB4` | `0x007FFFFF` |
| `+0x124` | `0x0002FFFF` | `+0x2E8` | `0x0000FFFF` | `+0x82C` | `0xFFFFFFFF` | `+0xDB8` | `0x007803FF` |
| `+0x128` | `0x0002FFFF` | `+0x2F0` | `0x0000FFFF` | `+0x840` | `0x000000FF` | `+0xDBC` | `0x007803FF` |
| `+0x12C` | `0x0002FFFF` | `+0x2F8` | `0x00000FFF` | `+0xBF8` | `0x0FFFFFFF` | `+0xDC0` | `0x007803FF` |
| `+0x130` | `0x0002FFFF` | `+0x2FC` | `0x000000FF` | `+0xC00` | `0xFFFFFFFF` | `+0xDC4` | `0x007803FF` |
| `+0x134` | `0x0002FFFF` | `+0x304` | `0xFFFFFFFF` | `+0xC10` | `0xFFDC0FFF` | `+0xDCC` | `0xFFFFFFFF` |
| `+0x138` | `0x0002FFFF` | `+0x308` | `0x00000002` | `+0xC14` | `0xF9FEFFFF` | `+0xDD0` | `0xFFFFFFFF` |
| `+0x13C` | `0xFFFFFFFF` | `+0x318` | `0x0001FC00` | `+0xC18` | `0x0000FFFF` | `+0xDD4` | `0x003FFFFF` |
| `+0x140` | `0xFFFFFFFF` | `+0x31C` | `0x0001FC00` | `+0xC1C` | `0xC0000FFF` | `+0xDD8` | `0x0003FFFF` |
| `+0x144` | `0xFFFFFFFF` | `+0x320` | `0x0001FC00` | `+0xC20` | `0x80000FFF` | `+0xDE0` | `0x01FFFFFF` |
| `+0x148` | `0xFFFFFFFF` | `+0x324` | `0x0001FC00` | `+0xC24` | `0x80000FFF` | `+0xDE8` | `0xFFFFFFFF` |
| `+0x14C` | `0xFFFFFFFF` | `+0x328` | `0x0001FC00` | `+0xC28` | `0x00007FFF` | `+0xDF0` | `0xFFFFFFFF` |
| `+0x150` | `0xFFFFFFFF` | `+0x32C` | `0x0001FC00` | `+0xC2C` | `0x00007FFF` | `+0xDF4` | `0x00FFFFFF` |
| `+0x154` | `0xFFFFFFFF` | `+0x330` | `0x0001FC00` | `+0xC30` | `0x00007FFF` | `+0xDF8` | `0x0000FC00` |
| `+0x158` | `0xFFFFFFFF` | `+0x334` | `0x0001FC00` | `+0xC3C` | `0x1FB8FFFF` | `+0xE14` | `0xFFFFFFFF` |
| `+0x15C` | `0xFFFFFFFF` | `+0x338` | `0x0001FC00` | `+0xC40` | `0x1FB8FFFF` | `+0xE18` | `0x007FF800` |
| `+0x160` | `0xFFFFFFFF` | `+0x33C` | `0x0001FC00` | `+0xC44` | `0x1FB8FFFF` | `+0xE1C` | `0xC0000000` |
| `+0x164` | `0xFFFFFFFF` | `+0x344` | `0x007F0000` | `+0xC50` | `0xFFFFFFFF` | `+0xE30` | `0x000001FF` |
| `+0x168` | `0xFFFFFFFF` | `+0x34C` | `0x0001FC00` | `+0xC54` | `0x7FFFFFFF` | `+0xE58` | `0x0000003F` |
| `+0x16C` | `0xFFFFFFFF` | `+0x3A4` | `0x0000000F` | `+0xC58` | `0x7FFFFFFF` | `+0xE5C` | `0xFFFFFFFF` |
| `+0x170` | `0xFFFFFFFF` | `+0x3F8` | `0x0FFFFFFF` | `+0xC5C` | `0xFFFFFFFC` | `+0xE60` | `0xC000FFFF` |
| `+0x174` | `0x00000FFF` | `+0x400` | `0xFFFFFFFF` | `+0xC60` | `0xFFFFFFFF` | `+0xE78` | `0x00000400` |
| `+0x178` | `0xC000F01F` | `+0x404` | `0xFFFFFFFF` | `+0xC68` | `0x000FFFFF` | `+0xE8C` | `0x003FC03F` |
| `+0x17C` | `0x01FFFFFF` | `+0x408` | `0x00FFFFFF` | `+0xC6C` | `0x000FFFFF` | `+0xFF8` | `0x0FFFFFFF` |
| `+0x180` | `0xFFFFFFFF` | `+0x40C` | `0x00FFFFFF` | `+0xC70` | `0xFFF0F00F` |  |  |
| `+0x188` | `0x00000FFF` | `+0x410` | `0x00FFFFFF` | `+0xC78` | `0x00FFFFFF` |  |  |

**Table A-5: Bluetooth block, part A**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x000` | `0x321E0F01` | `0xFFFFFFFF` | [31:0] |
| `+0x004` | `0xF5787001` | `0xFFFF7FEF` | [31:16], [14:5], [3:0] |
| `+0x008` | `0x00000000` | `0xE003FFFF` | [31:29], [17:0] |
| `+0x00C` | `0x0199A1A8` | `0xFFFFFFFD` | [31:2], [0] |
| `+0x010` | `0x3F0067E1` | `0xFFE1FFFF` | [31:21], [16:0] |
| `+0x014` | `0x00180010` | `0x00FF00FF` | [23:16], [7:0] |
| `+0x018` | `0x16102801` | `0xFFFFFFFF` | [31:0] |
| `+0x01C` | `0x00001100` | `0x00003FE0` | [13:5] |
| `+0x020` | `0x00000051` | `0x0000007F` | [6:0] |
| `+0x024` | `0x287D8A9E` | `0xFFFFFFFF` | [31:0] |
| `+0x028` | `0x00133444` | `0x00FFFFFF` | [23:0] |
| `+0x02C` | `0xC6E6E789` | `0xFFFFFFFF` | [31:0] |
| `+0x030` | `0x15086143` | `0xFFFFFFFF` | [31:0] |
| `+0x034` | `0x50665665` | `0xFFFFFFFF` | [31:0] |
| `+0x038` | `0x56200000` | `0x7FFFFFFF` | [30:0] |
| `+0x03C` | `0x64664555` | `0xFFFFFFFF` | [31:0] |
| `+0x040` | `0x62800002` | `0xFFFFFFFF` | [31:0] |
| `+0x044` | `0x81A4A4A4` | `0xFFFFFFFF` | [31:0] |
| `+0x048` | `0x540C00A4` | `0x7FFC00FF` | [30:18], [7:0] |
| `+0x04C` | `0x73390206` | `0xFFFFFFFF` | [31:0] |
| `+0x050` | `0x54DE0000` | `0xFFFFFFFF` | [31:0] |
| `+0x054` | `0x81F47D14` | `0xFFFF7FFF` | [31:16], [14:0] |
| `+0x058` | `0x1B00C3BC` | `0xFFF0FFFF` | [31:20], [15:0] |
| `+0x05C` | `0x20000000` | `0xFFC00000` | [31:22] |
| `+0x060` | `0x10208280` | `0xFFFFFFC0` | [31:6] |
| `+0x064` | `0x0C518608` | `0xFFFFFFFC` | [31:2] |
| `+0x068` | `0x04D9E060` | `0xFFFFF7F0` | [31:12], [10:4] |
| `+0x06C` | `0x00004000` | `0x00000000` | none |
| `+0x070` | `0x0000000A` | `0x00000000` | none |
| `+0x078` | `0x8E89BED6` | `0x00000000` | none |
| `+0x084` | `0x00000000` | `0x000FFFFF` | [19:0] |
| `+0x088` | `0x00001420` | `0x00000000` | none |
| `+0x094` | `0x80000000` | `0x80000000` | [31] |
| `+0x098` | `0x00000000` | `0xFFFF8000` | [31:15] |
| `+0x0A4` | `0xF4830300` | `0xFFFFFFC0` | [31:6] |
| `+0x0A8` | `0xFAC10000` | `0xFFFF0000` | [31:16] |
| `+0x0AC` | `0x00000000` | `0xFFF00000` | [31:20] |
| `+0x0B0` | `0xA30000A3` | `0x00000000` | none |
| `+0x0B4` | `0x00000000` | `0x00000001` | [0] |
| `+0x0B8` | `0x0B834FB1` | `0xFFFFFFFF` | [31:0] |
| `+0x0BC` | `0xC60F4000` | `0xFFFFC000` | [31:14] |
| `+0x0C0` | `0x00000001` | `0x003FFFFF` | [21:0] |
| `+0x0C4` | `0x1D07E2C4` | `0xFFFFFFFF` | [31:0] |
| `+0x0C8` | `0x00000008` | `0x000000FF` | [7:0] |
| `+0x0D4` | `0x20000000` | `0x01E00000` | [24:21] |
| `+0x0DC` | `0x02000000` | `0xFFFFE000` | [31:13] |
| `+0x0E0` | `0x000428B8` | `0xFFFFFFFC` | [31:2] |
| `+0x0E4` | `0x4DB1EC60` | `0xFFFFFFFC` | [31:2] |
| `+0x0E8` | `0x9CD9C000` | `0xFFFFFC00` | [31:10] |
| `+0x0EC` | `0xEC5F1C00` | `0xFFFFFC00` | [31:10] |
| `+0x0F0` | `0x000E6900` | `0xFFFFFF00` | [31:8] |
| `+0x0F4` | `0x962D3F8F` | `0xFFFFFFFF` | [31:0] |
| `+0x0F8` | `0x8234F0C0` | `0xFFFFFFE0` | [31:5] |
| `+0x0FC` | `0x8C0000A6` | `0xFFFF80FF` | [31:15], [7:0] |
| `+0x100` | `0x517857C0` | `0xFFFFFFC0` | [31:6] |
| `+0x104` | `0x08080000` | `0xFFFFC000` | [31:14] |
| `+0x108` | `0x08080000` | `0xFFFFC000` | [31:14] |
| `+0x10C` | `0x00000000` | `0xFFFFF840` | [31:11], [6] |
| `+0x114` | `0x008AA680` | `0x0FFFFFFF` | [27:0] |
| `+0x118` | `0x80000000` | `0xFFFFE000` | [31:13] |
| `+0x11C` | `0x00C35000` | `0xFFFFFF00` | [31:8] |
| `+0x120` | `0xFF3CAF00` | `0xFFFFFF00` | [31:8] |
| `+0x124` | `0x00240680` | `0xFFFFFFC0` | [31:6] |
| `+0x128` | `0x14140909` | `0xFFFFFFFF` | [31:0] |
| `+0x12C` | `0x05050E0E` | `0xFFFFFFFF` | [31:0] |
| `+0x130` | `0x00000001` | `0xFFFFFFFF` | [31:0] |
| `+0x134` | `0x00020003` | `0xFFFFFFFF` | [31:0] |
| `+0x138` | `0x00040005` | `0xFFFFFFFF` | [31:0] |
| `+0x13C` | `0x00060007` | `0xFFFFFFFF` | [31:0] |
| `+0x140` | `0x00080009` | `0xFFFFFFFF` | [31:0] |
| `+0x144` | `0x000A000B` | `0xFFFFFFFF` | [31:0] |
| `+0x148` | `0x000C000D` | `0xFFFFFFFF` | [31:0] |
| `+0x14C` | `0x000E000F` | `0xFFFFFFFF` | [31:0] |
| `+0x150` | `0x80080000` | `0xFFFF8000` | [31:15] |
| `+0x154` | `0x0E040C04` | `0xFFFFFFFF` | [31:0] |
| `+0x158` | `0x05050C09` | `0xFFFFFFFF` | [31:0] |
| `+0x15C` | `0x04CCE808` | `0xFFFFFFF8` | [31:3] |
| `+0x160` | `0x0C040904` | `0xFFFFFFFF` | [31:0] |
| `+0x164` | `0x48040000` | `0xFC0FC00F` | [31:26], [19:14], [3:0] |
| `+0x168` | `0xFF000000` | `0x00000000` | none |
| `+0x16C` | `0x7F7F8080` | `0x00000000` | none |
| `+0x170` | `0x00040000` | `0xFFFFFFFF` | [31:0] |
| `+0x174` | `0x0EA60000` | `0xFFFFFB00` | [31:11], [9:8] |
| `+0x178` | `0x01770000` | `0xFFFFF000` | [31:12] |
| `+0x17C` | `0x000007F0` | `0x00000000` | none |
| `+0x180` | `0x12A20141` | `0xFFFFFFFD` | [31:2], [0] |
| `+0x184` | `0x00000000` | `0xFFFFC000` | [31:14] |
| `+0x188` | `0x000000AA` | `0x000000FF` | [7:0] |
| `+0x1C0` | `0x04000100` | `0xFFFFFF00` | [31:8] |
| `+0x1C4` | `0x0C100000` | `0xFFF80000` | [31:19] |
| `+0x1C8` | `0x01884040` | `0x01FFFFFF` | [24:0] |
| `+0x1FC` | `0x02412050` | `0x3FFFFFFF` | [29:0] |

**Table A-6: Bluetooth block, part B**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x800` | `0x000EDFFF` | `0x000FFFFF` | [19:0] |
| `+0x804` | `0x10060201` | `0xFFFFFFFF` | [31:0] |
| `+0x808` | `0x00804020` | `0x00FFFFFF` | [23:0] |
| `+0x820` | `0x000000ED` | `0x200001FF` | [29], [8:0] |
| `+0x824` | `0x00608101` | `0x0FFFFFFF` | [27:0] |
| `+0x828` | `0x00600012` | `0x0FFFFFFF` | [27:0] |
| `+0x82C` | `0x59038045` | `0xFFFF8FFF` | [31:15], [11:0] |
| `+0x840` | `0x303A804C` | `0xFFBFE07F` | [31:23], [21:13], [6:0] |
| `+0x844` | `0x00000C99` | `0x1FFFFFFF` | [28:0] |
| `+0x848` | `0x60600000` | `0xFFFF0000` | [31:16] |
| `+0x84C` | `0x08700800` | `0xFFFFFFFF` | [31:0] |
| `+0x850` | `0x00194000` | `0x0FFFC000` | [27:14] |
| `+0x854` | `0x32000109` | `0x3FFC01FD` | [29:18], [8:2], [0] |
| `+0x858` | `0x10203040` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] |
| `+0x85C` | `0x08112727` | `0x7F7F7F7F` | [30:24], [22:16], [14:8], [6:0] |
| `+0x860` | `0x2BD8C4C9` | `0xFFFFFFFF` | [31:0] |
| `+0x864` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x868` | `0x60603AB4` | `0xFFFF7FFF` | [31:16], [14:0] |
| `+0x86C` | `0x0F000000` | `0xFF000000` | [31:24] |
| `+0x880` | `0x224211F0` | `0xFFFFFFFF` | [31:0] |
| `+0x884` | `0xF4000000` | `0xFF000000` | [31:24] |
| `+0x888` | `0xC0040000` | `0xE0040000` | [31:29], [18] |
| `+0x88C` | `0x3F800000` | `0x3FF00000` | [29:20] |
| `+0x894` | `0x00750000` | `0x007FC000` | [22:14] |
| `+0x898` | `0x3A8019D4` | `0x3FFFFFFF` | [29:0] |
| `+0x8A0` | `0x249C2001` | `0x3FFFFFFF` | [29:0] |
| `+0x8A8` | `0x00003887` | `0x0001FFFF` | [16:0] |
| `+0x8AC` | `0x00E2AB48` | `0x00FFFFFF` | [23:0] |
| `+0x8B0` | `0xEA630007` | `0xFFFFE7FF` | [31:13], [10:0] |
| `+0x8B4` | `0xE3001500` | `0xFF803F00` | [31:23], [13:8] |
| `+0x8B8` | `0x00088740` | `0x000FFFC0` | [19:6] |
| `+0x8BC` | `0x800000A0` | `0x800001E0` | [31], [8:5] |
| `+0x8C0` | `0x9C752940` | `0xFFFFFFE0` | [31:5] |
| `+0x8C4` | `0x9CA7BC00` | `0xFFFFFC00` | [31:10] |
| `+0x8C8` | `0xFDB4DEB0` | `0xFFFFFFF0` | [31:4] |
| `+0x8CC` | `0xA0F141E0` | `0xFFFFFFF0` | [31:4] |
| `+0x8D0` | `0x3C74E140` | `0xFFFFFFF0` | [31:4] |
| `+0x8D4` | `0x2609C420` | `0xFFFFFFE0` | [31:5] |
| `+0x8D8` | `0xF0000000` | `0xF0000000` | [31:28] |
| `+0x8DC` | `0xFD540000` | `0xFFFE0000` | [31:17] |
| `+0x8E0` | `0x140E0E0F` | `0xFFFFFFFF` | [31:0] |
| `+0x8E4` | `0x1EECF2F2` | `0xFFFFFFFF` | [31:0] |
| `+0x8E8` | `0xF1E20C00` | `0xFFFFFC00` | [31:10] |
| `+0x8EC` | `0x2D28D3D8` | `0xFFFFFFFF` | [31:0] |
| `+0x8F0` | `0xA6A641C0` | `0xFFFFFFC0` | [31:6] |
| `+0x8F4` | `0x42885180` | `0xFFFFFF80` | [31:7] |
| `+0x8F8` | `0x30580C30` | `0xFFFFFFFC` | [31:2] |
| `+0x8FC` | `0x00800000` | `0x00800000` | [23] |
| `+0x900` | `0x6668A000` | `0xFFFFF000` | [31:12] |
| `+0x904` | `0x00000000` | `0xFFFFFFFC` | [31:2] |
| `+0x908` | `0x02401220` | `0x1FFFFFFF` | [28:0] |

**Table A-7: Writable bits of the Wi-Fi MAC block**

| Offset | Writable bits | Offset | Writable bits | Offset | Writable bits | Offset | Writable bits |
|---|---|---|---|---|---|---|---|
| `+0x000` | `0xFFFFFFFF` | `+0x1AC` | `0x00000FFF` | `+0x440` | `0x3FFFFFFF` | `+0xCA8` | `0x07FF17FF` |
| `+0x004` | `0xFFFFFFFF` | `+0x1B4` | `0xFFFFFFFF` | `+0x444` | `0x3FFFFFFF` | `+0xCB0` | `0x00FF07FF` |
| `+0x008` | `0xFFFFFFFF` | `+0x1BC` | `0xFFFFFFFF` | `+0x448` | `0x3FFFFFFF` | `+0xCB8` | `0x000007FF` |
| `+0x00C` | `0xFFFFFFFF` | `+0x1C0` | `0xC000F01B` | `+0x44C` | `0x00FFFFFF` | `+0xCBC` | `0xE000001F` |
| `+0x010` | `0xFFFFFFFF` | `+0x1C4` | `0x01FFFFFF` | `+0x450` | `0x00FFFFFF` | `+0xCC8` | `0xF0C00000` |
| `+0x014` | `0xFFFFFFFF` | `+0x1C8` | `0xFFFFFFFF` | `+0x454` | `0xFFFFFFFF` | `+0xCCC` | `0xEFDFFFFF` |
| `+0x018` | `0xFFFFFFFF` | `+0x1D0` | `0x00000FFF` | `+0x458` | `0x00FFFFFF` | `+0xCD8` | `0xF0C00000` |
| `+0x01C` | `0xFFFFFFFF` | `+0x1D8` | `0xFFFFFFFF` | `+0x45C` | `0x00FFFFFF` | `+0xCDC` | `0xEFDFFFFF` |
| `+0x020` | `0xFFE7FFFF` | `+0x1E0` | `0xFFFFFFFF` | `+0x460` | `0xFFFFFFFF` | `+0xCE4` | `0x00000004` |
| `+0x024` | `0xFFFFFFFF` | `+0x1E4` | `0xC000F01B` | `+0x464` | `0x07FFFFFF` | `+0xCE8` | `0xF0C00000` |
| `+0x028` | `0x00FFFFFF` | `+0x1E8` | `0x01FFFFFF` | `+0x474` | `0x00FFFFFF` | `+0xCEC` | `0xEFDFFFFF` |
| `+0x02C` | `0xFFE3FFFF` | `+0x1EC` | `0xFFFFFFFF` | `+0x478` | `0x00FFFFFF` | `+0xCF0` | `0xFFFFFFFF` |
| `+0x030` | `0xFFFFFFFF` | `+0x1F4` | `0x00000FFF` | `+0x47C` | `0x00FFFFFF` | `+0xCF4` | `0x003FFFFE` |
| `+0x034` | `0x00FFFFFF` | `+0x1FC` | `0xFFFFFFFF` | `+0x480` | `0xFC000000` | `+0xCF8` | `0xFFFFFFFF` |
| `+0x038` | `0x007FFFFF` | `+0x204` | `0xFFFFFFFF` | `+0x488` | `0x003FFFFF` | `+0xCFC` | `0xFFFFFFFF` |
| `+0x03C` | `0x00FFFFFF` | `+0x208` | `0xC000F01B` | `+0x48C` | `0xFFFFFFFF` | `+0xD00` | `0xFFFFFFFF` |
| `+0x048` | `0x00001FFE` | `+0x20C` | `0x01FFFFFF` | `+0x490` | `0xFFFC0000` | `+0xD04` | `0x003FFFFE` |
| `+0x04C` | `0xFFFFFFFF` | `+0x210` | `0xFFFFFFFF` | `+0x494` | `0xFFFF8000` | `+0xD08` | `0xFFFFFFFF` |
| `+0x050` | `0xFFFFFFFF` | `+0x218` | `0x00000FFF` | `+0x498` | `0xFFFFFFFF` | `+0xD0C` | `0xFFFFFFFF` |
| `+0x054` | `0xFFFFFFFF` | `+0x220` | `0xFFFFFFFF` | `+0x49C` | `0xFFFFFFFF` | `+0xD10` | `0xFFFFFFFF` |
| `+0x058` | `0xFFFFFFFF` | `+0x228` | `0xFFFFFFFF` | `+0x4A0` | `0xFFFFFFFF` | `+0xD14` | `0x003FFFFE` |
| `+0x05C` | `0xFFFFFFFF` | `+0x22C` | `0xC000F01B` | `+0x4A4` | `0xFFFFFFFF` | `+0xD18` | `0xFFFFFFFF` |
| `+0x060` | `0x0001FFFF` | `+0x230` | `0x01FFFFFF` | `+0x4A8` | `0xFFFFFFFF` | `+0xD1C` | `0xFFFFFFFF` |
| `+0x064` | `0xFFFFFFFF` | `+0x234` | `0xFFFFFFFF` | `+0x4AC` | `0xFFFFFFFF` | `+0xD20` | `0xFFFFFFFF` |
| `+0x068` | `0x0001FFFF` | `+0x23C` | `0x00000FFF` | `+0x4B0` | `0xFFFFFFFF` | `+0xD24` | `0x003FFFFE` |
| `+0x06C` | `0xFFFFFFFF` | `+0x244` | `0xFFFFFFFF` | `+0x4B4` | `0xFFFFFFFF` | `+0xD28` | `0xFFFFFFFF` |
| `+0x070` | `0x0001FFFF` | `+0x24C` | `0xFFFFFFFF` | `+0x4B8` | `0xFFFFFFFF` | `+0xD2C` | `0xFFFFFFFF` |
| `+0x074` | `0xFFFFFFFF` | `+0x250` | `0xC000F01B` | `+0x4BC` | `0x03FFFFFF` | `+0xD30` | `0xFFFFFFFF` |
| `+0x078` | `0x0001FFFF` | `+0x254` | `0x01FFFFFF` | `+0x4C0` | `0x0000FFFF` | `+0xD34` | `0x003FFFFE` |
| `+0x07C` | `0x100000FF` | `+0x258` | `0xFFFFFFFF` | `+0x4C4` | `0x3FFFFFFF` | `+0xD38` | `0xFFFFFFFF` |
| `+0x080` | `0xF803F7FE` | `+0x260` | `0x00000FFF` | `+0x4C8` | `0x0FFFFFFF` | `+0xD3C` | `0xFFFFFFFF` |
| `+0x084` | `0x00FFFFFF` | `+0x268` | `0xFFFFFFFF` | `+0x4CC` | `0xFFFFFFFF` | `+0xD40` | `0xFFFFFFFF` |
| `+0x098` | `0xFFFFFFFF` | `+0x270` | `0xFFFFFFFF` | `+0x4D0` | `0x7FFFFFFF` | `+0xD44` | `0x003FFFFE` |
| `+0x09C` | `0x0000000C` | `+0x274` | `0xC000F01B` | `+0x4D4` | `0x00000FFF` | `+0xD48` | `0xFFFFFFFF` |
| `+0x0A0` | `0xFF9FE7FF` | `+0x278` | `0x01FFFFFF` | `+0x560` | `0x0000000F` | `+0xD4C` | `0xFFFFFFFF` |
| `+0x0A4` | `0xFFFFFFF8` | `+0x27C` | `0xFFFFFFFF` | `+0x564` | `0x8000FFFF` | `+0xD50` | `0xFFFFFFFF` |
| `+0x0D8` | `0x000FFFFF` | `+0x284` | `0x00000FFF` | `+0x568` | `0x0000003F` | `+0xD54` | `0x003FFFFE` |
| `+0x0DC` | `0x000FFFFF` | `+0x28C` | `0xFFFFFFFF` | `+0x7F8` | `0x0FFFFFFF` | `+0xD58` | `0xFFFFFFFF` |
| `+0x0E0` | `0x000FFFFF` | `+0x294` | `0xFFFFFFFF` | `+0x800` | `0xFFFFFFFF` | `+0xD5C` | `0xFFFFFFFF` |
| `+0x0E4` | `0x000FFFFF` | `+0x2B0` | `0x0000007F` | `+0x804` | `0xFFFFFFFF` | `+0xD60` | `0xFFFFFFFF` |
| `+0x0E8` | `0x07FFFFFF` | `+0x2B4` | `0xFFFFFFFF` | `+0x808` | `0xFFFFFFFF` | `+0xD64` | `0x003FFFFE` |
| `+0x0EC` | `0x07FFFFFF` | `+0x2B8` | `0xFFFFFFFF` | `+0x80C` | `0xFFFFFFFF` | `+0xD68` | `0xFFFFFFFF` |
| `+0x0F0` | `0x07FFFFFF` | `+0x2BC` | `0x3FFFFFFF` | `+0x810` | `0xFFFFFFFF` | `+0xD6C` | `0xFFFFFFFF` |
| `+0x0F4` | `0x07FFFFFF` | `+0x2C0` | `0x000000FC` | `+0x814` | `0xFFFFFFFF` | `+0xDB0` | `0x001FFFFF` |
| `+0x0F8` | `0x0000FFFF` | `+0x2C8` | `0x0000FFFF` | `+0x818` | `0xFFFFFFFF` | `+0xDB4` | `0x007FFFFF` |
| `+0x0FC` | `0xFFFF0FFF` | `+0x2D0` | `0x0000FFFF` | `+0x81C` | `0xFFFFFFFF` | `+0xDB8` | `0x007803FF` |
| `+0x100` | `0xFFFF0FFF` | `+0x2D8` | `0x0000FFFF` | `+0x820` | `0xFFFFFFFF` | `+0xDBC` | `0x007803FF` |
| `+0x104` | `0xFFFF0FFF` | `+0x2E0` | `0x0000FFFF` | `+0x824` | `0xFFFFFFFF` | `+0xDC0` | `0x007803FF` |
| `+0x108` | `0xFFFF0FFF` | `+0x2E8` | `0x0000FFFF` | `+0x828` | `0xFFFFFFFF` | `+0xDC4` | `0x007803FF` |
| `+0x10C` | `0x00000001` | `+0x2F0` | `0x0000FFFF` | `+0x82C` | `0xFFFFFFFF` | `+0xDCC` | `0xFFFFFFFF` |
| `+0x110` | `0xFFFFFFFF` | `+0x2F8` | `0x00000FFF` | `+0x840` | `0x000000FF` | `+0xDD0` | `0xFFFFFFFF` |
| `+0x114` | `0x000000FF` | `+0x2FC` | `0x000000FF` | `+0xBF8` | `0x0FFFFFFF` | `+0xDD4` | `0x003FFFFF` |
| `+0x118` | `0x8FF00000` | `+0x304` | `0xFFFFFFFF` | `+0xC00` | `0xFFFFFFFF` | `+0xDD8` | `0x0003FFFF` |
| `+0x11C` | `0x00003E7F` | `+0x308` | `0x00000002` | `+0xC10` | `0xFFDC0FFF` | `+0xDE0` | `0xFFFFFFFF` |
| `+0x120` | `0x00003FFF` | `+0x318` | `0x0003FC00` | `+0xC14` | `0xF9FEFFFF` | `+0xDE4` | `0xFFFFF801` |
| `+0x124` | `0x0002FFFF` | `+0x31C` | `0x0003FC00` | `+0xC18` | `0x0000FFFF` | `+0xDE8` | `0x0FC03FFF` |
| `+0x128` | `0x0002FFFF` | `+0x320` | `0x0003FC00` | `+0xC1C` | `0xC0000FFF` | `+0xDF0` | `0xFFFFFFFF` |
| `+0x12C` | `0x0002FFFF` | `+0x324` | `0x0003FC00` | `+0xC20` | `0x80000FFF` | `+0xDF8` | `0xFFFFFFFF` |
| `+0x130` | `0x0002FFFF` | `+0x328` | `0x0003FC00` | `+0xC24` | `0x80000FFF` | `+0xDFC` | `0x00FFFFFF` |
| `+0x134` | `0x0002FFFF` | `+0x32C` | `0x0003FC00` | `+0xC28` | `0x0000FFFF` | `+0xE00` | `0x0000FC00` |
| `+0x138` | `0x0002FFFF` | `+0x330` | `0x0003FC00` | `+0xC2C` | `0x0000FFFF` | `+0xE1C` | `0xFFFFFFFF` |
| `+0x13C` | `0x0002FFFF` | `+0x334` | `0x0003FC00` | `+0xC30` | `0x0000FFFF` | `+0xE20` | `0x007FF800` |
| `+0x140` | `0xFFFFFFFF` | `+0x338` | `0x0003FC00` | `+0xC3C` | `0x1FB8FFFF` | `+0xE24` | `0xC0000000` |
| `+0x144` | `0xFFFFFFFF` | `+0x33C` | `0x0003FC00` | `+0xC40` | `0x1FB8FFFF` | `+0xE28` | `0x00000218` |
| `+0x148` | `0xFFFFFFFF` | `+0x348` | `0x00FF0000` | `+0xC44` | `0x1FB8FFFF` | `+0xE38` | `0x000001FF` |
| `+0x14C` | `0xFFFFFFFF` | `+0x350` | `0x0003FC00` | `+0xC50` | `0xFFFFFFFF` | `+0xE60` | `0x0000FFFF` |
| `+0x150` | `0xFFFFFFFF` | `+0x354` | `0x0003FC00` | `+0xC54` | `0x7FFFFFFF` | `+0xE64` | `0xFFFFFFFF` |
| `+0x154` | `0xFFFFFFFF` | `+0x3B0` | `0x0000003F` | `+0xC58` | `0x7FFFFFFF` | `+0xE68` | `0xC000FFFF` |
| `+0x158` | `0xFFFFFFFF` | `+0x3F8` | `0x0FFFFFFF` | `+0xC5C` | `0xFFFFFFFC` | `+0xE80` | `0x00000400` |
| `+0x15C` | `0xFFFFFFFF` | `+0x400` | `0xFFFFFFFF` | `+0xC60` | `0xFFFFFFFF` | `+0xE94` | `0x003FC03F` |
| `+0x160` | `0xFFFFFFFF` | `+0x404` | `0xFFFFFFFF` | `+0xC68` | `0x000FFFFF` | `+0xE98` | `0xFFFFFFFF` |
| `+0x164` | `0xFFFFFFFF` | `+0x408` | `0x00FFFFFF` | `+0xC6C` | `0x000FFFFF` | `+0xE9C` | `0x000001F1` |
| `+0x168` | `0xFFFFFFFF` | `+0x40C` | `0x00FFFFFF` | `+0xC70` | `0xFFF00000` | `+0xEA0` | `0xC000F3FB` |
| `+0x16C` | `0xFFFFFFFF` | `+0x410` | `0x00FFFFFF` | `+0xC78` | `0x1FFFFFFF` | `+0xEA4` | `0x01FFFFFF` |
| `+0x170` | `0xFFFFFFFF` | `+0x414` | `0x00FFFFFF` | `+0xC7C` | `0xFF86FFFF` | `+0xEA8` | `0xFFFFFFFF` |
| `+0x174` | `0xFFFFFFFF` | `+0x418` | `0x00FFFFFF` | `+0xC80` | `0xFC1FFFFF` | `+0xEAC` | `0x00000FFF` |
| `+0x178` | `0xC000F01B` | `+0x41C` | `0x00FFFFFF` | `+0xC84` | `0xFFFFFFFF` | `+0xEB0` | `0xFFFFFFFF` |
| `+0x17C` | `0x01FFFFFF` | `+0x420` | `0x00FFFFFF` | `+0xC88` | `0x00020003` | `+0xEB4` | `0xFFFFFFFF` |
| `+0x180` | `0xFFFFFFFF` | `+0x424` | `0x00FFFFFF` | `+0xC8C` | `0xFFFFFFFF` | `+0xEB8` | `0x01FFFFFF` |
| `+0x188` | `0x00000FFF` | `+0x428` | `0x00FFFFFF` | `+0xC90` | `0x3FFFFFFF` | `+0xEBC` | `0x3FFFFFFF` |
| `+0x190` | `0xFFFFFFFF` | `+0x42C` | `0x00FFFFFF` | `+0xC94` | `0x8000FFFF` | `+0xEC0` | `0xFFFFFFFF` |
| `+0x198` | `0xFFFFFFFF` | `+0x430` | `0xFFFFFFFF` | `+0xC98` | `0x03FFFFFF` | `+0xFF8` | `0x0FFFFFFF` |
| `+0x19C` | `0xC000F01B` | `+0x434` | `0xFFFFFFFF` | `+0xC9C` | `0x00000003` |  |  |
| `+0x1A0` | `0x01FFFFFF` | `+0x438` | `0xFFFFFFFF` | `+0xCA0` | `0x3FFFFFFF` |  |  |
| `+0x1A4` | `0xFFFFFFFF` | `+0x43C` | `0x3FFFFFFF` | `+0xCA4` | `0x000000FF` |  |  |

**Table A-8: Wi-Fi MAC registers, base `0x20104000` (MEASURED, E189)**

| Offset | Default | Writable bits | Bit ranges |
|---|---|---|---|
| `+0x000` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x004` | `0x80000000` | `0xFFFFFFFF` | [31:0] |
| `+0x008` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x00C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x010` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x014` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x018` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x01C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x020` | `0x18000000` | `0xFFEFFFFF` | [31:21], [19:0] |
| `+0x024` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x028` | `0x00000000` | `0x00FFFFFF` | [23:0] |
| `+0x02C` | `0x18000000` | `0xFFE7FFFF` | [31:21], [18:0] |
| `+0x030` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x034` | `0x00000000` | `0x00FFFFFF` | [23:0] |
| `+0x038` | `0x003FE800` | `0x007FFFFF` | [22:0] |
| `+0x03C` | `0x00000000` | `0x00FFFFFF` | [23:0] |
| `+0x048` | `0x00002250` | `0x00003FF8` | [13:3] |
| `+0x04C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x050` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x054` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x058` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x05C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x060` | `0x00010000` | `0x0001FFFF` | [16:0] |
| `+0x064` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x068` | `0x00000000` | `0x0001FFFF` | [16:0] |
| `+0x06C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x070` | `0x00000000` | `0x0001FFFF` | [16:0] |
| `+0x074` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x078` | `0x00000000` | `0x0001FFFF` | [16:0] |
| `+0x07C` | `0x1000000C` | `0x100000FF` | [28], [7:0] |
| `+0x080` | `0x8005B000` | `0xF807FFFF` | [31:27], [18:0] |
| `+0x084` | `0x00800000` | `0x00FFFFFF` | [23:0] |
| `+0x098` | `0x00280100` | `0xFFFFFFFF` | [31:0] |
| `+0x09C` | `0x00000000` | `0x0000000C` | [3:2] |
| `+0x0A0` | `0x3A064000` | `0xFF9FE7FF` | [31:23], [20:13], [10:0] |
| `+0x0A4` | `0x00000188` | `0xFFFFFFF8` | [31:3] |
| `+0x0D8` | `0x0001E7C0` | `0x000FFFFF` | [19:0] |
| `+0x0DC` | `0x0001E7C0` | `0x000FFFFF` | [19:0] |
| `+0x0E0` | `0x0001E7C0` | `0x000FFFFF` | [19:0] |
| `+0x0E4` | `0x0001E7C0` | `0x000FFFFF` | [19:0] |
| `+0x0E8` | `0x07860000` | `0x07FFFFFF` | [26:0] |
| `+0x0EC` | `0x07860000` | `0x07FFFFFF` | [26:0] |
| `+0x0F0` | `0x07860000` | `0x07FFFFFF` | [26:0] |
| `+0x0F4` | `0x07860000` | `0x07FFFFFF` | [26:0] |
| `+0x0F8` | `0x0000FFFF` | `0x0000FFFF` | [15:0] |
| `+0x0FC` | `0x87800000` | `0xFFFF0FFF` | [31:16], [11:0] |
| `+0x100` | `0x87800000` | `0xFFFF0FFF` | [31:16], [11:0] |
| `+0x104` | `0x87800000` | `0xFFFF0FFF` | [31:16], [11:0] |
| `+0x108` | `0x87800000` | `0xFFFF0FFF` | [31:16], [11:0] |
| `+0x10C` | `0x00000000` | `0x00000001` | [0] |
| `+0x110` | `0xA0180820` | `0xFFFFFFFF` | [31:0] |
| `+0x114` | `0x000000FF` | `0x000000FF` | [7:0] |
| `+0x118` | `0x00E00000` | `0x8FF00000` | [31], [27:20] |
| `+0x11C` | `0x0000387F` | `0x00003E7F` | [13:9], [6:0] |
| `+0x120` | `0x00000000` | `0x00003FFF` | [13:0] |
| `+0x124` | `0x00000000` | `0x0002FFFF` | [17], [15:0] |
| `+0x128` | `0x00000000` | `0x0002FFFF` | [17], [15:0] |
| `+0x12C` | `0x00000000` | `0x0002FFFF` | [17], [15:0] |
| `+0x130` | `0x00000000` | `0x0002FFFF` | [17], [15:0] |
| `+0x134` | `0x00000000` | `0x0002FFFF` | [17], [15:0] |
| `+0x138` | `0x00000000` | `0x0002FFFF` | [17], [15:0] |
| `+0x13C` | `0x00000000` | `0x0002FFFF` | [17], [15:0] |
| `+0x140` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x144` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x148` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x14C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x150` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x154` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x158` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x15C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x160` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x164` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x168` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x16C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x170` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x174` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x178` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x17C` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x180` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x188` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x190` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x198` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x19C` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x1A0` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x1A4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x1AC` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x1B4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x1BC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x1C0` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x1C4` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x1C8` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x1D0` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x1D8` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x1E0` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x1E4` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x1E8` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x1EC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x1F4` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x1FC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x204` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x208` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x20C` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x210` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x218` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x220` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x228` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x22C` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x230` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x234` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x23C` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x244` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x24C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x250` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x254` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x258` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x260` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x268` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x270` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x274` | `0x00000000` | `0xC000F01B` | [31:30], [15:12], [4:3], [1:0] |
| `+0x278` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0x27C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x284` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x28C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x294` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x2B0` | `0x00000060` | `0x0000007F` | [6:0] |
| `+0x2B4` | `0xFEFE0646` | `0xFFFFFFFF` | [31:0] |
| `+0x2B8` | `0x0FE3F8FE` | `0xFFFFFFFF` | [31:0] |
| `+0x2BC` | `0x0FE3F8FE` | `0x3FFFFFFF` | [29:0] |
| `+0x2C0` | `0x00000000` | `0x000000FC` | [7:2] |
| `+0x2C8` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0x2D0` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0x2D8` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0x2E0` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0x2E8` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0x2F0` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0x2F8` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0x2FC` | `0x00000000` | `0x000000FF` | [7:0] |
| `+0x304` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x308` | `0x00000002` | `0x00000002` | [1] |
| `+0x318` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x31C` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x320` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x324` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x328` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x32C` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x330` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x334` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x338` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x33C` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x348` | `0x00000000` | `0x00FF0000` | [23:16] |
| `+0x350` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x354` | `0x00000000` | `0x0003FC00` | [17:10] |
| `+0x3B0` | `0x00000008` | `0x0000003F` | [5:0] |
| `+0x3B8` | `0x01C00128` | `0x00000000` | none |
| `+0x3C8` | `0x80000000` | `0x00000000` | none |
| `+0x3F8` | `0x02509240` | `0x0FFFFFFF` | [27:0] |
| `+0x400` | `0xC1C93730` | `0xFFFFFFFF` | [31:0] |
| `+0x404` | `0x80808080` | `0xFFFFFFFF` | [31:0] |
| `+0x408` | `0x00001414` | `0x00FFFFFF` | [23:0] |
| `+0x40C` | `0x00011414` | `0x00FFFFFF` | [23:0] |
| `+0x410` | `0x00051414` | `0x00FFFFFF` | [23:0] |
| `+0x414` | `0x00091111` | `0x00FFFFFF` | [23:0] |
| `+0x418` | `0x000A1212` | `0x00FFFFFF` | [23:0] |
| `+0x41C` | `0x000B1212` | `0x00FFFFFF` | [23:0] |
| `+0x420` | `0x00401212` | `0x00FFFFFF` | [23:0] |
| `+0x424` | `0x00801212` | `0x00FFFFFF` | [23:0] |
| `+0x428` | `0x00811212` | `0x00FFFFFF` | [23:0] |
| `+0x42C` | `0x00411212` | `0x00FFFFFF` | [23:0] |
| `+0x430` | `0x11121212` | `0xFFFFFFFF` | [31:0] |
| `+0x434` | `0x0D0F1011` | `0xFFFFFFFF` | [31:0] |
| `+0x438` | `0x0D0D0D0D` | `0xFFFFFFFF` | [31:0] |
| `+0x43C` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0x440` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0x444` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0x448` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0x44C` | `0x00090A0B` | `0x00FFFFFF` | [23:0] |
| `+0x450` | `0x00050100` | `0x00FFFFFF` | [23:0] |
| `+0x454` | `0x11111110` | `0xFFFFFFFF` | [31:0] |
| `+0x458` | `0x00090A0B` | `0x00FFFFFF` | [23:0] |
| `+0x45C` | `0x00050100` | `0x00FFFFFF` | [23:0] |
| `+0x460` | `0x11111110` | `0xFFFFFFFF` | [31:0] |
| `+0x464` | `0x00804020` | `0x07FFFFFF` | [26:0] |
| `+0x474` | `0x00000000` | `0x00FFFFFF` | [23:0] |
| `+0x478` | `0x00000000` | `0x00FFFFFF` | [23:0] |
| `+0x47C` | `0x00000000` | `0x00FFFFFF` | [23:0] |
| `+0x480` | `0x00000000` | `0xFC000000` | [31:26] |
| `+0x488` | `0x002A0000` | `0x003FFFFF` | [21:0] |
| `+0x48C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x490` | `0x00000000` | `0x0FFFFC0F` | [27:10], [3:0] |
| `+0x494` | `0x00000000` | `0xFFFF8000` | [31:15] |
| `+0x498` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x49C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4A0` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4A4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4A8` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4AC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4B0` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4B4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4B8` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4BC` | `0x00000000` | `0x03FFFFFF` | [25:0] |
| `+0x4C0` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0x4C4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4C8` | `0x00000000` | `0x1FFFFFFF` | [28:0] |
| `+0x4CC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x4D0` | `0x00000000` | `0x7FFFFFFF` | [30:0] |
| `+0x4D4` | `0x00000000` | `0x1FFFFFFF` | [28:0] |
| `+0x4D8` | `0x00000000` | `0x003FFFFF` | [21:0] |
| `+0x4DC` | `0x00000000` | `0x000FFFFF` | [19:0] |
| `+0x4E0` | `0x00200000` | `0x00000000` | none |
| `+0x4E4` | `0x00000800` | `0x00000000` | none |
| `+0x4E8` | `0x00008000` | `0x00000000` | none |
| `+0x530` | `0x0010C001` | `0x00000000` | none |
| `+0x538` | `0x00000001` | `0x00000000` | none |
| `+0x540` | `0x000F0075` | `0x00000000` | none |
| `+0x55C` | `0x00000400` | `0x00000000` | none |
| `+0x568` | `0x00000000` | `0x0000000F` | [3:0] |
| `+0x56C` | `0x00000000` | `0x8000FFFF` | [31], [15:0] |
| `+0x570` | `0x00000008` | `0x0000003F` | [5:0] |
| `+0x578` | `0x80000000` | `0x00000000` | none |
| `+0x7F8` | `0x02508270` | `0x0FFFFFFF` | [27:0] |
| `+0x800` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x804` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x808` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x80C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x810` | `0x003FFFC0` | `0xFFFFFFFF` | [31:0] |
| `+0x814` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x818` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x81C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x820` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x824` | `0xD8000000` | `0xFFFFFFFF` | [31:0] |
| `+0x828` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x82C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0x834` | `0x00080000` | `0x00000000` | none |
| `+0x840` | `0x00000000` | `0x000000FF` | [7:0] |
| `+0xBF8` | `0x02508270` | `0x0FFFFFFF` | [27:0] |
| `+0xC00` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xC10` | `0xF7C40000` | `0xFFDC0FFF` | [31:22], [20:18], [11:0] |
| `+0xC14` | `0x10000000` | `0xF9FEFFFF` | [31:27], [24:17], [15:0] |
| `+0xC18` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0xC1C` | `0xC0000157` | `0xC0000FFF` | [31:30], [11:0] |
| `+0xC20` | `0x80000157` | `0x80000FFF` | [31], [11:0] |
| `+0xC24` | `0x000000F0` | `0x80000FFF` | [31], [11:0] |
| `+0xC28` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0xC2C` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0xC30` | `0x00001000` | `0x0000FFFF` | [15:0] |
| `+0xC3C` | `0x00000000` | `0x1FB8FFFF` | [28:23], [21:19], [15:0] |
| `+0xC40` | `0x00000000` | `0x1FB8FFFF` | [28:23], [21:19], [15:0] |
| `+0xC44` | `0x00000000` | `0x1FB8FFFF` | [28:23], [21:19], [15:0] |
| `+0xC50` | `0x09102020` | `0xFFFFFFFF` | [31:0] |
| `+0xC54` | `0x2EA9D800` | `0x7FFFFFFF` | [30:0] |
| `+0xC58` | `0x0BD2356D` | `0x7FFFFFFF` | [30:0] |
| `+0xC5C` | `0x00000000` | `0xFFFFFFFC` | [31:2] |
| `+0xC60` | `0x0FFF2710` | `0xFFFFFFFF` | [31:0] |
| `+0xC68` | `0x0007FFFF` | `0x000FFFFF` | [19:0] |
| `+0xC6C` | `0x00000000` | `0x000FFFFF` | [19:0] |
| `+0xC70` | `0x2F000000` | `0xFFF00000` | [31:20] |
| `+0xC78` | `0x069096C8` | `0x1FFFFFFF` | [28:0] |
| `+0xC7C` | `0x10823800` | `0xFF86FFFF` | [31:23], [18:17], [15:0] |
| `+0xC80` | `0xF8010C80` | `0xFC1FFFFF` | [31:26], [20:0] |
| `+0xC84` | `0x0E7C0000` | `0xFFFFFFFF` | [31:0] |
| `+0xC88` | `0x0002001C` | `0x00020003` | [17], [1:0] |
| `+0xC8C` | `0xA3C81D2C` | `0xFFFFFFFF` | [31:0] |
| `+0xC90` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0xC94` | `0x00002020` | `0x8000FFFF` | [31], [15:0] |
| `+0xC98` | `0x00000010` | `0x03FFFFFF` | [25:0] |
| `+0xC9C` | `0x00012104` | `0x003FFFFF` | [21:0] |
| `+0xCA0` | `0x00000000` | `0x00000003` | [1:0] |
| `+0xCA4` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0xCA8` | `0x00000060` | `0x000000FF` | [7:0] |
| `+0xCAC` | `0x00000000` | `0x07FF17FF` | [26:16], [12], [10:0] |
| `+0xCB4` | `0x00000000` | `0x00FF07FF` | [23:16], [10:0] |
| `+0xCBC` | `0x00000000` | `0x000007FF` | [10:0] |
| `+0xCC0` | `0xA0000000` | `0xE000001F` | [31:29], [4:0] |
| `+0xCCC` | `0x00000000` | `0xF0C00000` | [31:28], [23:22] |
| `+0xCD0` | `0x00000000` | `0xEFDFFFFF` | [31:29], [27:22], [20:0] |
| `+0xCDC` | `0x00000000` | `0xF0C00000` | [31:28], [23:22] |
| `+0xCE0` | `0x00000000` | `0xEFDFFFFF` | [31:29], [27:22], [20:0] |
| `+0xCE8` | `0x00000000` | `0x00000004` | [2] |
| `+0xCEC` | `0x00000000` | `0xF0C00000` | [31:28], [23:22] |
| `+0xCF0` | `0x00000000` | `0xEFDFFFFF` | [31:29], [27:22], [20:0] |
| `+0xCF4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xCF8` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xCFC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD00` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD04` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD08` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xD0C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD10` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD14` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD18` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xD1C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD20` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD24` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD28` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xD2C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD30` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD34` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD38` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xD3C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD40` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD44` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD48` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xD4C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD50` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD54` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD58` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xD5C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD60` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD64` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD68` | `0x00000000` | `0x003FFFFE` | [21:1] |
| `+0xD6C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xD70` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xDB4` | `0x00000000` | `0x001FFFFF` | [20:0] |
| `+0xDB8` | `0x00000000` | `0x007FFFFF` | [22:0] |
| `+0xDBC` | `0x00040000` | `0x007803FF` | [22:19], [9:0] |
| `+0xDC0` | `0x00040000` | `0x007803FF` | [22:19], [9:0] |
| `+0xDC4` | `0x00040000` | `0x007803FF` | [22:19], [9:0] |
| `+0xDC8` | `0x00040000` | `0x007803FF` | [22:19], [9:0] |
| `+0xDD0` | `0x01234567` | `0xFFFFFFFF` | [31:0] |
| `+0xDD4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xDD8` | `0x00000000` | `0x003FFFFF` | [21:0] |
| `+0xDDC` | `0x00000041` | `0x0003FFFF` | [17:0] |
| `+0xDE4` | `0x6903E950` | `0xFFFFFFFF` | [31:0] |
| `+0xDE8` | `0x06032001` | `0xFFFFF801` | [31:11], [0] |
| `+0xDEC` | `0x300447D0` | `0x00003FFF` | [13:0] |
| `+0xDF0` | `0x00000000` | `0x00000001` | [0] |
| `+0xDF4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xDF8` | `0x00000000` | `0x00000001` | [0] |
| `+0xDFC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xE00` | `0x00004000` | `0x00FFFFFF` | [23:0] |
| `+0xE04` | `0x00000000` | `0x0000FC00` | [15:10] |
| `+0xE20` | `0x14C00000` | `0xFFFFFFFF` | [31:0] |
| `+0xE24` | `0x00626000` | `0x007FF800` | [22:11] |
| `+0xE28` | `0x40000000` | `0xC0000000` | [31:30] |
| `+0xE3C` | `0x00000000` | `0x000001FF` | [8:0] |
| `+0xE5C` | `0x0F000000` | `0x00000000` | none |
| `+0xE60` | `0xC0110020` | `0x00000000` | none |
| `+0xE64` | `0x00000000` | `0x0000FFFF` | [15:0] |
| `+0xE68` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xE6C` | `0x00000000` | `0xC000FFFF` | [31:30], [15:0] |
| `+0xE84` | `0x00000000` | `0x00000400` | [10] |
| `+0xE90` | `0x80000000` | `0x00000000` | none |
| `+0xE98` | `0x0000000F` | `0x003FC03F` | [21:14], [5:0] |
| `+0xE9C` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xEA0` | `0x00000000` | `0x000001F1` | [8:4], [0] |
| `+0xEA4` | `0x00000000` | `0xC000F3FB` | [31:30], [15:12], [9:3], [1:0] |
| `+0xEA8` | `0x00000000` | `0x01FFFFFF` | [24:0] |
| `+0xEAC` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xEB0` | `0x00000000` | `0x00000FFF` | [11:0] |
| `+0xEB4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xEB8` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xEBC` | `0x01000373` | `0x01FFFFFF` | [24:0] |
| `+0xEC0` | `0x00000000` | `0x3FFFFFFF` | [29:0] |
| `+0xEC4` | `0x00000000` | `0xFFFFFFFF` | [31:0] |
| `+0xFF8` | `0x02508270` | `0x0FFFFFFF` | [27:0] |
