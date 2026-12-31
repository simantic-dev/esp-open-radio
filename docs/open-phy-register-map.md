# ESP32 Series Radio Register Reference

**Analog, RF, Bluetooth and Wi-Fi registers of the ESP32-C3, ESP32-S3, ESP32-C6, ESP32-C5 and ESP32-S31**

By Ahnaf Shahriar, Simantic. An esp-open-radio document. Not an Espressif publication.

## Contents

1. [About this document](#1-about-this-document)
2. [Introduction](#2-introduction)
3. [Conventions](#3-conventions)

**First radio: ESP32-C3 and ESP32-S3**

4. [ESP32-C3](#4-esp32-c3): access conditions, analog registers, memory-mapped blocks, Bluetooth LE baseband core, open items
5. [ESP32-S3](#5-esp32-s3): analog and RF blocks, Bluetooth LE baseband core, Wi-Fi MAC block, [analog side](#56-analog-side-every-analog-front-end-and-rf-register-and-what-each-bit-does-to-a-running-receiver)

**Second radio: ESP32-C6, ESP32-C5 and ESP32-S31**

6. [ESP32-C6](#6-esp32-c6): analog bus, Bluetooth register block, Wi-Fi MAC block, [analog side](#66-analog-side-analog-bus-power-bits-nine-analog-blocks-and-the-synthesiser)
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
| ESP32-S3 | QFN56 devkit | v0.2 | Bluetooth LE baseband, sample capture, analog blocks, synthesiser and receiver corrections (5.6) |
| ESP32-C6 | QFN40 devkit | v0.2 | nine analog blocks, reset values and synthesiser (6.6), Bluetooth registers and Wi-Fi MAC |
| ESP32-C5 | devkit | v1.0 | analog bus, power controls and readback of three RF blocks (7.2.1), Wi-Fi MAC, Bluetooth MAC, baseband and timer (7.6) |
| ESP32-S31 | Korvo-1 V1.1 | v0.0 | analog bus, power controls, writable bits, modem window layout, Bluetooth MAC (link layer core), Wi-Fi MAC block |

The tables describe specific boards and silicon revisions. Individual experiments list their test conditions. Results can vary across boards.

## 2. Introduction

### 2.1 The project

esp-open-radio is an open Bluetooth LE controller for ESP chips, ESP32-C3 first. Espressif's controller and its radio
bring-up ("PHY") library are closed binaries. The open controller drives the radio registers directly under NimBLE.
Espressif’s libphy still starts and calibrates the radio. This document is the hardware reference that work rests on.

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
| Sample word, lanes 0, 1, 2, 3 | [9:0], [19:10] | Two signed 10-bit fields. Our tools call them I and Q in that order (Section 5.5.7) | MEASURED (values), names by convention |
| | [27:20] | Steps with the signal level: the gain index | INFERRED |

> [!WARNING]
> **HW QUIRK.** While a bank is handed over, the CPU does not read that RAM. Clear the bit before reading the capture.

#### 5.5.7 Sample order and frequency sign

With `0x60033D90` set to `0x000C2040`, sign-extend bits [9:0] and [19:10] separately. Call them
`lo` and `hi`. The `g` command treats `lo` as I and `hi` as Q. Its complex sample is `z = lo + j*hi`.

With this convention, a tone below the receiver centre gives a positive offset. In E247 the S3
on channel 6 measured a channel 5 tone at +5019.78 kHz and a channel 7 tone at -4979.46 kHz
(medians of ten captures each, Table 5-39). The difference from 5 MHz includes crystal error.

Swapping the fields gives `hi + j*lo = j*conj(z)`. Power is unchanged. Frequency offsets and
phase differences reverse sign. The measurements establish the sign for this decoding order.
They do not identify which physical mixer drives each field. The placement of the capture tap
after the 20 MHz channel filter is inferred (E225).

### 5.6 Analog side: every analog, front-end and RF register, and what each bit does to a running receiver

This section covers E244, E246, E247, E248, E249, E269, E270 and E272. Sections 5.1 to 5.3 are the earlier host measurements (E181, E208 to E210).

**Table 5-8a: The analog side in plain words.** One row per block. MEASURED means the role follows from an effect
measured on air; PUBLISHED that ESP-IDF names it; GUESS that it is our reading of the evidence and nothing measured
separates it from another reading. The last three columns count the block's writable bits: those with an effect in at
least one on-air test (the receiver's samples, E246; the carrier's frequency and level, E247; the level of a sent
packet, E247; the vendor's transmitted tone, E249), those tested with none, and those not tested. The tests ran on
top of the vendor's bring-up, one bit at a time. Counted by `tools/trace/e268_tables.py` from the raw files.

| Block | What it does | How sure | Evidence | Effect | None seen in the state tested | Not tested |
|---|---|---|---|---|---|---|
| `0x62` | Synthesiser: the oscillator. Its enable, its coarse tuning code, the search that finds the code | MEASURED | carrier moves 1.45 MHz a code and vanishes without the enable (5.6.3.6); the code follows our target from a cold start (5.6.6.8) | 9 | 63 | 0 |
| `0x63` | Synthesiser: the divider that sets the frequency. A 16-bit fraction and a whole part, in units of 30 MHz | MEASURED | every bit of the word moves the carrier by its binary weight, to 0.1 kHz (5.6.3.6) | 27 | 21 | 0 |
| `0x64` | Receive chain between antenna and converter: amplifier, mixer, filter. Which bit belongs to which stage is not separated | GUESS for the stages; MEASURED that it is receive only | 7 bits change received samples, none changes a transmitted tone; power bit named `RFRX_PBUS_PU` (5.6.4.1) | 7 | 73 | 0 |
| `0x65` | Clocks of the two converters, receive and transmit | GUESS, well supported | 7 bits change received samples; 5 bits of register 0 take the transmitted tone away; power bit named `CKGEN_I2C_PU` (5.6.4.2, 5.6.6.8) | 7 | 17 | 0 |
| `0x67` | Tables and trims: three tables of sixteen entries looked up by the receive gain index, and a few mode bits used by receive and transmit | MEASURED for entry 4 of the third table and for five bits; GUESS for the rest of the tables | one entry acts at the gain index that selects it (5.6.6.7); `0x67.0` [6], `0x67.2` [3], [5] cost a sent packet 11 dB or more (5.6.4.4) | 8 | 448 | 0 |
| `0x6A` | Bias and references for the radio blocks | GUESS, well supported | 14 bits change received samples, `0x6A.1` [3] takes the transmitted tone away, two bits reach the synthesiser's status at rest (5.6.5.4, 5.6.3.3) | 14 | 36 | 0 |
| `0x6B` | Transmit amplifier chain: gain and bias trims | MEASURED that it is transmit only; GUESS which stage | 18 bits move a sent packet's level by 1 to 3.7 dB, none changes received samples; power bit named `TXRF_I2C_PU` (5.6.4.4) | 18 | 70 | 0 |
| `0x61` | Low-power bias and the brown-out detector | PUBLISHED | `regi2c_lp_bias.h`, `regi2c_brownout.h`; 5 bits change received samples; three registers hold a bit that stops the chip (5.6.5.1) | 5 | 51 | 0 |
| `0x66` | System PLL: the 480 MHz clock of the digital side, and the divider that clocks the receive converter | PUBLISHED | `regi2c_bbpll.h`; `RSTB_DIV_ADC` stops the converter, `BBADC_INPUT_SHORT` shorts its input (5.6.5.2, 5.6.6.7) | 8 | 64 | 0 |
| `0x69` | SAR converters (the ADC pins) and the temperature sensor. Not part of the radio | PUBLISHED | `regi2c_saradc.h`; no bit acts on the receiver or on a tone | 0 | 72 | 0 |
| `0x6D` | Regulators of the digital supplies | PUBLISHED | `regi2c_dig_reg.h`; no bit acts on the receiver or on a tone; one register holds a bit that stops the chip | 0 | 92 | 0 |
| all eleven | | | | 103 | 1007 | 0 |
| Front end, `0x60006000` | Digital side of both paths: receive DC and I/Q corrections and level, the transmit baseband's level fields, the test tone, and the port that switches transmit | MEASURED | 48 bits change received samples (5.6.6.1); 40 move the transmitted tone (5.6.6.8) | | | |
| RF page, `0x6001C000` | Receive gain control: the gain index and what it is looked up in | MEASURED for the index, GUESS for the tables | 17 bits change received samples, most through the gain index (5.6.6.6); none moves a transmitted tone | | | |
| The 40 MHz crystal | Reference of both PLLs | not found | no register that trims it has been identified on this chip | | | |

"None seen" is a statement about one state: the radio already running after the vendor's bring-up, on one channel,
one bit at a time. It is not "does nothing". Section 5.6.6.9 has bits that show nothing in that state and stop the
synthesiser from our cold start, and the reverse (Table 5-35g); seven bits counted here as none seen move the cold
synthesiser's code. A bit can also act only together with another, only in a state not tested (another
channel, another gain index, transmit at full power), or below the thresholds (4 of 4 runs outside the noise range for
the receiver, 1 kHz or 2 dB for the carrier, 1 dB for a packet, 6 dB for the tone). The sign of a bit is not recorded
where the vendor's code held the register.

#### 5.6.1 Overview and scope

This section describes the analog side of the ESP32-S3 radio as far as it has been measured: the eleven blocks on the
internal analog bus, the front-end page at `0x60006000`, the RF page at `0x6001C000`, how they are powered, reset and
reached, which bits hold a write, which registers follow which, and what each bit does to the samples of a running
receiver. The vendor publishes field names for four of the eleven blocks and nothing for the rest; its PHY library is closed.

It is a map and a set of measured effects, not yet a replacement for the vendor's bring-up. The receiver whose samples
are used here is started by the vendor PHY library through ESP-IDF's public RF test calls. What that library wrote into a
register is never given: every value in this section is a power-on default or one written by us, and every effect is
that of our own single-bit write, restored afterwards.

To start: Section 5.6.2.2 is the bus transaction, Section 5.6.6.3 the receive corrections, Section 5.6.12 lists every register and
word with what each bit did.

##### 5.6.1.1 Status summary

**Table 5-9: What has been measured**

| Subject | Result | Section | Confidence |
|---|---|---|---|
| Analog bus: blocks, select bits, command word | 11 blocks answer; read and write from the host and from firmware | 5.6.2.2 | MEASURED |
| Two bus masters and the routing word | `ANA_CONFIG2` bits [16:4] hand each block to one of two command words | 5.6.2.2 | MEASURED |
| Power bits, cold start, three kinds of reset | Clearing a power bit returns its blocks to their defaults | 5.6.2.3 | MEASURED |
| Power-on value and writable bits of every analog register | 154 registers, bit by bit; two boards agree on every writable register | 5.6.3, 5.6.4, 5.6.5, 5.6.12 | MEASURED |
| Which register follows which, at rest | 1115 holding bits inverted one at a time against 432 observers | 5.6.3.3, 5.6.5, 5.6.12 | MEASURED |
| Synthesiser tuning loop from our own writes | Runs after a cold start, follows our frequency word and whole part (the code in use falls by 8 for 7.5 MHz), holds by one bit; reaches targets from about 2455 MHz up in that state | 5.6.3.4, 5.6.6.8 | MEASURED |
| Every analog bit against a running receiver | see Table 5-37 | 5.6.3.5, 5.6.4, 5.6.5 | MEASURED |
| Every front-end bit against a running receiver | see Table 5-37 | 5.6.6 | MEASURED |
| Receive DC offset: switch and codes | Switch `+0x104` [28]; two binary-weighted codes in `+0x078` | 5.6.6.3 | MEASURED |
| Receive I/Q imbalance correction | Switch `+0x07C` [27]; what it does to I and Q measured with a known step; balance bits `+0x078` [30:28], `+0x070` [20]; per-path fields in `+0x074` | 5.6.6.3 | MEASURED |
| Receive chain enables, gain and bias bits in the analog blocks | bits of `0x61`, `0x62`, `0x64`, `0x65`, `0x67`, `0x6A`, each with its effect | 5.6.4, 5.6.5 | MEASURED |
| Select bit of block `0x61` | `ANA_CONFIG` [22] | 5.6.5.1 | MEASURED |
| Which bits differ between idle, receive and a transmitted tone | positions only | 5.6.6.5 | MEASURED |
| Carrier frequency against the registers | 30 MHz x (N + word / 65536): word in `0x63.4` and `0x63.5`, N = 80 + `0x63.3` [1:0]; coarse code `0x62.1`; the loop holds over 20 MHz | 5.6.3.6 | MEASURED (with the vendor's bring-up running) |
| Transmit-side effect of the calibration registers | see Section 5.6.4.4 | 5.6.4.4 | MEASURED (with the vendor's bring-up running) |
| From our own cold start, no vendor PHY call: the baseband switch, a gain index held by us, the converter delivering | `WIFI_BB_CFG` [1]; `RF+0x02C` [23] with [30:24]; 16 to 19 of 128 indices show the converter's small steps | 5.6.6.7 | MEASURED |
| DC codes found by our own search, on that cold chain | mean brought from -62..-56 and +47..+66 to within 2.1 counts of zero, five cold starts | 5.6.6.7 | MEASURED |
| A signal received with no vendor call | not reached: a tone that the vendor's receiver sees 27 dB above its noise changes nothing in any state tried | 5.6.6.7 | MEASURED (negative) |
| What the vendor's transmitted tone depends on | 40 front-end bits and 36 analog bits move it by 6 dB or more; no bit of the RF page (2577) or of `0x6001D000` (703) | 5.6.6.8 | MEASURED (with the vendor's bring-up running) |
| A carrier sent with no vendor call | not reached: single bits (3122), groups of up to 14 bits in every combination, and the vendor tone state's own contents of 3668 words written into three other states all leave the air silent | 5.6.6.8 | MEASURED (negative) |

##### 5.6.1.2 What still depends on vendor calls

> [!WARNING]
> The analog bus, the power bits and every register in this section are reached with our own writes. A working
> receiver is not: the live measurements run on top of the vendor PHY library.

**Table 5-10: Vendor calls used**

| Call | Needed for | What is known |
|---|---|---|
| none | everything in Sections 5.6.2 to 5.6.5 marked "at rest", from download mode | The chip's ROM loader only |
| ESP-IDF start-up code and `wifi_module_enable()` (open source) | the same from firmware, and all of Section 5.6.6.7 | Sets the clock words; it also writes blocks `0x61`, `0x66`, `0x6A` and `0x6D`, so power-on values are taken from download mode |
| `esp_phy_rftest_init()`, `esp_phy_wifi_rx()`, `esp_phy_wifi_tx_tone()` | "receiver live" and Section 5.6.6.5 | Closed PHY library. What it writes is not recorded here |

##### 5.6.1.3 Conventions

- **Register names.** An analog register is written block, dot, register number in decimal: `0x62.5`. A front-end word
  is `FE+0x104` or, inside Section 5.6.6, just `+0x104`; an RF word is `RF+0x02C`. Names in capitals with an `I2C_`,
  `ANA_` or `RTC_CNTL_` prefix are the vendor's published names (ESP-IDF v5.4.4, `components/soc/esp32s3`). Every other
  name ("synthesiser", "DC offset code") is ours and is a reading of the measurement.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Hexadecimal carries a `0x` prefix or is in code type. Sample values are counts of the 10-bit capture
  (Section 5.6.7.4): -512 to 511.
- **Holds.** A bit holds if it reads back inverted after being written inverted. A bit that does not hold is either read-only or not there.
- **Inverted.** With the receiver live a bit is inverted against whatever it held and restored afterwards. Which way it
  went is not recorded, so an effect is "of this bit", not "of setting this bit".
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 5-11: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 5.6.8.1 |
| PUBLISHED | A name or meaning from ESP-IDF's published headers, not measured here |
| INFERRED | Concluded from measurements or from published names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour that a reader would not expect |

#### 5.6.2 System integration

##### 5.6.2.1 Blocks

**Table 5-12: Analog bus blocks**

| Block | Our reading | Registers | Select bit | Routing bit | Power bit | Published | Section |
|---|---|---|---|---|---|---|---|
| `0x61` | low-power bias and brown-out detector | 9 | 22 | 15 | none | `regi2c_ulp.h`, `regi2c_lp_bias.h`, `regi2c_brownout.h`, 6 fields | 5.6.5.1 |
| `0x62` | radio synthesiser | 13 | 11 | 7 | `PLL_I2C_PU` | no | 5.6.3 |
| `0x63` | radio synthesiser, loop | 6 | 9 | 5 | `PLL_I2C_PU` | no | 5.6.3 |
| `0x64` | receive chain | 11 | 8 | 4 | `RFRX_PBUS_PU` | no | 5.6.4.1 |
| `0x65` | clock generation for the converters | 3 | 16 | 13 | `CKGEN_I2C_PU` | no | 5.6.4.2 |
| `0x66` | system PLL (`I2C_BBPLL`) | 11 | 17 | 14 | none | `regi2c_bbpll.h`, 44 fields | 5.6.5.2 |
| `0x67` | tables: three of sixteen entries, and trims | 57 | 10 | 6 | none | no | 5.6.4.3 |
| `0x69` | SAR converters and temperature sensor (`I2C_SAR_ADC`) | 9 | 18 | 16 | none | `regi2c_saradc.h`, 14 fields | 5.6.5.3 |
| `0x6A` | bias and references for the radio | 8 | 13 | 9 | none | no | 5.6.5.4 |
| `0x6B` | transmit side | 12 | 12 | 8 | `TXRF_I2C_PU` | no | 5.6.4.4 |
| `0x6D` | regulators (`I2C_DIG_REG`) | 15 | 14 | 10 | none | `regi2c_dig_reg.h`, 11 fields | 5.6.5.5 |

Block ids `0x60`, `0x68`, `0x6C`, `0x6E` and `0x6F` do not answer (MEASURED on the ESP32-C3, E178; the S3 answers on the
same ids, E181). "Registers" counts those that hold a bit or read non-zero at power-on. The readings of `0x64`, `0x65`, `0x6A` and
`0x6B` are INFERRED from the effects in Sections 5.6.4 and 5.6.5 and from the power bit names.

##### 5.6.2.2 The analog bus

The blocks sit on an internal serial bus. A transaction is one write to a command word; the answer is read from the same
word. MEASURED (E178, E246).

**Table 5-13: Bus words**

| Word | Address | Use |
|---|---|---|
| command, master A | `0x6000E004` | reaches a block whose routing bit is clear |
| command, master B | `0x6000E000` | reaches a block whose routing bit is set |
| `I2C_MST_ANA_CONF0` | `0x6000E040` | PUBLISHED: [2] and [3] force the system PLL's stop signal, [24] its calibration done |
| `ANA_CONFIG` | `0x6000E044` | select bits [18:8], one per block (Table 5-12): cleared to select, a transaction with the block's bit set reads `0xFF` |
| `ANA_CONFIG2` | `0x6000E048` | routing bits [16:4] (Table 5-12): clear for master A, set for master B. Bits [31:24] do not hold |

**Table 5-14: Command word**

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

##### 5.6.2.3 Power bits and resets

**Table 5-15: Power bits of `RTC_CNTL_ANA_CONF` (`0x60008034`, published names)**

| Bit | Name | Blocks that answer only with it set |
|---|---|---|
| [31] | `PLL_I2C_PU` | `0x62`, `0x63` |
| [30] | `CKGEN_I2C_PU` | `0x65` |
| [28] | `RFRX_PBUS_PU` | `0x64` |
| [27] | `TXRF_I2C_PU` | `0x6B` |

The other seven blocks answer with none set; `0x61` reads all zeros until the four bits are set (MEASURED, E210).

**Table 5-16: What returns a block to its power-on values**

| Event | Radio blocks `0x62` to `0x65`, `0x6B` | `0x67` | Evidence |
|---|---|---|---|
| Its power bit cleared and set | yes | no power bit | E178 |
| Reset through the board's UART bridge (the chip's enable pin) | yes; `RTC_CNTL_ANA_CONF` reads `0x00440000` after it | yes | E209 |
| Deep sleep | yes | not tested | E178 |
| Reset over the chip's own USB serial/JTAG port | no | no | E181, E210 |

##### 5.6.2.4 Memory-mapped pages

**Table 5-17: Pages of the analog side**

| Page | Our name | Words that hold a bit | Readable when |
|---|---|---|---|
| `0x60006000` | front end (`FE`) | 86 of 128; the page repeats every `0x200` | always, also in download mode |
| `0x6001C000` | RF block (`RF`) | 229 of 1024 | system clock on the PLL and one bit of `SYSTEM_WIFI_CLK_EN` set since reset (E179, E209); reads zero otherwise |
| `0x6001D000` | not identified (`BB`) | 35 of 64 tested | as the RF block |

Counted from firmware at rest (E246, `docs/reference/e246-s3-words.txt`): each word written all ones, all zeros and
restored. No word of the three pages moved by itself in that state.

#### 5.6.3 Synthesiser blocks 0x62 and 0x63

The synthesiser is the one part of the analog side that works on its own: no memory-mapped register is involved, and it
runs from download mode with no firmware (E208).

##### 5.6.3.1 Block 0x62

**Table 5-18: Block 0x62 registers**

| Reg | Power-on | Holds | What is known | Confidence |
|---|---|---|---|---|
| 0 | `70` | `FF` | [7] hold: with the loop running, the code in use reads steady. [5] changes status registers 6 and 12. [4] cleared with the loop running: the code wanders | MEASURED |
| 1 | `00` | `FF` | start value of the code: shows in register 5 for a read or two, then the loop moves it. Receiver live: [7] changes the I/Q balance. With a carrier running: the oscillator's coarse code, about 1.45 MHz a step (5.6.3.6) | MEASURED |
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

**Receive tuning, register 12 [3:2] (MEASURED).** Two S3 boards, revision v0.2, ran a receive-only
test with the vendor PHY and ESP-IDF 6.1.1. At a requested 1930 MHz, both returned field value 0.
At 2110, 2412, 2437 and 2462 MHz, one returned 0 and the other 2. Repeating 2437, 1930, 2437 MHz
after reset gave 0, 0, 0 on the first board and 2, 0, 2 on the second. The test software rejected
2 before sampling. No independent carrier measurement established whether the synthesiser locked.
See `docs/reference/s3-rx-tuning.txt` for the firmware revision, settings and readings.

##### 5.6.3.2 Block 0x63

**Table 5-19: Block 0x63 registers**

| Reg | Power-on | Holds | What is known | Confidence |
|---|---|---|---|---|
| 0 | `37` | `FF` | [4] sends a settled code back to `7F`. With a carrier running: [3] switches the fraction of the frequency word off (5.6.3.6) | MEASURED |
| 1 | `A3` | `FF` | [1] cleared takes `0x62.5` from `7F` to `00` | MEASURED |
| 2 | `00` | `FF` | [0] changes `0x62.12` | MEASURED |
| 3 | `29` | `DF` | [1] loop on. [2], [4], [6], [7] change `0x62.12`; [4] and [7] change `0x62.7`. HW QUIRK: [5] reads one and does not hold a zero. With a carrier running: [1:0] the whole part of the frequency, in steps of 30 MHz (5.6.3.6) | MEASURED |
| 4 | `66` | `FF` | [4] and [7] lower the code the loop settles on. High byte of the frequency word, 117.1875 kHz a step (5.6.3.6) | MEASURED |
| 5 | `66` | `FF` | Low byte of the frequency word, 457.8 Hz a step (5.6.3.6) | MEASURED |

##### 5.6.3.3 Couplings at rest

Each holding bit of every analog register was inverted alone, three times, and all other analog registers, the 128
front-end words, 64 RF words and 16 words of `0x6001D000` compared before and after (E246,
`docs/reference/e246-s3-couple.txt`; firmware at rest). Registers `0x62.5` and `0x62.7` move by themselves and were
left out as observers.

**Table 5-20: Bits that move a synthesiser status register (3 of 3)**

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

##### 5.6.3.4 The tuning loop

MEASURED from the host with no firmware (E208), after the cold start of Section 5.6.7.2.

**Table 5-21: Synthesiser tuning loop**

| Step | Register | Value | Observed |
|---|---|---|---|
| At rest | none | none | The code in use, `0x62.5`, sits at `7F`, the top of its range |
| Start | `0x63.3` | [1] set | `0x62.5` settles by itself in `4F`..`5F` from any start value in `0x62.1`; `0x62.12` alternates `00` / `04` / `08`. E249: the bit is the upper bit of the frequency's whole part; set, the target is 60 MHz higher and inside the loop's reach, which is why the code leaves `7F`. The loop runs with it clear too (Section 5.6.6.8) |
| Hold | `0x62.0` | [7] set | `0x62.5` reads `50`, twelve reads of twelve |
| Force a code | `0x62.2` | [7] set, code in the low bits | `0x62.6` [3:0] shows the low four bits of the code |

> [!NOTE]
> Nothing was measured on air for this loop from our own cold start: whether the held code is right for a channel is
> NOT MEASURED. With the vendor's bring-up running, the registers that select the channel are measured (Section 5.6.3.6).

##### 5.6.3.5 Against a running receiver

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
> afterwards with a second radio on air (Section 5.6.3.6).

##### 5.6.3.6 Frequency, measured with a second board (E247)

A second board (an ESP32-C6) sent a single tone by ESP-IDF's public RF test call, and this chip received it with the
vendor receive test on Wi-Fi channel 6 (2437 MHz). The capture of Section 5.6.7.4 gives the tone's distance from this
chip's own carrier to a fraction of a kHz (Section 5.6.8.5). Each register of `0x62` and `0x63` was then written by us with
the tone fixed. A carrier that left the passband was looked for by moving the tone through Wi-Fi channels 1 to 14.
Every figure is MEASURED unless marked. A single-bit result says "inverted" and gives its shift without sign, because
the bit started from what the vendor's call had left.

**Table 5-22: The frequency word**

| Register | Bits | Weight | Measured |
|---|---|---|---|
| `0x63.4` | [7:0] | 117.1875 kHz for the lowest bit, 15 MHz for the highest | single bits [0] to [6]: 117.1, 234.4, 468.7, 937.5, 1875.0, 3750.0, 7500.0 kHz. Our codes `00` to `AA`, every fifth: 585.9 to 586.0 kHz per five codes |
| `0x63.5` | [7:0] | 457.8 Hz for the lowest bit, 58.6 kHz for the highest | single bits [0] to [7]: 0.4, 0.9, 1.8, 3.7, 7.3, 14.6, 29.3, 58.6 kHz. Our codes `00` to `FF`, every seventeenth: 7.78 kHz per step, 116.6 kHz over 255 codes |
| `0x63.3` | [1:0] | 30 MHz and 60 MHz | [0] inverted on channel 6: the carrier locks exactly 30.000 MHz lower. [1] inverted on channel 1: exactly 60.000 MHz higher. Both need the coarse code moved (Table 5-23) |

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
  N = 82. Without the coarse code moved, either bit inverted leaves the loop out of lock (Table 5-24). The value 3 of
  the field (N = 83, above 2490 MHz) is NOT MEASURED.
- **30 MHz** is three quarters of the 40 MHz crystal. INFERRED: the oscillator runs at four thirds of the carrier and a
  fractional divider locks it to the crystal; nothing here measures the oscillator itself.
- **`0x63.0` [3] switches the fraction off.** Inverted, the carrier moves by 6999.7 kHz on channel 6 and by 2000.0 kHz
  on channel 11, locked both times: to 2430 and 2460 MHz, which is 30 MHz x N.
- **The loop holds.** The first capture after a write, a few milliseconds later, already reads the new frequency, and
  the five after it agree within 0.0 to 0.2 kHz.

**Table 5-23: How far the loop follows**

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

**Table 5-24: Single bits, inverted alone** (120 holding bits of registers 0 to 4 and 8 to 11 of `0x62` and 0 to 5 of
`0x63`; the 85 not marked moved the carrier by less than 1 kHz and its level by less than 2 dB)

| Bit | Carrier |
|---|---|
| `0x63.4` [6:0], `0x63.5` [7:0] | moves by the bit's weight (Table 5-22), locked |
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
another temperature or on a second board; any of this from our own cold start with no vendor call (Section 5.6.3.4 starts
the loop, and its frequency can now be measured the same way).

#### 5.6.4 Radio blocks 0x64, 0x65, 0x67 and 0x6B

At rest these four blocks are plain storage: every register listed holds all eight bits, and no bit of any of them
changes another analog register, a front-end word or an RF word (MEASURED, 648 bits, Section 5.6.3.3). What they do shows
only with the receiver running. Effects below repeated in the sweep on Wi-Fi channel 14 (4 of 4), in the re-run on
channel 1 and in a third pass of 7 shots each way (`e246-s3-bits-analog.txt`), unless a row says otherwise. Sizes are
the range over those passes.

##### 5.6.4.1 Block 0x64: the receive chain

Power bit `RFRX_PBUS_PU`. Power-on `00 00 00 00 48 12 10 48 84 00 FF`; registers 0, 1 and 3 to 10 hold all bits, register 2 holds none.

**Table 5-25: Block 0x64 bits that change the received samples**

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

##### 5.6.4.2 Block 0x65: clocks of the converters

Power bit `CKGEN_I2C_PU`. Power-on `63 88 10`; three registers, all bits hold.

**Table 5-26: Block 0x65 bits that change the received samples**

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

##### 5.6.4.3 Block 0x67: tables and trims

No power bit: the block answers always and is returned to its defaults only by a reset through the enable pin.
57 registers, all bits hold. The power-on values show its layout:

**Table 5-27: Block 0x67 layout**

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

##### 5.6.4.4 Block 0x6B: transmit side

Power bit `TXRF_I2C_PU`. Power-on `00 68 36 AB 08 78 A8 59 04 00 D8 07`; registers 1 to 11 hold all bits, register 0 none.

None of its 88 holding bits changed the received samples: 75 with no change and 13 that left the range once and did
not repeat (MEASURED). E244 found the same for 17 values each of registers 1 and 2. Registers 1 and 2 change when the
receive test selects a channel (Section 5.6.6.5).

**Against a transmitted signal (E247, MEASURED).** This chip sent 1 Mbit/s packets without pause by the vendor's test
call on channel 14, and the second board (an ESP32-C6) received them by its own test call and reported the mean level
of the good packets of a 0.6 s window, in tenths of a dBm (the call's own figure). Ten windows with nothing written
all read -22.0 dBm. Each holding bit was inverted alone for one window and restored; a change of 1 dB or more was
tried twice more and counts when all three agree.

**Table 5-28: Bits that change the transmitted level** (three windows each; negative is weaker)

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

#### 5.6.5 System blocks 0x61, 0x66, 0x69, 0x6A and 0x6D

These five answer with no radio power bit set. Four have published field names; the tables give those names with
what was measured. They matter to the radio because some of their bits reach it.

##### 5.6.5.1 Block 0x61: low-power bias and brown-out detector

Select bit: `ANA_CONFIG` [22] (MEASURED, E246). It is clear after reset, which is why the block appeared to answer
"under any select bit" (E178). The vendor receive test leaves it set, and the block then reads `0xFF` until it is cleared.

**Table 5-29: Block 0x61**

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

> HW QUIRK, E272: do not write `0x61.5` with [4] set more than the once of the row above. Sixteen such writes in a
> row (values `10` to `1F`, a reset after each) left this board's synthesiser dead after every reset we can give it
> (Section 5.6.6.11). `tools/trace/e272_cold.py` leaves these values out.

##### 5.6.5.2 Block 0x66: system PLL

All field names PUBLISHED (`regi2c_bbpll.h`, 44 fields, Section 5.6.12.6). Power-on
`18 25 50 08 6B 80 63 00 C1 92 03` on one board and the same with register 8 = `C2` on the other; registers 0 to 6, 9 and 10 hold all bits.

**Table 5-30: Block 0x66, measured**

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

##### 5.6.5.3 Block 0x69: SAR converters and temperature sensor

Field names PUBLISHED (`regi2c_saradc.h`, Section 5.6.12.8). Power-on `00 60 11 00 60 11 2F 00 05`, nine registers, all
bits hold. At rest no bit moves any observer; with the receiver live none of the 72 bits changes the samples
(MEASURED). The block is not part of the radio.

##### 5.6.5.4 Block 0x6A: bias and references for the radio

Not published for this chip. Power-on `77 77 58 82 1C 0B 10 73`; register 5 is a status register (it read `11` on the
other board and `0B` here, and its bit [5] follows `0x6A.3` [0]); the others hold all bits.

**Table 5-31: Block 0x6A bits that reach the radio**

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

##### 5.6.5.5 Block 0x6D: regulators

Field names PUBLISHED (`regi2c_dig_reg.h`, Section 5.6.12.11). Power-on `F0 04 80 04 98 18 98 18 1F 0F`, then status
registers 10 to 12, then `4E 80` in 13 and 14.

| Bit | Published field | Measured |
|---|---|---|
| `0x6D.6` [4] | `EXT_DIG_DREG`, the digital core voltage | inverted: the firmware stops answering (at rest and live) |
| `0x6D.6` [7] | `ENX_DIG_DREG` | `0x6D.12` [0] follows it |
| all other holding bits | | no observer moves at rest; none of 92 changes the received samples |

#### 5.6.6 Front end, RF block and the receive corrections

##### 5.6.6.1 The front-end page

128 words at `0x60006000`, 86 of which hold at least one bit (Section 5.6.12.12). At rest nothing follows any of them
(Section 5.6.3.3). With the receiver live 2432 holding bits were inverted one at a time; 48 changed the samples four
times in four, in ten words.

**Table 5-32: Front-end words that act on a running receiver**

| Word | Bits | Effect of inverting one | Section |
|---|---|---|---|
| `+0x058` | [0] | noise up 30 to 36 dB and DC to about I +400, Q -400: the corrections of the whole chain are bypassed, or a test source is switched in | 5.6.6.4 |
| `+0x070` | [20] | I 34 to 46% larger than Q, I-Q correlation +0.09 to +0.14 | 5.6.6.3 |
| `+0x070` | [28] | the samples stop changing | 5.6.6.4 |
| `+0x074` | [8:3], [17:12] | two six-bit fields, Q and I: noise and DC of one path | 5.6.6.3 |
| `+0x078` | [10:2], [21:13] | two DC offset codes, Q and I | 5.6.6.3 |
| `+0x078` | [30:28] | I-Q correlation and balance | 5.6.6.3 |
| `+0x07C` | [27] | switch of the I/Q imbalance correction | 5.6.6.3 |
| `+0x088` | [22:19], [23] | level: down 2.3, 4.6, 7.6 and 16 dB for bits 19 to 22; bit 23 up 18 to 31 dB with the gain index dropping | 5.6.6.4 |
| `+0x08C` | [26] | the samples stop changing (also E232, E244) | 5.6.6.4 |
| `+0x100` | [21:20] | spectrum: lag-1 correlation down by 0.12 and 0.25, noise up 1.3 and 2.9 dB | 5.6.6.4 |
| `+0x104` | [28] | switch of a DC offset correction | 5.6.6.3 |
| `+0x110` | [22], [23] | its I half and its Q half | 5.6.6.3 |
| `+0x110` | [9], [15], [26] | the samples stop changing | 5.6.6.4 |

##### 5.6.6.2 The port, at rest

`+0x104` with `+0x110` is used by three of the vendor's calibrations (E175). MEASURED at rest (E208): all 32 bits of
`+0x104` hold, default `0x5FFE0000`; bits [29:0] of `+0x110` hold, default `0x00000050`. `+0x110` [31] reads one while
any of bits [14:1] of `+0x104` is set; [30] is set by the first write to `+0x104` and stays. `+0x0C8` holds 21 bits
(`0x001CFFFF`) and `+0x0CC` 32; neither changes what the other reads.

##### 5.6.6.3 The receive corrections

Four separate mechanisms act on the samples between the converter and the capture point. Each was found by its
effect and then measured bit by bit with 7 shots each way (`docs/reference/e246-s3-bits-front-end.txt`).

**DC offset codes, `+0x078` (MEASURED).** Two fields, each bit moving the mean of one path by twice as much as the bit below:

**Table 5-33: `+0x078`, change of the mean per bit (counts; three passes agree within 2)**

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
The I row of Table 5-33 measures what the correction does to a known step put in before it: a step of 444 in I comes
out as 333 in I and -35 in Q, so the correction multiplies I by 0.75 and adds -0.08 of it to Q. Q passes unchanged.
INFERRED: the two coefficients (0.75 and -0.08 on this board, this boot) are held somewhere this section has not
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

##### 5.6.6.4 Level, bandwidth and the bits that stop the samples

- **`+0x088` [23:19]** (MEASURED): bits 19 to 22 lower the noise by 2.3, 4.6, 7.6 and 15 to 16 dB, close to a
  binary-weighted field in steps of 2.3 dB, with no change of gain index. Bit 23 raises it by 18 to 31 dB and the gain
  index falls by 11 to 76 as the receiver's own gain control reacts. INFERRED: a digital gain after the converter.
- **`+0x100` [21:20]** (MEASURED on channel 14 in two passes; on channel 1 only bit 21 repeated): the lag-1 correlation of the noise drops, so the
  spectrum is wider. INFERRED: a filter bandwidth select.
- **`+0x058` [0]** (MEASURED, four passes): noise up 30 to 36 dB and a DC of several hundred counts in both paths.
- **Samples stop** (MEASURED, 4 of 4 in each of three passes): `+0x070` [28], `+0x08C` [26], `+0x110` [9], [15] and
  [26]. `+0x110` [26] leaves them at I -372, Q -475. In block `0x66`, `RSTB_DIV_ADC` does the same.

##### 5.6.6.5 Which bits differ between idle, receive and a transmitted tone

One boot, ESP-IDF's public calls in order: `esp_phy_rftest_init()` (idle), `esp_phy_wifi_rx(6, 0)` (receive),
`esp_phy_test_start_stop(0)` (stopped), `esp_phy_wifi_tx_tone(1, 6, 0)` (tone). Six snapshots of every analog register,
the front-end page, 64 RF words and 16 words of `0x6001D000` in each state. Only positions are given
(`docs/reference/e246-s3-states.txt`). MEASURED.

**Table 5-34: Bits that read differently between two states and are steady within each**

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
  pair to look at for the channel's divider. `0x62.1` is the start code of Section 5.6.3.4 and `0x63.3` [1] the loop bit.
- **Going from receive to transmit changes no analog-bus register.** The whole turn is in the front-end page: the port
  (`+0x104`, `+0x110`), `+0x040`, and the run `+0x118` to `+0x128`, which are zero at rest and do not hold writes.
- The stored words `+0x024` to `+0x030` are written when a channel is set, not at init.

##### 5.6.6.6 The RF page

1024 words at `0x6001C000`; 229 hold at least one bit (Section 5.6.12.13), 97 of them below `+0x400`. The page reads zero
until the system clock is on the PLL and a bit of `SYSTEM_WIFI_CLK_EN` has been set (E179, E209). At rest no RF word
follows any analog bit (first 64 words observed).

With the receiver live the words below `+0x400` were swept: 2577 holding bits, 17 changed the samples four times in
four (one pass, channel 14; not re-run on channel 1). Most of them move the gain index, which no front-end bit and
only two analog bits do: this page is where the receiver's gain is decided (INFERRED).

**Table 5-35: RF words that act on a running receiver (MEASURED, one pass)**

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
these are the bits to try for holding the receiver at a chosen gain index, which Section 5.6.8.4 lists as open. `RF+0x02C`,
which the vendor's fourth calibration writes (E175), acts on the gain through bit [23]. No bit of the words from
`+0x200` to `+0x3BC` held a write with the receiver live.

##### 5.6.6.7 From our own cold start (E248)

Everything above this point that is marked "receiver live" was measured on a receiver the vendor library had started.
This section starts from the other end: a reset through the enable pin, ESP-IDF's start-up code, `fw/poke` command `m`
(ESP-IDF's open-source `esp_wifi_bt_power_domain_on()`, `wifi_bt_common_module_enable()` and `wifi_module_enable()`),
the four power bits cleared and set by us (Section 5.6.7.2), and from there only our own writes. No `esp_phy` function
is called. The instrument is the capture of Section 5.6.7.4, and a second board sending a tone (Section 5.6.8.5).
Raw output `docs/reference/e248-*.txt`. All MEASURED unless marked.

**The baseband switch.** In this state every captured word is zero. Bit [0] of `WIFI_BB_CFG` (`SYSCON` `+0x0C`,
`0x6002600C`, published name, no description) set alone leaves them zero. Bit [1] set by us makes the words non-zero
and lanes 0 to 5 of the engine change. The switch latches: the words stay non-zero with the bit written back to zero,
until a reset, so the other bits of this word and of `WIFI_BB_CFG_2` were tested with it already on and are not
separated. E232 had found that the two words together open the path; bit [1] is enough.

**After the switch alone** both samples sit at -507, five counts from the rail, and the gain index in the captured
word moves by itself, between 0 and 17 in some starts and between 0 and 70 in others: the gain control runs and finds
nothing to settle on.

**A gain index held by us.** `RF+0x02C` with bit [23] set holds the gain index at the value of bits [30:24]: the
index read back in each captured word equals the value written, for all 128 values. This is the bit Section 5.6.6.6
named as the one to try. What the samples do at each index (`e248-s3-gain-index.txt`, two cold starts, the second with `0x63.3` [1] set):

| Samples | Indices |
|---|---|
| Fixed at -507 in both paths, no word differs from the one before | 98 and 96 of 128 |
| Fixed at +34 in both paths | 8 and 12 |
| Fixed at a rail in one or both paths, other values | 3 |
| Steady mean with steps of one to twelve counts from word to word | 19 and 17, among them 8, 20, 29, 33, 48, 50, 60, 68, 83, 93, 95, 107, 119, 125 |

So most indices put the converter's input out of its range, and about one in seven leaves it inside. Indices 8, 33,
50, 55, 83, 93 and 125 give the same samples (I +4 to +6, Q -17 to -13); the others each have their own mean, from -160 to
+339 counts. Index 48 is the power-on content of the field and was used for what follows. INFERRED: the index is
looked up in tables that the vendor's bring-up fills in and that hold no usable content at power-on.

**What acts at index 48** (`e248-s3-index48-sweep.txt`: 13972 holding bits of the analog blocks, the front-end, RF
and `0x6001D000` pages, the Wi-Fi MAC page and `0x60035000`, each inverted alone; `e248-s3-index48-words.txt`: 2494
words written all ones and all zeros). Baseline: I -58 to -55, Q +62 to +68, about half of the words differing from the
one before by a count or two.

| Bit or field, our write | Effect | Our reading |
|---|---|---|
| `0x66.4` [0] `RSTB_DIV_ADC` cleared | no word differs any more | the converter's clock divider held in reset (published name) |
| `0x66.10` [2] `BBADC_INPUT_SHORT` set | I spreads to -29..-1 and 1992 of 2048 words differ | the converter's input shorted (published name): with it shorted the converter shows its own noise, so it runs |
| `0x67.2` [6], [7] set | the sign of both means turns over: I +46 to +49, Q -30 to -27 | a polarity switch in front of the converter |
| `0x67.2` [5] cleared | I +6, Q +29 to +35 | not known |
| `0x67.40` [0], [2] inverted | I -160, Q +138 to +143; and I -62 to -58, Q +56 to +62 | entry 4 of the third table of block `0x67`: 48 is 4 x 12. No other entry acts at this index |
| `0x6A.0` [6], [7] | means move by 5 to 22 counts | bias |
| front end `+0x078` [10:2], [21:13] | the mean of Q, of I, moves by 3.5 counts a code step; a higher code lowers it | the DC codes of Section 5.6.6.3 |
| front end `+0x078` [28], [29] | the sign of Q, of I, turns over | |
| front end `+0x094` [6:2] | both means multiplied by 1.12, 1.26, 1.57, 2.5 and 6.2 for bits 2 to 6 | a gain in steps of 1 dB: +1, +2, +4, +8, +16 dB. Bit [7] set alone leaves -1 and +2: the field is signed (INFERRED) |
| front end `+0x088` [22:18] | both means multiplied by 1.12 for bit 18 and by 0.79, 0.64, 0.40, 0.16 for bits 19 to 22; bit 23 puts them at the rails | the level field of Section 5.6.6.4, now with a known input |
| front end `+0x070` [28] set, `+0x08C` [26] cleared | both samples zero | as Section 5.6.6.4 |
| `RF+0x0B8` [0] | the index in the captured word reads 0, the samples do not change | as Section 5.6.6.6: it is the report that changes, not the gain |
| every bit of blocks `0x61`, `0x62`, `0x63`, `0x64`, `0x65`, `0x69`, `0x6B`, `0x6D` (the five registers with a bit that stops the chip left out) | nothing | |

The DC codes and the 1 dB gain are digital stages behind the converter: they act the same where the
converter's output does not move at all (after the switch alone, `+0x078` [6] takes Q from -507 to -452 and it stays
fixed there, `e248-s3-cold-sweep.txt`). Blocks
`0x64` and `0x65`, which carry the bits that matter most to the vendor's receiver (Tables 5-25 and 5-26), have no
bit that does anything here.

HW QUIRK: the mean does not have one value per state. It sits at one of a few levels (I near -62, -56 or -46; Q near
+41, +47, +53, +60 or +66 at index 48), differs between cold starts, and a write to block `0x67`, to the front-end
words `+0x0E0` to `+0x110`, to `0x6001D028` to `0x6001D048` or to the Wi-Fi MAC words `+0x444` to `+0x45C` and
`+0xCB8` to `+0xCC8` moves it to another level, where it stays after the bit is put back. The cause is NOT MEASURED.
It is why the sweep files hold many rows whose only content is such a step.

**No signal.** The second board sent its test tone at full power on each Wi-Fi channel in turn. The same tone,
received by the vendor's receive test with the boards as they lay, takes the samples from 21.4 dB to 48.1 dB and the
gain index from 76 to 12 (`e248-control.txt`). From our cold start it changed nothing:

| State (after the switch) | Tone on channels 1 to 14 | Silent |
|---|---|---|
| index 48 held; the same with `0x63.3` [1] set (the loop bit of Section 5.6.3.4); with the code then held by `0x62.0` [7]; with `RF+0x000` [22], [19], [17] set (the bits that differ between idle and receive, Table 5-34) | power 2.9 to 8.4 dB over the 56 rows of the four states, five captures each | 3.6 to 7.6 dB |
| index 48 with our coarse code `C2` in `0x62.1`; the switch alone | the samples are fixed at a rail in these two starts, tone or no tone | the same |
| every gain index in turn, tone off, on, off, on | no index wider with the tone in both passes | |
| index 48, our values of `0x63.3` (128) against our coarse codes in `0x62.1` (64 each), tone on channel 7 | 8192 cells, none wider than the baseline | |

The power is that of steps of a count or two around a fixed mean, with a lag-1 correlation under 0.07: it is not
receiver noise, which is 21 dB and correlated at 0.87 under the vendor's bring-up.

INFERRED: the converter and the digital chain behind it run from our own writes, and what reaches the converter is a
DC level set by block `0x67` and the bias block. The radio-frequency path in front, the low-noise amplifier, mixer and
the stages of block `0x64`, is not switched on by any single bit or any one word of the pages swept, nor is it a
matter of the synthesiser's frequency alone. NOT MEASURED: what switches it on. The candidates are several values
at once: the gain tables behind the index, the port of Section 5.6.6.2 in a mode that needs more than one bit, and
whatever the Wi-Fi MAC does when the vendor's receive call arms it.

**DC codes by our own search** (`e248-s3-dc.txt`). At index 48 on this cold chain the two codes of `+0x078` were
searched from their power-on value `092` each: two captures give the slope, then steps along it, then the two
neighbours. Five cold starts:

| Start | Mean before, I and Q | I code | Q code | Mean after, five readings |
|---|---|---|---|---|
| 1 | -56.4, +66.1 | `085` | `0A5` | I -1.0 to -0.6, Q +0.4 to +0.7 |
| 2 | -56.3, +47.0 | `085` | `0A0` | I -1.1 to -0.8, Q -1.9 to -1.6 |
| 3 | -61.7, +56.8 | `083` | `0A2` | I +0.7 to +1.8, Q +1.6 to +2.1 |
| 4 | -56.2, +46.8 | `085` | `0A0` | I -1.0 to -0.8, Q -1.7 to -1.4 |
| 5 | -56.3, +65.9 | `082` | `0A5` | I -0.3 to 0.0, Q +0.5 to +0.9 |

One step is 3.5 counts, so 1.75 is the best a single code can do, and the search ends within 2.1. The Q code follows
the level the mean started from (+47 gives `0A0`, +66 gives `0A5`), so the codes are right for that start and that
index, not for the board. These are codes for a chain that carries no signal: they show that the loop closes on our
own measurement, and say nothing yet about a receiver.

##### 5.6.6.8 Towards a carrier from our own cold start (E249)

The aim was a carrier on air from this chip with no `esp_phy` call, seen by a second board. It was not reached. What
was reached is an instrument for it, the list of bits the vendor's own tone depends on, and a control that says why
searches over register contents do not find it. Raw output `docs/reference/e249-*.txt`. All MEASURED unless marked.

**The instrument.** The second board (an ESP32-C6) reads the energy on the sixteen IEEE 802.15.4 channels, 2405 to
2480 MHz in steps of 5 MHz and each about 2 MHz wide, through ESP-IDF's open-source driver (`fw/poke` command `h`).
A reading is the lowest of several 128 us readings a millisecond apart, so that other people's packets do not count.

**Table 5-35a: What the instrument reads** (boards a hand's width apart)

| State of this chip | Reading |
|---|---|
| Reset | -106 to -99 dBm on the sixteen channels |
| The vendor's receive test, its oscillator put on 2445 MHz by our frequency word | no channel moves: an oscillator alone is not seen |
| The vendor's test tone 20 dB below full power, our word `8000` | -42 dBm on 2445 MHz (-47 to -41 over the day), and 8 to 20 dB of broad noise on the other channels |
| The same, then the port's lowest bit `+0x104` [0] inverted for a second | -95 dBm on 2445 MHz, 10 dB over that channel's floor; it does not come back with the bit |

So a transmit path shows by about 60 dB, and one channel is read in 15 ms.

**The synthesiser follows our frequency word from the cold start.** After the cold start of Section 5.6.7.2 the code in
use (`0x62.5`) cycles through a search by itself; `0x62.0` [7] holds it, and it then reads one value 24 times of 24:

**Table 5-35b: Held code against our target, cold start** (target = 30 MHz x (80 + `0x63.3` [1:0] + `0x63.4` / 256), `0x63.5` = `00`)

| Target | Held code | Target | Held code |
|---|---|---|---|
| 2400 to 2452.5 MHz (nine targets) | `7F`, the top of the range | 2489.9, 2490.0 MHz | `5F` |
| 2459.9, 2460.0 MHz | `77` | 2497.5 MHz | `57` |
| 2467.5 MHz | `6F` | 2505.0 MHz | `4F` |
| 2475.0 MHz | `6B` | 2512.5 MHz | `47` |
| 2482.5 MHz | `67` | 2519.9 MHz | `43` |

The code falls by 8 for every 7.5 MHz, and runs on without a gap where `0x63.3` [1:0] steps from 2 to 3: the whole part
and the word are one number here as they are under the vendor's bring-up (Section 5.6.3.6). Targets below about
2455 MHz are out of reach in this state. With the vendor's bring-up running, the same board locks 2437 MHz at coarse
codes `38` to `52` and 2475 MHz at `22` to `37` (Table 5-23, without the top bit), 50 to 70 codes lower. INFERRED: the
bring-up sets something outside blocks `0x62` and `0x63` that moves the oscillator's range. NOT MEASURED: whether the
oscillator is on the target; the instrument does not see an oscillator alone.

**What the vendor's tone depends on** (control). With the tone on 2445 MHz each holding bit was inverted alone and
put back; a change of 6 dB or more was done twice more. The sign of a bit is not recorded.

**Table 5-35c: Bits that move the vendor's transmitted tone by 6 dB or more, three times of three**

| Area | Bits tested | Bits | Effect of inverting one |
|---|---|---|---|
| Front end | 2440 | `+0x040` [4] to [8], [18], [20], [27] | 20 to 35 dB weaker ([3]: 10 dB) |
| | | `+0x06C` [23]; `+0x070` [30]; `+0x088` [15]; `+0x08C` [25], [27] | 31 to 38 dB weaker |
| | | `+0x110` [16], [17] | 26 to 31 dB weaker |
| | | `+0x040` [15], [16], [17] | 9, 18, 29 dB stronger |
| | | `+0x06C` [15] to [19] | 8 to 28 dB stronger, about 5 dB a bit ([3]: 6 dB weaker) |
| | | `+0x070` [4] to [9], and [15] to [19] | 6 to 28 dB stronger, two fields with the same steps |
| | | `+0x044` [18]; `+0x078` [26]; `+0x088` [13], [14] | 27; 29; 8 and 17 dB stronger |
| | | `+0x104` [0] | the tone stops and does not return with the bit |
| Analog blocks | 1040 | 26 bits of `0x62` and `0x63` (those of Table 5-24) | 26 to 48 dB weaker |
| | | `0x65.0` [1], [3], [4], [5], [6] | 44 to 56 dB weaker: the tone is gone |
| | | `0x6A.1` [3]; `0x6A.1` [2] | 53 dB; 11 dB weaker |
| | | `0x67.0` [6], `0x67.40` [2], `0x6B.4` [2] | 6 to 7 dB weaker |
| | | `0x62.0` [0], `0x67.2` [5] | the level does not return with the bit |
| RF page `+0x000` to `+0x3FC` | 2577 | none | |
| Page at `0x6001D000` | 703 | none | |

INFERRED: `+0x040` is the word of the test tone itself, and `+0x06C`, `+0x070`, `+0x044` [18], `+0x078` [26] and
`+0x088` [14:13] are level fields of the transmit baseband; the tone ran 20 dB below full power, which is the room
they have upwards. Block `0x65`, the converters' clocks, did nothing to a received sample from the cold start (Section
5.6.6.7) and takes the transmitted tone away with any of five bits of its register 0. `+0x104` [0] is the transmit
switch as far as one bit can be: off, the level is the 10 dB of the last row of Table 5-35a.

**From the cold start, nothing on air.**

**Table 5-35d: Searches for a carrier** (each cold-start row: the cold start of Section 5.6.7.6 through its step 2, then our writes)

| State | What was set | Tried | Carrier |
|---|---|---|---|
| Cold start | nothing more; and `0x63.3` [1] with `0x62.0` [7] | sixteen channels, three rounds | none |
| Cold start, synthesiser set for 2475 MHz and held | each holding bit of the front-end page and of blocks `0x64`, `0x65`, `0x67`, `0x6A`, `0x6B` inverted alone | 3122 bits | none (no bit moves 2475 MHz by 4 dB) |
| Cold start, our coarse code and word for 2475 MHz | `0x65.0` [1], [3], [4], [5], [6], `0x6A.1` [2], [3], `+0x110` [16], [17] | all 512 combinations | none |
| Control: vendor's receive test | `+0x104` [0], [3], [6], [9], [13], [15], [16], `+0x110` [16], [17] | all 512 | none |
| Control: vendor's bring-up alone, our synthesiser values | the same | all 512 | none |
| Control: the same | the same and `+0x000` [26], `+0x0C0` [31], `+0x1E4` [10], `RF+0x050` [4], [6] | all 16384 | none |
| Control: bring-up alone, and receive test, `+0x104` [0] inverted | `+0x040` [3] to [8], [13], [14], [18], [20], [27], `+0x110` [16], [17] | all 8192, each state | none |

A combination counts when the channel rises by 8 dB and follows our writes twice more.

**Register contents are not enough.** The last control took the question from the other end. With the vendor's tone
running, the test program read 3668 places into its own memory: the 148 analog registers, the front-end page, all 1024
words of the RF page, 256 words at `0x6001D000`, 64 `SYSCON` words, the Wi-Fi MAC page and the page at `0x60035000`.
The chip was then put in another state and all of it written there, the front-end page once more at the end. No
content was printed or stored.

**Table 5-35e: The tone state's contents written into another state**

| State written into | 2445 MHz before | After all of it |
|---|---|---|
| The vendor's receive test, carrier on 2445 MHz by our word | -105 dBm | -105 dBm |
| The vendor's bring-up alone | -104 dBm | -104 dBm |
| Our cold start with the baseband switch | -105 dBm | -105 dBm |

The tone itself read -42 to -41 dBm in the same runs. So what switches the transmit path on is not what these 3668
places hold: it does not come even on top of the vendor's own bring-up. INFERRED: the vendor's call does something
that leaves no trace in a read: a write that does not read back, or a sequence the hardware steps through; or it uses a
page outside the seven. The same would explain the receive side: Section 5.6.6.7 set contents, 20877 single bits and
2494 whole words, and found no signal. The next searches have to be over writes in order, not over contents.

NOT MEASURED: pages outside the seven (the second front-end page at `0x60005000`, the Bluetooth baseband); each word
of the tone state written once in the vendor's order; the Wi-Fi MAC's transmit start with our values; a frequency for
anything sent, which the energy reading gives only to a channel.

##### 5.6.6.9 The bring-up as a ladder of stages (E269)

A single bit inverted against one fixed state cannot find a bring-up. The analog side is set up in order, and a bit can
act only once the stages before it are in place; Table 5-35e already showed that contents without order give no tone.
So the method changes here. Each stage gets something we can read ourselves; each bit that matters is knocked out of
a working state with every stage read, not only the last; and the sweeps from our own cold start are run again in each
state reached. Raw output `docs/reference/e269-*.txt`, tool `tools/trace/e269_ladder.py`. All MEASURED unless marked.

**Table 5-35f: The ladder**

| Stage | What it is | What we read for it | Bits placed on it by the knock-out | Reached from our own cold start |
|---|---|---|---|---|
| 1 | Supplies and bias | nothing of its own was found. Read through stage 2: the code the synthesiser's search settles on | `0x6A.1` [0] to [3], `0x61.6` [4], [6], [7] | yes, by the reset values: the search runs |
| 2 | Synthesiser: oscillator, search, divider | blocks `0x62` and `0x63` as the chip reports them, with the code in use `0x62.5`; the frequency of what is sent or received | 26 bits of `0x62` and `0x63` (those of Table 5-24) with the vendor's bring-up; 22 bits of the two blocks from the cold start, 7 of those not seen in any earlier test | yes for the code, which follows our target (Table 5-35b). NOT MEASURED: that the oscillator is on the target |
| 3 | What both paths need after the synthesiser: the converters' clock, the switch that starts a transmission | lost in both tests with stage 2 unchanged. E270: the read-only front-end words `+0x114` to `+0x120` read differently with the tone running and stopped (Section 5.6.6.10); what they report is NOT MEASURED | `0x65.0` [4], [5], [6]; front end `+0x104` [0]; `0x67.2` [5] | no: nothing we read from the cold start shows it; the new words read neither way from the cold start |
| 4 | Receive chain, gain and corrections | the second board's tone in this chip's samples: level, gain index, mean | 25 bits: 5 of `0x64`, `0x65.0` [2], `0x66.4` [0], 3 of `0x6A`, 15 front-end and RF-page bits | the converter and the corrections, yes (Section 5.6.7.6); a signal from the antenna, no |
| 5 | Transmit path and its level fields | the tone's level on the second board | 34 bits: `0x65.0` [1], [3], `0x67.40` [2], 31 front-end bits (the tone word `+0x040`, level fields `+0x06C`, `+0x070`, `+0x088`) | no |

The knock-out took the 79 bits of Table 5-35c with the vendor's tone running, and those and the 121 receiver bits of
E246 with the vendor's receive test running and the second board sending. 31 more bits move the signal in frequency
with the synthesiser's registers unchanged: the tone word's low bits, six bits of `0x66.3` (the system PLL, which
clocks the converter: the samples are taken at another rate), and front-end and RF-page bits. 58 bits showed nothing
in either test this time, the five of `+0x06C` [19:15] among them (below).

**Steps, not levels.** Three things found here are events and not settings.

- `+0x104` [0] inverted with the tone running: the tone rises 18 dB for a few tens of milliseconds and then stops by
  itself, the bit still inverted. Putting it back, or inverting it again, gives nothing. From that dead state each of
  6723 holding bits of the front-end page, the analog blocks, the RF page and the page at `0x6001D000` was inverted and
  put back, and `+0x104` [0] tried again after each: none brings the tone back twice (two rows came once). Only the
  vendor's tone call does. INFERRED: the call arms something the first edge of this bit uses up, and what it arms is
  not a holding bit of these four areas.
- `0x67.2` [5] inverted: the tone is 12 dB stronger; put back, it is 18 to 23 dB stronger than before the write, and
  stays there. The level in use is taken at an event, not read from a register all the time.
- `+0x06C` [19:15] moved the tone by 8 to 28 dB in the sweep of E249, which went through every word in order, and by
  nothing here, where only the listed bits were written after a new start. The effect of one field depends on what
  was written and put back before it. Which earlier write: NOT MEASURED.

Among bits that only take the tone away and give it back, order does not matter: the 46 bits that cost 20 dB or more
were inverted two at a time and put back in both orders, 2070 ordered pairs, and the tone returned every time.

**The same bit in two states.** From the cold start, with our target of 2475 MHz, each of 6787 holding bits was
inverted, the search let go and held again. 26 move the code it settles on (and one more leaves it changed when put
back): 22 bits of `0x62` and `0x63`, `0x61.6` [6], [7] and `0x6A.1` [0], [1], [2]. No bit of the front-end page, the
RF page, the page at `0x6001D000` or blocks `0x64`, `0x65`, `0x66`, `0x67`, `0x69`, `0x6B`, `0x6D` does.

**Table 5-35g: Bits whose effect depends on the state**

| Bit | From our cold start | With the vendor's bring-up running |
|---|---|---|
| `0x61.6` [6] | the search stops at code `00`, and does not recover when the bit is put back | nothing, receive or transmit |
| `0x6A.1` [1], [2] | the search stops at code `00` | the carrier moves by 71 kHz and by 10 MHz; the synthesiser's registers read the same |
| `0x6A.1` [0] | the code is changed after the bit is put back | nothing |
| `0x62.2` [7], `0x62.4` [5], `0x62.8` [6], `0x62.9` [4], [5], `0x62.11` [6], `0x63.1` [0] | move the code | none seen in E246, E247 or E249 |
| `0x65.0` [1] to [6] | none on the samples (E248) | [4], [5], [6] take away both paths, [2] only receive, [1], [3] only the tone |
| `0x62.2` [3:0] (E270) | none with [7] clear, the reset state; with [7] set the field moves the code over 20 steps (Table 5-35h) | not tested as a field |
| `0x62.8` [3:0] (E270) | none bit by bit; the value `F` lowers the code by 12 to 20, the value `D` sends it to the top | not tested as a field |

No single bit moves the cold oscillator's range to where the vendor's bring-up has it (50 to 70 codes lower, Section
5.6.6.8): the largest single shift is 8 codes (`0x61.6` [7]).

**The receiver sweep again, in the state reached.** With the baseband switch, gain index 48, the synthesiser set by us
for 2472 MHz and held, and the second board's tone on 2472 MHz throughout, 6222 holding bits of the analog blocks, the
front-end page and the RF page were inverted alone. 80 change the capture: the same families as without the
synthesiser (Section 5.6.6.7): the DC codes, the gain index, the tables of `0x67`, the converter's divider. No bit of
`0x62`, `0x63`, `0x64` or `0x65` does, and nothing looks like a tone.

**Where the ladder stops.** Stage 2 is the highest stage our own cold start reaches with a reading to show for it. For
stage 3 no reading exists from the cold start: the oscillator alone is not seen on air (Table 5-35a), and the samples
show no tone. What is missing is a sign that the oscillator's output and the converters' clock reach the mixers.

NOT MEASURED: which earlier write makes `+0x06C` act. The ladder on the ESP32-C6 is in Section 6.6.13, with the two
side by side in Table 6-58. Pairs from the cold start and the pages outside the four areas are in Section 5.6.6.10.

##### 5.6.6.10 From stage 2 towards stage 3: fields, the tone call's other pages, pairs (E270)

Three experiments on what keeps the cold start at stage 2. Raw output `docs/reference/e270-*.txt`; tools
`tools/trace/e270_fields.py` (new method: every value of a register) and `tools/trace/e269_ladder.py` (parts `snap`,
`coldpairs`, `course`). All MEASURED unless marked. The cold start does not reach stage 3 here either.

**Fields, not bits.** From the cold start with our target of 2475 MHz, every value of each of the twelve registers
that hold a bit which moves the held code was written alone, the search let go and held again: 2874 values that the
registers read back. Then the registers that lower the code were written together.

**Table 5-35h: Held code against register value, cold start, target 2475 MHz** (cold code `6B`; `00` and `7F` are the ends of the range)

| Register | Codes reached by any value | What the sweep shows that single bits did not |
|---|---|---|
| `0x61.6` | `00`, `5F`, `67`, `68`, `6B`, `6F` | one number: values up to `1A` stop the search, `1D` to `6B` change nothing, `73` to `F3` give `67`, `F4` and over `5F`. After five of the low values the code does not come back |
| `0x62.2` | `00`, `5B` to `6F` | [4] clear stops the search. [3:0] is a field that acts only with [7] set: `6F` at 0 to 3 down to `5B` at `F` |
| `0x62.3`, `0x62.11` | `00`, `6B` | one bit each ([5]; [6]); no other bit acts at any value |
| `0x62.4` | `6B`, `6F` | [5] alone |
| `0x62.8` | `57` to `6B`, `7F` | [6] takes 4. [3:0] acts at two values only: `F` gives `57` to `5F`, `D` the top of the range |
| `0x62.9` | `6B` to `6F` | 4 codes at most |
| `0x63.0` | `6A` to `7F` | [1] and [4:3] raise the code only |
| `0x63.1`, `0x63.2` | `00`, `68` to `6B`, `7F` | [0] and [1] of `0x63.1` and [0] of `0x63.2` stop the search at one end or the other |
| `0x63.3` [7:2] | `00`, `09`, `6B`, `7F` | only [2] set leaves the search alive, at `09` |
| `0x6A.1` | `00`, `6B`, `7F` | [3:0] as one number: 6 and over runs, 5 and under stops; the value 6 goes to the top at eight values of [7:4], and does not come back |

The lowest code that still follows the target is `57`, with `0x62.8` [3:0] = `F`: 20 codes under the cold `6B`.
Written together, `0x61.6`, `0x62.2` and `0x62.8` (100 combinations of one value for each code a register reaches)
reach `57` and no lower: the three do not add. `0x63.3` [2] set gives `09` at 2475 MHz and `0E` at 2467.5 MHz, and
out-of-range readings with the top bit set at 2490 MHz. With `0x62.2` [7] also set it reads `13`, `0D` and the bottom of the range, `00`. INFERRED: [2] is part of the number the divider counts, not of the oscillator's range; the code
falls as it does for a higher target. NOT MEASURED: where the oscillator then is.

So no field of these twelve registers puts the cold range where the vendor's bring-up has it (50 to 70 codes lower,
Section 5.6.6.8). A count that needs no value: in blocks `0x61`, `0x62`, `0x63` and `0x6A`, 103 bits read differently
after our cold start and after the bring-up alone (40, 32, 16 and 15). INFERRED: under the bring-up the synthesiser does not run in the mode of the cold
start, in which the chip's own search picks the code; the gap is a difference of mode and not one field. Which bits
they are is not recorded here (the positions together with the cold values of Table 5-35h would give the values the
bring-up leaves).

**What differs when the tone runs.** 6906 words were read per state: the four swept areas and fourteen more pages
(Table 5-35i), each state read twice in each of two cycles. A bit counts when it differs the same way in both cycles
and is steady within each state. Only positions are recorded.

**Table 5-35i: Pages read around the vendor's tone call, and bits that differ**

| Page (published base) | Words | Tone running against stopped by `+0x104` [0] | Tone running against the bring-up alone |
|---|---|---|---|
| `SYSTEM` `0x600C0000`, `SYSCON` `0x60026000`, `RTC_IO` `0x60008400`, `APB_SARADC` `0x60040000`, `GPIO` `0x60004000`, `IO_MUX` `0x60009000`, second front-end page `0x60005000`, RF page `+0x000` to `+0x3FC`, page `0x6001D000` to `+0xFFC`, Bluetooth page `0x60011000` | 3696 | 0 | 0 |
| `RTC_CNTL` `0x60008000` | 96 | 0 | 3 |
| `SENS` `0x60008800` | 80 | 0 | 6 |
| Analog bus master `0x6000E000` | 64 | 0 | 23 |
| RF page `+0x400` to `+0xFFC` | 768 | 0 | 8, all in `+0xC48` |
| Wi-Fi MAC page `0x60033000` | 1024 | 3 and 31 (two runs; 25 of the 31 in one word, `+0x830`) | 3 |
| Front-end page `+0x000` to `+0x1FC` | 128 | 28 to 31: `+0x114` [15], `+0x118` (16 bits), `+0x11C` (11), `+0x120` (3) | 85 |
| Front-end page `+0x200` to `+0xFFC` | 896 | the same offsets again every `0x200`; in one run one more bit, at `+0x4C0` [31] | 563 |
| Analog blocks | 154 | 0 | 66 |

- The front-end page repeats every `0x200` up to `+0xFFC`: the bits that differ sit at the same offsets in each
  of the eight copies (INFERRED from that; not tested by writing).
- **Stopped against running:** nothing differs outside the front-end page and the Wi-Fi MAC page. The front-end
  words `+0x114` to `+0x120` do not hold a write: they are readings. Six bits hold a write (second run; two in the first), all on the MAC page
  (`0x60033C24` [2], [4]; `0x60033C38` [5], [10], [14], [24]). In the stopped state each was inverted and put back,
  then left inverted, with `+0x104` [0] tried after each, and last all six together: the tone does not come back.
  So what the tone call arms is not a holding bit of any of these eighteen pages. INFERRED: it is a start event
  inside the baseband, and `+0x114` to `+0x120` are its readings.
- **Running against the bring-up alone:** outside the four swept areas 43 bits differ. 16 hold a write (`RTC_CNTL`
  `+0x54` [12]; `0x6000E044` [11], [13]; `0x6000E0C4` [1], [2], [4], [5]; RF page `+0xC48`, eight bits; `0x60033C24` [4]).
  Each was inverted and put back under the running tone and under the receive test with every stage read: no change
  of level, frequency or synthesiser status, so none goes on the ladder. The 27 that do not hold a write were
  written too and say nothing.

**Pairs from the cold start.** The 22 synthesiser bits and the five stage-3 bits, 351 pairs, each inverted together:
the held code and the second board's energy reading on sixteen channels. 242 pairs end at `00` or `7F`. 162 went to
a second pass (the code with nothing, each bit and both; three rounds of energy readings). Energy three times of
three: one pair, on 2420 MHz, and ten more rounds of that pair show nothing (`-105` dBm both ways): another
transmitter, not ours. The code moves by more than the two bits alone in three pairs, all inside the target's own
number (`0x63.3` [0] with [2], `0x63.3` [0] with `0x63.4` [6], `0x62.8` [6] with `0x63.4` [6]). None of the five
stage-3 bits moves the code, alone or with any synthesiser bit. No pair gives a carrier.

**The two events against time** (`e270-s3-course.txt`, three runs each, 200 energy readings 1.3 ms apart; the
write's place in the row is good to some tens of milliseconds). `+0x104` [0] inverted: the tone is 18 dB up and then
falls to the noise within about 10 to 80 ms of the next row, before the bit is put back; one second later it is
still gone. `0x67.2` [5] inverted: 12 dB up; put back: no change within the row; one second later 17 to 19 dB over
the start.

**Where it stands.** Stage 3 is not reached. Ruled out as the cause: any one field of the twelve registers; any
pair of the 27 bits; a holding bit of the eighteen pages for what the tone call arms. Left: the synthesiser's other
mode (the 103 bits, which cannot be taken from the bring-up under the source rule and have to be found from the
cold start: groups of more than two, starting with the search-stopping bits), and the baseband's start event.

NOT MEASURED: groups of three or more from the cold start; pages not read (the UARTs, the flash controllers, the
eFuse page, the interrupt and access-control pages); analog block ids `0x60`, `0x68`, `0x6C`, `0x6E`, `0x6F`, which
do not answer; what `+0x114` to `+0x120` report; the ladder on the ESP32-C6.

##### 5.6.6.11 Every value of blocks 0x61, 0x62, 0x63 and 0x6A from the cold start: stopped at 0x61.5 (E272)

The plan was every value of every register of the four blocks, written alone on our cold start with every stage
read; then the registers that moved something written together. No register state of this chip after a vendor PHY
call is read, kept or compared in this experiment. **It did not get there.** The sweep reached `0x61.5`; sixteen
writes of that register with bit [4] set left the synthesiser dead, and it has stayed dead through every reset
available without taking the board's power away. Stage 3 is not reached, and until the board is recovered stage 2
is not either. Raw output `docs/reference/e272-s3-*.txt`, tool `tools/trace/e272_cold.py`. All MEASURED unless marked.

**The observing chain.** The second board carried `fw/poke`'s default build, which has no energy meter (command
`h` needs the other build, and nothing was flashed). The reading used instead: ESP-IDF's public receive test on
Wi-Fi channel 11 (2462 MHz) for half a second, then the number of packets of other people's Wi-Fi it saw
(`esp_phy_get_rx_result`). A carrier in or near the channel takes that number down.

**Table 5-35j: Controls for the packet count** (three rounds, `e272-s3-control.txt`)

| State of this chip | Packets in half a second |
|---|---|
| Reset | 72 to 425 (24 readings) |
| The vendor's test tone on channel 11, 20 dB below full power | 5 to 15 (12 readings) |
| The same on channel 13, 10 MHz higher | 0 to 8 |
| The same on channel 9, 10 MHz lower | 3 to 12 |
| Our cold start, target 2462 MHz, code `77` | 43 to 268 (24 readings) |

So a transmit path shows as a count of a tenth or less, 10 MHz either side of 2462 MHz, and the cold start shows
nothing: the negative control. A state is flagged when its count is under half the lowest recent count at rest, and
counts when it is low three times of three and not low three times of three with the write put back. Limits: the
reading does not give a frequency closer than the 20 MHz around the channel; how weak a carrier it still sees is NOT
MEASURED (the call's lower tone levels gave 0 packets, not more); it depends on the neighbours' traffic, which fell
to 50 to 120 packets at night.

**What was read for each value:** the held code at our targets 2475, 2490 and 2462 MHz (`6B`, `5F`, `77` cold;
"follows" when it falls as the target rises); whether the code reads one value eight times of eight; every register
of the four blocks against the cold start; the front-end words `+0x110` to `+0x124`; the packet count.

**Table 5-35k: The sweep, as far as it is valid** (`e272-s3-sweep.txt`, `e272-s3-sweep-62.8.txt`; 1552 values)

| Register | Values | What moved |
|---|---|---|
| `0x61.0` | 256 | [0] clear stops the chip (128 values; it came back each time). With [3] clear and the top bits high (30 values, `71` to `F7`) the code is 4 higher at 2475 and 2462 MHz and `0x62.6` reads `02` for `04`. At three values (`95`, `A5`, `C5`) block `0x63` reads its power-on values again in place of our target, and `0x62.12` reads `04`. No count low |
| `0x61.1`, `0x61.2` | 256 each | nothing |
| `0x61.3`, `0x61.4` | 256 each | do not hold a write; nothing. Both are readings that change by themselves from one search to the next (`0x61.4` read `41` to `4C` over the cold starts of this pass) |
| `0x61.5` | 16 valid (`00` to `0F`) | `00`, `02` to `08`, `0A` to `0F`: nothing. `01`, `09`: the chip stops and comes back. `10` to `1F`: see below |
| `0x62.8` (trial run before the sweep) | 256 | as Table 5-35h. New: with [3:0] = `F`, where the code is 12 to 20 lower, `0x62.6` reads `0F` for `04` and `0x62.12` `01` for `00`. No count low |

No value of these gives a carrier by the packet count, and none moves a bit of `+0x110` to `+0x124`.

**New readings.** `0x62.6` moves with two of the fields that move the code (`02`, `04`, `0F`), and `0x62.6` and
`0x62.7` both read `00` in the dead state below, where `0x62.7` otherwise reads `04`, `05` or `07` from search to
search. INFERRED: they report the oscillator's swing, and are a reading for stage 2 that does not need the search to
close. `0x62.7` and `0x61.4` are not steady with nothing written and cannot be compared value by value.

**The dead state** (`e272-s3-dead.txt`). `0x61.5` values `10` to `1F` stopped the chip sixteen times in a row, each
followed by a reset through the enable pin. From the next value on:

| Reading | Before | Since |
|---|---|---|
| Held code, any target | `6B` at 2475 MHz | `00` (eight cold starts of eight) |
| `0x62.6`, `0x62.7` | `04`; `04` to `07` | `00`; `00` or `01` |
| Block `0x63` after the cold start | holds our target | reads its power-on values; a write does not read back. `0x62`, `0x64`, `0x65`, `0x6A`, `0x6B` hold |
| Download mode, no firmware, Section 5.6.7.3 | code `7F`, then `4F` to `5F` | code `00`; every holding register reads its power-on value of Table 5-1 |
| The vendor's test tone (control) | packet count 5 to 15 | 86 to 98, as with the chip reset: no carrier |

Tried without effect: a reset through the enable pin (a power-on reset for registers: `RTC_CNTL_STORE0` and two
analog registers of ours read their reset values after it), one second of deep sleep, the enable pin held low for
90 s, the four power bits off for half a second. After the vendor's tone call and a reset, block `0x63` held our
write for one cold start and the code stayed `00`. Not tried: taking the board's power away. INFERRED: the cause
is not a register; an analog supply of the oscillator is latched off, or damaged. One write of [4] alone had
stopped the firmware before and a reset recovered it (Table 5-29); which of the sixteen values did this, or
whether it is their number, is NOT MEASURED. Rows of the sweep after that point (`0x61.6` to `0x6A.7`, 7,920 values) were
measured on the dead synthesiser, are not results and are not kept.

NOT MEASURED: `0x61.5` from `20`, `0x61.6` to `0x61.8` and all of blocks `0x62`, `0x63` and `0x6A` in the full
form (everything read for each value); the registers together, pairs and triples; what `+0x114` to `+0x120` report
as the synthesiser's settings change (parts `joint` and `words` of the tool are written and have not been run);
whether the board recovers when its power is taken away.

#### 5.6.7 Programming sequences

Each sequence uses only our own writes. Addresses of `RTC_CNTL_ANA_CONF` and `ANA_CONFIG` are the published ones.

##### 5.6.7.1 One analog-bus transaction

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

##### 5.6.7.2 Cold start of the radio blocks

1. Clear bits [31], [30], [28] and [27] of `RTC_CNTL_ANA_CONF` (`0x60008034`).
2. Set them. Blocks `0x62`, `0x63`, `0x64`, `0x65` and `0x6B` now answer and read their power-on values (E178).

Block `0x67` is not reset by this. A reset through the enable pin resets it.

##### 5.6.7.3 Start and hold the synthesiser loop

1. Cold start (5.6.7.2).
2. `0x63.3` |= `0x02`: the code in `0x62.5` leaves `7F` and settles in `4F`..`5F`.
3. `0x62.0` |= `0x80`: the code reads steady.

Works from download mode with no firmware (E208). Step 2 works because it raises the target by 60 MHz: write the
target as `0x63.3` [1:0], `0x63.4` and `0x63.5` (Section 5.6.3.6) and the code follows it, from about 2455 MHz up in this
state (Section 5.6.6.8). Whether the oscillator is then on the target is NOT MEASURED.

##### 5.6.7.4 Capture samples and compute their statistics

The capture engine is in the Wi-Fi MAC block (E223, E225). With a receiver running:

1. Select lanes 0 to 3 with `0x60033D90` = `0x000C2040`. Reserve the bank at `0x3FCD0000` from the heap before handing it to the engine with `0x600C101C` = 4.
2. `0x60033D5C` = `0x80000000 | n`, then the same with bit [19] set: n words are captured, at 80 per microsecond.
3. Wait for bit [18]. Clear the word and `0x600C101C`.
4. Decode [9:0] and [19:10] as signed values in the order used by `g` (Section 5.5.7). The inferred gain index is in [27:20].

`tools/trace/e246_s3.py` selects the lanes before calling `fw/poke` command `g N`. The script converts its sums to mean, deviation,
I-Q correlation and lag-1 correlation. With a third argument, `g N DIV STEP`, it also measures a narrow signal near a
given frequency (Section 5.6.8.5).

For one receive check on an S3 running `fw/poke`, run `E246_CHAN=6 python3 tools/trace/e246_s3.py PORT rx`.
It starts the vendor receive test on channel 6, reads `0x62.12` [3:2] twice and attempts one capture
for any pair of readings. Only a completed capture produces sample statistics. Completion confirms
that the engine filled the buffer. It does not establish the receiver frequency.

##### 5.6.7.5 Reach block 0x61 while the vendor receive test runs

Clear `ANA_CONFIG` [22] before the transaction of 7.1 and set it again afterwards.

##### 5.6.7.6 Cold start to a converter that delivers, no vendor PHY call

1. Clocks and power domain by ESP-IDF's open-source calls (`fw/poke` command `m`), then the cold start of 5.6.7.2.
2. `0x6002600C` |= `0x2`: the baseband runs and the capture of 5.6.7.4 returns words that are not zero.
3. `RF+0x02C` (`0x6001C02C`): bit [23] set and a gain index in [30:24]. At index 48 the samples are a steady mean with
   steps of a count or two.
4. Search the two codes of front end `+0x078` until the mean is at zero (Section 5.6.6.7).

This is as far as our own writes reach (E248): no signal from the antenna is in these samples.

#### 5.6.8 Bench verification

##### 5.6.8.1 Test setup

**Table 5-36: Setup**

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

##### 5.6.8.2 Method of the live sweep

For each bit that holds: invert it, take the median of 3 shots, restore it. If a statistic leaves the range of the
baseline (taken over 18 shots and renewed every 64 bits) by more than the width of that range, the bit is tried three
more times, each against 5 shots taken just before; it counts as a change only if the same statistic leaves its range
in all four. After each register the baseline is checked, and the chip is reset and the receive test started again if
it did not come back.

Section 5.6.12 reports a change when it exceeds one of: 1 dB of noise power, 12 counts of mean, 0.05 of I-Q correlation,
15% of the I to Q deviation ratio, 0.03 of lag-1 correlation, any change of gain index. Smaller ones are marked
`small`; the mean wanders by up to 10 counts by itself, so those are not findings.

Baseline on channel 14: gain index 76, I-Q correlation 0.00 to 0.04, lag-1 correlation 0.87 to 0.89, no railed word.
HW QUIRK: the noise deviation differed from boot to boot, between 5 and 17 counts and not always equal in I and Q
(I 12, Q 6 in one boot; 7.4 and 6.2 in the next; 16.5 and 16.5 in E244). It was steady within a boot, and every
comparison here is within one boot.

##### 5.6.8.3 Results

**Table 5-37: Sweep totals**

| Sweep | Bits tested | Change, 4 of 4 | Left the range once | No change | Firmware stops |
|---|---|---|---|---|---|
| Analog blocks at rest (couplings) | 1115 | 34 move another register | n/a | 1080 | 5, of which 4 while testing whether the bit holds |
| Analog blocks, receiver live | 1110 | 56 | 98 | 953 | 3 |
| Front-end page, receiver live | 2432 | 48 | 287 | 2097 | 0 |
| RF page below `+0x400`, receiver live | 2577 | 17 | 286 | 2274 | 0 |

Per block in Section 5.6.12.15. Registers `0x6A.4` and `0x6D.6` were not swept live: one bit of each stops the firmware
(`0x6A.4` [2], `0x6D.6` [4], found at rest) and the sweep skipped the register. About one bit in nine left the range
on its first trial and not again: that is the rate at which something else is on the channel.

**Agreement between passes.** Block `0x61` was swept after the others and is not in this count. Of the 99 bits that changed the samples in the channel 14 sweep (analog and front end),
88 exceeded the thresholds above; 84 of those did so again on channel 1, which is a busy channel here. The DC code steps
of Table 5-33 agree within 2 counts over three passes. One effect of the first sweep did not repeat and is not claimed:
`0x62.1` [6], noise up 27 dB (a burst on the channel).

**Check against published names.** `I2C_BBPLL_OR_LOCK` drops when a divider bit is inverted; `RSTB_DIV_ADC` stops the
samples; `EXT_DIG_DREG` stops the firmware; `I2C_SAR_M` is select bit 18 and `ANA_SAR_CFG2_M` routing bit 16.

##### 5.6.8.4 Not measured

- **Frequency without the vendor's bring-up.** Section 5.6.3.6 measures the carrier of a receiver the vendor library
  started. The loop of Section 5.6.3.4, started by us from a cold start, has not been measured on air: that needs a
  receive path, and Section 5.6.6.7 did not get one.
- **What switches the transmit path on.** Section 5.6.6.8: not single bits, not the groups tried, and not the contents of
  3668 words and registers of the vendor's tone state. Open: writes in order (strobes), pages not yet read, the Wi-Fi
  MAC's transmit start.
- **What switches the radio-frequency path on** from a cold start. Single bits (20877 tried), single words written whole
  (2494) and two synthesiser registers against each other (8192 cells) are done and found nothing. Not tried: the gain
  tables behind the index, more than one bit of the port at a time, the Wi-Fi MAC armed for receive by our own writes,
  and the second front-end page at `0x60005000`, which reads zero in this state.
- **Why the mean sits at one of a few levels** and moves between them on unrelated writes (Section 5.6.6.7).
- **The transmit side beyond level.** Section 5.6.4.4 has the level of a sent packet against block `0x6B`, part of `0x67`
  and the stored front-end words. The spectrum of what is sent, and the calibration loop of `+0x144`, are open: they
  need a receiver that captures samples of this board's signal.
- **Other gain indices.** The receiver sat at 76. Entries 1 to 15 of the three tables in block `0x67`, and any per-gain
  word, were therefore not exercised. Holding `+0x104` [0] inverted, which gave index 73 in E244, left it at 76 here.
  The bits of Table 5-35 that move the gain index were found last and not used for this.
- **Bit combinations and field values.** Every test inverts one bit. A field whose single bits each do little is missed.
- **Direction.** Whether an effect belongs to setting or clearing a bit is not recorded while vendor code holds the register.
- **The values the vendor's calibration arrives at**, on purpose: they have to come from our own procedure.
- **Block `0x6001D000`** against the receiver, the 137 RF words above `+0x3FC` that hold a bit, a second pass over the RF page, and the ESP32-C3.
- **Silicon other than revision v0.2**, and the core revision of this board.

##### 5.6.8.5 The two-board frequency measurement (E247)

**Table 5-38: Setup**

| Item | Value |
|---|---|
| This board | as Table 5-36, `fw/poke`: `m`, `x i`, `x r 6 0` (channel 6 unless stated) |
| Other board | ESP32-C6 devkit, revision v0.2, a hand's width away, `fw/poke`: `m`, `x i`, `x o CHAN 50`, a single tone at a Wi-Fi channel's centre, 20 dB below full power (the call's backoff, published as 0.25 dB a unit) |
| Instrument | three captures of 16380 samples at 80 MS/s. The first gives a rough offset from the lag correlations. The second and third are turned back by that frequency on the chip and summed over segments of 64 and 1024 samples (`g N DIV STEP`); the phase from one segment to the next gives the rest |
| Figure | offset = this chip's carrier minus the tone, median of 3 or 5 such measurements |
| Script | `tools/trace/e247_freq.py` |
| Date | 2026-12-29 |

**Table 5-39: Checks of the method** (10 measurements each, `docs/reference/e247-method.txt`)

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

##### 5.6.8.6 Second pass of the single-bit carrier sweep (E248)

The sweep of Table 5-24 was run a second time some hours later, same commands, with the search on the other
channels left out: a carrier that leaves the passband is reported as lost and not looked for
(`docs/reference/e248-s3-bits-pass2.txt`, compared with `tools/trace/e248_pass2.py`). MEASURED.

| Kind of row | First pass | The same in the second |
|---|---|---|
| carrier within 1 kHz, level within 2 dB | 84 | 84 |
| carrier moved and still in the passband | 17 | 17 |
| no tone in the passband | 19 | 19 |

All 120 rows repeat in kind. Of the 16 that moved by more than 1 kHz in both passes:

- **Eight agree within 1 kHz**: `0x63.4` [0], [1] and `0x63.5` [2] to [7], the low end of the frequency word.
- **`0x63.4` [2] and [3]** read 468.4 and 937.2 kHz against 474.9 and 940.3: the second pass has the binary weights
  (468.75 and 937.5), the first read 6 and 3 kHz high there, as E247 noted.
- **`0x62.1` [4] and `0x62.2` [3]**, the two unlocked carriers of Table 5-24, sit 10.09 and 3.52 MHz away against
  10.05 and 4.42: a carrier that is not locked does not come back to the same place.
- **`0x63.4` [4], [5], [6] and `0x63.0` [3]** read 20 to 73 kHz away from the first pass (1894.1, 3823.1, 7428.5 and
  7072.8 kHz against 1874.4, 3750.0, 7499.9 and 6999.7). The first pass has the binary weights. INFERRED: the last
  stage of the measure is unambiguous over 78.1 kHz only (one turn per 1024 samples), and in the second pass the
  stage before it was off by more than half of that; the baseline of the second pass itself read +5096.1 kHz against
  +5026.3 kHz in the first. The tone was 6 dB lower in the samples and the gain index 16 lower than in E247, so the
  boards did not lie as they had. The large shifts of this pass are not to be used; the kind of each row is.

The ESP32-C6's sweep (Section 6.6.4.8, 152 bits) was repeated in the same session
(`docs/reference/e248-c6-bits-pass2.txt`): all 152 rows repeat in kind, 113 with the carrier within 1 kHz, 22 moved
and 17 lost. The twelve low bits of its frequency word agree within 0.3 kHz; `0x63.4` [4], [5], [6] read 70 to 73 kHz
high, the same fault of the measure; and seven carriers that sit 14 to 19.5 MHz away with a bit of `0x63.1` or `0x63.3`
inverted come back 45 to 136 kHz from where they were.

#### 5.6.9 Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did not measure.

| Entry | Subject | Sections |
|---|---|---|
| E75 | The vendor bring-up's poll of `0x62.7` is an analog-bus read | 5.6.3.1 |
| E175 | Where the vendor bring-up acts (ESP32-C3) | 5.6.4.3, 5.6.6.2 |
| E178 | The analog bus from the host: select bits, power bits, cold start (ESP32-C3) | 5.6.2.2, 5.6.2.3, 5.6.7.2 |
| E179, E180 | Memory-mapped pages from the host; register periods | 5.6.2.2, 5.6.2.4 |
| E181, E210 | The S3 from power-on; resets that leave application state | 5.6.2.3, 5.6.5 |
| E208 | Synthesiser loop from our own writes; front-end port at rest | 5.6.3, 5.6.6.2, 5.6.7.3 |
| E209 | Block `0x67` from power-on; calibrations 2 to 4 do not answer at rest | 5.6.2.3, 5.6.4 |
| E223, E225 | The sample capture engine | 5.6.7.4 |
| E232 | What the receive path depends on | 5.6.6.4 |
| E244 | Calibration result registers against a live receiver; DC and imbalance switches | 5.6.4.3, 5.6.4.4, 5.6.6.3 |
| E246 | Two bus masters and routing; select bit of `0x61`; every bit at rest and against the receiver; correction words; states | all |
| E247 | Carrier frequency against the synthesiser registers, with an ESP32-C6 as tone source; transmit level against block `0x6B`, with the C6 as receiver | 5.6.3.6, 5.6.4.4, 5.6.8.5 |
| E248 | From our own cold start with no vendor PHY call: the baseband switch, the gain index held, what acts on the converter's samples, DC codes by our own search; no signal received. Second pass of the single-bit carrier sweep | 5.6.6.7, 5.6.7.6, 5.6.8.6 |
| E249 | Towards a carrier from our own cold start: the second board as an energy meter, the cold synthesiser against our frequency word, every bit against the vendor's tone, group searches, and the tone state's contents written into three other states; no carrier | 5.6.6.8 |
| E268 | Counts per block of bits with a known effect (Table 5-8a), from the raw files of E246, E247 and E249 | 5.6 |
| E269 | The bring-up as a ladder of stages: knock-out with every stage read, steps against levels, the sweeps again from the cold start | 5.6.6.9 |
| E270 | Towards stage 3: every value of the registers that move the cold code; what differs on eighteen pages around the tone call; pairs from the cold start; the two events against time | 5.6.6.10 |
| E272 | Every value of blocks `0x61`, `0x62`, `0x63`, `0x6A` from the cold start with every stage read, the second board counting packets: 1552 values valid, no carrier; stopped at `0x61.5`, which left the synthesiser dead | 5.6.6.11 |

#### 5.6.10 Files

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
| `tools/trace/e246_tables.py` | Writes Section 5.6.12 from the raw files |
| `docs/reference/e247-method.txt`, `e247-level.txt` | E247: checks of the two-board method |
| `docs/reference/e247-s3-bits.txt`, `e247-s3-word-bits.txt` | E247: single bits of `0x62` and `0x63` against the carrier |
| `docs/reference/e247-s3-word.txt`, `e247-s3-coarse.txt`, `e247-s3-abs.txt`, `e247-s3-n.txt` | E247: code sweeps of the frequency word and the coarse code; absolute check; the whole part |
| `docs/reference/e247-s3-tx.txt` | E247: transmit level against block `0x6B`, `0x67` and the stored front-end words |
| `tools/trace/e247_freq.py` | E247, all of it |
| `docs/reference/e248-s3-gate.txt`, `e248-s3-cold-sweep.txt` | E248: the baseband switch, lanes, and every bit after the switch alone |
| `docs/reference/e248-s3-gain-index.txt` | E248: all 128 gain indices held in turn, tone off and on |
| `docs/reference/e248-s3-index48-sweep.txt`, `e248-s3-index48-words.txt` | E248: every bit and every word at index 48 |
| `docs/reference/e248-s3-tone.txt`, `e248-s3-lo.txt`, `e248-control.txt` | E248: the tone against six cold states and against the synthesiser grid; the same tone under the vendor's receive test |
| `docs/reference/e248-s3-dc.txt` | E248: the DC code search, five cold starts |
| `docs/reference/e248-s3-bits-pass2.txt`, `e248-c6-bits-pass2.txt` | E248: second pass of the single-bit carrier sweep, this chip and the ESP32-C6 |
| `tools/trace/e248_cold.py`, `tools/trace/e248_pass2.py` | E248: the cold-start parts; the comparison of two passes |
| `tools/trace/e249_tx.py`, `e249_row.py` | E249: the group searches and controls; rows of the sixteen channels |
| `docs/reference/e249-instrument.txt`, `e249-s3-cold.txt`, `e249-s3-synth-cold.txt` | E249: what the energy meter reads; the cold start on sixteen channels; the cold synthesiser against our targets |
| `docs/reference/e249-s3-control-fe.txt`, `-ana.txt`, `-rf.txt`, `-bb.txt` | E249: every bit against the vendor's tone |
| `docs/reference/e249-s3-climb.txt`, `e249-s3-grid-a.txt` | E249: single bits and one group from the cold start |
| `docs/reference/e249-s3-rx-port.txt`, `e249-s3-idle-port.txt`, `e249-s3-idle-port14.txt`, `e249-s3-idle-tone-word.txt`, `e249-s3-rx-tone-word.txt`, `e249-s3-tone-port.txt` | E249: the groups on top of the vendor's bring-up |
| `docs/reference/e249-s3-transplant-rx.txt`, `-idle.txt`, `-cold.txt` | E249: the tone state's contents written into three other states |
| `tools/trace/e272_cold.py`, `docs/reference/e272-s3-control.txt`, `e272-s3-sweep.txt`, `e272-s3-sweep-62.8.txt`, `e272-s3-dead.txt` | E272: the packet-count control; the sweep as far as it is valid; the state the chip was left in |
| `fw/poke` | The firmware; commands `i`, `j`, `g`, and for the cold start `n`, `v` and `y`. On the ESP32-C6, built with `sdkconfig.ed`, command `h` is the energy meter of E249 |

#### 5.6.11 Glossary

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

#### 5.6.12 Every register

Written by `tools/trace/e246_tables.py` from the raw files `docs/reference/e246-s3-*.txt`. All rows MEASURED on the board of Section 5.6.8.1.

- **Power-on**: read in download mode straight after a reset through the UART bridge, the four analog power bits set by us.
- **Holds**: mask of the bits that read back inverted after being written inverted, one at a time.
- **At rest**: other registers that read differently (3 of 3) with the bit inverted, firmware running, no vendor radio call.
- **Receiver live**: what the received samples do with the bit inverted alone while the vendor receive test runs on Wi-Fi channel 14
  (4 of 4 against a baseline taken just before). No entry means no change that repeated. `small` means a statistic left its range by less than the thresholds of Section 5.6.8.2.
  `(channel 14 only)`: the re-run on channel 1 showed no change of the same kind and sign. Block `0x61` and the RF page were not re-run.

##### 5.6.12.1 Analog block 0x61, 9 registers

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

##### 5.6.12.2 Analog block 0x62, 13 registers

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

##### 5.6.12.3 Analog block 0x63, 6 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `37` | `FF` |  |  | [4] noise +1.4 dB (channel 14 only) |
| 1 | `A3` | `FF` |  | [1] moves 62.12, 62.6 |  |
| 2 | `00` | `FF` |  | [0] moves 62.12 |  |
| 3 | `29` | `DF` |  | [2] moves 62.12; [4] moves 62.12; [7:6] moves 62.12 | [4] noise +1.4 dB (channel 14 only); [5] noise +3.3 dB (channel 14 only) |
| 4 | `66` | `FF` |  |  | [5] small (rho4) |
| 5 | `66` | `FF` |  |  |  |

##### 5.6.12.4 Analog block 0x64, 11 registers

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

##### 5.6.12.5 Analog block 0x65, 3 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `63` | `FF` |  |  | [1] noise +1.1 dB, DC I +5 Q -38; [2] noise -14.7 dB, DC I +25 Q +4, I/Q balance 1.08 to 0.78, spectrum (lag-1 -0.33); [3] noise +4.1 dB, DC I +7 Q -35; [4] gain index +4, noise +5.9 dB, DC I +39 Q -24, spectrum (lag-1 -0.04); [5] noise -19.3 dB, DC I +24 Q +11, I/Q balance 0.55 to 0.75, spectrum (lag-1 -0.36); [6] noise -1.7 dB, DC I -8 Q -36, I-Q correlation -0.15 |
| 1 | `88` | `FF` |  |  | [7] small (mI) |
| 2 | `10` | `FF` |  |  |  |

##### 5.6.12.6 Analog block 0x66, 11 registers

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

##### 5.6.12.7 Analog block 0x67, 57 registers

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

##### 5.6.12.8 Analog block 0x69, 9 registers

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

##### 5.6.12.9 Analog block 0x6A, 8 registers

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

##### 5.6.12.10 Analog block 0x6B, 12 registers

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

##### 5.6.12.11 Analog block 0x6D, 15 registers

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

##### 5.6.12.12 Front end, `0x60006000`, 86 words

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

##### 5.6.12.13 RF block, `0x6001C000`, 234 words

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

##### 5.6.12.14 Block at `0x6001D000`, 37 words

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

##### 5.6.12.15 Sweep totals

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

### 5.7 Open items

Everything in the open items of the C3, and also:

- the C3 pages from power-on, for a clean word-by-word comparison;
- whether the synthesiser code the loop holds (Section 5.2.3, E208) is right for a channel, from our own cold start: the frequency word and the coarse code are measured with the vendor's start (Section 5.6.3.6);
- the items listed as not measured in Section 5.6.8;
- a capture of a signal of known frequency (Section 5.5.6);
- the receive path on without the vendor library: the digital side, the converter and the DC codes come up from our own writes (`WIFI_BB_CFG` [1], `RF+0x02C`, `+0x078`; Section 5.6.6.7, E248); the radio-frequency path in front of the converter does not yet;
- a carrier from our own cold start: the synthesiser follows our frequency word, and nothing is sent; the contents of the vendor's tone state do not make a tone in any other state, so the search goes on over writes in order (Section 5.6.6.8, E249).

## 6. ESP32-C6

### 6.1 Access and power conditions

#### 6.1.1 Measurement conditions

The analog blocks were read with the board as its own application had left it. No analog register values are listed,
because the content of a block after a vendor library has run is not a property of the chip. All accesses were reads,
except writes to the clock and select words of the analog-I2C master, which were restored afterwards.

> [!NOTE]
> The analog block defaults were measured later, after a reset (E245): Section 6.6.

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
> Later tests (E262 and E263) place parts A to C in the baseband. The Bluetooth MAC at `0x600A1000` handles packet commands and events. See the [C6 Bluetooth manual](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/chips/esp32c6.md).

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

In E264 the C6 stored frames with `+0x080` set to `0x80000001` and the vendor receive test running on channel 6. The C5 heard all 15 probe requests from the C6. It heard none in either control test.

#### 6.5.4 Writable bits

318 words are writable. Every other word of the 4 KB block accepts nothing.

The register list is Table A-4 in Appendix A.

### 6.6 Analog side: analog bus, power bits, nine analog blocks and the synthesiser

This section covers E243, E245, E247, E249, E268 and E271. It supersedes the notes of Sections 6.1.1 and 6.2 that say the analog defaults are not measured.

**Table 6-9a: The analog side in plain words.** One row per block. MEASURED means the role follows from an effect
measured on air; PUBLISHED that ESP-IDF names it; GUESS that it is our reading of the evidence. The last three columns
count the block's writable bits: those with an effect in at least one on-air test (this chip's receiver, E268 and
E271; its transmitted tone's frequency and level, E247, E268 and E271), those tested with none, and those not written
at all. The tests ran on top of the vendor's bring-up, one bit at a time (Sections 6.6.12 and 6.6.13). For blocks
`0x61`, `0x66`, `0x69`, `0x6A` and `0x6D` only E271 counts: before it their writes did not land (Section 6.6.13).
Counted by `tools/trace/e268_tables.py`.

| Block | What it does | How sure | Evidence | Effect | None seen in the state tested | Not written |
|---|---|---|---|---|---|---|
| `0x62` | Synthesiser: the oscillator. Its enable, its coarse tuning code, the search that finds the code | MEASURED | carrier vanishes without the enable and moves 1.6 MHz a code (6.6.4.2, 6.6.4.8); 5 bits take a received tone away (6.6.12) | 10 | 86 | 0 |
| `0x63` | Synthesiser: the divider that sets the frequency. A 16-bit fraction in units of 60 MHz | MEASURED | every bit of the word moves the carrier by its binary weight (6.6.4.8) | 28 | 28 | 0 |
| `0x6B` | Transmit amplifier chain: gain and bias | MEASURED that it is transmit only; GUESS which stage | 6 bits move the transmitted tone by 2 dB or more (12 by 1.2 dB), none changes what the receiver reads; power bit named `XPD_TXRF_I2C` (6.6.5, 6.6.12) | 6 | 98 | 0 |
| `0x67` | A table of 32 bytes with mode bits for both paths | GUESS | `0x67.2` [5] takes the received signal away entirely, `0x67.24` [5] and `0x67.25` [5] cost it 8 to 22 dB, `0x67.0` [6] costs the transmitted tone 10 dB; 252 bits show nothing (6.6.5, 6.6.12) | 4 | 252 | 0 |
| `0x6A` | Bias | PUBLISHED; MEASURED that it feeds the synthesiser and the receive chain | `regi2c_bias.h`; one bit makes block `0x63` stop answering at rest (6.6.2.7) and takes the tone away; four bits cost the receiver 18 to 46 dB (6.6.13); four bits are published as a supply's code and were not written | 5 | 23 | 4 |
| `0x61` | Low-power bias and the brown-out detector | PUBLISHED; MEASURED that the radio needs it | `regi2c_lp_bias.h`, `regi2c_brownout.h`; one bit makes blocks `0x63` and `0x6A` stop answering (6.6.2.7); one takes both signals away, one changes the tone's level, two move the carrier by 1.4 and 3.5 kHz (6.6.13); three bits end the connection | 4 | 57 | 3 |
| `0x66` | System PLL: the clock of the digital side | PUBLISHED; MEASURED that the receiver depends on it | `regi2c_bbpll.h`; three bits cost the receiver 26 to 73 dB, none changes the tone (6.6.13) | 3 | 69 | 0 |
| `0x69` | SAR converter (the ADC pins) and temperature sensor. Not part of the radio | PUBLISHED | `regi2c_saradc.h`; no bit acts on the receiver or the tone (6.6.13) | 0 | 64 | 0 |
| `0x6D` | Regulators of the digital supplies | PUBLISHED | `regi2c_dig_reg.h`; no bit acts on the receiver or the tone (6.6.13); 26 bits are voltage codes and switches and were not written | 0 | 70 | 26 |
| all nine | | | | 60 | 747 | 33 |
| Receive amplifier, mixer, filter and the converters | On the ESP32-S3 these are blocks `0x64` and `0x65`. On this chip those ids do not answer (6.6.2.1) | not found | where this chip keeps them is not known; its memory-mapped front end is not mapped | | | |
| The 40 MHz crystal | Reference of both PLLs | GUESS | `0x61.7` [2:0] move the carrier by 0.6 to 3.5 kHz with the synthesiser's registers unchanged (6.6.13); not confirmed as a crystal trim | | | |

"None seen" is a statement about one state: this chip's radio already running after the vendor's bring-up, one bit at
a time. It is not "does nothing". The sweep repeated from a cold start finds bits that act only there, and bits
that act only under the bring-up (Table 6-57; for the ESP32-S3, Table 5-35g). A bit can also act only together with
another, and the receiver test has a blind spot of its own (Section 6.6.12).

#### 6.6.1 Overview and scope

This section describes the analog side of the ESP32-C6 as far as it has been measured from the register side: the
internal bus that reaches the analog blocks, the power bits that switch them, every register of the nine blocks that
answer, and the search that tunes the radio's synthesiser. The vendor publishes names for five of the nine blocks and
for a part of their registers. It publishes nothing for the four blocks of the radio (0x62, 0x63, 0x67, 0x6B).

All but two sections were done from a host computer with the chip in download mode: no firmware ran, and nothing was
written to flash. That is also their limit: they say what each register holds and what follows it inside the chip,
not what it does to a carrier. Sections 6.6.4.8 and 6.6.5 add that for the synthesiser and for block 0x6B. For those the
chip ran firmware with the vendor's bring-up, sent a tone, and a second board measured its frequency and level (E247).

To start: Section 6.6.6.6 is a complete program that brings up the bus, powers the blocks, runs a synthesiser search and
forces a code. Section 6.6.11 lists every register.

##### 6.6.1.1 Status summary

**Table 6-10: What has been measured**

| Subject | Result | Section | Confidence |
|---|---|---|---|
| Analog bus from the host | Answers on every connection with three clock writes | 6.6.2.3, 6.6.6.1 | MEASURED |
| Which power bit switches which block | All six bits of `PMU_RF_PWC` [31:26], nine blocks | 6.6.2.5 | MEASURED |
| Block 0x69 needs its power before its reset is released | Its registers read their reset values only in that order, 20 of 20 against 0 of 12 | 6.6.2.5 | MEASURED |
| Blocks 0x64 and 0x65 | No answer under any of 32 power settings, 2 masters, 24 select bits | 6.6.2.1 | MEASURED |
| Register map of nine blocks | 144 registers read; 807 bits hold a write, in 105 registers | 6.6.11 | MEASURED |
| Reset values | Every one of the 105 writable registers returns to the same value after a reset | 6.6.2.6 | MEASURED |
| What follows each writable bit at rest | 807 bits inverted alone, 153 observers | 6.6.11 | MEASURED |
| Two bits that make other blocks stop answering | `0x61.0` [0] and `0x6A.2` [3] | 6.6.2.7 | MEASURED |
| Synthesiser enable | `0x62.0` [5], with a start condition on bits [7:6] | 6.6.4.2 | MEASURED |
| Synthesiser search | Started by our own writes; result in `0x62.5`; 200 runs | 6.6.4.4 | MEASURED |
| What sets the search result | A 4-bit field of `0x63.3` moves it over the whole range | 6.6.4.5 | MEASURED |
| Carrier frequency against the registers | 60 MHz x (N + word / 65536), word in `0x63.4` and `0x63.5`; N = 40 below 2460 MHz; coarse code `0x62.1`; loop holds over 42 MHz | 6.6.4.8 | MEASURED (with the vendor's bring-up running) |
| Blocks 0x6B and 0x67 against a transmitted tone | 12 bits of 0x6B and 2 of 0x67 change its level; none its frequency | 6.6.5 | MEASURED (with the vendor's bring-up running) |
| A carrier from our own writes alone | none seen between 2401 and 2423 MHz after a cold start and one search; the rest of the band not looked at (Section 6.6.7.3, E249) | 6.6.7.3 | MEASURED (negative) |
| Every writable bit against this chip's receiver | 18 of 807 change its energy reading (10 in E268, where five blocks were not written; 8 more in E271); the frequency word cannot show in this test | 6.6.12, 6.6.13 | MEASURED (with the vendor's bring-up running) |
| Blocks 0x61, 0x66, 0x69, 0x6A, 0x6D against a transmitted tone | E268's 295 bits were not written. E271: 5 bits act at 1 kHz or two index steps, 2 stop the chip, none of 0x66, 0x69, 0x6D | 6.6.13 | MEASURED (with the vendor's bring-up running) |
| The bring-up as a ladder of stages | 71 of 807 bits placed on five stages; the cold start reaches stage 2 by the search's code only | 6.6.13 | MEASURED |
| Bits that act in one state only | Table 6-57: four act only from the cold start, the frequency word and coarse code only under the bring-up | 6.6.13 | MEASURED |
| Order among bits that take a signal away | none: 810 ordered pairs, the signal returned every time | 6.6.13 | MEASURED |
| `0x67.2` [5] | an event: the tone's level stays changed after it is put back; no holding bit restores it twice | 6.6.13 | MEASURED |
| The channel's integer part; received samples | none | n/a | NOT MEASURED |

##### 6.6.1.2 What this section does not replace

> [!WARNING]
> A radio that works still needs the vendor's PHY bring-up (`esp_phy_enable()`, in a closed library). This section
> opens the registers that bring-up writes to. It does not yet give the values a working radio needs, and the project
> does not copy them: a value that vendor code wrote is the vendor's choice, not a property of the chip.

**Table 6-11: What is and is not recorded here**

| Kind of value | Recorded | Reason |
|---|---|---|
| A register's value after a reset, where the reset was shown to restore it | yes | A property of the chip (Section 6.6.2.6) |
| What the chip does after one of our own writes | yes | Our own measurement |
| A status register's reading in download mode | yes, marked "status" | Produced by the chip, not written by anyone |
| Any value read after an application or the vendor's bring-up ran | no | The vendor's choice |

The mask ROM runs before download mode and is vendor code. Whether it writes an analog register was not measured. The
reset values of three blocks published for both chips (0x66, 0x69, 0x6D) agree with those read on the ESP32-S3
straight after power-on in all but two writable registers (Section 6.6.3.2), so they are taken as the chip's own.

##### 6.6.1.3 Conventions

- **Register names.** An analog register is written block, a dot, and the register number in decimal: `0x62.5` is
  register 5 of block 0x62. Names in capitals (`PMU_RF_PWC`, `I2C_ANA_MST_ANA_CONF1`, `IR_RESETB`) are the vendor's
  published names, from ESP-IDF v5.4.4. Words such as "synthesiser" for a block without a published name are this
  project's reading of its behaviour.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Register contents are two hexadecimal digits in code type (`a4`). Addresses and masks carry a `0x` prefix.
- **Cold start.** `PMU_RF_PWC` bits [31:26] cleared, then bits [31:27] set, then bit [26] set (Section 6.6.6.3). Most
  measurements begin with one.
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 6-12: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 6.6.7.1 |
| PUBLISHED | Taken from a published ESP-IDF header or source file, named where it is used |
| INFERRED | Concluded from measurements or from published names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour that a reader would not expect |

#### 6.6.2 System integration

##### 6.6.2.1 Blocks

The analog blocks are not memory mapped. A small bus master in the modem's low-power domain reaches them: each block
has an 8-bit id, 8-bit registers, and one select bit in the master.

**Table 6-13: Analog blocks**

| Block | Select bit | Power bit of `PMU_RF_PWC` | Registers in use | Writable registers | Published name | Subject |
|---|---|---|---|---|---|---|
| 0x61 | [8] | none (always on) | 0 to 10 | 8 | `I2C_ULP`, `I2C_BOD` | Low-power bias calibration, brown-out detector |
| 0x62 | [5] | [31] | 0 to 18 | 12 | none | Synthesiser (Section 6.6.4) |
| 0x63 | [4] | [31] | 0 to 6 | 7 | none | Synthesiser (Section 6.6.4) |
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

##### 6.6.2.2 Memory map

**Table 6-14: Addresses used in this section**

| Address | Name | Contents | Confidence |
|---|---|---|---|
| `0x600AF010` | `MODEM_LPCON_I2C_MST_CLK_CONF` | [0] `CLK_I2C_MST_SEL_160M`, the master's clock select | PUBLISHED; effect MEASURED |
| `0x600AF018` | `MODEM_LPCON_CLK_CONF` | [2] `CLK_I2C_MST_EN`, the master's clock enable | PUBLISHED; effect MEASURED |
| `0x600AF01C` | `MODEM_LPCON_CLK_CONF_FORCE_ON` | [2] `CLK_I2C_MST_FO`, the master's clock forced on | PUBLISHED; effect MEASURED |
| `0x600AF024` | `MODEM_LPCON_RST_CONF` | [2] `RST_I2C_MST`, the master's reset | PUBLISHED; effect MEASURED |
| `0x600AF800` | `I2C_ANA_MST_I2C0_CTRL` | Command word of the first master. Nothing answers on it | MEASURED |
| `0x600AF804` | `I2C_ANA_MST_I2C1_CTRL` | Command word of the second master. Every block answers here | MEASURED |
| `0x600AF818` | `I2C_ANA_MST_ANA_CONF0` | [23:0] hold a write; [31:24] read only, status (Table 6-15) | MEASURED |
| `0x600AF81C` | `I2C_ANA_MST_ANA_CONF1` | Block select: all ones in [23:0] with the block's bit clear | PUBLISHED; MEASURED |
| `0x600AF820` | `I2C_ANA_MST_ANA_CONF2` | Reads `0x00000004`. Published code reads a master select from it | PUBLISHED; not written here |
| `0x600B0154` | `PMU_RF_PWC` | [31:26] power and reset bits of the radio's analog blocks (Table 6-17) | PUBLISHED; effect MEASURED |

**Table 6-15: Status bits of `I2C_ANA_MST_ANA_CONF0`**

| Bit | Reads | What moves it | Confidence |
|---|---|---|---|
| [24] | 1 | Nothing tried. Published as `I2C_MST_BBPLL_CAL_DONE` | PUBLISHED name; value MEASURED |
| [27] | 1 with the synthesiser enabled, 0 otherwise | Power bit [31] and `0x62.0` [6:5] (Section 6.6.4.2). No other bit of 0x62 or 0x63 | MEASURED |
| [29] | 1 | Nothing tried moved it: no power bit, no analog bit | MEASURED |
| [31:30], [28], [26:25] | 0 | Nothing tried moved them | MEASURED |

At rest the word reads `0x2900E408` with the radio blocks powered and `0x2100E408` without. Bits [2] and [3] are
published as the stop and start of the PLL's calibration (Section 6.6.3.2).

##### 6.6.2.3 Clock and reset of the bus master

**Table 6-16: What the master needs before the first transaction**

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

##### 6.6.2.4 A transaction

1. Write `I2C_ANA_MST_ANA_CONF1` = `0x00FFFFFF` with the block's select bit clear.
2. Write `I2C_ANA_MST_I2C1_CTRL` = block id | register << 8 for a read, and | data << 16 | 1 << 24 for a write.
3. Read `I2C_ANA_MST_I2C1_CTRL` until bit [25] reads 0. For a read, the byte is in [23:16].

The word layout is PUBLISHED (the same source file); that the second master is the one that answers, and that a read
needs no flag, are MEASURED. From the host one transaction takes two to three serial exchanges.

##### 6.6.2.5 Power bits

**Table 6-17: `PMU_RF_PWC` (`0x600B0154`), bits [31:26]**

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

**Table 6-18: Block 0x69 against the order of bits [27] and [26]** (4 runs each, MEASURED)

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

##### 6.6.2.6 What a reset restores

A reset through the board's UART bridge (the EN pin) returns every writable analog register to one value.

**Table 6-19: Reset test** (one run, MEASURED)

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

So the reset values of Section 6.6.11 are the chip's, whatever ran before the reset. Blocks 0x62, 0x63, 0x69 and 0x6B
are also restored by their power bits alone. Three connections in a row read the same value in every register
except the status registers `0x61.4` (`52`, `53`) and `0x61.9` (`54`, `55`).

In the supply, PLL and bias blocks only one bit per register was changed for this test, so as not to move a supply
far. A reset that restores one bit of a register is taken to restore the register (INFERRED).

##### 6.6.2.7 Blocks that depend on other blocks

> [!WARNING]
> **HW QUIRK.** Two bits outside the synthesiser make blocks stop answering: every register of the block reads `ff`
> while the bit is in that state, and writes to the block are lost.

**Table 6-20: Bits that stop a block answering** (3 of 3 each, MEASURED)

| Bit | State | Blocks that read `ff` | Also |
|---|---|---|---|
| `0x61.0` [0], published `IR_RESETB` | 0 | 0x63, 0x6A | `0x61.3` reads `40`, `0x61.4` `80`, `0x62.12` `08`, `0x66.8` `50` |
| `0x6A.2` [3] | 0 | 0x63 | `0x62.12` reads `08` |

Both blocks answer again when the bit is set. INFERRED: block 0x61 produces a bias that 0x6A and 0x63 need, and
`0x6A.2` [3] gates what 0x6A passes on to the synthesiser.

**Table 6-21: Other couplings between blocks** (3 of 3 each, MEASURED)

| Bit | State | What follows |
|---|---|---|
| `0x61.8` [5] | 0 | `0x62.12` reads `04`; afterwards `0x6B.14` reads `00` until the next cold start |
| `0x6A.0` [7] | 1 | `0x62.12` reads `04` |
| `0x6A.2` [4] | 0 | `0x62.12` reads `05` or `01` |
| `0x62.0` [5] | 0 | `I2C_ANA_MST_ANA_CONF0` [27] reads 0 |

`0x62.12` is the synthesiser's status register (Section 6.6.4.3). No bit of 0x66, 0x67, 0x69, 0x6B or 0x6D moved a
register of another block.

##### 6.6.2.8 Writes that end the connection

Five writes ended the serial connection to the chip. A reset brought it back each time, with every register at its
reset value.

**Table 6-22: Writes that end the connection** (MEASURED)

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

#### 6.6.3 Always-on blocks

These five answer with every power bit clear. Their registers are listed in Section 6.6.11 with the published field
names. This section holds what was measured beyond the table.

##### 6.6.3.1 Block 0x61: low-power bias and brown-out detector

Published names: `regi2c_lp_bias.h` (`I2C_ULP`) and `regi2c_brownout.h` (`I2C_BOD`).

**Table 6-23: The calibration of block 0x61** (MEASURED)

| Step | Observed | Runs |
|---|---|---|
| At rest | `0x61.3` = `49`: `O_DONE_FLAG` [0] and `BG_O_DONE_FLAG` [3] set, and bit [6]. `0x61.4` (`OCODE`) steady | 100 reads |
| `0x61.0` [0] (`IR_RESETB`) cleared | `0x61.3` = `40`, `0x61.4` = `80`; blocks 0x63 and 0x6A read `ff` | 20 of 20 |
| Set again | Done flags back and a new `OCODE` at the first read, 27 ms later | 20 of 20 |
| `OCODE` after that | `52` 7 times, `53` 11 times, `54` twice | 20 |
| `0x61.0` [1] cleared and set again | `OCODE` reads `91` afterwards; `8d`, `8e`, `90`, `91` after four runs of the register map, which inverts that bit | 1; 4 |
| `0x61.5` [6] (`IR_FORCE_CODE`) set, `0x61.6` (`EXT_CODE`) `00` to `e0` | `OCODE` does not change | 5 values |

`OCODE` is the result of a calibration that runs by itself when the block leaves reset, and it differs by a few
counts from run to run. A forced code does not show in `OCODE`; what it does was not measured, apart from Table 6-22.
`0x61.9` is a second read-only register (`54` to `56`); `0x61.7` [5] cleared makes it read `20`.

##### 6.6.3.2 Block 0x66: the system PLL

Published names: `regi2c_bbpll.h`. Reset values `18 25 50 08 63 80 63`, `0x66.9` = `96`, `0x66.10` = `03`. The
ESP32-S3 reads the same after power-on except `0x66.4` (`6b`) and `0x66.9` (`92`) (E178).

**Table 6-24: The PLL's status register `0x66.8`** (MEASURED)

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

##### 6.6.3.3 Block 0x6A: bias

Published: one field, `DREG_1P1_PVT` in `0x6A.1` [3:0] (`regi2c_bias.h`), not written here. Reset values
`77 77 1a 07`. Three of its bits reach the synthesiser (Tables 2-8 and 2-9).

##### 6.6.3.4 Block 0x6D: digital regulators

Published names: `regi2c_dig_reg.h`. Reset values `f0 04 80 04 98 18 98 18 1f 0f`, `0x6D.13` = `4e`, `0x6D.14` =
`80`: the same as the ESP32-S3 after power-on in every writable register (E178).

Thirty bits of this block and of `0x6A.1` are published as a regulator's voltage code or its power switch. They were
not written (Section 6.6.11, "not written (supply)"). Every other bit holds a write. `0x6D.11` and `0x6D.12` are status:
`04` and `16` after a reset, `05` and `00` after `0x6D.9` was written and restored.

##### 6.6.3.5 Block 0x67: a table

Thirty-two registers that each hold all eight bits. Reset values: `00 00 2a f4`, sixteen times `10`, twelve times
`1e`. No register of any block follows any of its 256 bits at rest (MEASURED). On the ESP32-S3 the same block is
written by the bring-up in the stretch that follows the first synthesiser calibration
(`docs/open-phy-calibration.md`). What reads the table, and when, is NOT MEASURED.

##### 6.6.3.6 Block 0x69: SAR ADC

Published names: `regi2c_saradc.h`. Reset values `00 60 11 00 60 11 2f 00`, the same as the ESP32-S3. All 64 bits
hold; nothing follows them at rest. Power and reset order: Section 6.6.2.5. The published
`regi2c_ctrl_ll_i2c_saradc_enable()` sets two more bits (`ANA_I2C_SAR_FORCE_PD` clear, `ANA_I2C_SAR_FORCE_PU` set);
the block answered the same with and without them (scratch run, 4 combinations, not in the raw files).

#### 6.6.4 Synthesiser blocks 0x62 and 0x63

Both are powered by `PMU_RF_PWC` [31], published as `XPD_PLL_I2C`, and both carry the ids the ESP32-C3 and ESP32-S3
use for the radio's synthesiser. The role names below are this project's.

##### 6.6.4.1 Registers

**Table 6-25: Block 0x62**

| Register | Reset | Access | Role | Confidence |
|---|---|---|---|---|
| `0x62.0` | `70` | R/W | Enable and search trigger (4.2, 4.4) | MEASURED |
| `0x62.1` | `00` | R/W | No effect seen at rest or on the search (16 values). With a carrier running: the oscillator's coarse code (6.6.4.8) | MEASURED |
| `0x62.2` | `18` | R/W | Forced code A: [7] enable, [3:0] code (6.6.4.6) | MEASURED |
| `0x62.3` | `61` | R/W | [6] must be 1 for a code; [1] lowers the search result (6.6.4.5) | MEASURED |
| `0x62.4` | `2c` | R/W | [5] cleared: `0x62.12` reads `02`. No effect on the search | MEASURED |
| `0x62.5` | `a4` | RO | The code in use | MEASURED; role INFERRED |
| `0x62.6` | `0c` | RO | Shows forced code A; `08` when disabled | MEASURED |
| `0x62.7` | `03` | RO | Status (6.6.4.3) | MEASURED |
| `0x62.8` to `0x62.10` | `80 f0 a0` | R/W | No effect seen at rest or on the search | MEASURED |
| `0x62.11` | `24` | R/W | [6] set: code `00`, no search | MEASURED |
| `0x62.12` | `00` | RO | Status (6.6.4.3) | MEASURED |
| `0x62.13` | `00` | RO | Read `00` in every run | MEASURED |
| `0x62.14` | `85` | RO | Shows forced code B | MEASURED |
| `0x62.15` | `30` | R/W | Forced code B: [6:5] mode, [4:0] code. [6:5] = 00: no search | MEASURED |
| `0x62.16` | `07` | R/W | [0] cleared: `0x62.17` reads `00` | MEASURED |
| `0x62.17` | `ff` | RO | Shows forced code C; `20` when disabled | MEASURED |
| `0x62.18` | `60` | R/W | Forced code C: [6] cleared, [5:0] code | MEASURED |
| `0x62.19` to `0x62.31` | `00` | none | Hold nothing | MEASURED |

**Table 6-26: Block 0x63**

| Register | Reset | Access | Role | Confidence |
|---|---|---|---|---|
| `0x63.0` | `5b` | R/W | [1] must be 1 for a code; [3:2] other than `10`: some searches end on `be` | MEASURED |
| `0x63.1` | `ab` | R/W | [0] cleared: the search gives `5f`. [1:0] = `01`: code `00` | MEASURED |
| `0x63.2` | `00` | R/W | [0] set: code `00` | MEASURED |
| `0x63.3` | `08` | R/W | [7:4] must be 0 for a code; [3:0] sets the search result (6.6.4.5) | MEASURED |
| `0x63.4` | `dd` | R/W | Moves `0x62.12` at rest. Search: `be` or `b8` once each in 32 runs. High byte of the frequency word, 234.375 kHz a step (6.6.4.8) | MEASURED |
| `0x63.5` | `dd` | R/W | Low byte of the frequency word, 915.5 Hz a step (6.6.4.8) | MEASURED |
| `0x63.6` | `07` | R/W | No effect seen, at rest, on the search or on a running carrier | MEASURED |
| `0x63.7` | `00` | none | Holds nothing | MEASURED |

##### 6.6.4.2 Enable

`0x62.0` [5] is the enable. When it is clear the synthesiser is off, whatever the other bits are.

**Table 6-27: Disabled and enabled readings**

| Register | Disabled | Enabled, at rest |
|---|---|---|
| `0x62.5` | `00` | `a4` (now and then `a3`) |
| `0x62.6` | `08` | `0c` |
| `0x62.7` | `04` | `03` |
| `0x62.12` | `09` | `00` |
| `0x62.17` | `20` | `ff` |
| `I2C_ANA_MST_ANA_CONF0` [27] | 0 | 1 |

**Table 6-28: `0x62.0` bits [7:5], from three starting states** (3 runs each after a cold start, 72 runs, MEASURED)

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

##### 6.6.4.3 Status registers

**Table 6-29: `0x62.12`** (MEASURED)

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

**Table 6-30: `0x62.7`** (MEASURED)

| Reads | When |
|---|---|
| `03` | Enabled, at rest and after a search (200 of 200) |
| `04` | Disabled |
| `07` | `0x62.11` [6] set |
| `00`, `01` | Half enabled (`0x62.0` = `b0`) |

##### 6.6.4.4 The search

Writing `0x62.0` from a value with bit [5] clear to `e0` starts a search. The result is in `0x62.5` at the first read
afterwards and stays there.

**Table 6-31: Conditions for a search** (MEASURED)

| Condition | Evidence |
|---|---|
| The value before has bit [5] clear | 16 of 16 such values searched, 3 runs each; 16 of 16 values with bit [5] set did not (`a4`) |
| The value written is `e0`: bits [7:5] = `111`, bits [4:0] = 0 | `e1` to `e7`: `a4`, 6 of 6 each. `e8`, `f0`, `f8`: `a4` (E243) |
| `0x62.15` [6:5] is not `00` | 64 values with `00`: `a4` or `a5`. 192 others: a search |
| `0x62.3` [6], `0x63.0` [1] set; `0x63.1` [1:0] = `11`; `0x63.2` [0], `0x62.11` [6], `0x63.3` [7:4] clear | Otherwise the code reads `00` or `5f` (6.6.4.5) |

**Table 6-32: The search with reset values**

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

##### 6.6.4.5 What sets the result

Each row is a search after a cold start with one register changed. Registers not listed did not move the result: 16
values of each, two searches per value (`0x62.1`, `0x62.2`, `0x62.4`, `0x62.8`, `0x62.9`, `0x62.10`, `0x62.16`,
`0x62.18`, `0x63.5`, `0x63.6`).

**Table 6-33: `0x63.3` [3:0], with [7:4] = 0** (2 searches per value, MEASURED)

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

**Table 6-34: Other bits that move the result** (MEASURED)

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

**Table 6-35: Two changes together** (4 searches each, MEASURED)

| Change | Alone | With `0x63.3` [1] | With `0x63.3` [2] | With `0x63.1` [0] cleared |
|---|---|---|---|---|
| `0x63.3` [1] set | `6f` | n/a | `17` | `5f` |
| `0x63.3` [2] set | `40` | `17` | n/a | `5f` |
| `0x62.3` [1] set | `7a` to `7d` | `65` to `6a` | `3e` to `42` | `5f` |
| `0x62.15` [5] cleared | `a4`, `a5` | `6f` | `40` | `5f` |

`0x62.3` [1] lowers the result by 5 to 10 wherever the `0x63.3` field puts it. `0x63.1` [0] cleared gives `5f`
against everything: INFERRED, a fixed code and not a search result.

##### 6.6.4.6 Forced codes

**Table 6-36: Three forced codes** (every value, MEASURED, E243)

| Write | Read back in | Otherwise reads |
|---|---|---|
| `0x62.2` [7] set, code in [3:0] | `0x62.6` [3:0]; `0x62.6` keeps the last one when [7] is cleared. `0x62.12` reads `05` meanwhile | `0c` |
| `0x62.15` [6:5] not `01`, code in [4:0] | `0x62.14` [4:0] | `85` |
| `0x62.18` [6] cleared, code in [5:0] | `0x62.17` [5:0] | `ff` |

`0x62.16` [0] cleared makes `0x62.17` read `00`. What each code tunes is NOT MEASURED. The ESP32-S31 has the same
three and a fourth in `0x62.19` (E188).

##### 6.6.4.7 Not measured

- A carrier from the search of Section 6.6.4.4, so whether its result is right for a channel. With the vendor's bring-up
  the carrier and the frequency word are measured (Section 6.6.4.8).
- The search with the vendor's bring-up values in the other registers. Those values are not recorded by this project.
- Why the result is one of three codes, and what the low four bits of the code are.
- `0x63.3` [3:0] at rest, beyond `0x62.12` reading `08`.

##### 6.6.4.8 Frequency, measured with a second board (E247)

For this section the chip ran firmware (`fw/poke`): the vendor PHY library was started by ESP-IDF's public RF test
call and sent a single tone on a Wi-Fi channel, 20 dB below full power. An ESP32-S3 a hand's width away received it with
its own receive test and its sample capture, which gives the tone's distance from the S3's carrier to a fraction of a
kHz (method and its checks: E247 in the measurement record, `docs/reference/e247-method.txt`). Each register of `0x62`
and `0x63` was then written by us through the bus of Section 6.6.2.4, from firmware, with the tone running. A carrier that
left the S3's passband was looked for by moving the S3 through Wi-Fi channels 1 to 14. Every figure is MEASURED unless
marked. What the vendor's call had put in a register is not given: a single-bit result says "inverted", and its shift
is given without sign.

**Table 6-37: The frequency word**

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
  of 30 MHz (Section 5.6.3.6). INFERRED: a fractional divider locks the oscillator to the crystal.
- **The loop holds.** The first capture after a write, a few milliseconds later, reads the new frequency, and the five
  after it agree within 0.0 to 0.3 kHz.

**Table 6-38: How far the loop follows** (coarse state as the tone call for channel 5, 2432 MHz, left it)

| What was changed | Locked | Outside that |
|---|---|---|
| The word | from `2800` (2409.4 MHz) to `DC00` (2451.6 MHz): 42 MHz without touching anything else | below, the carrier stays between 2409.4 and 2410 MHz and wanders by 17 to 760 kHz between captures; above, it sits 7 to 10 MHz lower than asked and wanders by 0.1 to 9 MHz |
| The coarse code `0x62.1`, our codes, every fourth | `A4` to `B8`: the offset stays within 0.3 kHz | `A0` 8.0 MHz higher and `9C` 14.2 MHz higher, `BC` 9.4 MHz lower, none locked (wander 31 to 80 kHz); no tone in the passband for the other codes |

So `0x62.1` is the oscillator's coarse code: about 1.6 MHz a step, lower for a higher code (INFERRED from the unlocked
carrier). Section 6.6.4.1 found no effect of this register at rest or on the search; it acts on a running oscillator. With
the loop locked it changes nothing that can be measured. The codes that lock are a property of this board at this
temperature.

**Table 6-39: Single bits, inverted alone** (152 bits of registers 0 to 4, 8 to 11, 15, 16 and 18 of `0x62` and 0 to 6
of `0x63`; the 114 not listed moved the carrier by less than 1 kHz and its level by less than 2 dB)

| Bit | Carrier |
|---|---|
| `0x63.4` [6:0], `0x63.5` [7:0] | moves by the bit's weight (Table 6-37), locked |
| `0x62.0` [5] | gone: not found between 2400 and 2496 MHz. The enable of Section 6.6.4.2 |
| `0x62.1` [7:4] | gone (the coarse code, moved by 16 or more) |
| `0x62.2` [4], `0x62.3` [6], `0x62.16` [0], [1], [3] | gone |
| `0x63.0` [2], [3], `0x63.2` [0], `0x63.3` [6], [7], `0x63.4` [7] | gone |
| `0x63.0` [1] | 24.0 MHz away, seen from three channels that agree within 5 kHz |
| `0x63.1` [1] | 18.6 MHz away, not locked (wanders by 480 kHz), 14 dB lower |
| `0x63.3` [0] to [5] | 14.4 to 19.5 MHz away, not locked (wanders by 450 to 1170 kHz), 9 to 24 dB lower |

Every bit came back within 1 kHz when restored. Several rows match what Section 6.6.4.5 found on the search: `0x62.3` [6]
and `0x63.0` [1] "must be 1 for a code", `0x63.2` [0] set gives code `00`.

- **`0x63.3` [3:0], our values.** Of the sixteen, only `8`, the reset value, keeps the carrier where it was. The
  others put it 9 to 14 MHz away, wandering by 84 to 1730 kHz. So the field that moves the search result over the whole
  code range (Table 6-33) is not a tuning input: any other value takes a running loop out of lock.
- **The three forced codes** (Section 6.6.4.6) do not move a locked carrier: `0x62.2` with [7] set and every code in
  [3:0], and every single bit of `0x62.15` and `0x62.18`, changed it by less than 0.2 kHz and 0.2 dB.
- **`0x63.0` [3]**, which on the ESP32-S3 switches the fraction off, takes the carrier away on this chip.

NOT MEASURED: where N is held and its value above 2460 MHz; the oscillator's own frequency; a carrier from our own
search of Section 6.6.4.4, with no vendor call; the word during receive; another temperature or a second board.

#### 6.6.5 Block 0x6B

Powered by `PMU_RF_PWC` [28], published as `XPD_TXRF_I2C`, so INFERRED to belong to the transmitter. Reset values
`00 02 36 ab 0c 07 98 48 80 00 a8 29 80 06 3f 82`.

- Registers 1 to 8, 10 to 13 and 15 hold all eight bits. Registers 0 and 9 read `00` and hold nothing. Register 14
  is status.
- `0x6B.12` [0] set makes `0x6B.14` read `60` in place of `3f`. No other bit of the block moves anything at rest
  (104 bits, 153 observers, MEASURED).
- `0x6B.14` reads `00` after `0x61.8` [5] was cleared once, until the next cold start.
- On the ESP32-S3, registers 1, 2 and 9 of the same block take the results of the bring-up's second calibration, and
  changing them does nothing to received samples (E244). On this chip register 9 holds nothing.

**Against a transmitted tone (E247, MEASURED).** With the tone of Section 6.6.4.8 running, each bit of registers 0 to 15
of this block and of the 32 registers of block 0x67 was inverted alone and restored (360 bits listed). The measure is
the gain index the S3's receiver settles at: it rises when the tone gets weaker. One step of that index is worth
about 1.2 dB here (the tone call's own backoff, published as 0.25 dB a unit, stepped from 14 to 28 dB moved the index
from 40.0 to 51.4). No bit of either block moved the tone's frequency (all under 0.2 kHz).

**Table 6-40: Bits that change the level of a transmitted tone** (index steps of the receiver; positive is a weaker tone)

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

#### 6.6.6 Programming sequences

All of these were run from the host, through the serial loader's read and write commands.

##### 6.6.6.1 Bus bring-up

1. `MODEM_LPCON_CLK_CONF` (`0x600AF018`) |= 1 << 2.
2. `MODEM_LPCON_CLK_CONF_FORCE_ON` (`0x600AF01C`) |= 1 << 2.
3. `MODEM_LPCON_I2C_MST_CLK_CONF` (`0x600AF010`) |= 1.

If a transaction does not end: step 3, then `MODEM_LPCON_RST_CONF` (`0x600AF024`) [2] set and cleared.

##### 6.6.6.2 Read or write one register

Section 6.6.2.4. Always on `I2C_ANA_MST_I2C1_CTRL`.

##### 6.6.6.3 Power the radio's analog blocks (a cold start)

1. `PMU_RF_PWC` [31:26] = 0.
2. `PMU_RF_PWC` [31:27] = `11111`.
3. `PMU_RF_PWC` [26] = 1.

All nine blocks answer after it with their reset values. Step 3 must come after step 2 (Section 6.6.2.5).

##### 6.6.6.4 Run one synthesiser search

1. A cold start, or any state with the reset values in 0x62 and 0x63.
2. `0x62.0` = `10` (disabled).
3. `0x62.0` = `e0`.
4. Read `0x62.5`: `82`, `84` or `88`. `0x62.12` reads `04`.
5. Optional: `0x62.0` = `70`. The code stays.

To place the result elsewhere, write `0x63.3` [3:0] before step 2 (Table 6-33).

##### 6.6.6.5 Force a code

`0x62.2` = `80` | code: `0x62.6` reads the code. Write `0x62.2` = `18` to end it; `0x62.6` keeps the code until the
next cold start.

##### 6.6.6.6 Complete example

`tools/trace/e245_example.py`, esptool only. It ran three times on three connections (Section 6.6.7.2).

```python
import sys, esptool

LPCON, MST, PMU_RF_PWC = 0x600AF000, 0x600AF800, 0x600B0154
SELECT = {0x61: 8, 0x62: 5, 0x63: 4, 0x66: 7, 0x67: 2, 0x69: 9, 0x6A: 6, 0x6B: 3, 0x6D: 10}   # bit of ANA_CONF1 to clear

esp = esptool.get_default_connected_device([sys.argv[1]], port=sys.argv[1], connect_attempts=3, initial_baud=115200, chip="esp32c6")
r, w = esp.read_reg, esp.write_reg

# 6.6.6.1 Bus bring-up: clock enable, clock force-on, 160 MHz clock select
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

# 6.6.6.3 Power: off, then bits 31:27, then bit 26 (the reset of block 0x69, released after its power)
keep = r(PMU_RF_PWC) & 0x03FFFFFF
for v in (0, 0xF8000000, 0xFC000000): w(PMU_RF_PWC, keep | v)

print("0x62:", " ".join(f"{ana(0x62, i):02x}" for i in range(19)))
print("0x63:", " ".join(f"{ana(0x63, i):02x}" for i in range(7)))
print("code in use at rest, 0x62.5:", f"{ana(0x62, 5):02x}")

# 6.6.6.4 One search: disable (bit 5 clear), then enable with bits 7:5 = 111 and bits 4:0 = 0
ana(0x62, 0, 0x10); ana(0x62, 0, 0xE0)
print("code after the search:", f"{ana(0x62, 5):02x}", " status 0x62.12:", f"{ana(0x62, 12):02x}")
ana(0x62, 0, 0x70)
print("0x62.0 back at its reset value, code:", f"{ana(0x62, 5):02x}")

# 6.6.6.5 A forced code: bit 7 of 0x62.2 with the code in bits 3:0; 0x62.6 shows it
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

#### 6.6.7 Bench verification

##### 6.6.7.1 Test setup

**Table 6-41: Device under test**

| Item | Value |
|---|---|
| Device | ESP32-C6 devkit, silicon revision v0.2, 40 MHz crystal, one board |
| State | Download mode, entered by a reset through the board's UART bridge. No firmware ran. Flash not written |
| Host | esptool's `read_reg` and `write_reg` at 115200 baud, through `tools/phy_poke.py` and `tools/trace/e245_*.py` |
| Antenna, receiver | None used. Nothing was measured on air |
| Dates | 2026-12-28 and 2026-12-29 |
| On air (Sections 6.6.4.8 and 6.6.5 only, E247) | The same board running `fw/poke` (ESP-IDF v5.4.4): `m`, `x i`, `x o 5 50`, a tone on Wi-Fi channel 5 at 20 dB backoff. Receiver: an ESP32-S3 rev v0.2 a hand's width away, vendor receive test on channel 6, 16380 samples at 80 MS/s per capture. `tools/trace/e247_freq.py` |

##### 6.6.7.2 Results

**Table 6-42: Results**

| Test | Result | Evidence |
|---|---|---|
| Bus answers on a fresh connection with the three clock writes | 12 of 12; 6 of 6 again; every connection of E245 | E243, E245 |
| Power bits against blocks | Table 6-17, one pass of 13 power settings | E245 |
| Block 0x69 against the order of its two bits | Reset values 20 of 20 in the right order, 0 of 12 otherwise | E245 |
| Blocks 0x64, 0x65 | 0 of 3072 transactions each | E245 |
| Each bit inverted alone and read back | 807 bits hold; 30 not written; 3 ended the connection | E245 |
| Reset restores the writable registers | 105 of 105 | E245 |
| Couplings at rest | 807 bits, each against 153 observers; a candidate confirmed 3 of 3 on and off | E245 |
| Enable decode of `0x62.0` | 72 runs, the three runs of each case alike except the half-enabled one | E245 |
| Search with reset values | 200 of 200 end on `82`, `84` or `88` | E245 |
| Search against register values | 7 registers at all 256 values, 10 at 16 values, 2 searches each | E245 |
| The example of Section 6.6.6.6 | 3 of 3 runs; search results `84`, `84`, `82` | E245 |
| Frequency word against a second board | Single bits within 0.2 kHz of binary weights; two code sweeps; absolute check on three channels | E247 |
| Synthesiser bits against a running carrier | 152 bits, two passes; 38 move or remove the carrier, and every row is of the same kind in the second pass (Section 5.6.8.6) | E247, E248 |
| Blocks 0x6B and 0x67 against a transmitted tone | 360 bits, one pass; 14 change the level by one index step or more | E247 |

##### 6.6.7.3 Not measured

- On air, beyond Sections 6.6.4.8 and 6.6.5: a received sample, a packet, the spectrum of what is sent, and any carrier that
  does not come from the vendor's bring-up. One look was taken (E249, `docs/reference/e249-c6-search.txt`): the cold
  start of Section 6.6.6.3 and the search of Section 6.6.6.4, with the ESP32-S3 under the vendor's receive test looking in
  bins of 78 kHz for a signal that is there with our writes, gone with this chip reset and there again after a
  second cold start. Only 2401 to 2423 MHz was finished: none. An oscillator alone may be too weak
  to see: the ESP32-S3's own, under the vendor's receive test, is not seen by this chip's energy reading (Section 5.6.6.8).
- The memory-mapped side of the radio's analog part on this chip (the front end that the ESP32-S3 has at
  `0x60006000`). Its registers read zero from the host.
- The 30 bits published as regulator voltage codes and power switches. They were left alone on purpose.
- Whether the mask ROM writes any analog register before download mode.
- Which of reset, brown-out or clock loss ends the connection in Table 6-22.
- A new calibration of the system PLL, and what the forced code of block 0x61 does.
- Blocks 0x64 and 0x65 in a state that makes them answer, if there is one.
- A second board, another silicon revision, temperature.
- Two bits changed together, apart from Table 6-35 and the order pairs of Section 6.6.13.

#### 6.6.8 Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did
not measure.

| Entry | Subject | Sections |
|---|---|---|
| E180 | The bus from the host; select bits of the four unpublished blocks | 6.6.2.1, 6.6.2.3 |
| E243 | Clock select of the master; power bits [31] and [28]; first synthesiser search; forced codes | 6.6.2.3, 6.6.4.4, 6.6.4.6 |
| E245 | Everything else in this section | all |
| E178, E208, E209 | The same blocks on the ESP32-S3, for comparison | 6.6.3.2, 6.6.3.4, 6.6.3.6 |
| E188 | The same synthesiser decode on the ESP32-S31 | 6.6.4.6 |
| E244 | Block 0x6B on the ESP32-S3 with the receiver running | 6.6.5 |
| E247 | Carrier frequency against the synthesiser registers, and blocks 0x6B and 0x67 against a transmitted tone, with an ESP32-S3 as receiver | 6.6.4.8, 6.6.5 |
| E249 | One look for a carrier after our own cold start and search, with the ESP32-S3 as receiver; this chip as an energy meter for the ESP32-S3 (`fw/poke` command `h`) | 6.6.7.3, 5.6.6.8 |
| E268 | Every writable bit against the receiver's energy reading; blocks 0x61, 0x66, 0x69, 0x6A and 0x6D against a transmitted tone; counts per block | 6.6.12, Table 6-9a |
| E271 | The ladder of stages; the bus master of the five published blocks under the bring-up; bits that act in one state only; order pairs and the pulse test | 6.6.13, Table 6-9a |

#### 6.6.9 Files

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| `tools/trace/e245_survey.py` | Power bits, register map, couplings, reset test, blocks 0x61 and 0x66 |
| `tools/trace/e245_synth.py` | The synthesiser: enable, search, sweeps |
| `tools/trace/e245_example.py` | The example of Section 6.6.6.6 |
| `tools/trace/e245_tables.py` | Writes Section 6.6.11 from the raw files |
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
| `tools/trace/e249_tx.py`, `docs/reference/e249-c6-search.txt` | E249: the look for a carrier from our own cold start |
| `tools/trace/e268_c6.py`, `docs/reference/e268-c6-rx.txt`, `e268-c6-tx.txt`, `e268-c6-tx-check.txt` | E268: every bit against the receiver; five blocks against the tone, and the second and third trial of its rows |
| `tools/trace/e268_tables.py` | E268: the counts of Tables 5-8a and 6-9a from the raw files |
| `tools/trace/e269_ladder.py` (chip argument `c6`), `docs/reference/e271-c6-*.txt` | E271: knock-out with every stage read (`knock-rx`, `knock-tx`, `knock-tx-check`), the placement (`ladder`), the cold sweep (`cold-synth`), order pairs (`pairs-rx`, `pairs-tx`), the pulse test (`pulse-tx`), which bits read back in each state (`readback`) |
| `fw/poke` | The firmware of Sections 6.6.4.8 and 6.6.5; command `i` is the bus transaction of Section 6.6.2.4; command `h` (build with `sdkconfig.ed`) reads the energy on an IEEE 802.15.4 channel |

Published sources used for names, all in ESP-IDF v5.4.4: `components/soc/esp32c6/include/soc/regi2c_bbpll.h`,
`regi2c_bias.h`, `regi2c_brownout.h`, `regi2c_defs.h`, `regi2c_dig_reg.h`, `regi2c_lp_bias.h`, `regi2c_saradc.h`;
`components/soc/esp32c6/register/soc/pmu_reg.h`, `i2c_ana_mst_reg.h`; `components/soc/esp32c6/include/modem/modem_lpcon_reg.h`;
`components/hal/esp32c6/include/hal/regi2c_ctrl_ll.h`; `components/esp_rom/patches/esp_rom_hp_regi2c_esp32c6.c`.

#### 6.6.10 Glossary

| Term | Meaning |
|---|---|
| Analog bus | The internal bus between the master at `0x600AF800` and the analog blocks |
| Block | One device on that bus, with an 8-bit id |
| Code | A digital setting of an analog quantity, here mostly the synthesiser's tuning setting in `0x62.5` |
| Cold start | The power sequence of Section 6.6.6.3 |
| Forced code | A code written by hand in place of one the chip found |
| Holds | A bit that reads back what was written, both ways |
| Observer | A register or word read to see whether a change elsewhere moved it |
| Search | The synthesiser's own procedure that ends with a code in `0x62.5` |
| Select bit | The bit of `I2C_ANA_MST_ANA_CONF1` that is cleared to address a block |
| Status | A read-only register whose value the chip produces |

#### 6.6.11 Every register

Written by `tools/trace/e245_tables.py` from the raw files. One line per register; registers in a row that are alike
share a line.

- **Reset**: the value after a reset and a cold start, on three connections. Two values: it differed between them.
  "(status)": read only, produced by the chip.
- **Holds a write**: the bits that read back inverted when inverted alone, and were then restored.
- **Other bits**: read only; not written because published as a supply's voltage code or switch; or ended the
  connection when inverted (Section 6.6.2.8).
- **What follows it at rest**: every other register of the nine blocks and nine memory-mapped words were read with
  each bit inverted. "[5] = 0: ..." is what read differently with bit 5 at 0, three times of three. "Nothing" is not
  proof that a bit does nothing: the radio was not running.

##### 6.6.11.1 Block 0x61, low-power bias and brown-out detector (`I2C_ULP`, `I2C_BOD`)

Registers 0 to 10; the others up to 15 read `00` and hold nothing. Field names: `regi2c_lp_bias.h, regi2c_brownout.h`.

**Table 6-43: Block 0x61**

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

##### 6.6.11.2 Block 0x62, synthesiser, first block

Registers 0 to 18; the others up to 23 read `00` and hold nothing. No published names.

**Table 6-44: Block 0x62**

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

##### 6.6.11.3 Block 0x63, synthesiser, second block

Registers 0 to 6; the others up to 7 read `00` and hold nothing. No published names.

**Table 6-45: Block 0x63**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x63.0` | `5b` | `0xFF` | none | none | [1] = 0: `0x62.12` `00` to `04`; [2] = 1: `0x62.12` `00` to `04`; [3] = 0: `0x62.12` `00` to `04` |
| `0x63.1` | `ab` | `0xFF` | none | none | [0] = 0: `0x62.12` `00` to `04`; [1] = 0: `0x62.12` `00` to `08` |
| `0x63.2` | `00` | `0xFF` | none | none | [0] = 1: `0x62.12` `00` to `08` |
| `0x63.3` | `08` | `0xFF` | none | none | [0] = 1: `0x62.12` `00` to `08`; [1] = 1: `0x62.12` `00` to `08`; [2] = 1: `0x62.12` `00` to `08`; [3] = 0: `0x62.12` `00` to `08`; [4] = 1: `0x62.12` `00` to `08`; [5] = 1: `0x62.12` `00` to `08`; [6] = 1: `0x62.12` `00` to `08`; [7] = 1: `0x62.12` `00` to `08` |
| `0x63.4` | `dd` | `0xFF` | none | none | [4] = 0: `0x62.12` `00` to `04`; [5] = 1: `0x62.12` `00` to `08`; [6] = 0: `0x62.12` `00` to `04`; [7] = 0: `0x62.12` `00` to `04` |
| `0x63.5` | `dd` | `0xFF` | none | none | nothing |
| `0x63.6` | `07` | `0xFF` | none | none | nothing |

##### 6.6.11.4 Block 0x66, system PLL (`I2C_BBPLL`)

Registers 0 to 10; the others up to 15 read `00` and hold nothing. Field names: `regi2c_bbpll.h`.

**Table 6-46: Block 0x66**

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

##### 6.6.11.5 Block 0x67, table of 32 bytes

Registers 0 to 31; the others up to 31 read `00` and hold nothing. No published names.

**Table 6-47: Block 0x67**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x67.0` to `0x67.1` | `00` | `0xFF` | none | none | nothing |
| `0x67.2` | `2a` | `0xFF` | none | none | nothing |
| `0x67.3` | `f4` | `0xFF` | none | none | nothing |
| `0x67.4` to `0x67.19` | `10` | `0xFF` | none | none | nothing |
| `0x67.20` to `0x67.31` | `1e` | `0xFF` | none | none | nothing |

##### 6.6.11.6 Block 0x69, SAR ADC (`I2C_SAR_ADC`)

Registers 0 to 7; the others up to 7 read `00` and hold nothing. Field names: `regi2c_saradc.h`.

**Table 6-48: Block 0x69**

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

##### 6.6.11.7 Block 0x6A, bias (`I2C_BIAS`)

Registers 0 to 3; the others up to 7 read `00` and hold nothing. Field names: `regi2c_bias.h`.

**Table 6-49: Block 0x6A**

| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |
|---|---|---|---|---|---|
| `0x6A.0` | `77` | `0xFF` | none | none | [7] = 1: `0x62.12` `00` to `04` |
| `0x6A.1` | `77` | `0xF0` | not written (supply) `0x0F` | `DREG_1P1_PVT` [3:0] | nothing |
| `0x6A.2` | `1a` | `0xFF` | none | none | [3] = 0: `0x62.12` `00` to `08`, block `0x63` reads `ff`; [4] = 0: `0x62.12` `00` to `05` |
| `0x6A.3` | `07` | `0xFF` | none | none | nothing |

##### 6.6.11.8 Block 0x6B, on the transmit power bit

Registers 0 to 15; the others up to 15 read `00` and hold nothing. No published names.

**Table 6-50: Block 0x6B**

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

##### 6.6.11.9 Block 0x6D, digital regulators (`I2C_DIG_REG`)

Registers 0 to 14; the others up to 15 read `00` and hold nothing. Field names: `regi2c_dig_reg.h`.

**Table 6-51: Block 0x6D**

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

#### 6.6.12 Every writable bit against a running receiver and a transmitted tone (E268)

Sections 6.6.4.8 and 6.6.5 had the synthesiser and blocks 0x6B and 0x67 against a transmitted tone. This section adds
the receiver, and the other five blocks against the tone, so that each of the 807 writable bits has been inverted
alone in both directions of the radio. The 30 bits published as a supply's code or switch and the 3 that end the
connection were not written. Both tests run on top of the vendor's bring-up; what a register held is kept in the
program's memory to put it back and is not recorded, so a result says "inverted" and no more. Raw output
`docs/reference/e268-c6-rx.txt`, `e268-c6-tx.txt`, `e268-c6-tx-check.txt`; tool `tools/trace/e268_c6.py`. MEASURED.

**The receiver.** This chip has no sample capture that is known. Its receiver was read through ESP-IDF's open-source
IEEE 802.15.4 driver, which reports the energy on a channel in dBm (`fw/poke` command `h`, built with `sdkconfig.ed`).
The channel was 2445 MHz, set once. An ESP32-S3 a hand's width away sent the vendor's test tone there (the reading is
then -38 dBm; the levels below are from that run) or was silent (-104 dBm). Each bit was inverted, the energy read (the lowest of four readings), and the
bit put back; a change of 4 dB or more was done twice more.

**Table 6-53: Bits that change what the receiver reads, three times of three**

| Bit inverted | With the tone | Silent |
|---|---|---|
| `0x62.0` [5] | 52 to 53 dB lower | no change |
| `0x62.3` [6] | 71 to 72 dB lower: under the silent reading | no change |
| `0x62.16` [0], [1], [3] | 66 to 68; 71 to 72; 57 dB lower | no change |
| `0x63.1` [1], `0x63.2` [0] | 50 to 52 dB lower | no change |
| `0x67.2` [5] | 90 to 91 dB lower: far under the silent reading | 23 to 24 dB lower |
| `0x67.24` [5] | 10 to 22 dB lower | no change |
| `0x67.25` [5] | 8 to 9 dB lower | no change |

The other 797 bits moved the reading by less than 4 dB in both states; none stopped the firmware. Five bits left
the reading changed after they were put back (`0x67.1` [7], `0x69.0` [7], `0x6B.5` [2], `0x6D.1` [4], [5]); an earlier
run of the same sweep had eight such rows on other bits and none of these, so they are taken as other people's
traffic and not counted.

- The seven synthesiser bits are among those that take a transmitted carrier away (Table 6-39): the receiver uses the
  same oscillator, and the enable of Section 6.6.4.2 is one of them.
- `0x67.2` [5] takes away the signal and 23 dB of the receiver's own noise reading: with it inverted nothing reaches
  the detector. On the ESP32-S3 the same bit stops a sent packet (Section 5.6.4.4). `0x67.24` and `0x67.25` are the only
  entries of the table with an effect.
- **The blind spot.** The frequency word (`0x63.4`, `0x63.5`) and the coarse code (`0x62.1`) show nothing here, though
  each moves a carrier by its weight (Table 6-37). INFERRED: the driver or the PHY under it writes the synthesiser
  again at the start of each reading, so a bit it rewrites cannot show. The command leaves the channel alone between
  readings (`h 0`) and the result is the same. So "no change" in this test is weaker for any register the vendor's
  code writes when a receive starts, and which registers those are on this chip is NOT MEASURED.
- No bit of block 0x6B changed the reading, which fits a transmit-only block. For blocks 0x61, 0x66, 0x69, 0x6A and
  0x6D this run could not tell: their writes did not land (Section 6.6.13, which found eight receive bits in them).

**The tone, remaining blocks.** As Section 6.6.4.8: this chip sends the vendor's test tone, the ESP32-S3 measures its
offset, level and its own gain index. The 295 writable bits of blocks 0x61, 0x66, 0x69, 0x6A and 0x6D:

**Table 6-54: Blocks 0x61, 0x66, 0x69, 0x6A, 0x6D against a transmitted tone**

| Block | Bits | First pass: moved by 2 dB, 2 index steps or 1 kHz | Repeat in two more trials |
|---|---|---|---|
| 0x61 | 61 | 10 | 0 |
| 0x66 | 72 | 5 | 0 |
| 0x69 | 64 | 1 | 0 |
| 0x6A | 28 | 0 | 0 |
| 0x6D | 70 | 1 | 0 |

The 17 rows of the first pass each read within 0.4 dB of the baseline in both later trials: they were other people's
traffic moving the ESP32-S3's gain control during one measurement. No bit moved the frequency by 0.2 kHz. So none
of these five blocks trims the transmitter or the synthesiser by a single bit, with the regulator codes not tried.

> [!WARNING]
> Table 6-54 is not a test: under the vendor's bring-up the firmware's writes to these five blocks did not land
> (Section 6.6.13). Done again with writes that read back, five bits of `0x61` and `0x6A` act on the tone.

**Table 6-55: Coverage** (807 writable bits)

| Test | Bits tested | With an effect | Evidence |
|---|---|---|---|
| Receiver's energy reading | 807 | 18: 10 here, 8 more in the five blocks once their writes landed | E268, E271 |
| Transmitted tone: frequency, level | 807 (512 in E247, 295 in E271) | 50: 38 of the synthesiser, 6 of 0x6B, 1 of 0x67, 4 of 0x61, 1 of 0x6A, at 1 kHz or 2 dB | E247, E271 |
| Either | 807 | 60 | |
| Not written | 33 | | E245 |

NOT MEASURED: received samples (noise spectrum, DC, I/Q balance), which is what the ESP32-S3's sweep had; anything
through the vendor's rewrite at the start of a receive; two bits together; the regulator codes.

#### 6.6.13 The bring-up as a ladder of stages (E271)

The method of Section 5.6.6.9, on this chip: each stage gets something we can read ourselves, each bit that matters is
knocked out of a working state with every stage read, and the sweep is run again from our own cold start. The
ESP32-S3 is the instrument. Raw output `docs/reference/e271-c6-*.txt`; tool `tools/trace/e269_ladder.py` with the
chip argument `c6` (one ladder tool for both chips). All MEASURED unless marked.

> [!WARNING]
> **A correction to E268.** In E268 the writes of `fw/poke` to blocks `0x61`, `0x66`, `0x69`, `0x6A` and `0x6D` were
> not checked by reading back, and in that run they did not land. ESP-IDF's published routine
> (`esp_rom_hp_regi2c_esp32c6.c`) picks the bus master per block from `I2C_ANA_MST_ANA_CONF2` [12:8], and the
> firmware now does the same; every write is now checked by read-back, and all 807 bits read back in every state.
> So "no effect" for those five blocks in Section 6.6.12 and Table 6-54 was not a test; this section replaces it,
> and it finds effects in three of the five.

**Table 6-56: The ladder on the ESP32-C6**

| Stage | What it is | What we read for it | Bits placed on it by the knock-out | Reached from our own cold start |
|---|---|---|---|---|
| 1 | Supplies and bias | its own reading, which the ESP32-S3 lacks: blocks `0x63` and `0x6A` stop answering without it (Section 6.6.2.7), and the status `0x62.12` | 9: `0x61.0` [0] and `0x6A.2` [3], [4] stop the chip; `0x61.8` [5] takes both paths away; `0x61.6` [7] changes the synthesiser's status and the tone's level; `0x6A.0` [7], `0x6A.1` [6] change the status only; `0x61.7` [1], [2] move the carrier by 1.4 and 3.5 kHz | yes, by the reset values: every block answers |
| 2 | Synthesiser: oscillator, search, divider | blocks `0x62` and `0x63` as the chip reports them, with the code in use `0x62.5`; the frequency of the tone it sends | 47 bits of `0x62` and `0x63` | the search runs and gives a code (`82`, `84` or `88`). It does not follow the frequency word, and NOT MEASURED: that the oscillator runs at all |
| 3 | What both paths need after the synthesiser | lost in the receive test and changed in the tone test, with stage 2 unchanged | `0x67.2` [5] | no reading exists |
| 4 | Receive chain | the second board's tone in this chip's energy reading (the vendor PHY under ESP-IDF's open-source IEEE 802.15.4 driver) | 9: `0x66.4` [0], [5], `0x66.10` [2], `0x6A.0` [1], [2], [3], `0x6A.1` [7], `0x67.24` [5], `0x67.25` [5] | no reading exists: the energy reading needs the driver, which starts the vendor PHY, and no sample capture is known on this chip |
| 5 | Transmit path | the tone's level on the second board (its gain index; one step is about 1.2 dB) | 5 at two steps or more: `0x67.0` [6], `0x6B.3` [3], `0x6B.4` [2], `0x6B.6` [1], `0x6B.11` [0] | no: no carrier seen (E249, 2401 to 2423 MHz only) |

**The knock-out.** Receive: all 807 holding bits, the ESP32-S3 sending the vendor's test tone on 2445 MHz (-54 dBm
on this chip); a change of 4 dB or more counts when it comes three times of three. Tone: this chip sends the vendor's
test tone and the ESP32-S3's capture measures offset, level and gain index, on 351 bits: all 295 of the five blocks
above, and the 56 bits of the other four blocks that showed an effect in E247, in E268 or from the cold start. The
other 456 bits of `0x62`, `0x63`, `0x67` and `0x6B` had the tone test in E247 without the stage readings. Outside the
synthesiser a tone row is done three times. 71 bits act; 736 show nothing in either test (`e271-c6-ladder.txt`).

- **Stage 4 is where the ESP32-S3 has it.** `0x66.4` [0] and three bits of `0x6A` are receive-only on the ESP32-S3
  too (Table 5-35f). On this chip `0x66.4` [0] and `0x67.2` [5] each take 73 dB off the reading, `0x66.4` [5] 36 dB,
  `0x6A.0` [3] 46 dB, `0x6A.1` [7] 30 dB, `0x66.10` [2] 26 dB, `0x6A.0` [1], [2] 18 to 20 dB. None of the nine changes
  the tone this chip sends. Blocks `0x64` and `0x65`, which hold the rest of the receive chain on the ESP32-S3, do not
  answer here (Section 6.6.2.1), so the list is not the whole chain.
- **Stage 1 can be read here.** `0x61.8` [5] takes the tone away and changes the synthesiser's status, nine times
  of nine, and takes 46 dB off the receiver's reading; `0x6A.2` [3] does the same to the tone. `0x61.0` [0], published as
  `IR_RESETB`, stops the chip in every state.
- **A frequency trim outside the synthesiser.** `0x61.7` [0], [1], [2] move the carrier by 0.6, 1.4 and 3.5 kHz
  (0.25, 0.6 and 1.4 parts in a million), three times of three, with every synthesiser register reading the same;
  `0x61.8` [0] by 0.6 kHz in three runs of four. GUESS: a trim of the reference both PLLs use, which Table 6-9a lists
  as not found. NOT MEASURED: whether the baseband's clock moves with it.
- **The synthesiser's bits that read back but do nothing on air.** `0x62.4` [5], `0x62.15` [0] to [4], [6],
  `0x62.18` [6] and `0x63.1` [0] change the status registers and neither signal.

**Steps against levels.**

- Bits that take the signal away and give it back have no order. The 25 that lose the tone were inverted two at a
  time and put back in both orders, 600 ordered pairs, and the tone returned every time. The 15 that cost the
  receiver 20 dB or more: 210 ordered pairs, the same.
- `0x67.2` [5] is an event on this chip as on the ESP32-S3. Inverted, the tone is one index step weaker. Put back,
  the second board's gain index settles 4 to 20 steps lower and stays there (nine runs; with the level in its
  samples that is a tone 5 to 18 dB stronger, INFERRED). Inverting it again gives the first state again. From the
  changed state each of 797 holding bits was inverted and put back: 44 were followed by the old level once, none of
  those 44 a second time from a new start. Only a reset and the vendor's bring-up restore it. In the receive test
  the same bit takes the signal away and gives it back.
- `0x61.5` [6] (published `IR_FORCE_CODE`) and `0x61.6` [7] each moved the carrier by 71 kHz and the level by 12
  steps in the pass that went through block `0x61` in order. From a new start `0x61.5` [6] did nothing in four runs
  and `0x61.6` [7] moved the level by 3 to 9 steps and the carrier by 0.5 kHz. The effect depends on what was
  written and put back before, as `+0x06C` does on the ESP32-S3. Which earlier write: NOT MEASURED.

**The same bit in two states.** From the cold start of Section 6.6.6.3 each of 797 holding bits was inverted alone on
the reset values and one search run (Section 6.6.6.4); two more stopped the chip at the write. 17 move the code or
end the search (`e271-c6-cold-synth.txt`).

**Table 6-57: Bits whose effect depends on the state**

| Bit | From our cold start | With the vendor's bring-up running |
|---|---|---|
| `0x62.11` [6], `0x62.15` [5], `0x62.3` [1] | no search (code `00`; `A4`, `A5`); code `7D` | nothing on the tone or the receiver |
| `0x63.1` [0] | code `5F` | the status changes, neither signal does |
| `0x63.4`, `0x63.5` (the frequency word), `0x62.1` [7:4] (the coarse code) | nothing: the search gives the same three codes | every bit moves the carrier by its weight; `0x62.1` [7:4] and `0x63.4` [7] lose the tone |
| `0x62.2` [4], `0x62.16` [0], [1], [3], `0x63.0` [2], `0x63.3` [0] | nothing | the tone is lost, and for `0x62.16` the received signal too |
| `0x6A.2` [3] | the chip stops answering | under the tone call: the tone is lost and comes back, the chip goes on. Under the 802.15.4 driver: the chip stops |
| `0x6A.2` [4] | nothing on the search | the chip stops under the tone call; under the driver one reading of -63 dB that did not repeat |
| `0x61.8` [5] | code `5F` | both signals lost |
| `0x66.4` [0], [5], `0x66.10` [2], `0x6A.0` [1] to [3], `0x6A.1` [7], `0x67` and `0x6B` | nothing on the search; no other reading exists | receive only (stage 4), or the tone's level (stage 5) |

`0x62.3` [6], `0x63.0` [1], [3], `0x63.1` [1], `0x63.2` [0] and `0x63.3` [1] to [7] act in both states: no code from
the cold start, and under the bring-up the tone lost or far out of place.

**Table 6-58: The two ladders side by side**

| Stage | ESP32-S3 (Section 5.6.6.9) | ESP32-C6 |
|---|---|---|
| 1. Supplies and bias: reading | none of its own; read through the synthesiser's code | blocks that stop answering; status `0x62.12` |
| 1: reached from the cold start | yes | yes |
| 2. Synthesiser: reading | status registers, code in use, frequency of the signal | the same |
| 2: reached from the cold start | the code follows our target; oscillator frequency not measured | the search gives a code that does not follow the frequency word; oscillator not measured |
| 3. Shared by both paths: bits | `0x65.0` [4] to [6], front end `+0x104` [0], `0x67.2` [5] | `0x67.2` [5] |
| 3: reached from the cold start | no; no reading | no; no reading |
| 4. Receive: reading | the chip's own samples | an energy figure from the vendor PHY |
| 4: reached from the cold start | converter and DC corrections; no antenna signal | cannot be read without the vendor PHY |
| 5. Transmit: reading | tone level on the second board | the same |
| 5: reached from the cold start | no carrier | no carrier (one look, 22 MHz of the band) |
| Events that are not settings | `+0x104` [0] (one way), `0x67.2` [5] (level), `+0x06C` (history) | `0x67.2` [5] (level), `0x61.5` [6] and `0x61.6` [7] (history) |
| Order among level bits | none, 2070 ordered pairs | none, 810 ordered pairs |
| Where it stops | at stage 2: nothing shows the oscillator's output reaching the mixers | at stage 2, one step earlier: the search result is not tied to a frequency, and the receive side has no reading of our own at all |

**Where this chip's ladder stops.** Stage 2, and with less in hand than the ESP32-S3. The cold search settles on one
of three codes whatever the frequency word says, so nothing ties its result to a channel. And every reading of the
receive side comes through the vendor PHY. The next reading to look for is a sample capture or a level register on
this chip's memory-mapped side, which is not mapped (Section 6.6.7.3).

NOT MEASURED: the tone test with stage readings on the 456 bits of `0x62`, `0x63`, `0x67` and `0x6B` not listed
above; fields and pairs from the cold start (Section 5.6.6.10 did these on the ESP32-S3); a carrier from the cold start
outside 2401 to 2423 MHz; the pages outside the analog bus; the 30 regulator bits and the 3 that end the
connection. `0x63.3` [0] set gave one of the three usual codes here and `81` from download mode (Table 6-33).

### 6.7 Open items

**Table 6-52: Open items**

| Item | Status | Section |
|---|---|---|
| A carrier from our own synthesiser search, with no vendor call | NOT MEASURED | 6.6.4.7 |
| Blocks 0x64 and 0x65: no answer under any power setting, master or select bit | MEASURED (E245) | 6.6.2.1 |
| What firmware start-up provides for Bluetooth access that download mode lacks | NOT MEASURED | 6.4.1 |
| Function of the raw-interrupt sources at `+0xDE4` and `+0xDEC` | NOT MEASURED | 6.5.1 |

## 7. ESP32-C5

The ESP32-C5 is a dual-band chip. The original host measurements (E182,
`docs/reference/e182-c5-host.txt`) started with `PMU_RF_PWC` at `0x0C000000`.
Section 7.2.1 repeats the power test from a different initial state on the same board.

### 7.1 Access and power conditions

#### 7.1.1 Analog bus masters

The chip has two analog bus masters.

**Table 7-1: Analog bus masters**

| Master | Access condition | Blocks reached | Confidence |
|---|---|---|---|
| Published `LP_I2C_ANA_MST`, `0x600B2400` | `LPPERI_CLK_EN` bit [29] set (clear in download mode: without it the busy bit never clears). One `DEVICE_EN` bit set per block, `ANA_CONF1` bit [8] clear, byte read in `I2C0_DATA` | 0x67 (bit [0]), 0x66 ([5]), 0x61 ([6]), 0x69 ([7]), 0x6D ([8]). No RF block under any power bit | MEASURED |
| Modem-side master `0x600AF800` (`DR_REG_I2C_ANA_MST_BASE`, ESP-IDF v6.1.1 modem headers) | `MODEM_LPCON` clock enable and force-on bit [2]; `ANA_CONF1` `0x600AF81C` with one bit clear; command to `0x600AF804` | All of the above and the RF blocks | MEASURED |

#### 7.1.2 Board state after the analog bus measurements

The original E182 test left the board with `LPPERI_CLK_EN` bit [29] set. `PMU_RF_PWC` was written back to `0x0C000000`.

### 7.2 Analog bus blocks

**Table 7-2: Analog blocks, select bits and power bits (E182)**

| Block | Select bit (C5) | Select bit (C6) | Power bit of `PMU_RF_PWC` (`0x600B0158`) required to answer | Register bytes when first powered by the test |
|---|---|---|---|---|
| 0x61 | 8 | 8 | none needed | Not listed: read after an application had run |
| 0x63 | 4 | 4 | `XPD_PLL_I2C` ([31]) | See the power sequence and readings in Section 7.2.1 |
| 0x66 BBPLL | 7 | 7 | none needed | Not listed: read after an application had run |
| 0x67 | 2 | 2 | none needed | Not listed: read after an application had run |
| 0x69 | 9 | 9 | none needed | Not listed: read after an application had run |
| 0x6A | 6 | 6 | none needed | Not listed: read after an application had run |
| 0x6B | 3 | 3 | `XPD_TXRF_I2C` ([28]) | `00 02 36 bb bb aa aa 00 00 07 18 3c 88 88 4c 80 a8 29 80 06 3d 82` |
| 0x6D | 10 | 10 | none needed | Not listed: read after an application had run |
| 0x6E | 11 | not seen | `XPD_TC5G_I2C` ([24]) | `03 35 77 57 45 03 00 51 77 07 01 00 44 25 22 04 51 07 04 51 07 04 51 07` |

Every select bit that the C5 shares with the C6 is the same. Block 0x6E is new. By its power bit it belongs to the 5 GHz side.

> [!WARNING]
> No block id answers as 0x62 (the synthesiser on the other chips; select bit [5] on the C6). With all power bits on, select bits [5] and [12] read `0x00` for every block id where an empty select reads `0xFF`. A zero by itself cannot identify a block.
> `GUESS`: the 2.4 GHz and 5 GHz synthesisers, waiting for a power or reset control not yet found.
> `XPD_CKGEN_I2C`, `XPD_RFRX_PBUS`, `XPD_RX5G_I2C` and `XPD_CKGEN5G` made no new block answer.

#### 7.2.1 Readback after switching power

**MEASURED, E182 follow-up.** One ESP32-C5 rev v1.0, three entries into the ROM loader.
Read through `I2C1_CTRL` at `0x600AF804`. Clear the select bit in `0x00FFFFFF` at
`0x600AF81C`. Register numbers below are decimal. Bytes are hexadecimal.

**Table 7-2a: Power controls and first four bytes**

| Block | Select bit | Power bit | Power on | Power off |
|---|---|---|---|---|
| `0x63` | 4 | 31 | `1B AB 01 96` | `00 00 00 00` |
| `0x6B` | 3 | 28 | `00 02 36 BB` | `00 00 00 00` |
| `0x6E` | 11 | 24 | `03 35 77 57` | `00 00 00 00` |

Clear `PMU_RF_PWC` bits [31:27] and [25:23], leaving
`PERIF_I2C_RSTB` [26] set. Turn on each listed bit alone, then all eight, then clear them again.
With power off, even a different block ID (`0x60`, register 1) returned zero on the same select.
With power on, that control returned `FF`. The other command word, `I2C0_CTRL` at
`0x600AF800`, returned `FF` throughout registers 0 to 31 in all six states.

**Table 7-2b: Block 0x63, six powered readings**

| Registers | Bytes in order |
|---|---|
| 0 to 7 | `1B AB 01 96 66 67 00 00` |
| 8 to 15 | `11 xx xx xx 80 xx 00 20` |
| 16 to 23 | `10 0A 80 10 00 90 48 F2` |
| 24 to 31 | `CD C8 14 20 00 00 00 00` |

`xx` marks a byte that varied across those readings. The other bytes are observations under
this sequence. Do not use the row as initialisation values.

With all eight power bits set, each block returned the same 32 bytes at offsets 32, 64, 96,
128, 160, 192 and 224 as at offset 0. All 63 comparisons matched. This establishes the
read pattern only. Write aliasing and the effect of each bit on a running receiver remain open.
See `tools/trace/c5_analog.py` and `docs/reference/c5-analog-readback.txt`.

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

This section covers E212 to E220. The [ESP32-C5 Bluetooth manual](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/chips/esp32c5.md) is newer and more complete.

#### 7.6.1 Overview and scope

This section describes the Bluetooth LE register blocks of the ESP32-C5 as far as they have been measured: where
they are, how they are clocked and reset, what each known register does, and the register sequences that send and
receive packets. The vendor publishes no reference for these blocks; its controller is a closed library.

The original E212 to E220 experiments polled the radio with interrupts masked. The open peripheral now pairs, exchanges encrypted data and reconnects with a stored key (one full run in E260).

##### 7.6.1.1 Status summary

**Table 7-10: What has been demonstrated**

| Capability | Result | Section | Confidence |
|---|---|---|---|
| Transmit `ADV_NONCONN_IND` on channels 37, 38, 39 | 54 to 58 of about 60 frames per second received with a good CRC (channel 37) | 7.6.6.2 | MEASURED |
| Receive advertisements on channels 37, 38, 39 | 100 of 100 starts, 99 to 100 with a good CRC | 7.6.6.3 | MEASURED |
| Scannable advertising, response decided by firmware | 36 of 36 scan requests answered; 843 of 843 unwanted responses cancelled | 7.6.6.4 | MEASURED |
| Radio side of a connection (peripheral) | 200 of 200 events received and replied to, in three connections | 7.6.6.5 | MEASURED |
| Open controller under NimBLE | Pairing, 20 encrypted reads and a bonded reconnect | E260 | MEASURED |

##### 7.6.1.2 What still depends on vendor calls

> [!WARNING]
> The current C5 driver calls ESP-IDF for the clock and RF front end. It writes the baseband itself (E250, E251).

**Table 7-11: Vendor calls still required**

| Call | Needed for | What is known |
|---|---|---|
| `modem_clock_module_enable(PERIPH_BT_MODULE)` | all access from firmware | Sets the clock enables of Section 7.6.2.3 |
| `esp_phy_enable(PHY_MODEM_BT)` | transmit and receive | Brings up the RF front end. Not characterised at register level here |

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
| 3 | Write zero to `BTBB+0x82C` | C5 receive setup in the open driver (E250, E251). The original experiment used `esp_btbb_enable()` |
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

##### 7.6.7.4 Outside the original E212 to E220 tests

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
| [#88](https://github.com/simantic-dev/esp-open-radio/issues/88) | Replacing `esp_btbb_enable()` for receive (E250, E251) |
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
- Cold power-on defaults versus the readings after switching power in Section 7.2.1.
- Writable bits.
- Every memory-mapped radio block (addresses not published).

The project now runs the C5 peripheral in simulation. The measurements in this chapter come from hardware.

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

The measurement log is `docs/measured-behaviour.md` in the esp-open-radio repository, including E176, E178 to E220, E223 to E229, E231, E232, E243 to E251, E260, E262 to E264 and E268 to E272, with raw
captures under `docs/reference/`. The C3's memory-mapped pages are listed word by word in
`docs/reference/e180-host-sweeps.txt`.

Third-party source, used only for claims that were then tested on the chip: the esp32-open-mac project's `esp-pacs` and
`esp-wifi-hal` repositories (register names for the original ESP32's Wi-Fi MAC).

The receive tuning test in Section 5.6.3.1 used Jonathan Muller's NoModem `cell_scan` at
`b7e23ed0` with two diagnostic prints. The setup and results are in the E246 follow-up.

**Table 10-1: Revision history**

| Date | Change |
|---|---|
| 2026-12-31 | S3 sample order and frequency sign (5.5.7, E247), receive tuning and capture checks (5.6.3.1 and 5.6.7.4) |
| 2026-12-31 | C5 analog power controls and 32-byte readback pattern (Section 7.2.1, E182 follow-up) |
| 2026-12-31 | v0.2.0. Updated C5 and C6 controller results, C6 Wi-Fi and the role of libphy. |
| 2026-12-29 | Analog side of the ESP32-S3 (Section 5.6) and the ESP32-C6 (Section 6.6): every analog register, receive corrections, synthesiser frequency word, transmit level (E243 to E247) |
| 2026-12-29 | ESP32-S3 from our own cold start with no vendor PHY call (Section 5.6.6.7, E248): baseband switch, gain index held, DC codes by our own search; no signal received yet |
| 2026-12-29 | The analog side in plain words, one row per block with counts (Tables 5-8a and 6-9a); every writable analog bit of the ESP32-C6 against its receiver and its transmitted tone (Section 6.6.12, E268) |
| 2026-12-29 | Towards a carrier from our own cold start (Section 5.6.6.8, E249): the cold synthesiser follows our frequency word; what the vendor's tone depends on; register contents alone do not make a tone; no carrier yet |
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
