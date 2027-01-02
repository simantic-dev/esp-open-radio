# ESP32 Series Radio Register Reference

**Analog, RF, Bluetooth and Wi-Fi registers of the ESP32-C3, ESP32-S3, ESP32-C6, ESP32-C5 and ESP32-S31**

By Ahnaf Shahriar, Simantic. An esp-open-radio document. Not an Espressif publication.

## Contents

1. [About this document](#1-about-this-document)
2. [Introduction](#2-introduction)
3. [Conventions](#3-conventions)

**First radio: ESP32-C3 and ESP32-S3**

4. [ESP32-C3](#4-esp32-c3): access conditions, analog registers, memory-mapped blocks, Bluetooth LE baseband core, access limits
5. [ESP32-S3](#5-esp32-s3): analog and RF blocks, Bluetooth LE baseband core, Wi-Fi MAC block, [analog side](#56-analog-side-every-analog-front-end-and-rf-register-and-what-each-bit-does-to-a-running-receiver)

**Second radio: ESP32-C6, ESP32-C5 and ESP32-S31**

6. [ESP32-C6](#6-esp32-c6): analog bus, Bluetooth register block, Wi-Fi MAC block, [analog side](#66-analog-side-analog-bus-power-bits-nine-analog-blocks-and-the-synthesiser), [receive path](#610-receive-path), [channel request](#69-channel-request-and-receive-clocks)
7. [ESP32-C5](#7-esp32-c5): analog bus, Bluetooth register block, Wi-Fi MAC block, [Bluetooth programming sequences](#76-bluetooth-subsystem-blocks-registers-and-programming-sequences)
8. [ESP32-S31](#8-esp32-s31): analog bus, modem window, Bluetooth MAC, Wi-Fi MAC block, open items

**Reference**

9. [Measurement records](#9-measurement-records)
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

Each table applies to the stated silicon revision and operating conditions. Readback values can vary across boards.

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

### 2.3 Scope and evidence

The register tables use published ESP-IDF names, block resets, readback and the effects of
writes made by this project. A measured effect applies to the silicon revision and power state
shown. An unassigned field has no confirmed function. The tables do not specify a calibration algorithm.

[Section 9](#9-measurement-records) links the board records. The [provenance ledger](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/provenance-gen2.md)
lists the sources for the second radio family. The S3 and S31 capture addresses from ESPARGOS/esp-sdr
were checked on the boards (E223 and E224).

## 3. Conventions

**Table 3-1: Terms and confidence tags**

| Term | Meaning |
|---|---|
| `0x62`, block 0x62 | an analog block, by its address on the internal analog bus |
| select bit | the bit that routes the analog master to one block |
| Default | the value after the block's power control is switched off and on |
| Writable bits | the mask that held `ff` and then `00` when written from the host |
| MEASURED | observed on the board named in section 1 |
| NOT MEASURED | open; nothing should be assumed |
| HW QUIRK | a measured behaviour a reader would not expect |
| E176, E178 ... E210 | entries in the project’s measurement log (Section 9) |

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
| `+0x004` | `VERSION` | RO | Reads `0x09001B00` on the C3 and the S3. The documented parts report an older type | MEASURED |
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

### 4.5 Access limits

> [!WARNING]
> In E176 the C3 stopped responding over USB during a power-control test. The responsible control was not isolated.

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
between the chips. Their meaning is unknown.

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

The transmit slot and interrupt offsets differ from the C6 and the original ESP32.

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
| | [3] | Stops the ROM loader. Bank address unverified. | MEASURED |
| Wi-Fi MAC `+0xD90` | [5:0], [11:6], [17:12], [23:18] | Byte lane written to byte 0, 1, 2, 3 of each word, one of 64 each | MEASURED |
| Sample word, lanes 0, 1, 2, 3 | [9:0], [19:10] | Two signed 10-bit fields. Our tools call them I and Q in that order (Section 5.5.7) | MEASURED (values), names by convention |
| | [27:20] | Varies in steps with signal level. Called the gain index here. | MEASURED |

> [!WARNING]
> **HW QUIRK.** While a bank is handed over, the CPU does not read that RAM. Clear the bit before reading the capture.

#### 5.5.7 Sample order and frequency sign

With `0x60033D90` set to `0x000C2040`, sign-extend bits [9:0] and [19:10] separately. Call them
`lo` and `hi`. This reference treats `lo` as I and `hi` as Q. Its complex sample is `z = lo + j*hi`.

With this convention, a tone below the receiver centre gives a positive offset. In E247 the S3
on channel 6 measured a channel 5 tone at +5019.78 kHz and a channel 7 tone at -4979.46 kHz. The difference from 5 MHz includes crystal error.

Swapping the fields gives `hi + j*lo = j*conj(z)`. Power is unchanged. Frequency offsets and
phase differences reverse sign. The measurements establish the sign for this decoding order.
The physical mixer assignment and capture tap location are unverified.

### 5.6 Analog side: every analog, front-end and RF register, and what each bit does to a running receiver

This section covers E244, E246, E247, E248, E249, E269, E270 and E272. Sections 5.1 to 5.3 are the earlier host measurements (E181, E208 to E210).

**Table 5-8a: ESP32-S3 analog blocks.** Effects were measured with the vendor PHY running (E246, E247, E249). The last three columns count writable bits.

| Block | What it does | How sure | Evidence | Effect | None seen in the state tested | Not tested |
|---|---|---|---|---|---|---|
| `0x62` | Synthesiser: the oscillator. Its enable, its coarse tuning code, the search that finds the code | MEASURED | carrier moves 1.45 MHz a code and vanishes without the enable (5.6.3.6); the code follows our target from a cold start (E249) | 9 | 63 | 0 |
| `0x63` | Synthesiser: the divider that sets the frequency. A 16-bit fraction and a whole part, in units of 30 MHz | MEASURED | every bit of the word moves the carrier by its binary weight, to 0.1 kHz (5.6.3.6) | 27 | 21 | 0 |
| `0x64` | Receive path | MEASURED | 7 bits change received samples, none changes a transmitted tone; power bit named `RFRX_PBUS_PU` (5.6.4.1) | 7 | 73 | 0 |
| `0x65` | Receive sample and transmit tone controls | MEASURED | 7 bits change received samples; 5 bits of register 0 take the transmitted tone away; power bit named `CKGEN_I2C_PU` (5.6.4.2, 5.6.6.8) | 7 | 17 | 0 |
| `0x67` | Gain-dependent correction and other receive and transmit controls | MEASURED | one entry acts at the gain index that selects it (5.6.6.7); `0x67.0` [6], `0x67.2` [3], [5] cost a sent packet 11 dB or more (5.6.4.4) | 8 | 448 | 0 |
| `0x6A` | Receive, transmit and synthesiser controls | MEASURED | 14 bits change received samples, `0x6A.1` [3] takes the transmitted tone away, two bits reach the synthesiser's status at rest (5.6.5.4, 5.6.3.3) | 14 | 36 | 0 |
| `0x6B` | Transmit level controls | MEASURED | 18 bits move a sent packet's level by 1 to 3.7 dB, none changes received samples; power bit named `TXRF_I2C_PU` (5.6.4.4) | 18 | 70 | 0 |
| `0x61` | Low-power bias and the brown-out detector | PUBLISHED | `regi2c_lp_bias.h`, `regi2c_brownout.h`; 5 bits change received samples; three registers hold a bit that stops the chip (5.6.5.1) | 5 | 51 | 0 |
| `0x66` | System PLL: the 480 MHz clock of the digital side, and the divider that clocks the receive converter | PUBLISHED | `regi2c_bbpll.h`; `RSTB_DIV_ADC` stops the converter, `BBADC_INPUT_SHORT` shorts its input (5.6.5.2, 5.6.6.7) | 8 | 64 | 0 |
| `0x69` | SAR converters (the ADC pins) and the temperature sensor. Not part of the radio | PUBLISHED | `regi2c_saradc.h`; no bit acts on the receiver or on a tone | 0 | 72 | 0 |
| `0x6D` | Regulators of the digital supplies | PUBLISHED | `regi2c_dig_reg.h`; no bit acts on the receiver or on a tone; one register holds a bit that stops the chip | 0 | 92 | 0 |
| all eleven | | | | 103 | 1007 | 0 |
| Front end, `0x60006000` | Digital side of both paths: receive DC and I/Q corrections and level, the transmit baseband's level fields, the test tone, and the port that switches transmit | MEASURED | 48 bits change received samples (5.6.6.1); 40 move the transmitted tone (E249) | | | |
| RF page, `0x6001C000` | Receive gain index | MEASURED | 17 bits change received samples, most through the gain index (5.6.6.5); none moves a transmitted tone | | | |
| The 40 MHz crystal | Reference of both PLLs | not found | no register that trims it has been identified on this chip | | | |

“None seen” applies only to the measured state and resolution. Table 5-35g lists effects that depend on the initial state.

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
| Receive DC offset: switch and codes | Switch `+0x104` [28]; two binary-weighted codes in `+0x078` | 5.6.6.3 | MEASURED |
| Receive I/Q imbalance correction | Switch `+0x07C` [27]; what it does to I and Q measured with a known step; balance bits `+0x078` [30:28], `+0x070` [20]; per-path fields in `+0x074` | 5.6.6.3 | MEASURED |
| Receive chain enables, gain and bias bits in the analog blocks | bits of `0x61`, `0x62`, `0x64`, `0x65`, `0x67`, `0x6A`, each with its effect | 5.6.4, 5.6.5 | MEASURED |
| Select bit of block `0x61` | `ANA_CONFIG` [22] | 5.6.5.1 | MEASURED |
| Carrier frequency against the registers | 30 MHz x (N + word / 65536): word in `0x63.4` and `0x63.5`, N = 80 + `0x63.3` [1:0]; coarse code `0x62.1`; the loop holds over 20 MHz | 5.6.3.6 | MEASURED (with the vendor's bring-up running) |
| Transmit-side effect of the calibration registers | see Section 5.6.4.4 | 5.6.4.4 | MEASURED (with the vendor's bring-up running) |
| Cold start without the vendor PHY | Converter data and synthesiser code readback. Independent carrier lock remains unverified. | 5.6.6.7 | MEASURED |

##### 5.6.1.2 What still depends on vendor calls

> [!WARNING]
> The analog bus, the power bits and every register in this section are reached with our own writes. A working
> receiver is not: the live measurements run on top of the vendor PHY library.

**Table 5-10: Vendor calls used**

| Call | Needed for | What is known |
|---|---|---|
| none | everything in Sections 5.6.2 to 5.6.5 marked "at rest", from download mode | The chip's ROM loader only |
| ESP-IDF start-up code and `wifi_module_enable()` (open source) | the same from firmware, and all of Section 5.6.6.7 | Sets the clock words; it also writes blocks `0x61`, `0x66`, `0x6A` and `0x6D`, so power-on values are taken from download mode |
| `esp_phy_rftest_init()`, `esp_phy_wifi_rx()`, `esp_phy_wifi_tx_tone()` | Measurements with a live receiver or transmitted tone | Closed PHY library. What it writes is not recorded here |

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
| MEASURED | Observed on the silicon revision in Table 1-1 |
| PUBLISHED | A name or meaning from ESP-IDF's published headers, not measured here |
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
| `0x65` | receive sample and transmit tone controls | 3 | 16 | 13 | `CKGEN_I2C_PU` | no | 5.6.4.2 |
| `0x66` | system PLL (`I2C_BBPLL`) | 11 | 17 | 14 | none | `regi2c_bbpll.h`, 44 fields | 5.6.5.2 |
| `0x67` | tables: three of sixteen entries, and trims | 57 | 10 | 6 | none | no | 5.6.4.3 |
| `0x69` | SAR converters and temperature sensor (`I2C_SAR_ADC`) | 9 | 18 | 16 | none | `regi2c_saradc.h`, 14 fields | 5.6.5.3 |
| `0x6A` | radio controls | 8 | 13 | 9 | none | no | 5.6.5.4 |
| `0x6B` | transmit side | 12 | 12 | 8 | `TXRF_I2C_PU` | no | 5.6.4.4 |
| `0x6D` | regulators (`I2C_DIG_REG`) | 15 | 14 | 10 | none | `regi2c_dig_reg.h`, 11 fields | 5.6.5.5 |

Block ids `0x60`, `0x68`, `0x6C`, `0x6E` and `0x6F` do not answer (MEASURED on the ESP32-C3, E178; the S3 answers on the
same ids, E181). "Registers" counts those that hold a bit or read non-zero at power-on.

##### 5.6.2.2 The analog bus

The blocks sit on an internal serial bus. A transaction is one write to a command word; the answer is read from the same
word. MEASURED (E178, E246).

**Table 5-13: Bus words**

| Word | Address | Use |
|---|---|---|
| command, master A | `0x6000E004` | reaches a block whose routing bit is clear |
| command, master B | `0x6000E000` | reaches a block whose routing bit is set |
| `I2C_MST_ANA_CONF0` | `0x6000E040` | PUBLISHED: [2] and [3] force the system PLL's stop signal, [24] its calibration done |
| `ANA_CONFIG` | `0x6000E044` | select bits [18:8] and [22] (Table 5-12): cleared to select, a transaction with the block's bit set reads `0xFF` |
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
`0x64`. `fw/poke` clears the routing bits for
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
| 7 | `04` or `05`, moves alone | status | [0] alternates at rest | MEASURED |
| 8 | `80` | `FF` | inverted whole it moves registers 5, 6, 7 and 12; no single bit does | MEASURED |
| 9 | `F0` | `FF` | [4] changes register 6 | MEASURED |
| 10 | `A0` | `FF` | none found | MEASURED |
| 11 | `24` | `FF` | [6] changes register 7 | MEASURED |
| 12 | `04`, moves alone | status | result of a loop step: three levels (`00`, `04`, `08`) while the loop runs | MEASURED |

Power-on values are equal on two boards (E208 and E246) and equal to the ESP32-C3's in every writable register (E181).
**Receive tuning status, register 12 [3:2].** On ESP32-S3 rev v0.2 with the vendor PHY, this
field read 0 or 2 at 2437 MHz depending on the board. Neither value establishes carrier lock.
See the [E246 readback record](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/s3-rx-tuning.txt).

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
`0x63` reads.

No bit of any analog block changed a front-end, RF or `0x6001D000` word at rest, and no front-end word changed an analog
register: ten bits of four front-end words appeared to move `0x62.5` and a 12-round check showed that register reading
`00` instead of `7F` as often without the bit as with it (`docs/reference/e246-s3-fecouple.txt`).

##### 5.6.3.4 The tuning loop

MEASURED from the host with no firmware (E208), after the cold start of Section 5.6.7.2.

**Table 5-21: Synthesiser tuning loop**

| Step | Register | Value | Observed |
|---|---|---|---|
| At rest | none | none | The code in use, `0x62.5`, sits at `7F`, the top of its range |
| Start | `0x63.3` | [1] set | `0x62.5` settles by itself in `4F`..`5F` from any start value in `0x62.1`; `0x62.12` alternates `00` / `04` / `08`. E249: the bit is the upper bit of the frequency's whole part; set, the target is 60 MHz higher and inside the loop's reach, which is why the code leaves `7F`. The loop runs with it clear too (E249) |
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

> [!WARNING]
> The instrument is the statistics of received noise. A bit that moves the synthesiser's frequency and nothing else
> changes none of them, so "no change" in these two blocks does not mean "no function". The frequency was measured
> afterwards with a second radio on air (Section 5.6.3.6).

##### 5.6.3.6 Frequency, measured with a second board (E247)

The frequency measurements use the vendor PHY in receive mode at 2437 MHz and the sample convention in Section 5.5.7. Shifts for inverted bits are magnitudes (E247).

**Table 5-22: The frequency word**

| Register | Bits | Weight | Measured |
|---|---|---|---|
| `0x63.4` | [7:0] | 117.1875 kHz for the lowest bit, 15 MHz for the highest | single bits [0] to [6]: 117.1, 234.4, 468.7, 937.5, 1875.0, 3750.0, 7500.0 kHz. Our codes `00` to `AA`, every fifth: 585.9 to 586.0 kHz per five codes |
| `0x63.5` | [7:0] | 457.8 Hz for the lowest bit, 58.6 kHz for the highest | single bits [0] to [7]: 0.4, 0.9, 1.8, 3.7, 7.3, 14.6, 29.3, 58.6 kHz. Our codes `00` to `FF`, every seventeenth: 7.78 kHz per step, 116.6 kHz over 255 codes |
| `0x63.3` | [1:0] | 30 MHz and 60 MHz | [0] inverted on channel 6: the carrier locks exactly 30.000 MHz lower. [1] inverted on channel 1: exactly 60.000 MHz higher. Both need the coarse code moved (Table 5-23) |

`0x63.4` and `0x63.5` are one 16-bit binary fraction, `0x63.4` the high byte, and `0x63.3` [1:0] is the whole part
counted from 80:

    carrier = 30 MHz x (N + word / 65536),   N = 80 + 0x63.3[1:0]

The measured range covers N = 80, 81 and 82. N = 83 is unverified.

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

With the loop unlocked, increasing `0x62.1` by one step lowered the carrier by approximately 1.45 MHz. With lock, no shift was resolved.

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

“Not locked” indicates disagreement between the frequencies measured on different channels.

**The forced code** (`0x62.2`, our values). With [7] set, codes `0` to `B` in [3:0] change nothing; `C`, `D`, `E`, `F`
move the carrier by 0.2, 1.6, 3.3 and 4.2 MHz and it is no longer locked (wanders by 15 to 105 kHz). With [7] and [4]
clear, `00` to `0F` change nothing. With [4] set and [7] clear (`10` to `1F`) there is no tone in the passband.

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
| `0x64.5` [4] | gain index 76 to 0, noise down 16 to 22 dB, spectrum goes flat |  | MEASURED |
| `0x64.8` [2] | the same: gain index to 0, noise down 16 to 24 dB, flat |  | MEASURED |
| `0x64.5` [1] | noise down 12 to 17 dB, flatter spectrum, DC moves by about I +30, Q +25 | a gain stage or its bias | MEASURED |
| `0x64.5` [0] | DC moves by I -11 to -19, Q -45 to -49; noise up 1.5 to 2 dB | offset of the Q path | MEASURED |
| `0x64.4` [3] | noise down 3.6 to 4.2 dB | gain or bias trim | MEASURED |
| `0x64.4` [1], [4] | noise down 3.5 to 3.8 dB (third pass only) | the same field, [4:1] | MEASURED once |
| `0x64.9` [7] | noise down 2.5 to 2.9 dB, I larger than Q by 23 to 40% | I path only | MEASURED |

The other 73 holding bits changed nothing that repeated, in noise at gain index 76.

##### 5.6.4.2 Block 0x65: effects on received samples

Power bit `CKGEN_I2C_PU`. Power-on `63 88 10`; three registers, all bits hold.

**Table 5-26: Block 0x65 bits that change the received samples**

| Bit | Effect of inverting it | Confidence |
|---|---|---|
| `0x65.0` [2], [5] | noise down 13 to 25 dB and a flatter spectrum (lag-1 correlation down by 0.30 to 0.37) | MEASURED |
| `0x65.0` [1], [3] | DC of Q moves by -35 to -46, I by +5 to +12 | MEASURED |
| `0x65.0` [4] | DC moves by I +36 to +40, Q -13 to -24 | MEASURED |
| `0x65.0` [6] | DC of Q moves by -31 to -54, and I and Q become correlated (-0.15 to -0.58) | MEASURED |
| `0x65.1` [7] | small: I mean +7 to +18 | MEASURED |

Six bits of register 0 affect the I and Q samples differently.

##### 5.6.4.3 Block 0x67: tables and trims

No power bit: the block answers always and is returned to its defaults only by a reset through the enable pin.
57 registers, all bits hold. The power-on values show its layout:

**Table 5-27: Block 0x67 layout**

| Registers | Power-on | Our reading | Receiver live |
|---|---|---|---|
| 0, 1 | `00 00` | Mode bits | none |
| 2, 3 | `2A F4` | configuration | `0x67.2` [5]: noise down 15 to 20 dB, flatter spectrum, DC moves by I +12 to +18, Q +36 |
| 4 to 19 | sixteen `10` | table of 16 entries, one byte each | `0x67.4` [4]: noise up 1.2 to 1.7 dB; [5]: down 2.3 dB (third pass). Registers 5 to 19: none |
| 20 to 35 | sixteen `1E` | table of 16 entries | none that repeats |
| 36 to 51 | sixteen `90` | table of 16 entries | `0x67.36` [0]: DC moves by I +32 to +36, Q +29 to +36; [1]: I -7 to -9, Q -18 to -22; [2]: I -17 to -19, Q -40 to -41. Registers 37 to 51: none |
| 52, 53 | `00 00` | not known | none that repeats |
| 54, 55, 56 | `55 55 AA` | not known | none that repeats |

In each of the three tables only the first entry acts on the samples, and the receiver sat at one gain index (76)
throughout. Registers 28 to 31 showed no change under the same conditions.

> [!NOTE]
> NOT MEASURED: any other entry in use. That needs the receiver at another gain index, which needs a signal of known level.

##### 5.6.4.4 Block 0x6B: transmit side

Power bit `TXRF_I2C_PU`. Power-on `00 68 36 AB 08 78 A8 59 04 00 D8 07`; registers 1 to 11 hold all bits, register 0 none.

None of its 88 holding bits changed the received samples: 75 with no change and 13 that left the range once and did
not repeat (MEASURED). E244 found the same for 17 values each of registers 1 and 2.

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
move the level by 1 to 3.6 dB.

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

The measured changes are packet levels at 1 Mbit/s. The function of the quartet is undetermined.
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
the synthesiser and the receive chain.

> [!WARNING]
> **Avoid setting `0x61.5` [4].** After repeated writes with this bit set on one S3, the synthesiser
> code stayed at `00` and block `0x63` no longer held writes. Cycling the enable pin did not restore
> operation. Recovery after removing board power was not measured ([E272](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md#L10702-L10709)).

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

##### 5.6.5.4 Block 0x6A: radio controls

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
than any other block.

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

MEASURED at rest (E208): all 32 bits of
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

**Balance bits, `+0x078` [30:28] and `+0x070` [20] (MEASURED).** `+0x078` [28] and [29] each move the I-Q correlation
by -0.15 to -0.20; [30] changes the ratio of I to Q deviation from 1.0 to 0.55. `+0x070` [20] does what `+0x07C` [27]
does (I larger by 34 to 46%, correlation +0.09 to +0.14). All four act the same with `+0x07C` [27] inverted, so they are
separate from that switch. Bits [27:22] of `+0x078` change nothing.

**Per-path fields, `+0x074` (MEASURED).** Bits [8:3] act on Q only and bits [17:12] on I only. Each bit raises the
noise of its path (Q field, bits 3 to 8: +0.4, +1.7, +3.1, +8.9, +13.1, +15.5 dB in the third pass) and moves its mean
(I field, bits 14 to 17: 21, 42, 81, 160 counts). The function of these fields is undetermined.

**DC offset switch, `+0x104` [28] with `+0x110` [22] and [23] (MEASURED, E244 and E246).** Bit [28] inverted moves
the mean by I -58 to -62, Q -17 to -18 on this boot (E244: I -155 to -186, Q -55 to -77); `+0x110` [22] moves I
alone (-45 to -47) and [23] Q alone (-18). With `+0x104` [0] held inverted none of the three has any effect, nor has
`+0x110` [26]: bit [0] decides whether the port's bits act at all.

##### 5.6.6.4 Level, bandwidth and the bits that stop the samples

- **`+0x088` [23:19]** (MEASURED): bits 19 to 22 lower the noise by 2.3, 4.6, 7.6 and 15 to 16 dB, close to a
  binary-weighted field in steps of 2.3 dB, with no change of gain index. Bit 23 raises it by 18 to 31 dB and the gain
  index falls by 11 to 76 as the receiver's own gain control reacts.
- **`+0x100` [21:20]** (MEASURED on channel 14 in two passes; on channel 1 only bit 21 repeated): the lag-1 correlation of the noise drops, so the
  spectrum is wider.
- **`+0x058` [0]** (MEASURED, four passes): noise up 30 to 36 dB and a DC of several hundred counts in both paths.
- **Samples stop** (MEASURED, 4 of 4 in each of three passes): `+0x070` [28], `+0x08C` [26], `+0x110` [9], [15] and
  [26]. `+0x110` [26] leaves them at I -372, Q -475. In block `0x66`, `RSTB_DIV_ADC` does the same.

##### 5.6.6.5 The RF page

1024 words at `0x6001C000`; 229 hold at least one bit (Section 5.6.12.13), 97 of them below `+0x400`. The page reads zero
until the system clock is on the PLL and a bit of `SYSTEM_WIFI_CLK_EN` has been set (E179, E209). At rest no RF word
follows any analog bit (first 64 words observed).

With the receiver live the words below `+0x400` were swept: 2577 holding bits, 17 changed the samples four times in
four (one pass, channel 14; not re-run on channel 1). Most of them move the gain index, which no front-end bit and
only two analog bits do.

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

`RF+0x0B8` [0] changes the reported gain index. `RF+0x13C` [21:19] change it in steps of 2, 4 and 8. No bit from `+0x200` to `+0x3BC` held a write with the receiver live.

##### 5.6.6.7 Cold-start readback

Without a vendor PHY call, the front end returned converter samples and the synthesiser reported
a code. Neither reading establishes reception of a known signal or carrier lock (E248, E249).
The following values apply to the cold-start state with gain index 48.

| Bit or field, our write | Effect |
|---|---|
| `0x66.4` [0] `RSTB_DIV_ADC` cleared | no word differs any more |
| `0x66.10` [2] `BBADC_INPUT_SHORT` set | I spreads to -29..-1 and 1992 of 2048 words differ |
| `0x67.2` [6], [7] set | the sign of both means turns over: I +46 to +49, Q -30 to -27 |
| `0x67.2` [5] cleared | I +6, Q +29 to +35 |
| `0x67.40` [0], [2] inverted | I -160, Q +138 to +143; and I -62 to -58, Q +56 to +62 |
| `0x6A.0` [6], [7] | means move by 5 to 22 counts |
| front end `+0x078` [10:2], [21:13] | the mean of Q, of I, moves by 3.5 counts a code step; a higher code lowers it |
| front end `+0x078` [28], [29] | the sign of Q, of I, turns over |
| front end `+0x094` [6:2] | both means multiplied by 1.12, 1.26, 1.57, 2.5 and 6.2 for bits 2 to 6 |
| front end `+0x088` [22:18] | both means multiplied by 1.12 for bit 18 and by 0.79, 0.64, 0.40, 0.16 for bits 19 to 22; bit 23 puts them at the rails |
| front end `+0x070` [28] set, `+0x08C` [26] cleared | both samples zero |
| `RF+0x0B8` [0] | the index in the captured word reads 0, the samples do not change |
| every bit of blocks `0x61`, `0x62`, `0x63`, `0x64`, `0x65`, `0x69`, `0x6B`, `0x6D` (the five registers with a bit that stops the chip left out) | nothing |

##### 5.6.6.8 Transmit level and synthesiser code

With the vendor PHY running, the following bits changed a transmitted tone. The effects give
the change in level for one bit inverted, relative to the original tone (E249).

**Table 5-35c: Transmit level changes of at least 6 dB**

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

##### 5.6.6.9 State-dependent effects

The cold-start column describes synthesiser code readback. The running column describes changes
with the vendor PHY enabled (E269, E270).

**Table 5-35g: Bits whose effect depends on the state**

| Bit | Cold start | With the vendor's bring-up running |
|---|---|---|
| `0x61.6` [6] | the search stops at code `00`, and does not recover when the bit is put back | nothing, receive or transmit |
| `0x6A.1` [1], [2] | the search stops at code `00` | the carrier moves by 71 kHz and by 10 MHz; the synthesiser's registers read the same |
| `0x6A.1` [0] | the code is changed after the bit is put back | nothing |
| `0x62.2` [7], `0x62.4` [5], `0x62.8` [6], `0x62.9` [4], [5], `0x62.11` [6], `0x63.1` [0] | move the code | none seen in E246, E247 or E249 |
| `0x65.0` [1] to [6] | none on the samples (E248) | [4], [5], [6] take away both paths, [2] only receive, [1], [3] only the tone |
| `0x62.2` [3:0] (E270) | none with [7] clear, the reset state; with [7] set the field moves the code over 20 steps (Table 5-35h) | not tested as a field |
| `0x62.8` [3:0] (E270) | none bit by bit; the value `F` lowers the code by 12 to 20, the value `D` sends it to the top | not tested as a field |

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

The reported code does not establish the emitted frequency.

#### 5.6.7 Programming sequences

Each sequence uses only our own writes. Addresses of `RTC_CNTL_ANA_CONF` and `ANA_CONFIG` are the published ones.

##### 5.6.7.1 One analog-bus transaction

```c
#define REG(a) (*(volatile uint32_t *)(a))
/* sel: the block's select bit (Table 5-12; 22 for block 0x61). data < 0 reads. */
static int ana(uint8_t block, uint8_t reg, int sel, int data)
{
    uint32_t conf = REG(0x6000E044), conf2 = REG(0x6000E048), v;
    REG(0x6000E044) = (conf | 0x7FFu << 8) & ~(1u << sel);
    REG(0x6000E048) = conf2 & ~0x1FFF0u;              /* every block on the command word 0x6000E004 */
    REG(0x6000E004) = block | reg << 8 | (data < 0 ? 1u << 26 : (uint32_t)data << 16 | 1u << 24);
    for (unsigned i = 0; i < 100000; ++i) {
        v = REG(0x6000E004);
        if (!(v & (1u << 25))) break;
    }
    REG(0x6000E048) = conf2; REG(0x6000E044) = conf;
    if (v & (1u << 25)) return -1;
    return data < 0 ? (int)((v >> 16) & 0xffu) : 0;
}
```

Use exclusive access to the bus. This example returns the byte on a read, 0 on a completed write and
−1 if the busy bit remains set. Stop the sequence on timeout. The 100,000 polls follow the limit in
[`fw/poke`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/fw/poke/main/main.c#L322-L338).
The maximum hardware transaction time is NOT MEASURED.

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
state (E249). Whether the oscillator is then on the target is NOT MEASURED.

##### 5.6.7.4 Capture samples and compute their statistics

The capture engine is in the Wi-Fi MAC block (E223, E225). With a receiver running:

1. Select lanes 0 to 3 with `0x60033D90` = `0x000C2040`. Reserve the bank at `0x3FCD0000` from the heap before handing it to the engine with `0x600C101C` = 4.
2. `0x60033D5C` = `0x80000000 | n`, then the same with bit [19] set: n words are captured, at 80 per microsecond.
3. Wait for bit [18]. Clear the word and `0x600C101C`.
4. Decode [9:0] and [19:10] as signed values (Section 5.5.7). The gain index is in [27:20].

Capture complete confirms that the buffer filled. It does not identify the receiver frequency.

##### 5.6.7.5 Reach block 0x61 while the vendor receive test runs

Clear `ANA_CONFIG` [22] before the transaction of 7.1 and set it again afterwards.

#### 5.6.8 Operating limits

The frequency relation in Section 5.6.3.6 was measured with the PHY active. At cold start the
search code can change without a detectable carrier. [Measurements and conditions](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md) cover
E246 to E249, E269, E270 and E272.

The `small` tag marks a change below the reporting thresholds of 1 dB in noise power,
12 counts in the mean, 0.05 in I-Q correlation, 15% in the I/Q deviation ratio or 0.03 in lag-1 correlation.

#### 5.6.9 Evidence index

| Entry | Subject | Sections |
|---|---|---|
| [E246](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-live-analog.txt) | Analog fields and received samples | 5.6.3 to 5.6.5, 5.6.12 |
| [E247](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-method.txt) | Frequency scaling and sign | 5.5.7, 5.6.3.6 |
| [E272](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-dead.txt) | Access warning for `0x61.5` | 5.6.5.1 |

#### 5.6.10 Register data

[Analog writable bits](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-bits-analog.txt) and
[front-end writable bits](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-bits-front-end.txt) are indexed by address.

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

ESP32-S3 rev v0.2. Values apply under the following conditions (E246).

- **Power-on**: read in download mode straight after a reset through the UART bridge, the four analog power bits set by us.
- **Holds**: mask of the bits that read back inverted after being written inverted, one at a time.
- **At rest**: other registers that read differently (3 of 3) with the bit inverted, firmware running, no vendor radio call.
- **Receiver live**: what the received samples do with the bit inverted alone while the vendor receive test runs on Wi-Fi channel 14
  (4 of 4 against a baseline taken just before). No entry means no change that repeated. `small` means a statistic left its range by less than the thresholds in Section 5.6.8.
  `(channel 14 only)`: the re-run on channel 1 showed no change of the same kind and sign. Block `0x61` and the RF page were not re-run.

##### 5.6.12.1 Analog block 0x61, 9 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `0F` | `FF` | [0] `ULP_IR_RESETB` | [0] firmware stops | [0] firmware stops; [3] small (mI) |
| 1 | `02` | `FF` |  |  |  |
| 2 | `08` | `FF` |  |  |  |
| 3 | `49` | `00` | [3] `ULP_BG_O_DONE_FLAG`; [0] `ULP_O_DONE_FLAG` |  |  |
| 4 | `7C`, differs from reset to reset | `00` |  |  |  |
| 5 | `00` (E210) | Mask undetermined. Inverting [0] stops the loader. Avoid setting [4] (Section 5.6.5.1, E272) | [6] `ULP_IR_FORCE_CODE`; [2:0] `BOD_THRESHOLD` | [4] firmware stops | [4] firmware stops |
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

### 5.7 Limits

The register data does not establish a complete cold-start sequence for an operational receiver
or transmitter. Receive statistics depend on the channel and gain setting.

## 6. ESP32-C6

For BLE reception, start with the [hardware diagram and programming sequence](#610-receive-path).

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
| Analog block access | `I2C_ANA_MST_ANA_CONF1` (`0x600AF81C`), `I2C1_CTRL` (`0x600AF804`) | In download mode, clear the target bit in `0x00FFFFFF` and issue the command on `I2C1_CTRL`. For firmware routing see Section 6.6.2.4. | MEASURED |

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

| Part | Range | Comparison word | Writable words | Confidence |
|---|---|---|---|---|
| A | `+0x000`..`+0x1FF`, mirrored up to `+0x7FF` | none found | 72 | MEASURED |
| B | `+0x800`..`+0xBFF` | `0x02201240` at `+0xBFC` | 196 | MEASURED |
| C | `+0xC00`..`+0xCFF`, mirrored up to `+0xFFF` | none found | 17 | MEASURED |

Part B repeats every `0x100`: its 196 writable words are 4 × 49, and the same value is read at `+0x8FC`, `+0x9FC`, `+0xAFC`
and `+0xBFC`. Table 7-18 counts one period (49 words, comparison word `+0x8FC`).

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

**Table 6-9a: ESP32-C6 analog blocks.** The final three columns count writable bits with and without measured effects and bits left untested. Values apply with the vendor PHY running (E247, E268 and E271).

Counted by `tools/trace/e268_tables.py`.

| Block | What it does | How sure | Evidence | Effect | None seen in the state tested | Not written |
|---|---|---|---|---|---|---|
| `0x62` | Synthesiser: the oscillator. Its enable, its coarse tuning code, the search that finds the code | MEASURED | carrier vanishes without the enable and moves 1.6 MHz a code (6.6.4.2, 6.6.4.8); 5 bits take a received tone away (6.6.12) | 10 | 86 | 0 |
| `0x63` | Synthesiser: the divider that sets the frequency. A 16-bit fraction in units of 60 MHz | MEASURED | every bit of the word moves the carrier by its binary weight (6.6.4.8) | 28 | 28 | 0 |
| `0x6B` | Transmit level controls | MEASURED | 6 bits move the transmitted tone by 2 dB or more (12 by 1.2 dB), none changes what the receiver reads; power bit named `XPD_TXRF_I2C` (6.6.5, 6.6.12) | 6 | 98 | 0 |
| `0x67` | Receive and transmit controls | MEASURED | `0x67.2` [5] takes the received signal away entirely, `0x67.24` [5] and `0x67.25` [5] cost it 8 to 22 dB, `0x67.0` [6] costs the transmitted tone 10 dB; 252 bits show nothing (6.6.5, 6.6.12) | 4 | 252 | 0 |
| `0x6A` | Bias | PUBLISHED; MEASURED that it feeds the synthesiser and the receive chain | `regi2c_bias.h`; one bit makes block `0x63` stop answering at rest (6.6.2.7) and takes the tone away; four bits cost the receiver 18 to 46 dB (6.6.13); four bits are published as a supply's code and were not written | 5 | 23 | 4 |
| `0x61` | Low-power bias and the brown-out detector | PUBLISHED; MEASURED that the radio needs it | `regi2c_lp_bias.h`, `regi2c_brownout.h`; one bit makes blocks `0x63` and `0x6A` stop answering (6.6.2.7); one takes both signals away, one changes the tone's level, two move the carrier by 1.4 and 3.5 kHz (6.6.13); three bits end the connection | 4 | 57 | 3 |
| `0x66` | System PLL: the clock of the digital side | PUBLISHED; MEASURED that the receiver depends on it | `regi2c_bbpll.h`; three bits cost the receiver 26 to 73 dB, none changes the tone (6.6.13) | 3 | 69 | 0 |
| `0x69` | SAR converter (the ADC pins) and temperature sensor. Not part of the radio | PUBLISHED | `regi2c_saradc.h`; no bit acts on the receiver or the tone (6.6.13) | 0 | 64 | 0 |
| `0x6D` | Regulators of the digital supplies | PUBLISHED | `regi2c_dig_reg.h`; no bit acts on the receiver or the tone (6.6.13); 26 bits are voltage codes and switches and were not written | 0 | 70 | 26 |
| all nine | | | | 60 | 747 | 33 |
| Receive amplifier, mixer, filter and the converters | On the ESP32-S3 these are blocks `0x64` and `0x65`. On this chip those ids do not answer (6.6.2.1) | not found | where this chip keeps them is not known; its memory-mapped front end is not mapped | | | |

“None seen” applies only to the measured state and resolution. Table 6-57 lists effects that depend on the initial state.

#### 6.6.1 Overview and scope

This section describes the analog side of the ESP32-C6 as far as it has been measured from the register side: the
internal bus that reaches the analog blocks, the power bits that switch them, every register of the nine blocks that
answer, and the search that tunes the radio's synthesiser. The vendor publishes names for five of the nine blocks and
for a part of their registers. It publishes nothing for the four blocks of the radio (0x62, 0x63, 0x67, 0x6B).

The host measurements use download mode. Sections 6.6.4.8, 6.6.5, 6.6.12 and 6.6.13 also include
firmware measurements. The carrier and receiver measurements use the vendor PHY. Section 6.6.2.4
distinguishes the bus routing in firmware from the download-mode observations.

Section 6.6.6 gives the programming sequences. Section 6.6.11 lists the register values and masks.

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
| Receiver energy and transmit level | Effects depend on power state and PHY configuration. | 6.6.12, 6.6.13 | MEASURED |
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
| MEASURED | Observed on the silicon revision in Table 1-1 |
| PUBLISHED | Taken from a published ESP-IDF header or source file, named where it is used |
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
| `0x600AF800` | `I2C_ANA_MST_I2C0_CTRL` | Master 0. No block answered here in the download-mode test | MEASURED |
| `0x600AF804` | `I2C_ANA_MST_I2C1_CTRL` | Master 1. All nine blocks answered here in the download-mode test | MEASURED |
| `0x600AF818` | `I2C_ANA_MST_ANA_CONF0` | [23:0] hold a write; [31:24] read only, status (Table 6-15) | MEASURED |
| `0x600AF81C` | `I2C_ANA_MST_ANA_CONF1` | Block select: all ones in [23:0] with the block's bit clear | PUBLISHED; MEASURED |
| `0x600AF820` | `I2C_ANA_MST_ANA_CONF2` | `0x00000004` in the download-mode test. Bits [12:8] select masters for five blocks (Section 6.6.2.4) | PUBLISHED; not written here |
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

In download mode all nine blocks answered on `I2C1_CTRL` (E243, E245). In firmware,
[`fw/poke`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/fw/poke/main/main.c#L347-L360)
reads `I2C_ANA_MST_ANA_CONF2` (`0x600AF820`) to select the command register for each block below.

**Table 6-16a: C6 analog master selection in firmware ([E271](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md#L10657-L10660))**

| Block | `0x6A` | `0x66` | `0x61` | `0x69` | `0x6D` |
|---|---|---|---|---|---|
| `ANA_CONF2` bit | [8] | [9] | [10] | [11] | [12] |

1. For these five blocks, use `I2C0_CTRL` when the corresponding bit is set and `I2C1_CTRL` when clear.
   For `0x62`, `0x63`, `0x67` and `0x6B` the firmware uses `I2C1_CTRL`.
2. Write `I2C_ANA_MST_ANA_CONF1` = `0x00FFFFFF` with the block's select bit clear (Table 6-13).
3. Write `block | (reg << 8)` to the selected command register for a read. For a write, include
   `(data << 16) | (1u << 24)`. Reads require no flag.
4. Poll bit [25] of the same register. When it clears, read data is in [23:16]. If busy persists,
   see Section 6.6.6.1.

For a field that holds a write, verify the value by readback. The earlier E268 writes to the five
blocks in Table 6-16a did not take effect. E271 verified the writes after selecting the master per block.

##### 6.6.2.5 Power bits

**Table 6-17: `PMU_RF_PWC` (`0x600B0154`), bits [31:26]**

| Bit | Published name | Blocks that answer only with it | Other effect seen | Confidence |
|---|---|---|---|---|
| [31] | `XPD_PLL_I2C` | 0x62, 0x63 | `I2C_ANA_MST_ANA_CONF0` [27] reads 1 | MEASURED |
| [30] | `XPD_CKGEN_I2C` | none | none | MEASURED |
| [29] | `XPD_RFRX_PBUS` | none | Clearing it reduced the tone bin in [Wi-Fi test RX](#610-receive-path) (E290) | MEASURED |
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
far. A reset of one bit does not establish the state of other bits in the same word.

##### 6.6.2.7 Blocks that depend on other blocks

> [!WARNING]
> **HW QUIRK.** Two bits outside the synthesiser make blocks stop answering: every register of the block reads `ff`
> while the bit is in that state, and writes to the block are lost.

**Table 6-20: Bits that stop a block answering** (3 of 3 each, MEASURED)

| Bit | State | Blocks that read `ff` | Also |
|---|---|---|---|
| `0x61.0` [0], published `IR_RESETB` | 0 | 0x63, 0x6A | `0x61.3` reads `40`, `0x61.4` `80`, `0x62.12` `08`, `0x66.8` `50` |
| `0x6A.2` [3] | 0 | 0x63 | `0x62.12` reads `08` |

Both blocks answer again when the bit is set.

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

No bit of any other block ended the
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
in bit [24] of that word: 10 cycles, then neither bit, then both (MEASURED).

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
| `0x62.5` | `a4` | RO | Code readback | MEASURED |
| `0x62.6` | `0c` | RO | Shows forced code A; `08` when disabled | MEASURED |
| `0x62.7` | `03` | RO | Status (6.6.4.3) | MEASURED |
| `0x62.8` to `0x62.10` | `80 f0 a0` | R/W | No effect seen at rest or on the search | MEASURED |
| `0x62.11` | `24` | R/W | [6] set: code `00`, no search | MEASURED |
| `0x62.12` | `00` | RO | Status (6.6.4.3) | MEASURED |
| `0x62.13` | `00` | RO | Read `00` in every run | MEASURED |
| `0x62.14` | `85` | RO | Shows forced code B | MEASURED |
| `0x62.15` | `30` | R/W | Forced code B: [6:5] mode, [4:0] code. [6:5] = 00: no search | MEASURED |
| `0x62.16` | `07` | R/W | [0] cleared: `0x62.17` reads `00`. In RX, [3] selects the 5/6 response (6.6.4.9) | MEASURED |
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
| `05` | Seen with forced code A on (E243). [Other observed values](analog-readback.md#register-12-during-forcing) include `00` and `01`. Also seen with `0x6A.2` [4] clear |
| `02` | `0x62.4` [5] clear |
| `01` | `0x62.8` = `ff` (E243) |

E243 also read `04` with `0x63.1` [5] or `0x63.4` [2], [3] inverted. E245 did not.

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
[7:4] set gives `00`.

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
across the measured range.

##### 6.6.4.6 Forced codes

**Table 6-36: Three forced codes** (every value, MEASURED, E243)

| Write | Read back in | Otherwise reads |
|---|---|---|
| `0x62.2` [7] set, code in [3:0] | `0x62.6` [3:0]; `0x62.6` keeps the last one when [7] is cleared. `0x62.12` can read [`00`, `01` or `05`](analog-readback.md#register-12-during-forcing) while forced | `0c` |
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
  of 30 MHz (Section 5.6.3.6).
- **The loop holds.** The first capture after a write, a few milliseconds later, reads the new frequency, and the five
  after it agree within 0.0 to 0.3 kHz.

**Table 6-38: How far the loop follows** (coarse state as the tone call for channel 5, 2432 MHz, left it)

| What was changed | Locked | Outside that |
|---|---|---|
| The word | from `2800` (2409.4 MHz) to `DC00` (2451.6 MHz): 42 MHz without touching anything else | below, the carrier stays between 2409.4 and 2410 MHz and wanders by 17 to 760 kHz between captures; above, it sits 7 to 10 MHz lower than asked and wanders by 0.1 to 9 MHz |
| The coarse code `0x62.1`, our codes, every fourth | `A4` to `B8`: the offset stays within 0.3 kHz | `A0` 8.0 MHz higher and `9C` 14.2 MHz higher, `BC` 9.4 MHz lower, none locked (wander 31 to 80 kHz); no tone in the passband for the other codes |

With the loop unlocked, increasing `0x62.1` by one step lowered the carrier by approximately 1.6 MHz. With lock, no shift was resolved.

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
search of Section 6.6.4.4, with no vendor call; another temperature or a second board.

##### 6.6.4.9 Receive divider and direct tuning (E278)

**Attribution.** [ESPARGOS](https://espargos.net/espsdr/) documented raw I/Q capture.
[h0m3us3r's eSpDR](https://github.com/h0m3us3r/eSpDR) identified the divider bit
and 5/6 ratio. [Konrad Beckmann](https://github.com/kbeckmann/esp32-multiband-sdr)
reported the C6 mixer model and external receive tests. We used his
[crystal harmonic method](https://kbeckmann.github.io/esp32-multiband-sdr/docs/findings.html#lo)
with our own [RAM probe and analysis](../tools/trace/c6_divider.py).

**MEASURED.** On C6 rev v0.2, set bit 3 of block `0x62`, register **16 decimal**
(`0x10`) after Espressif's receive test starts. Capture with Section 6.8.
For nominal PLL settings 2437, 2442, 2447, 2452 and 2457 MHz, the strongest
noncentral bins were −9.170, −5.000, −0.830, +3.330 and +7.500 MHz.
Clearing the bit removed that sequence. The offsets fit 5/6 of the PLL
setting minus 2040 MHz, harmonic 51 of the 40 MHz crystal.

Leaving the channel call at 7, our own writes to `0x63.4` and `0x63.5`
moved this line by 3.125 MHz per `0x1000` of the word. Section 6.6.4.8
predicts 3.750 MHz per step before conversion. [E278 results and controls](measured-behaviour.md#e278----c6-receive-divider-and-direct-tuning-2026-12-31)
cover 18 RAM boots. External multiband reception, the destination of the
missing E247 transmit tone and cold start without the vendor PHY remain open.

**Reproduce.** Follow the [C6 UART RAM build](../fw/README.md#c6-capture-with-the-poke-server).
Run `c6_divider.py` with setting `7`, then `words`. Compare the signed peak
in the 5/6 column of the [E278 data](reference/e278-c6-divider.txt).

| Channel 7 operation | Measured offset on both boots of the word test |
|---|---:|
| Set bit 3, leave the channel word unchanged | −5.000 MHz |
| Write `B000` to the frequency word, high byte first | −5.625 MHz |
| Write `D000` | +0.625 MHz |
| Restore the original word with bit 3 still set | −5.000 MHz |

Restoring the divider byte reduced the local contrast around ±5 MHz to
5.1 and 4.6 dB. The probe checks register readback and resets the board.
It runs separately from the Bluetooth LE and Wi-Fi firmware. An internal
clock can leak into the samples, so these measurements alone cannot
establish reception of an external signal.

On C6 rev 0.2 the frequency word also responded through the eight byte
pairs `04/05` through `E4/E5` in steps of `0x20` on block `0x63`. After
channel 7 RX startup, a write through any of these pairs read back through
all eight (128/128). Treat these as aliases of one word. See the
[receive measurements](c6-rx-aliases.md) for the spectral comparison.

#### 6.6.5 Block 0x6B

Powered by `PMU_RF_PWC` [28], published as `XPD_TXRF_I2C`. Reset values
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

Follow Section 6.6.2.4. The download-mode sequence uses `I2C1_CTRL`. In firmware check Table 6-16a first.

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

#### 6.6.7 Operating limits

The search result is a code readback. Independent carrier lock from a cold start has not been
verified. Frequency and level data apply with the vendor PHY running.
[Measurement records](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md) cover E243, E245, E247, E268 and E271.

#### 6.6.8 Evidence index

| Entry | Subject | Sections |
|---|---|---|
| [E243](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e243-c6-bus.txt) | Analog bus and clock | 6.6.2 |
| [E245](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-synth.txt) | Synthesiser search and forced code | 6.6.4, 6.6.6 |
| [E268](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e268-c6-rx.txt), [E271](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e271-c6-knock-rx.txt) | Receiver energy and state-dependent fields | 6.6.12, 6.6.13 |
| [E272-C6](reference/e272-c6-capture.txt), [E273](reference/e273-c6-poke.txt) | SRAM selection, capture trigger and sample statistics | 6.8 |
| [E278](reference/e278-c6-divider.txt) | Receive divider and frequency word after vendor RX startup | 6.6.4.9, 6.8 |

#### 6.6.9 Register data

The [analog register table](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-map.txt) lists readback and writable masks.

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

ESP32-C6 rev v0.2 with the vendor PHY enabled. Received energy at 2445 MHz was read through the ESP-IDF IEEE 802.15.4 driver. The reference levels were −38 dBm with a tone and −104 dBm without it.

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
The frequency word controls the transmitted carrier (Table 6-37). Its effect was not resolved by the receiver energy reading. For blocks `0x61`, `0x66`, `0x69`, `0x6A` and `0x6D`, only E271 verified that writes took effect.

**Table 6-55: Coverage** (807 writable bits)

| Test | Bits tested | With an effect | Evidence |
|---|---|---|---|
| Receiver's energy reading | 807 | 18: 10 here, 8 more in the five blocks once their writes landed | E268, E271 |
| Transmitted tone: frequency, level | 807 (512 in E247, 295 in E271) | 50: 38 of the synthesiser, 6 of 0x6B, 1 of 0x67, 4 of 0x61, 1 of 0x6A, at 1 kHz or 2 dB | E247, E271 |
| Either | 807 | 60 | |
| Not written | 33 | | E245 |

NOT MEASURED: received samples (noise spectrum, DC, I/Q balance), which is what the ESP32-S3's sweep had; anything
through the vendor's rewrite at the start of a receive; two bits together; the regulator codes.

#### 6.6.13 State-dependent effects

With the vendor PHY enabled, inverting `0x61.7` bits [0], [1] and [2] individually shifted the
carrier by 0.6, 1.4 and 3.5 kHz respectively. The synthesiser register readback did not change.
The cold-start column below refers to search code readback (E271).

**Table 6-57: Bits whose effect depends on the state**

| Bit | Cold start | With the vendor's bring-up running |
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

### 6.7 Open items

**Table 6-52: Open items**

| Item | Status | Section |
|---|---|---|
| A carrier from our own synthesiser search, with no vendor call | NOT MEASURED | 6.6.4.7 |
| Blocks 0x64 and 0x65: no answer under any power setting, master or select bit | MEASURED (E245) | 6.6.2.1 |
| What firmware start-up provides for Bluetooth access that download mode lacks | NOT MEASURED | 6.4.1 |
| Function of the raw-interrupt sources at `+0xDE4` and `+0xDEC` | NOT MEASURED | 6.5.1 |

### 6.8 Data dump block

Base `0x600A9000`, separate from the Wi-Fi MAC. E272-C6 on C6 rev v0.2, [measurements](reference/e272-c6-capture.txt).
In `MODEM_SYSCON` at `0x600A9800`, set bit 31 at +4 and +8 and pulse bit 31 at +0x10.
The date at dump +0x20 read `0x02202221`.

| Register | Bits | Observed effect (E272-C6) |
|---|---|---|
| `0x60095004` | [10:8], [16] | One of bits 8, 9, 10 hands over SRAM starting at 0x40800000, 0x40820000, 0x40840000 respectively. Bit 16 adds 64 KiB |
| Dump +0x04 | [14:0] | Count in words. 16384 completed, 16385 did not within 5 ms |
| | [16:15] | Codes 0..3 give about 32/16/10.67/6.4 Mword/s with SYSCON +4[21] clear and 80/40/26.67/16 with it set during RX |
| | [31], [17], [19] | Enable, rolling history, software trigger. With [17] clear the trigger starts the writer. With [17] set it freezes the history |
| | [18] | Completion. Also sets with no SRAM assigned |
| Dump +0x08 | [18:15] | Set to 15 before enabling for software trigger |
| | [14:0] | Write index. Oldest slot after freezing a full 257-word history |
| Dump +0x14 | [23:0] | `0x0C30C3` gave four equal bytes. `0x0C2040` gave changing data in RX. Signed 10-bit I/Q in bits [19:0] is inferred |

Reserve the entire selected SRAM region before use. Clear control and return ownership before reading
the buffer. The [RAM experiment](../experiments/c6dump/main/main.c) uses Espressif's receive test on channel 6.
E278 used these fields to measure the 5/6 response on channels 1 to 13 (Section 6.6.4.9).

### 6.9 Channel request and receive clocks

ESP32-C6 rev 0.2, UART0 loader reset, 40 MHz crystal. The channel flag
and the data dump completion flag in Section 6.8 are independent checks.
The [public sleep code](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_hw_support/lowpower/port/esp32c6/sleep_phy.c)
identifies reset, request and completion. The role of bit 25 below is
measured on this board. Its internal function remains unknown.

| Register | Bit | Measured behavior and access conditions |
|---|---|---|
| `0x600A00C0` | 30 | Hold low to reset the channel controller. After release, check that DONE is clear before pulsing the request. |
| `0x600A00C0` | 25 | Set through reset and request in the working cases. With this bit clear the pulse alone gave no completion. |
| `0x600A00C0` | 14 | A high then low pulse with bit 25 set allowed completion. Bit 25 alone gave none. |
| `0x600A00CC` | 8 | Channel DONE. Can assert with the RF power controls clear and I/Q constant. |
| `0x600AF01C` | 2 | Force modem I²C master clock on. The enable at `0x600AF018[2]` alone did not substitute in this state. |
| `0x600A9818` | 16, 13 | Forcing FE APB and FE 80 MHz together was sufficient with the PLL and I²C clock settings below. Omitting FE 80 MHz prevented completion. |
| `0x600A9818` | 10 | With the clock map zero, forcing Wi-Fi APB on allowed the AGC disable write at `0x600A7030[29]` to hold and stop the repeating digital pattern. |
| `0x600A9814` | 14 | In initialized RX, clearing FE 160 MHz stopped I/Q variation while channel requests still completed. |

The standalone test selected the PLL with the 80 MHz CPU divider,
forced the modem I²C master clock on and used FE mask `0x12000` in
`0x600A9818`. With `0x600A980C` and `0x600A9814` zero, 64/64 requests
completed within 10,000 status reads. Writing the same FE mask to
`0x600A9814` as well gave another 64/64. No PHY startup ran in the RAM
program. Frequency lock and live reception require separate measurements.
See the [channel results](reference/c6-channel.txt),
[AGC results](reference/c6-bb-clock.txt) and
[test conditions](../experiments/c6bb/CHANNEL.md).

### 6.9.1 Channel code at manual completion and BLE RX READY

ESP32-C6 rev 0.2, 40 MHz, IDF RAM startup after UART loader reset.
Bit 25 was set and bit 30 released. The measurements use the modem
clocks and receive power conditions in the
[access procedure and results](../experiments/c6air/OFFSET.md).

| Register | Bits | Measured behavior |
|---|---|---|
| `0x600A00C0` | 13–7 | Manual input. With bit 14 pulsed, the channel code followed this field. |
| `0x600A00C0` | 24–21 | Signed four-bit adjustment to the automatic RX input, −8 through +7. Bit 23 alone adds four. |
| `0x600A00C4` | 14–8 | After a manual pulse, the manual input. At RX READY without a pulse, the BTMAC input plus the signed adjustment, modulo 128. |
| `0x600A206C` | 12–6 | At READY, the unadjusted seven-bit input written to BTMAC `0x600A1508`. |

These are readback relationships. They do not establish frequency or lock.
[Manual and RX samples](../experiments/c6air/results/pair/gate.txt) ·
[Initialized RX comparison](../experiments/c6air/results/pair/gate_ref.txt).

### 6.9.2 Automatic receive fraction bytes

On C6 rev 0.2 with a 40 MHz crystal after PHY startup, four five-bit
fields of `0x600A00D8` showed the same behavior at RX READY. The tested
fields were [9:5], [14:10], [19:15] and [24:20]. Control was
`0x42000000`, with the request at BTMAC +0x508 and no manual pulse.

| Field value | Block 0x63 readback |
|---|---|
| 7 | Offset 5 followed the low byte of the fraction. |
| 8 | Offset 4 followed the high byte of the fraction. |

With the two values in adjacent fields and the rest of D8 zero,
either order gave `floor(code × 65536 / 60) mod 65536` for codes
0, 1, 2, 4, 28, 59, 60 and 82. The same writes without PHY startup
left both bytes at DD. The fraction alone cannot confirm packet
reception. [E289](measured-behaviour.md#e289----c6-channel-code-to-synthesizer-fraction-2027-01-02) ·
[Initialized readings](../experiments/c6air/results/pair/drive_ref.txt) ·
[Independent readings](../experiments/c6air/results/pair/drive.txt).

### 6.9.3 Modem I²C command pairs

C6 rev 0.2, 40 MHz crystal, UART loader reset. With the master clock
running as in §6.6.2, set `0x600AF01C[5]` and `0x600AF028[8]` with
`0x600AF028[9]` clear. These are the tested access conditions. The
individual bits have not been shown necessary.

| Address | Measured access and effect |
|---|---|
| `0x600AFC00 + 4 × i` | 64 distinct command slots, i = 0…63. Markers written here read back at the same index at FC00, FD00, FE00 and FF00 within the modem window. |
| Command bits [23:0] | For the tested writes, [23:16] data, [15:8] offset 4 or 5, [7:0] block 0x63. |
| `0x600AF810` | Master 1 enable [31], inclusive end [27:22], start [21:16]. Single-slot requests and adjacent pairs updated the selected fraction bytes. Master 0 requests left this pair unchanged. |
| `0x600AF814` | [2:0] read 1 before the request and 100 µs later. A high DONE sample alone does not identify a fresh transfer. |

The probe cleared the request after 100 µs and checked the fraction
20 µs later. No minimum delay was measured. Transfers worked without
PHY startup. [E291](measured-behaviour.md#e291----c6-modem-i2c-command-pairs-and-ble-reception-2027-01-02) ·
[Commands, conditions and readback](../experiments/c6air/BURST.md).

### 6.10 Receive path

![ESP32-C6 receive path from RF input through BTBB and BTMAC to SRAM, with two tuning paths and a separate I/Q capture](assets/c6-receiver.svg)

**Figure 6-1. ESP32-C6 receive controls and data paths**

Read left to right from the antenna for packets. Follow the arrow up from BTMAC for channel selection.
The two arrows into the synthesiser show ways to supply its fraction. A burst replaces only the two
byte updates. The channel controller still runs.

The arrows show functional relationships. The exact I/Q tap is unknown.
The [external tone test](../experiments/c6tone/README.md) used Wi-Fi test RX with PHY startup.
Clearing [RF power bit 29](#6625-power-bits) reduced the tone bin by about 25 dB. Clearing
[0x62.0 bit 5](#6642-enable) removed the line. BLE reception needs no dump bank.

#### 6.10.1 Listening for a BLE advertisement

On the tested C6 rev 0.2 with a 40 MHz crystal, the working receiver calls
`esp_phy_enable(PHY_MODEM_BT)` once. Open Radio then runs the packet engine.
The settings below come from the [RAM receiver](../experiments/c6air/main/main.c).
All MAC offsets use base `0x600A1000`. BTBB uses `0x600A2000`.

| Block | What to program | What to check |
|---|---|---|
| [Clocks and reset](chips/esp32c6.md#61-initialisation) | Enable `PERIPH_BT_MODULE`. Pulse `0x600A9810[18:17]`, then [16:15]. Run PHY startup. | A later BTBB reset loses part of the setup. |
| [BTBB](chips/esp32c6.md#33-four-writes-that-make-the-radio-work) | Clear `+0x008[19]`, set `+0x00C[29:24]` to `0x3E`, clear `+0x050[9]` and write zero to `+0x8C8`. | These are the C6 probe settings. Leave `+0x82C` alone. |
| [BTMAC packet format](chips/esp32c6.md#43-packet-buffers-and-the-access-address) | Write `0x89BED600` to `+0x51C`, `0x8E` to `+0x524`, `0x020300FF` to `+0x518`, 1 to `+0x530` and `0x555555` to `+0x53C`. | Advertising access address `0x8E89BED6` and CRC seed `0x555555`. |
| [Packet SRAM](chips/esp32c6.md#63-receive-one-packet) | Reserve a word-aligned 264-byte buffer. Write its address masked by `0xFFF00000` to `+0x844` and its low 20 bits to `+0x834`. Set `+0x854` to 21000 and `+0x200` to 1. | Keep the buffer valid through DISABLED. |
| [Channel controller](#691-channel-code-at-manual-completion-and-ble-rx-ready) | Keep the automatic selectors and check for a +4 adjustment. Write the offset to `+0x508` and the whitening value from §6.10.2 to `+0x554`. | At READY compare the request in `0x600A206C[12:6]` with the adjusted code in `0x600A00C4[14:8]`. |
| [BTMAC events](chips/esp32c6.md#41-commands-and-events) | Clear `+0x100`, `+0x104`, `+0x10C`, `+0x110` and `+0x130` before each window. Write 1 to `+0x004`. | Wait for READY at `+0x100`, then END at `+0x10C`. Write 1 to `+0x010` and wait for DISABLED at `+0x110`. Bound each wait. |
| [Packet check](../experiments/c6air/main/reference.h) | Require ADDRESS at `+0x104`, CRC good at `+0x130` and zero receive status at `+0x860`. | Check PDU type 0–6 and payload length 6–37 in SRAM. Recompute CRC-24 over header and payload and compare with `+0x40C`. |

For optional BLE 1M packet diagnostics, clear `+0x128` and `+0x134` before each window.
The [chain and threshold registers](chips/esp32c6.md#42-packet-timeline-and-the-chain-register)
let the packet engine signal progress at `+0x128` before the CRC result is available.
A failed CRC raised `+0x134` with status `0x10` at `+0x860`.
[E292 measurements](../experiments/c6air/COUNT.md#c6-results-e292).

#### 6.10.2 Checking the tuning word

With `0x600A00C0 = 0x42800000`, the signed adjustment adds four.
The [automatic selectors](#692-automatic-receive-fraction-bytes) update the fraction at READY
after PHY startup. The [burst test](../experiments/c6air/BURST.md) (§6.9.3) instead writes it before START.
The fraction is the low 16 bits of `floor(code × 65536 / 60)`. It wraps at code 60.

| BLE channel | MAC +0x508 | Whitening +0x554 | Code | 0x63.4 high / 0x63.5 low | Burst slots |
|---|---|---|---|---|---|
| 37 | 0 | `0x65` | 4 | `0x11` / `0x11` | 0, 1 |
| 38 | 24 | `0x66` | 28 | `0x77` / `0x77` | 2, 3 |
| 39 | 78 | `0x67` | 82 | `0x5D` / `0xDD` | 4, 5 |

For channel 38 the [burst probe](../experiments/c6air/main/burst.h) loads `0x00770463` and
`0x00770563` at `0x600AFC08` and `0x600AFC0C`. Under channel reset it clears only the
five-bit fields of `0x600A00D8` containing 7 or 8. After release it requests slots 2–3 with
`0x80C20000` at `0x600AF810`. It clears the request after 100 µs and
[reads both bytes](#6624-a-transaction) 20 µs later. Expect `0x7777` then and at READY.
The probe saves and restores the command memory and selector state.

#### 6.10.3 Where independent startup stops

Without the PHY call, the [second RAM build](../experiments/c6air/main/gate.h) enabled
`PERIPH_PHY_MODULE`, set mask `0x1E000` in `0x600A9814` and `0x600A9818`, and enabled
the [modem I²C clocks](#6623-clock-and-reset-of-the-bus-master). It required
[RF power](#6625-power-bits) to read `0x0C000000` before setting [31:29] with TXRF [28] clear.
These are observed test conditions. Both builds used UART loader resets, IDF startup and ROM delays.
Earlier flash execution was possible.

The [burst words matched at READY](../experiments/c6air/BURST.md#packet-test) on all three channels
without PHY startup. No ADDRESS event followed. DONE, READY and matching bytes leave oscillator
lock and front-end operation unverified. A controlled tone in the [dump buffer](#68-data-dump-block)
can test RF response separately. A verified PDU demonstrates BLE reception.

## 7. ESP32-C5

The ESP32-C5 has separate low-power and modem-side masters. The RF blocks listed in Table 7-2 answer on the modem side (E182).

### 7.1 Access and power conditions

#### 7.1.1 Analog bus masters

The chip has two analog bus masters.

**Table 7-1: Analog bus masters**

| Master | Access condition | Blocks reached | Confidence |
|---|---|---|---|
| Published `LP_I2C_ANA_MST`, `0x600B2400` | `LPPERI_CLK_EN` bit [29] set (clear in download mode: without it the busy bit never clears). One `DEVICE_EN` bit set per block, `ANA_CONF1` bit [8] clear, byte read in `I2C0_DATA` | 0x67 (bit [0]), 0x66 ([5]), 0x61 ([6]), 0x69 ([7]), 0x6D ([8]). No RF block under any power bit | MEASURED |
| Modem-side master `0x600AF800` (`DR_REG_I2C_ANA_MST_BASE`, ESP-IDF v6.1.1 modem headers) | `MODEM_LPCON` clock enable and force-on bit [2]; `ANA_CONF1` `0x600AF81C` with one bit clear; command to `0x600AF804` | All of the above and the RF blocks | MEASURED |

#### 7.1.2 Modem-side memory map

**Table 7-1a: Analog bus addresses (ESP32-C5 rev v1.0, E182)**

| Address | Name | Contents | Confidence |
|---|---|---|---|
| `0x600AF018` | `MODEM_LPCON` clock enable | [2] Analog master clock enable | MEASURED configuration |
| `0x600AF01C` | `MODEM_LPCON` clock force-on | [2] Analog master clock forced on | MEASURED configuration |
| `0x600AF800` | `I2C0_CTRL` | Command word 0. Returned `FF` for the three blocks in Table 7-2a | MEASURED |
| `0x600AF804` | `I2C1_CTRL` | Command word 1. [7:0] block ID, [15:8] register, [23:16] read data, [25] busy | MEASURED |
| `0x600AF81C` | `ANA_CONF1` | [23:0] Block select. Clear the selected bit and set the others | MEASURED |
| `0x600B0158` | `PMU_RF_PWC` | RF power controls. [26] `PERIF_I2C_RSTB` held high for readback | MEASURED |

### 7.2 Analog bus blocks

**Table 7-2: Analog blocks, select bits and power bits (E182)**

| Block | Select bit (C5) | Select bit (C6) | Power bit of `PMU_RF_PWC` (`0x600B0158`) required to answer | Register bytes when first powered by the test |
|---|---|---|---|---|
| 0x61 | 8 | 8 | none needed | Not listed: read after an application had run |
| 0x63 | 4 | 4 | `XPD_PLL_I2C` ([31]) | See Section 7.2.1 for powered readback |
| 0x66 BBPLL | 7 | 7 | none needed | Not listed: read after an application had run |
| 0x67 | 2 | 2 | none needed | Not listed: read after an application had run |
| 0x68 | 5 | — | Unknown. See entry condition below | See below |
| 0x69 | 9 | 9 | none needed | Not listed: read after an application had run |
| 0x6A | 6 | 6 | none needed | Not listed: read after an application had run |
| 0x6B | 3 | 3 | `XPD_TXRF_I2C` ([28]) | `00 02 36 bb bb aa aa 00 00 07 18 3c 88 88 4c 80 a8 29 80 06 3d 82` |
| 0x6D | 10 | 10 | none needed | Not listed: read after an application had run |
| 0x6E | 11 | not seen | `XPD_TC5G_I2C` ([24]) | `03 35 77 57 45 03 00 51 77 07 01 00 44 25 22 04 51 07 04 51 07 04 51 07` |

**Block 0x68, select 5.** On one C5 v1.0 at ROM loader entry with the modem I2C clocks enabled and `PMU_RF_PWC = 0xFF800000`, offsets 0–7 read `30 00 14 60 00 1F 1F 08`. Offsets 8–31 read zero. The 32-byte pattern repeated eight times across offsets 0–255. Rewriting the same power word preserved the pattern. Clearing and restoring bit 31 produced zeros at all 256 offsets. [Readback data](reference/c5-selects.txt). Access beyond reads and RF function are unknown.

> [!WARNING]
> On C6, select 5 reaches block 0x62. On C5, block 0x62 offsets 0–15 read `FF` on select 5 at entry and `00` after the power cycle. Select 12 returned `00` in both states. Neither result identifies a C5 synthesiser.

> `XPD_CKGEN_I2C`, `XPD_RFRX_PBUS`, `XPD_RX5G_I2C` and `XPD_CKGEN5G` made no new block answer.

#### 7.2.1 Readback after switching power

**MEASURED (E182 follow-up).** ESP32-C5 rev v1.0, ROM loader, `I2C1_CTRL`. Register offsets are decimal. Bytes are hexadecimal.

**Table 7-2a: Power controls and readback at offsets 0 to 3**

| Block | Select bit | Power bit | Power on | Power off |
|---|---|---|---|---|
| `0x63` | 4 | 31 | `1B AB 01 96` | `00 00 00 00` |
| `0x6B` | 3 | 28 | `00 02 36 BB` | `00 00 00 00` |
| `0x6E` | 11 | 24 | `03 35 77 57` | `00 00 00 00` |

With `PERIF_I2C_RSTB` [26] set, the listed power bit alone enables the corresponding readback. A zero byte with the block unpowered does not establish that a device answered.

**Table 7-2b: Block 0x63 powered readback (MEASURED)**

| Registers | Bytes in order |
|---|---|
| 0 to 7 | `1B AB 01 96 66 67 00 00` |
| 8 to 15 | `11 xx xx xx 80 xx 00 20` |
| 16 to 23 | `10 0A 80 10 00 90 48 F2` |
| 24 to 31 | `CD C8 14 20 00 00 00 00` |

`xx` marks a variable byte. These readings are neither reset defaults nor initialisation values.
With `PMU_RF_PWC` [31:27] and [25:23] set, the 32-byte read window repeats through offset 255
for all three blocks. [E182 readback record](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/c5-analog-readback.txt).

**Block 0x63 write aliases (MEASURED).** With `PMU_RF_PWC` set to `0x84000000`, offsets 4 and 5
each have eight addresses spaced 32 bytes apart. A one-bit write at any tested address changed the
corresponding byte at all eight addresses and left the other byte unchanged. Clearing bit 31 and
setting it again restored `66 67` in 16 of 16 trials. Write aliasing at other offsets and on blocks
0x6B and 0x6E remains unverified. [C5 measurements](analog-readback.md#block-0x63-offsets-4-and-5).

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

Table 7-4 identifies the three parts by readback value and repetition period.

**Table 7-4: Parts of the Bluetooth block (E199)**

| Part | Range | Comparison word | Repeats every | Writable words |
|---|---|---|---|---|
| A | `+0x000`..`+0x1FF`, mirrored up to `+0x7FF` | `0x02412050` at `+0x1FC` | `0x200` | 84 |
| B | `+0x800`..`+0x9FF`, mirrored up to `+0xBFF` | `0x02401220` at `+0x908` | `0x200` | 51 |
| C | `+0xC00`..`+0xCFF`, mirrored up to `+0xFFF` | `0x02411070` at `+0xCF8` | `0x100` | 17 |

Part A is the counterpart of the C3 block at `0x60011000` (same leading words). Table 7-18 compares parts A, B and C across the C5, C6 and S31.

#### 7.4.3 Behaviour

**Counting (E199).** With every modem clock on, nothing counts: no word of the block, of `0x600A8400`, `0x600AC000` or `0x600AD000` differed between two reads.

> [!WARNING]
> Side effects of the write test: `+0x0B0` read `0xA30000A3` afterwards (zero before) and `+0xC3C` read `0x00000003`.

**Couplings (E200).** Each of 3686 writable bits of parts A, B and C was toggled alone. Six of the eight observed effects also occur on the C6.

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
> The effect of `+0xCFC[11:0]` on the S31 slot trigger (Section 8.5.3) has not been measured on the C5.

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
| MEASURED | Observed on the silicon revision in Table 1-1 |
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
| `0x600A2000`..`0x600A2FFF` | BTBB | Bluetooth baseband, parts A, B, C | MEASURED range, name from ESP-IDF reset bits |
| `0x600A8400`..`0x600A85FF` | BLETMR | Bluetooth timer, three units | MEASURED range, name from ESP-IDF reset bits |
| `0x600A9C08` | MODEM_SYSCON | Clock enables | MEASURED |
| `0x600A9C10` | MODEM_SYSCON | `MODEM_SYSCON_MODEM_RST_CONF`, reset bits | MEASURED |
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

Table 7-17 lists the mask repetition period and comparison offset for each part.

**Table 7-17: BTBB parts on the ESP32-C5**

| Part | Start | Mask repeats every | Comparison word | Writable words | Reset bit |
|---|---|---|---|---|---|
| A | `BTBB+0x000` | 0x200, up to `+0x7FF` | `BTBB+0x1FC` | 84 | [17] |
| B | `BTBB+0x800` | 0x200 | `BTBB+0x908` | 51 | [18] |
| C | `BTBB+0xC00` | 0x100 | `BTBB+0xCF8` | 17 | [18] |

##### 7.6.3.2 Comparison with the ESP32-C6 and ESP32-S31

**Table 7-18: The same block on three chips**

| Part | Property | ESP32-C5 | ESP32-C6 | ESP32-S31 |
|---|---|---|---|---|
| A | Repeat period | 0x200 | 0x200 | 0x200; `+0x400`..`+0x7FF` is a separate part |
| A | Comparison word | `+0x1FC` | `+0x158` | `+0x1FC` |
| A | Writable words | 84 | 72 | not counted |
| B | Repeat period | 0x200 | 0x100 | 0x200 |
| B | Comparison word | `+0x908` | `+0x8FC` | `+0x908` |
| B | Writable words | 51 | 49 | not counted |
| C | Repeat period | 0x100 | 0x100 | 0x100 |
| C | Comparison word | `+0xCF8` | `+0xCF8` | `+0xCF8` |
| C | Writable words | 17 | 17 | not counted |

**Table 7-19: Writable masks equal between the ESP32-C5 and ESP32-C6**

| Part | Words writable on both | With the same mask |
|---|---|---|
| A | 70 | 41 |
| B | 50 | 29 |
| C | 17 | 14 |

At `+0x400`..`+0x7FF` the C5 repeats part A. The S31 has a separate block there (Table 8-17).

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
| [3:2] | | R/W | See the measured combinations in Table 7-25. Individual bit functions are unverified. | |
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

Write `0x07` during reception. The latest valid write time is NOT MEASURED.
Table 7-32 gives the measured scan response intervals.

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
| `+0x200` | R/W | | Chain | 7.6.4.2 | MEASURED combinations |
| `+0x304`, `+0x308`, `+0x30C` | R/W, WO, RO | | Interrupt enable set, enable clear, pending | 7.6.4.1 | MEASURED |
| `+0x400` | RO | | 1 when the received CRC was good | 7.6.4.5 | MEASURED |
| `+0x40C` | RO | | CRC as received, first bit on air in bit [23] | 7.6.4.5 | MEASURED |
| `+0x508` | R/W | | [6:0] frequency | 7.6.4.5 | MEASURED |
| `+0x50C` | R/W | | [4:0] output level | 7.6.4.5 | MEASURED |
| `+0x514` | R/W | | Packet format | 7.6.4.5 | Confirmed on air |
| `+0x518` | R/W | | Packet format, whitening, bit order | 7.6.4.5 | MEASURED |
| `+0x51C`, `+0x524` | R/W | | Access address | 7.6.4.3 | MEASURED |
| `+0x52C` | R/W | | Selects among several addresses | 7.6.4.5 | MEASURED, not characterised |
| `+0x530` | R/W | | Receive address enables | 7.6.4.5 | MEASURED |
| `+0x534` | R/W | | [1:0] CRC length | 7.6.4.5 | Confirmed on air |
| `+0x538` | R/W | `0x00065B` | CRC polynomial | 7.6.4.5 | MEASURED |
| `+0x53C` | R/W | `0x555555` | CRC initial value | 7.6.4.5 | MEASURED |
| `+0x554` | R/W | | Whitening initial value | 7.6.4.5 | MEASURED |
| `+0x650` | R/W | `0x06280064` | [9:0] response interval. Start conditions in Table 7-32 | 7.6.4.5 | MEASURED |
| `+0x654` | R/W | `0x00000000` | [14:10] start delay | 7.6.4.2 | MEASURED |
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

**Table 7-28: Relative output level at the sniffer against `BTMAC+0x50C`**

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
| [3:0] | Width of the length field, in bits | 8 | Confirmed on air |
| [8] | First header byte present | 1 | Confirmed on air |
| [25:24] | Unassigned | | Function unverified |

**Table 7-30: `BTMAC+0x518` packet format**

| Bits | Field | Value for Bluetooth LE | Confidence |
|---|---|---|---|
| [7:0] | Unassigned | | Function unverified |
| [15:8] | Unassigned | | Function unverified |
| [18:16] | Access address length less one | 3 | Confirmed on air |
| [24] | Bit order: 1 sends each byte most significant bit first | 0 | MEASURED |
| [25] | Whitening enable | 1 | MEASURED |

**Table 7-31: Other transmit and receive fields**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x530` | [0] | Receive enable for the address of `+0x51C` and `+0x524` | MEASURED |
| `+0x530` | [7:1] | Receive enables for seven more addresses | MEASURED, not used |
| `+0x534` | [1:0] | CRC length in bytes: 3 | Confirmed on air |
| `+0x538` | | CRC polynomial. The reset value `0x00065B` is the Bluetooth LE polynomial | MEASURED |
| `+0x53C` | | CRC initial value. The reset value `0x555555` is the advertising value; a connection writes its CRCInit | MEASURED |
| `+0x554` | | Whitening initial value: `0x40` + channel index. Channels 37, 38, 39: `0x65`, `0x66`, `0x67` | MEASURED |
| `+0x854` | [15:0] | Receive window, 0.94 µs per count. 0 is no limit | MEASURED |
| `+0x860` | | Receive end status: `0x00` good, `0x10` bad CRC, `0x01` window ran out | MEASURED |

**Table 7-32: `BTMAC+0x650` start conditions and scan response interval**

| Condition | Effect | Confidence |
|---|---|---|
| `[31:24] < 4`, or `[9:0] == 0` | Either start command ends at once: `+0x110` = 1, `+0x134` = `0x10` | MEASURED |
| `[9:0] = 142` | 148 µs from the end of SCAN_REQ to the start of SCAN_RSP | MEASURED (E252) |
| `[9:0] = 144` | 150 to 151 µs for the same interval | MEASURED (E252) |

A MAC reset restores [9:0] to 100. The C5 peripheral driver writes 144 and preserves [31:10] (Table 7-40).

> [!NOTE]
> **HW QUIRK.** A packet whose access address differs in one bit is still received.

#### 7.6.5 Bluetooth timer and other clocks

##### 7.6.5.1 Bluetooth timer (BLETMR)

`0x600A8400`..`0x600A85FF`. 47 writable words, all restored by `RST_BLE_TIMER`. Three identical units at
`BLETMR+0x000`, `+0x070` and `+0x0E0`. Nothing counts at rest. One bit at `BLETMR+0x150` and the word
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
| `0x600A8800` | `MODEM_SYSCON_CLK_ETM_EN` changes `0x600A88A0`  | MEASURED |
| `0x600AD000` | `CLK_LP_TIMER_EN` makes five words per 0x80 appear at `0x600AD058`  | MEASURED |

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

**Table 7-40: Connection setup for the C5 peripheral**

| Register | Value |
|---|---|
| `BTMAC+0x51C` | Access address bits [23:0] shifted left by 8 |
| `BTMAC+0x524` | Access address bits [31:24] |
| `BTMAC+0x53C` | CRCInit as a 24-bit number |
| `BTMAC+0x650[9:0]` | 144 in the open peripheral driver. Preserve bits [31:10]. |

**Table 7-41: Each connection event**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | `BTMAC+0x508`, `+0x554` | Frequency of data channel k (Table 7-27), `0x40` + k | Channel |
| 2 | `BTMAC+0x830` | Low 20 bits of the transmit buffer address | Reply |
| 3 | `BTMAC+0x200` | `0x07` | Receive, then transmit |
| 4 | `BTMAC+0x004[0]` | 1 at the opening of the receive window (Section 7.6.7) | Start receive |
| 5 | At the End event: finish the header of the reply; `BTMAC+0x200` = `0x03` | | Stop after the reply |

The first receive window follows the transmit window parameters in `CONNECT_IND`.
Later windows use the connection interval and the last valid packet’s anchor time.

#### 7.6.7 Timing and scope

The [radio probe](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e220-c5-probes.txt) used a 400 µs receive lead.
The [peripheral driver](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/components/blecore/gen2.c) uses 300 µs plus
clock widening. The peripheral operates on LE 1M with one packet per connection event.
The [C5 manual](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/chips/esp32c5.md#7-bench-verification) records the board results.

#### 7.6.8 Evidence index

| Entry | Subject | Sections |
|---|---|---|
| [E182](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/c5-analog-readback.txt) | RF block selection, power and readback | 7.1, 7.2 |
| [E200](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e200-c5-fw.txt), [E212](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e212-c5-bt-reset-map.txt) | Baseband access and reset domains | 7.6.2, 7.6.3 |
| [E213](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e213-c5-bt-mac-probes.txt), [E214](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e214-c5-probes.txt) | Commands, events and timer | 7.6.4, 7.6.5 |
| [E215](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e215-c5-probes.txt), [E216](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e216-c5-probes.txt) | Buffers and packet format | 7.6.4 |
| [E217](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e217-c5-probes.txt) to [E220](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e220-c5-probes.txt) | Receive, turnaround and connection events | 7.6.6 |
| [E251, E252](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md#e251----c5-a-full-connection-on-the-open-controller-without-esp_btbb_enable-2026-12-24) | Response interval after MAC reset and on-air timing | 7.6.4, 7.6.6 |

#### 7.6.9 Register data

| Block | Reset values and writable bits |
|---|---|
| BTBB | [E199 register list](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e199-c5-bt-block.txt) |
| BTMAC | [E213 register list](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e213-c5-bt-mac-table.txt) |
| BLETMR | [E214 register list](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e214-c5-ble-timer-table.txt) |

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

### 7.7 Readback limits

The powered readback in Section 7.2.1 does not establish power-on defaults or writable fields.
The functions of selects 5 and 12 remain unassigned.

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

#### 8.2.3 Readback conditions

Power bits [16] and [18] set, modem clocks enabled. `a→b` denotes a change in another register when a single bit is inverted (E186).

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
| `0x62` register 0 bit [5] and register 11 bit [6] | Both take register 5 to `0x00` and change registers 7 and 12. | MEASURED | E186 |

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

Three of the output registers therefore show either the block's own result or a code forced from a control register, chosen by a select field.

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
> The same code threshold read `0x18` in the coarser E187 run, so it is not fixed between runs.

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

### 8.3 Memory-mapped blocks

#### 8.3.1 Modem window map

The access conditions of this window are in Section 8.1.4.

**Table 8-13: Modem window `0x20100000`..`0x2010FFFF` (E184, one board, download mode)**

| Range | Published base name | Answers as found | Non-zero words at rest (clocks on) | Last word of blocks |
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

| Offset range | Comparison word | Description | Evidence |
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
- `+0xFF8` reads `0x02508270` and accepts writes to bits [27:0].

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
> The RF power word was zero during the E190 test, so nothing was transmitted. The meaning of the slot status bit is undetermined.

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

> [!WARNING]
> No frame from the board was detected on channels 1 to 13 with a 41-byte beacon and descriptor in RAM (E197).

#### 8.5.4 Reception

Writing a RAM descriptor address to `+0x304` and toggling individual writable bits in
`+0x000`..`+0x0FC`, `+0x300`..`+0x33C` and `+0xC00`..`+0xC1C` left the buffer unchanged (E196).
The S31 receive descriptor format and enable sequence are undetermined.

#### 8.5.5 Timer and PHY bring-up

These results were obtained with project firmware on the chip (MEASURED, E193 and E194): `fw/poke`, a register command server built on ESP-IDF's open start-up code with no Wi-Fi or Bluetooth stack.

**Table 8-22: Results with `fw/poke` (MEASURED, E193, E194)**

| Item | Description | Evidence |
|---|---|---|
| Microsecond timer at `+0xE2C` | Reads zero and stands still until the Wi-Fi module's modem clocks are enabled (`modem_clock_module_enable(PERIPH_WIFI_MODULE)`), then counts up at 999.986 kHz measured against the host's clock over 10 s, so 1 MHz. It does not need the PHY. | E193, E194 |
| Vendor PHY bring-up | `esp_phy_enable(PHY_MODEM_WIFI)`, called alone after the clock step, returns (PHY library version 100). On the C3 the same call alone never returns. What the call leaves in the registers is not recorded here. | E193, E194 |
| Start of reception | With the radio on, only the timer changed during individual all-ones writes to writable words outside the transmit slots. | E193, E194 |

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
| `+0x18` | `0x01FFFFFF` | Function unknown | NOT MEASURED |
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
| Wi-Fi MAC registers | Functions beyond those documented in Section 8.5 are undetermined. |
| Wi-Fi baseband blocks (`0x20107000`, `0x20108000`) | Have only been read. |
| The other fourteen power bits | What they do (they power no analog block). |
| Forced codes | Effect on radio frequency NOT MEASURED. |
| Bluetooth Classic | The Bluetooth Classic side. |
| Blocks 0x64, 0x65, 0x69 and 0x6E | None answered. |

## 9. Measurement records

The [measurement log](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md) gives board revisions, procedures and controls by experiment number.
[Board readouts and captures](https://github.com/simantic-dev/esp-open-radio/tree/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/) are kept separately.
For the C3 memory-mapped pages see the [word list](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e180-host-sweeps.txt).

## 10. Sources and revision history

The register names follow public ESP-IDF headers. The [source ledger](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/provenance-gen2.md)
distinguishes published definitions from independent measurements. The esp32-open-mac project's
`esp-pacs` and `esp-wifi-hal` provided names for comparison with the original ESP32 Wi-Fi MAC.
The [S3 tuning record](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/s3-rx-tuning.txt) used Jonathan Muller's NoModem
`cell_scan` at `b7e23ed0` (E246 follow-up).

**Table 10-1: Revision history**

| Date | Change |
|---|---|
| 2026-12-31 | ESP32-C6 RAM capture and receive divider, Sections 6.8 and 6.6.4.9 (E272-C6, E273, E278) |
| 2026-12-31 | S3 sample order and frequency sign (5.5.7, E247), receive tuning and capture checks (5.6.3.1 and 5.6.7.4) |
| 2026-12-31 | C5 analog power controls and 32-byte readback pattern (Section 7.2.1, E182 follow-up) |
| 2026-12-31 | v0.2.0. Updated C5 and C6 controller results, C6 Wi-Fi and the role of libphy. |
| 2026-12-29 | Analog side of the ESP32-S3 (Section 5.6) and the ESP32-C6 (Section 6.6): every analog register, receive corrections, synthesiser frequency word, transmit level (E243 to E247) |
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
