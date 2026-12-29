# ESP32-C5 Bluetooth Subsystem Register Reference

**Bluetooth baseband, MAC and timer blocks, with programming sequences**

An esp-open-radio document, by Simantic. Measured on one board. Not an Espressif publication.

## Contents

1. [Overview and scope](#1-overview-and-scope)
2. [System integration](#2-system-integration): blocks, memory map, clocks and resets, interrupts
3. [Bluetooth baseband block (BTBB)](#3-bluetooth-baseband-block-btbb)
4. [Bluetooth MAC block (BTMAC)](#4-bluetooth-mac-block-btmac): commands and events, packet timeline, buffers, registers
5. [Bluetooth timer and other clocks](#5-bluetooth-timer-and-other-clocks)
6. [Programming sequences](#6-programming-sequences), with a complete C example
7. [Bench verification](#7-bench-verification)
- [Appendix A: Evidence index](#appendix-a-evidence-index)
- [Appendix B: Files and open issues](#appendix-b-files-and-open-issues)
- [Appendix C: Glossary](#appendix-c-glossary)
- [Appendix D: Every writable register](#appendix-d-every-writable-register)

## 1. Overview and scope

This document describes the Bluetooth LE register blocks of the ESP32-C5 as far as they have been measured: where
they are, how they are clocked and reset, what each known register does, and the register sequences that send and
receive packets. The vendor publishes no reference for these blocks; its controller is a closed library.

An open controller runs on this chip with the sequences of this document: a Mac connects, reads, writes and receives
notifications (Section 7.2). Espressif's Bluetooth controller library and its baseband library (`libbtbb`) are not used. Its PHY library still is.

To start: Section 6.6 is a complete program that sends and receives. Appendix D lists every writable register with what is known about it.

### 1.1 Status summary

**Table 1-1: What has been demonstrated**

| Capability | Result | Section | Confidence |
|---|---|---|---|
| Transmit `ADV_NONCONN_IND` on channels 37, 38, 39 | 54 to 58 of about 60 frames per second received with a good CRC (channel 37) | 6.2 | MEASURED |
| Receive advertisements on channels 37, 38, 39 | 100 of 100 starts, 99 to 100 with a good CRC | 6.3 | MEASURED |
| Scannable advertising, response decided by firmware | 36 of 36 scan requests answered; 843 of 843 unwanted responses cancelled | 6.4 | MEASURED |
| Radio side of a connection (peripheral) | 200 of 200 events received and replied to, in three connections | 6.5 | MEASURED |
| Full connection to a Mac, without `libbtbb` | 10 of 10 connect and read; writes of 1 to 240 bytes; 200 of 200 notifications in order; one link held 51 s | 7.2 | MEASURED |
| Answer 150 µs after the peer's packet | 150 to 151 µs on air | 4.5 | MEASURED |
| 2M and coded PHYs, single packets | All four PHYs both ways between a C5 and a C6; coded also received by a sniffer | 4.6 | MEASURED |
| Signal level of a received packet | Follows the sender over 24 dB, 3 dB per step | 4.10 | MEASURED |
| Link encryption in the MAC block | Equal to the specification, 12 of 12 each way | 4.9 | MEASURED |
| Pairing (LE Secure Connections, Just Works), encrypted reads and writes, re-encryption, reconnect with a private address and the stored key | One full run, no failed step | 7.4 | MEASURED |
| A phone as the central | none | n/a | NOT MEASURED |

### 1.2 What still depends on vendor calls

> [!WARNING]
> The register writes in this document are the project's own. Two ESP-IDF calls are still required around them.

**Table 1-2: Vendor calls still required**

| Call | Needed for | What is known |
|---|---|---|
| `modem_clock_module_enable(PERIPH_BT_MODULE)` | all access from firmware | Sets the clock enables of Section 2.3 |
| `esp_phy_enable(PHY_MODEM_BT)` | transmit and receive | Brings up the RF front end. In the closed PHY library. Not characterised at register level in this document |

ESP-IDF's own controller also calls `esp_btbb_enable()`, from the closed `libbtbb`. It is not required: one register write
replaces it (Section 3.4).

### 1.3 Conventions

- **Register names.** The vendor publishes no names for these registers. They are written as block prefix plus
  offset: `BTBB+0x1FC`, `BTMAC+0x200`, `BLETMR+0x00`. Names in capitals with a `MODEM_` or `RST_` prefix are the
  vendor's published names.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Hexadecimal carries a `0x` prefix. Times are in µs.
- **Access.** `R/W` read and write, `WO` write-only (reads 0), `RO` read-only, `W0C` holds until written 0.
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 1-3: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 7.1 |
| INFERRED | Concluded from measurements or from published bit names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour of this board or block that a reader would not expect |

## 2. System integration

### 2.1 Blocks

![Figure 2-1: Bluetooth subsystem blocks](../assets/c5-bt-blocks.svg)

**Figure 2-1: Bluetooth subsystem blocks and their clock, reset and data paths**

### 2.2 Memory map

**Table 2-1: Addresses used in this document**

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
| `0x600AD800` | Tick counter | Free-running counter, Section 5.2 | MEASURED |
| `0x600AF480` | Counter | Free-running, 48 MHz / 50 | MEASURED |

### 2.3 Clocks and resets

**Table 2-2: Clock enables**

| Block | Enable | Behaviour when off | Confidence |
|---|---|---|---|
| BTBB | `MODEM_SYSCON_CLK_BT_APB_FO`, `0x600A9C08[7]`, or the module clock call | Every register returns `0x00000000` | MEASURED |
| BTMAC | The module clock call from firmware | Does not answer from the host loader | MEASURED |
| BLETMR | `MODEM_SYSCON_CLK_BLE_TIMER_EN`, set by the module clock call | Seven registers per 0x200 change when cleared | MEASURED |

**Table 2-3: Reset bits in `MODEM_SYSCON_MODEM_RST_CONF` (`0x600A9C10`)**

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

### 2.4 Interrupts

`0x60010150` shows each source before any enable in the CPU. None is set at rest.

**Table 2-4: Bluetooth interrupt sources in `0x60010150`**

| Bit | Source | Set by | Confidence |
|---|---|---|---|
| [4] | `BT_MAC` | An enabled pending BTMAC event (Section 4.1) | MEASURED |
| [5] | `BT_BB` | | NOT MEASURED |
| [7] | `LP_TIMER` | | NOT MEASURED |
| [9] | `BLE_TIMER` | Never seen set (Section 5.1) | MEASURED |
| [10] | `BLE_SEC` | | NOT MEASURED |

## 3. Bluetooth baseband block (BTBB)

`0x600A2000`..`0x600A2FFF`. 546 words hold or accept a value. The default of every word and its writable bits are in
the reference file of Appendix B (`PAGEW` is the value after the reset bits, `MASK` the writable bits).

### 3.1 Parts

The block has three parts, found by where the writable masks repeat and where a date-like word sits.

**Table 3-1: BTBB parts on the ESP32-C5**

| Part | Start | Mask repeats every | Date word | Writable words | Reset bit |
|---|---|---|---|---|---|
| A | `BTBB+0x000` | 0x200, up to `+0x7FF` | `BTBB+0x1FC` | 84 | [17] |
| B | `BTBB+0x800` | 0x200 | `BTBB+0x908` | 51 | [18] |
| C | `BTBB+0xC00` | 0x100 | `BTBB+0xCF8` | 17 | [18] |

### 3.2 Comparison with the ESP32-C6 and ESP32-S31

**Table 3-2: The same block on three chips**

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

**Table 3-3: Writable masks equal between the ESP32-C5 and ESP32-C6**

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

### 3.3 Couplings between registers

Toggling 3686 bits one at a time found eight couplings, where writing one word changes another. Six are identical
to the ESP32-C6's. The list is in the evidence for E200 (Appendix A).

### 3.4 Registers that matter for receive and transmit

At its reset default the block transmits normally, but receives only very strong senders. Any one of the four writes below, made once after
`esp_phy_enable`, brings the others back. They replace `esp_btbb_enable()`.

**Table 3-4: Writes that restore receive, 14 sessions of 16 starts each**

| Write | Packets not from the strongest sender | Per second, median | Confidence |
|---|---|---|---|
| None (reset default) | 25 of 203 | 4.0 | MEASURED |
| `BTBB+0x82C` = 0 (used by the driver) | 90 of 213 | 15.3 | MEASURED |
| `BTBB+0x844` = `0x1FFFFFFF` | 83 of 219 | 11.8 | MEASURED |
| `BTBB+0x8A0` = `0x3FFFFFFF` | 83 of 209 | 14.6 | MEASURED |
| `BTBB+0x8A8` = `0x0001FFFF` | 90 of 213 | 14.7 | MEASURED |
| All four | 96 of 216 | 18.8 | MEASURED |
| `BTBB+0x128` = 0 (control, a word with no effect) | 32 of 202 | 4.1 | MEASURED |
| `esp_btbb_enable()`, no write of ours | 87 of 218 | 11.9 | MEASURED |

Against a sniffer next to the board, each of the four writes and the vendor call receive senders down to the same level, −56 to
−59 dBm at the sniffer; the reset default stops at −37 dBm. No sender in the room was between −60 and −75 dBm, so a small
difference would not have shown.

**Table 3-5: `BTBB+0x8A0[21:16]`, the detection threshold, against one sender of known strength on channel 17**

Good packets of 150 receive windows of 10 ms. Levels are the sender's `BTMAC+0x50C`; one step is about 3 dB. A false packet is an End event with a bad
CRC while nobody sends.

| Setting | False packets, nothing sent | Level 4 | Level 5 | Level 6 | Confidence |
|---|---|---|---|---|---|
| `0x1C` (reset) | 0 of 25 | 0 of 25 | 0 of 25 | NOT MEASURED | MEASURED |
| `0x12` | 0 | 0 | 1 | 36 | MEASURED |
| `0x10` | 0 | 1 | 71 | 149 | MEASURED |
| `0x0F` | 0 | 6 | 116 | 149 | MEASURED |
| `0x0E` | 1 | 15 | 123 | 149 | MEASURED |
| `0x0C` | 12 | 28 | 131 | 149 | MEASURED |
| `BTBB+0x82C` = 0 (used by the driver) | 49 | 23 | 109 | 143 | MEASURED |
| `esp_btbb_enable()`, no write of ours | 0 | 1 | 125 | 148 | MEASURED |

**Table 3-6: The same settings in the driver, connecting to a stock central at about −72 dBm**

| Setting | Resets that led to a connection | Pairing completed | Confidence |
|---|---|---|---|
| `BTBB+0x82C` = 0 | 6 of 6 | 6 of 6 | MEASURED |
| `BTBB+0x8A0[21:16]` = `0x0F` | **0 of 6** | 0 of 6 | MEASURED |
| `BTBB+0x8A0[21:16]` = `0x0C` | 6 of 6 | 5 of 6 | MEASURED |

> [!WARNING]
> Do not choose this setting from Table 3-5 alone. `0x0F` looks best there, without false packets, and no connection opens with it. The cause is NOT MEASURED; the
> sweep used one channel and long receive windows. Use `BTBB+0x82C` = 0. Its false packets have a bad CRC and are dropped.

> [!NOTE]
> `BTBB+0x82C` = 0 also turns off the signal level measurement. A design that needs it leaves the word at reset and sets the threshold to `0x0C` (Section 4.10).

`BTBB+0x844` = `0x1FFFFFFF` received nothing at levels 0 to 8 (E255), although it helped with the senders of Table 3-4.

**Table 3-7: Words that stop the radio when written wrong**

| Direction | Words | Confidence |
|---|---|---|
| Receive | `+0x000`, `+0x004`, `+0x00C`, `+0x020`, `+0x038`, `+0x03C`, `+0x060`, `+0x064` | MEASURED, two runs |
| Receive | `+0x11C`, `+0x120`, `+0x170`, `+0x820`, `+0x824`, `+0x840`, `+0x84C`, `+0x854`, `+0x880`, `+0x88C`, `+0x8A0`, `+0x8B8` | MEASURED, one run |
| Transmit | `+0x000`, `+0x004`, `+0x010`, `+0x01C`, `+0x0B8`, `+0x0E0`, `+0x0E4`, `+0x0E8`, `+0x0EC` | MEASURED, one run |

No word of the block raises the output level. Table D-1 gives the values tried for every word.

> [!WARNING]
> The ESP32-C6 needs different writes. There the block neither sends nor receives at its default, and `+0x82C` = 0 stops receive.
> See E253 in the measurement record.

## 4. Bluetooth MAC block (BTMAC)

`0x600A1000`..`0x600A1FFF`. 148 writable words, no repeat, no free-running counters. The default of every word and
its writable bits are in the reference file of Appendix B.

### 4.1 Commands and events

Commands are write-only bits. Each event has its own register, which reads 1 when the event has happened and holds
until written 0.

**Table 4-1: Command bits**

| Register | Access | Command | Result | Confidence |
|---|---|---|---|---|
| `BTMAC+0x000[0]` | WO | Start transmit | Event `+0x100` | MEASURED |
| `BTMAC+0x004[0]` | WO | Start receive | Event `+0x100` | MEASURED |
| `BTMAC+0x008[0]` | WO | Go: run the packet after a start | Events `+0x104`, then `+0x10C`. Written without a start: event `+0x13C` | MEASURED |
| `BTMAC+0x010[0]` | WO | Disable: end the operation, required before the next start | Event `+0x110`, 8.6 µs later | MEASURED |

**Table 4-2: Event registers**

| Register | Event | Trigger | Clear | Confidence |
|---|---|---|---|---|
| `BTMAC+0x100` | Ready | Either start command; 100.5 µs after it | Write 0 | MEASURED |
| `BTMAC+0x104` | Address | End of preamble and access address, sent or received | Write 0 | MEASURED |
| `BTMAC+0x108` | Payload | The packet has a payload | Write 0 | MEASURED |
| `BTMAC+0x10C` | End | End of the packet | Write 0 | MEASURED |
| `BTMAC+0x110` | Disabled | After `+0x010[0]`, or a start refused by `+0x650` | Write 0 | MEASURED |
| `BTMAC+0x130` | CRC good | A packet arrived with a good CRC | Write 0 | MEASURED |
| `BTMAC+0x13C` | Illegal command | A command was written that the current state cannot take | Write 0 | MEASURED |

**Table 4-3: Interrupt registers**

| Register | Access | Function | Confidence |
|---|---|---|---|
| `BTMAC+0x304` | R/W | Interrupt enable set: a bit written 1 stays set. Bit [0] follows either start; bits [1] and [3] follow `+0x008[0]` after `+0x000[0]` | MEASURED |
| `BTMAC+0x308` | WO | Interrupt enable clear | MEASURED |
| `BTMAC+0x30C` | RO | Enabled events that are pending. Any bit set raises `BT_MAC` (Table 2-4) | MEASURED |

The normal order for one packet is: start, Ready, go, Address, End, disable, Disabled. With `BTMAC+0x200[0]` set the
go step is automatic (Section 4.2).

### 4.2 Packet timeline and the chain register

![Figure 4-1: Packet timeline and turnaround](../assets/c5-bt-timeline.svg)

**Figure 4-1: (a) one transmitted packet, (b) scannable advertising through the chain register**

**Table 4-4: Timeline of one packet**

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

**Table 4-5: `BTMAC+0x200` chain register**

| Bits | Field | Access | Description | Confidence |
|---|---|---|---|---|
| [0] | Ready to go | R/W | A start runs through to Address and End without `+0x008[0]` | MEASURED |
| [1] | End to disable | R/W | The block disables itself at the end of a packet | MEASURED |
| [2] | Disabled to transmit | R/W | A transmit start follows the disable | INFERRED |
| [3] | Disabled to receive | R/W | A receive start follows the disable | INFERRED |
| [4] | Measure the signal level | R/W | Each receive measures the level (Section 4.10) | MEASURED |
| [5] | | R/W | After a receive `+0x40C` reads 0 | MEASURED, meaning NOT MEASURED |
| [7:6] | | R/W | No MAC word differs after a receive or a send | MEASURED, meaning NOT MEASURED |

**Table 4-6: Chain values used**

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
> request and the start of the response, and rewrite `BTMAC+0x200` (Section 6.4).

The gap from a received packet to the response is set by `BTMAC+0x650[9:0]` (Table 4-13). The `0x07` write has to land while the
receive is running; how late it may come is NOT MEASURED.

### 4.3 Packet buffers and the access address

![Figure 4-2: PDU buffer and access address](../assets/c5-bt-pdu-layout.svg)

**Figure 4-2: (a) PDU buffer address and contents, (b) access address across two registers**

The block reads a packet to send from RAM and writes a received packet to RAM:

- Transmit address = `(BTMAC+0x844[31:20] << 20) | BTMAC+0x830[19:0]`
- Receive address = `(BTMAC+0x844[31:20] << 20) | BTMAC+0x834[19:0]`

`BTMAC+0x844` is shared by both directions and resets to `0x3FC00000`. With `BTMAC+0x834` left at 0 a received
packet is written to the start of the megabyte that `+0x844` selects. Alignment requirements are NOT MEASURED.

The buffer holds the header in byte 0, the length in byte 1, then the payload. On receive, whitening is already
removed.

### 4.4 Register summary

**Table 4-7: BTMAC registers with a known function**

| Offset | Access | Reset | Function | Section | Confidence |
|---|---|---|---|---|---|
| `+0x000` | WO | n/a | [0] start transmit | 4.1 | MEASURED |
| `+0x004` | WO | n/a | [0] start receive | 4.1 | MEASURED |
| `+0x008` | WO | n/a | [0] go | 4.1 | MEASURED |
| `+0x010` | WO | n/a | [0] disable | 4.1 | MEASURED |
| `+0x100`..`+0x110` | W0C | | Events: Ready, Address, Payload, End, Disabled | 4.1 | MEASURED |
| `+0x018` | WO | n/a | [0] during a receive the same effect as `+0x200[4]`: at that setting `+0x13C` = 2 | 4.10 | MEASURED |
| `+0x11C` | W0C | | Event: signal level measured | 4.10 | MEASURED |
| `+0x13C` | W0C | | 2: the measurement failed | 4.10 | MEASURED |
| `+0x548` | RO | | [7:0] signal level | 4.10 | MEASURED |
| `+0x114`, `+0x118` | W0C | | Events: device address matched, not matched | 4.8 | MEASURED |
| `+0x130` | W0C | | Event: CRC good | 4.1 | MEASURED |
| `+0x134` | RO | | Reads `0x10` after a start refused by `+0x650` | 4.5 | MEASURED; meaning NOT MEASURED |
| `+0x13C` | W0C | | Event: illegal command | 4.1 | MEASURED |
| `+0x200` | R/W | | Chain | 4.2 | MEASURED, [3:2] INFERRED |
| `+0x304`, `+0x308`, `+0x30C` | R/W, WO, RO | | Interrupt enable set, enable clear, pending | 4.1 | MEASURED |
| `+0x400` | RO | | 1 when the received CRC was good | 4.5 | MEASURED |
| `+0x408` | RO | | Number of the access address that matched, 0 to 7 | 4.7 | MEASURED |
| `+0x410` | RO | | Number of the device address that matched | 4.8 | MEASURED for 0 and 1 |
| `+0x40C` | RO | | CRC as received, first bit on air in bit [23] | 4.5 | MEASURED |
| `+0x508` | R/W | | [6:0] frequency | 4.5 | MEASURED |
| `+0x50C` | R/W | | [4:0] output level | 4.5 | MEASURED |
| `+0x510` | R/W | `0x00000333` | [3:0] PHY: 1M, 2M, coded | 4.6 | MEASURED |
| `+0x514` | R/W | `0x60800108` | Packet format | 4.5, 4.6 | MEASURED |
| `+0x518` | R/W | | Packet format, whitening, bit order | 4.5 | MEASURED |
| `+0x51C`, `+0x524` | R/W | | Access address 0 | 4.3 | MEASURED |
| `+0x520`, `+0x524`, `+0x528` | R/W | | Access addresses 1 to 7 | 4.7 | MEASURED |
| `+0x52C` | R/W | | [2:0] number of the access address to send with | 4.7 | MEASURED |
| `+0x530` | R/W | | Receive address enables | 4.5 | MEASURED |
| `+0x534` | R/W | | [1:0] CRC length | 4.5 | INFERRED from timing; confirmed on air |
| `+0x538` | R/W | `0x00065B` | CRC polynomial | 4.5 | MEASURED |
| `+0x53C` | R/W | `0x555555` | CRC initial value | 4.5 | MEASURED |
| `+0x554` | R/W | | Whitening initial value | 4.5 | MEASURED |
| `+0x600`..`+0x63C`, `+0x640` | R/W | | Device address filter, eight entries | 4.8 | MEASURED |
| `+0x650` | R/W | `0x06280064` | [9:0] gap before an answer | 4.5 | MEASURED, [31:16] NOT MEASURED |
| `+0x654` | R/W | | [14:10] start delay | 4.2 | MEASURED |
| `+0x700`..`+0x72C`, `+0x730` | R/W | | Link encryption | 4.9 | MEASURED |
| `+0x800` | R/W | | Reaches the radio; [31] changes what a transmit start does | 4.5 | MEASURED, not characterised |
| `+0x830`, `+0x834`, `+0x844` | R/W | `+0x844`: `0x3FC00000` | Buffer addresses | 4.3 | MEASURED |
| `+0x850` | R/W | `0x0000000F` | Not 0, or nothing is received | 4.5 | MEASURED, meaning NOT MEASURED |
| `+0x854` | R/W | | [15:0] receive window | 4.5 | MEASURED |
| `+0x860` | RO | | Receive end status | 4.5 | MEASURED |
| `+0xB20` | R/W | | With all bits set a received packet is not written to `+0x834` | 4.5 | MEASURED, meaning NOT MEASURED |

A blank Reset cell means the value is in the reference file of Appendix B and is not repeated here.

### 4.5 Register and field definitions

![Figure 4-3: Bit layout of the main registers](../assets/c5-bt-fields.svg)

**Figure 4-3: Bit layout of the main registers. White cells are writable; the tables below tell what is known of them; grey cells are not writable. In `+0x518`, W is whitening and M is bit order**

**Table 4-8: `BTMAC+0x508` frequency and `BTMAC+0x50C` output level**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x508` | [6:0] | Frequency = 2402 MHz + value in MHz. Channels 37, 38, 39: 0, 24, 78. Data channel k: 2 + 2k for k below 11, 4 + 2k from 11 | MEASURED |
| `+0x50C` | [4:0] | Output level. Acts on the front end at a transmit start | MEASURED |

**Table 4-9: Output level against `BTMAC+0x50C`, at the sniffer of Section 7.1**

| Value | Good packets | Level at the sniffer |
|---|---|---|
| `0x00`..`0x08` | 0 | Nothing received |
| `0x09` | 1 | −92 dBm |
| `0x0A` | 102 | −90 dBm |
| `0x0B` | 350 | −87 dBm |
| `0x0C` | 428 | −83 dBm |
| `0x0D` | 448 | −81 dBm |
| `0x0E` | 441 | −78 dBm |
| `0x0F` | 470 | −76 dBm |
| `0x10`..`0x1F` | 0 | Nothing received |

Only the steps between values carry over to another board. Conducted power in dBm is NOT MEASURED.

**Table 4-10: `BTMAC+0x514` packet format**

| Bits | Field | Reset | Value for Bluetooth LE | Confidence |
|---|---|---|---|---|
| [3:0] | Width of the length field, in bits | 8 | 8 | INFERRED from timing; confirmed on air |
| [8] | First header byte present | 1 | 1 | INFERRED from timing; confirmed on air |
| [19:16] | Width of a further header field, in bits, sent when [20] is 1 | 0 | 0 | INFERRED from timing, one bit time per count |
| [20] | The further header field is sent | 0 | 0 | INFERRED from timing |
| [23:22] | Length of the coding indicator, in bits (coded only) | 2 | 2 | INFERRED from timing; confirmed on air |
| [25:24] | Preamble: 0 for 1M, 1 for 2M, 3 for coded | 0 | By PHY | MEASURED |
| [26] | CRC left out of the packet (24 bit times shorter) | 0 | 0 | INFERRED from timing |
| [30:29] | Length of the terminator, in bits (coded only) | 3 | 3 | INFERRED from timing; confirmed on air |

**Table 4-11: `BTMAC+0x518` packet format**

| Bits | Field | Value for Bluetooth LE | Confidence |
|---|---|---|---|
| [7:0] | Maximum length | | INFERRED from timing |
| [15:8] | Fixed payload bytes | | INFERRED from timing |
| [18:16] | Access address length less one | 3 | INFERRED from timing; confirmed on air |
| [24] | Bit order: 1 sends each byte most significant bit first | 0 | MEASURED |
| [25] | Whitening enable | 1 | MEASURED |

**Table 4-12: Other transmit and receive fields**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x530` | [0] | Receive enable for the address of `+0x51C` and `+0x524` | MEASURED |
| `+0x530` | [7:1] | Receive enables for seven more addresses | MEASURED, not used |
| `+0x534` | [1:0] | CRC length in bytes: 3 | INFERRED from timing; confirmed on air |
| `+0x538` | | CRC polynomial. The reset value `0x00065B` is the Bluetooth LE polynomial | MEASURED |
| `+0x53C` | | CRC initial value. The reset value `0x555555` is the advertising value; a connection writes its CRCInit | MEASURED |
| `+0x554` | | Whitening initial value: `0x40` + channel index. Channels 37, 38, 39: `0x65`, `0x66`, `0x67` | MEASURED |
| `+0x854` | [15:0] | Receive window, 0.94 µs per count. 0 is no limit | MEASURED |
| `+0x860` | | Receive end status: `0x00` good, `0x10` bad CRC, `0x01` window ran out, [5] integrity check failed (Section 4.9), [8] device address not in the filter (Section 4.8) | MEASURED |

**Table 4-13: `BTMAC+0x650` answer gap and start condition**

| Bits | Value | Effect | Confidence |
|---|---|---|---|
| [9:0] | 100 (reset) | The answer is about 50 µs early. A central does not hear it and leaves after 6 events | MEASURED from the effect; the 50 µs INFERRED |
| [9:0] | 142 | Answer 147 to 149 µs after the peer's packet, on air | MEASURED |
| [9:0] | 144 | Answer 150 to 151 µs after the peer's packet, on air. Used by the driver | MEASURED |
| [9:0] | 0 | Either start command ends at once: `+0x110` = 1, `+0x134` = `0x10` | MEASURED |
| [31:24] | Below 4 | The same | MEASURED |

One count is about 1 µs. The specification asks for 150 ± 2 µs. A MAC reset brings the value back to 100, so write it after each reset.

> [!NOTE]
> **HW QUIRK.** A packet whose access address differs in one bit is still received.

### 4.6 PHY selection

**Table 4-14: `BTMAC+0x510[3:0]` and the preamble field**

| `+0x510[3:0]` | `+0x514[25:24]` | PHY | Time on air, 100-byte payload | Core specification | Confidence |
|---|---|---|---|---|---|
| 3 (reset) | 0 | LE 1M | 880 µs | 880 µs | MEASURED |
| 4 | 1 | LE 2M | 444 µs | 444 µs | MEASURED |
| 5 | 3 | LE coded, S = 8 | 7120 µs | 7120 µs | MEASURED |
| 6 | 3 | LE coded, S = 2 | 2062 µs | 2062 µs | MEASURED |

All 8192 values of the register were tried: other values of [3:0] keep the 1M timing, and bits [12:4] do not change the time on air. What they do is
NOT MEASURED. With the preamble field at 0 no coded packet is received by the sniffer. A receiver set to 5 or 6 receives both codings; the packet says which.

**Table 4-15: Packets received in each PHY**

| From, to | 1M | 2M | Coded, S = 8 | Coded, S = 2 |
|---|---|---|---|---|
| ESP32-C6 to ESP32-C5 | 30 of 30 | 30 of 30 | 30 of 30 | 30 of 30 |
| ESP32-C5 to ESP32-C6 | 30 of 30 | 28 of 30 | 25 of 30 | 30 of 30 |
| ESP32-C6 to the nRF Sniffer | 300 of 300 | Not supported there | 300 of 300 | 300 of 300 |

The chain of Section 4.2 and the answer gap of Table 4-13 were measured on 1M only.

### 4.7 Eight access addresses

**Table 4-16: Access address n**

| n | Low 24 bits | Top byte | Enable for receive | Confidence |
|---|---|---|---|---|
| 0 | `+0x51C[31:8]` | `+0x524[7:0]` | `+0x530[0]` | MEASURED |
| 1 to 3 | `+0x520[31:8]` | Byte n of `+0x524` | `+0x530[n]` | MEASURED |
| 4 to 7 | `+0x520[31:8]` | Byte n − 4 of `+0x528` | `+0x530[n]` | MEASURED on receive; on transmit for 4 to 6 |

`+0x52C[2:0]` selects the address to send with. After a receive `+0x408` holds the n that matched.

> [!WARNING]
> **HW QUIRK.** The match forgives wrong bits: an address two bits away was received too. With several addresses enabled, choose top
> bytes that differ in many bits, and expect fewer good packets: with all eight enabled, 0 to 4 of 8 for addresses 2 to 7, against 8 of 8 with one enabled.

### 4.8 Device address filter

Eight device addresses are compared with the six bytes after the header of a received packet, as in an advertising PDU.

**Table 4-17: Device address filter**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x600` + 4n | [31:0] | Address n, first four bytes on air, the first in [7:0] | MEASURED for n = 0, 1 |
| `+0x620` + 4n | [15:0] | Address n, last two bytes | MEASURED for n = 0, 1 |
| `+0x640` | [n] | Entry n is used | MEASURED for n = 0, 1 |
| `+0x640` | [8 + n] | Address type of entry n: compared with bit 6 of the header (TxAdd) | MEASURED for n = 0, 1 |
| `+0x114`, `+0x118` | | Event: matched, not matched | MEASURED |
| `+0x410` | | The entry that matched | MEASURED for n = 0, 1 |
| `+0x860` | [8] | 1 when not matched | MEASURED |

The packet is received either way; the filter only reports.

### 4.9 Link encryption

The block encrypts and decrypts while the packet is on air, with the AES-CCM of the Core specification (Vol 6 Part E), message check included.

**Table 4-18: Encryption registers**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x700`..`+0x70C` | [31:0] | Session key. Byte 0 as given to AES in `+0x700[7:0]`, byte 15 in `+0x70C[31:24]` | MEASURED |
| `+0x710`, `+0x714` | [31:0], [6:0] | Packet counter for transmit, 39 bits. Firmware counts; the block does not | MEASURED |
| `+0x718`, `+0x71C` | [31:0], [6:0] | Packet counter for receive, 39 bits | MEASURED |
| `+0x720`, `+0x724` | [31:0] | IV. Byte 0 in `+0x720[7:0]`, byte 7 in `+0x724[31:24]` | MEASURED |
| `+0x728` | [0] | Encrypt what is sent. The length on air is 4 more than in the buffer | MEASURED |
| `+0x728` | [1] | Decrypt what is received; used together with [0]. The length in the buffer is 4 less than on air | MEASURED as the value 3 |
| `+0x72C` | [0] | RO. 1 when the message check of the received packet was right | MEASURED |
| `+0x730` | [0] | Direction bit of the nonce, one bit for both directions | MEASURED |
| `+0x860` | [5] | 1 when the message check was wrong | MEASURED |

**Table 4-19: Against the specification computed in software, with random keys, IVs, counters and directions**

| Test | ESP32-C5 | ESP32-C6 |
|---|---|---|
| Bytes on air equal, message check included | 12 of 12 | 12 of 12 |
| Packet decrypted to the right bytes | 12 of 12 | 12 of 12 |
| Tampered packet reported in `+0x72C` and `+0x860` | 10 of 10 | 10 of 10 |

> [!NOTE]
> A connection sends in one direction and receives in the other, so `+0x730` has to change between the two. How late it may be written is NOT MEASURED. An empty
> packet is not encrypted by the specification; what the block does with one is NOT MEASURED. The driver encrypts in software today.

### 4.10 Signal level of a received packet

With `+0x200[4]` = 1 each receive measures the level. When `+0x11C` is 1, `+0x548[7:0]` holds it as a signed number. It reads 0 when nobody sends or the bit is clear.

**Table 4-20: `+0x548` against the sender's level (eight good packets each, median)**

| Baseband setting | `0x5` | `0x6` | `0x7` | `0x9` | `0xB` | `0xD` | Confidence |
|---|---|---|---|---|---|---|---|
| `BTBB+0x82C` at reset, `+0x8A0[21:16]` = `0x0C` | −113 | −111 | −108 | −102 | −96 | −89 | MEASURED |
| `esp_btbb_enable()`, no write of ours | −98 | −96 | −92 | −87 | −81 | −74 | MEASURED |
| `BTBB+0x82C` = 0 (the driver's setting) | None | None | None | None | None | None | MEASURED |

The two readings differ by 15 at every level, so a driver adds 15 to match the vendor's scale. That the vendor's scale is in dBm is INFERRED: Espressif's controller reports −72 dBm for
the same pair of boards at a setting of −12 dBm.

`BTBB+0x82C[11:0]` is a number the measurement needs to be at least `0x20`; below, `+0x13C` becomes 2 and `+0x548` stays 0. Values up to `0x1C` are the ones that make the receiver hear weak senders,
so the two uses exclude each other in this field, and the threshold in `+0x8A0` has to do the second. The driver uses `+0x82C` = 0 today and reports no level.

## 5. Bluetooth timer and other clocks

### 5.1 Bluetooth timer (BLETMR)

`0x600A8400`..`0x600A85FF`. 47 writable words, all restored by `RST_BLE_TIMER`. Three identical units at
`BLETMR+0x000`, `+0x070` and `+0x0E0`. Nothing counts at rest. One bit at `BLETMR+0x150` and a date-like word
`0x02210310` at `BLETMR+0x154` end the block.

**Table 5-1: One timer unit (offsets from the unit base)**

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

**Table 5-2: Timer characteristics**

| Parameter | Value | Confidence |
|---|---|---|
| Rate | 1.5 MHz (48 MHz / 32), all three units | MEASURED |
| Rate control | None of `+0x28`, `+0x34`, `+0x38`, `+0x3C` changes it | MEASURED |
| Compare | No effect found in 64 settings; `BLE_TIMER` never sets | MEASURED |
| Effect on a BTMAC start | None | MEASURED |

> [!NOTE]
> **Open question.** What divides 48 MHz to 1.5 MHz, whether the rate can be 1 MHz, and how a compare or a timed
> BTMAC start is programmed.

### 5.2 Other clocks

**Table 5-3: Free-running counters and neighbouring blocks**

| Address | Description | Confidence |
|---|---|---|
| `0x600AD800` | Counts at crystal / (`MODEM_LPCON_TICK_CONF` target + 1). Target 39: 1.2 MHz (1,199,787 counts in 1000 ms). Target 47: 1.0 MHz. Target 23: 2.0 MHz. Starts at zero when the module clock is enabled. No reset bit of Table 2-3 stops or clears it | MEASURED |
| `0x600AF480` | Counts at 48 MHz / 50 (959,829 counts in 1000 ms) | MEASURED |
| `0x600A8800` | Modem event matrix. `MODEM_SYSCON_CLK_ETM_EN` changes `0x600A88A0` | INFERRED from bit names |
| `0x600AD000` | Low-power timer. `CLK_LP_TIMER_EN` makes five words per 0x80 appear at `0x600AD058` | INFERRED from bit names |

## 6. Programming sequences

Each sequence starts from the BTMAC reset default.

### 6.1 Initialisation

**Table 6-1: Initialisation**

| Step | Action | Purpose |
|---|---|---|
| 1 | `modem_clock_module_enable(PERIPH_BT_MODULE)` | Clocks for BTBB, BTMAC, BLETMR |
| 2 | Set then clear `0x600A9C10[18:17]` | BTBB to its default |
| 3 | Set then clear `0x600A9C10[16:15]` | BTMAC to its default |
| 4 | `esp_phy_enable(PHY_MODEM_BT)` | RF front end |
| 5 | `BTBB+0x82C` = 0 | Receive weak senders (Section 3.4) |

> [!WARNING]
> Keep this order. The PHY library also sets registers in BTBB, so a BTBB reset after step 4 undoes part of its work.

### 6.2 Transmit one packet

Measured with an `ADV_NONCONN_IND` on channels 37, 38 and 39.

**Table 6-2: Transmit**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | `BTMAC+0x844`, `+0x830` | Address of the PDU (Section 4.3) | Packet to send |
| 2 | `BTMAC+0x200` | `0x01` | One start runs the whole packet |
| 3 | `BTMAC+0x508` | 0, 24 or 78 | Channel 37, 38 or 39 |
| 4 | `BTMAC+0x50C` | `0x0F` | Output level, the loudest value |
| 5 | `BTMAC+0x51C`, `+0x524` | `0x89BED600`, `0x8E` | Access address `0x8E89BED6` |
| 6 | `BTMAC+0x518[25]` | 1 | Whitening on |
| 7 | `BTMAC+0x518[24]` | 0 | Least significant bit first |
| 8 | `BTMAC+0x554` | `0x65`, `0x66` or `0x67` | Whitening initial value for the channel |
| 9 | `BTMAC+0x538`, `+0x53C` | Reset defaults | Advertising CRC |
| 10 | `BTMAC+0x010[0]`, then `+0x000[0]` | 1 | Per packet: disable, then start transmit |

The packet format fields of Tables 4-10 and 4-11 are left at their reset defaults.

### 6.3 Receive one packet

**Table 6-3: Receive**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | As Table 6-2 steps 3, 5, 6, 8 | | Channel, access address, whitening |
| 2 | `BTMAC+0x200` | `0x01` | One start runs the whole packet |
| 3 | `BTMAC+0x530[0]` | 1 | Receive enable for the address |
| 4 | `BTMAC+0x844`, `+0x834` | Address of the buffer | Where the packet is written |
| 5 | `BTMAC+0x854[15:0]` | 0, or a window | Receive window |
| 6 | Event registers | 0 | Per packet: clear |
| 7 | `BTMAC+0x004[0]` | 1 | Per packet: start receive |
| 8 | Wait for End (`+0x10C`); read `+0x130`, `+0x400`, `+0x860` | | Result |
| 9 | `BTMAC+0x010[0]` | 1 | Per packet: disable |

### 6.4 Scannable advertising: transmit, receive, transmit

**Table 6-4: One advertising event on one channel**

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

### 6.5 Connection event (peripheral)

**Table 6-5: Connection setup, from the `CONNECT_IND`**

| Register | Value |
|---|---|
| `BTMAC+0x51C` | Access address bits [23:0] shifted left by 8 |
| `BTMAC+0x524` | Access address bits [31:24] |
| `BTMAC+0x53C` | CRCInit as a 24-bit number |
| `BTMAC+0x650[9:0]` | 144, the answer gap (Table 4-13) |

**Table 6-6: Each connection event**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | `BTMAC+0x508`, `+0x554` | Frequency of data channel k (Table 4-8), `0x40` + k | Channel |
| 2 | `BTMAC+0x830` | Address of the PDU to send | Reply |
| 3 | `BTMAC+0x200` | `0x07` | Receive, then transmit |
| 4 | `BTMAC+0x004[0]` | 1, written 400 µs before the central's packet is due | Start receive |
| 5 | At the End event: finish the header of the reply; `BTMAC+0x200` = `0x03` | | Stop after the reply |

The time the central's packet is due comes from the transmit window of the `CONNECT_IND` for the first event, and
from the CPU cycle count at the last Address event plus the connection interval for later ones. Firmware command `c`
of `fw/poke` runs the radio side alone. `components/blecore/gen2.c` is the complete driver: channel selection, acknowledgement and
control PDUs in software on top of these steps.

### 6.6 Complete example

`examples/bare-radio` advertises as `C5-BARE` on channels 37, 38 and 39 and receives other devices' advertisements between its own packets. It uses
no Bluetooth stack. Build it with ESP-IDF v6.1: `idf.py set-target esp32c5 build flash monitor`.

<!-- listing: examples/bare-radio/main/main.c, written by tools/c5_reference.py -->
```c
/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* ESP32-C5 and ESP32-C6: send a Bluetooth LE advertisement and receive those of
 * other devices with register writes only. No Bluetooth stack, no libbtbb, no
 * libble_app. The registers are described in docs/chips/esp32c5.md and
 * docs/chips/esp32c6.md. */
#include <stdio.h>
#include <string.h>
#include "esp_phy_init.h"
#include "esp_private/esp_modem_clock.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "soc/periph_defs.h"

#define REG(a)   (*(volatile uint32_t *)(a))
#define BTMAC(o) REG(0x600A1000u + (o))
#define BTBB(o)  REG(0x600A2000u + (o))
#if CONFIG_IDF_TARGET_ESP32C5
#define RST_CONF REG(0x600A9C10u)
#else
#define RST_CONF REG(0x600A9810u)
#endif

/* ADV_NONCONN_IND, random address C0:FF:EE:C5:00:01, flags, name "C5-BARE" or "C6-BARE" */
static uint8_t tx[] __attribute__((aligned(4))) = {
    0x42, 18, 0x01, 0x00, 0xC5, 0xEE, 0xFF, 0xC0,       /* header, length, address */
    2, 0x01, 0x06, 8, 0x09, 'C', CONFIG_IDF_TARGET[6], '-', 'B', 'A', 'R', 'E' };
static uint8_t rx[260] __attribute__((aligned(4)));

static void reset(uint32_t bits) { uint32_t v = RST_CONF; RST_CONF = v | bits; RST_CONF = v; }

static bool wait_for(uint32_t event, int us)
{
    while (!BTMAC(event) && us-- > 0) esp_rom_delay_us(1);
    return BTMAC(event);
}

static void radio_init(void)
{
    modem_clock_module_enable(PERIPH_BT_MODULE);
    reset(3u << 17);                                    /* baseband to its defaults, */
    reset(3u << 15);                                    /* then the MAC, both before the PHY */
    esp_phy_enable(PHY_MODEM_BT);                       /* Espressif's closed PHY library */
#if CONFIG_IDF_TARGET_ESP32C5
    BTBB(0x82C)  = 0;                                   /* hear weak senders */
#else
    BTBB(0x008) &= ~(1u << 19);                         /* send at all */
    BTBB(0x00C)  = (BTBB(0x00C) & ~(0x3Fu << 24))       /* receive at all */
                   | 0x3Eu << 24;
    BTBB(0x8C8)  = 0;                                   /* hear weak senders */
#endif
    BTMAC(0x844) = (uint32_t)tx & 0xFFF00000u;          /* megabyte that holds both buffers */
    BTMAC(0x830) = (uint32_t)tx & 0xFFFFFu;             /* packet to send */
    BTMAC(0x834) = (uint32_t)rx & 0xFFFFFu;             /* where a received packet goes */
    BTMAC(0x51C) = 0x8E89BED6u << 8;                    /* access address, low 24 bits */
    BTMAC(0x524) = 0x8E89BED6u >> 24;                   /* and the top byte */
    BTMAC(0x518) = 0x020300FFu;                         /* whitening on */
    BTMAC(0x50C) = 0xF;                                 /* output level */
    BTMAC(0x530) = 1;                                   /* receive on this access address */
    BTMAC(0x854) = 21000;                               /* receive window, about 20 ms */
    BTMAC(0x200) = 1;                                   /* one start runs one whole packet */
}

/* start = 0x000 sends, 0x004 receives; index = 0, 1, 2 for channels 37, 38, 39 */
static bool run(uint32_t start, int index)
{
    static const uint8_t mhz[3] = { 0, 24, 78 };        /* above 2402 MHz */
    BTMAC(0x508) = mhz[index];
    BTMAC(0x554) = 0x40 | (37 + index);                 /* whitening start value */
    BTMAC(0x10C) = 0; BTMAC(0x110) = 0; BTMAC(0x130) = 0;
    BTMAC(start) = 1;
    bool ended = wait_for(0x10C, 30000), good = BTMAC(0x130);
    BTMAC(0x010) = 1;                                   /* off, needed before the next start */
    wait_for(0x110, 100);
    return ended && (start == 0x000 || good);
}

void app_main(void)
{
    nvs_flash_init();                                   /* the PHY calibration is kept there */
    radio_init();
    for (;;) {
        int sent = 0, received = 0;
        for (int n = 0; n < 30; n++) {
            sent += run(0x000, n % 3);
            if (run(0x004, n % 3)) {
                received++;
                if (n == 0) printf("PDU type %d, length %d, address ending %02X:%02X\n",
                                   rx[0] & 15, rx[1], rx[3], rx[2]);
            }
            vTaskDelay(1);
        }
        printf("sent %d, received %d of 30\n", sent, received);
    }
}
```

The same file builds for the ESP32-C6, where it was run: all 1227 of its packets that the sniffer heard had a good CRC, and 14 to 23 of every 30 receive
windows of 20 ms ended with a good packet.
On an ESP32-C5 the sniffer heard 212 of its packets at −69 to −78 dBm, 209 with a good CRC, and 6 to 16 of every 30 receive windows ended with a good packet (E254).

## 7. Bench verification

### 7.1 Test setup

**Table 7-1: Device under test and instruments**

| Item | Value |
|---|---|
| Device | ESP32-C5 devkit, silicon revision v1.0, 48 MHz crystal, one board |
| Core revision | Unknown |
| Receiver | nRF Sniffer for Bluetooth LE, on the same USB hub, next to the board |
| Peer for Sections 6.4 and 6.5 | The Bluetooth controller of a Mac, scanning actively or as central |
| Firmware | `fw/poke` (project firmware), driven by host scripts in `tools/trace/` |
| Reference firmware | Stock ESP-IDF v6.1 `bleprph` |
| Open controller | `examples/nimble-peripheral` on `components/blecore/gen2.c`, ESP-IDF v6.1.1 |

### 7.2 Results

**Table 7-2: Results**

| Test | Result | Evidence |
|---|---|---|
| Transmit, channel 37 | 54 to 58 of about 60 frames per second with a good CRC, at −82 dBm | E216 |
| Receive, channels 37, 38, 39 | 100 of 100 starts, 99 to 100 good; each also heard by the sniffer | E217 |
| Turnaround, channel 37 | A Mac reported the scan response; 5 of 7 reports carried the response byte | E218 |
| Scannable advertising | 36 of 36 requests answered; 843 of 843 unwanted responses cancelled | E219 |
| Connection events | 200 of 200 in each of three connections, interval 30 ms | E220 |
| Connect and read, driver with `BTBB+0x82C` = 0 | 40 of 40 | E251 |
| The same with neither the write nor the vendor call | 0 of 9 | E251 |
| Writes of 1, 20, 27, 100 and 240 bytes | Read back equal | E251 |
| Notifications, 100 of 20 and 100 of 200 bytes | All in order; 46.7 kbit/s at 200 bytes, 22 to 33 kbit/s in a later session | E251, E252 |
| One link held | 51 s, 79 reads | E251 |
| Gap from `SCAN_REQ` to `SCAN_RSP` | 150 to 151 µs | E252 |

### 7.3 RF level

> [!WARNING]
> **HW QUIRK.** This board transmits and receives about 30 dB low in both directions with the stock controller.
> The project's own advertisement reaches the sniffer at the level of the stock controller's (−82 dBm against −80
> to −86 dBm), which points to the board's RF path and not to a register setting. The board was used
> without an external antenna, which is the likely reason (INFERRED: no antenna was available to compare). No BTBB word and no value of `BTMAC+0x50C` raises it (E252). Until the cause is found, a sniffer
> has to sit next to the board.

**Table 7-3: Levels with the stock controller**

| Measurement | Value |
|---|---|
| Stock `ADV_IND` at the sniffer | −80 to −82 dBm on channel 39, −84 to −86 on 38, −88 to −89 on 37 |
| Strongest advertisement the C5 reports as a scanner | −83 dBm |
| Strongest the sniffer reports in the same room | −52 dBm |

NOT MEASURED: the distance between the two boards, the same board with an antenna, conducted power, a second ESP32-C5, and why channel
39 is 8 dB above channel 37.

### 7.4 Link procedures with a stock central

The driver on the chip under test, NimBLE as its host; the other board runs Espressif's own controller and NimBLE as the central, at −12 dBm on the ESP32-C6.
The driver does the encryption in software and answers a request for 2M by staying on 1M.

**Table 7-4: One run of each, connection interval 30 ms**

| Step | ESP32-C5 | ESP32-C6 |
|---|---|---|
| Reads of 30 bytes | 20 of 20 | 20 of 20 |
| Connection update procedure to the same interval, then 30 s | Held | Held |
| Write of 240 bytes read back | Equal | Equal |
| 60 notifications of 240 bytes | 60, 58 kbit/s | 60, 64 kbit/s |
| Channel map update, then 5 reads | 5 of 5 | 5 of 5 |
| Pairing with LE Secure Connections | Passed | Passed |
| Encrypted: 20 reads, 240-byte write, 60 notifications | All, 60 kbit/s | All, 60 kbit/s |
| Encryption paused and restarted, then 5 reads | 5 of 5 | 5 of 5 |
| 45 s idle, then 3 reads | 3 of 3 | 3 of 3 |
| Reconnect with a private address, stored key, 5 reads | 5 of 5 | 5 of 5 |

On the ESP32-C5 eight of nine further stages with other advertising types, filters and a private address passed. The ninth, non-connectable advertising, was heard once in
one run (passed) and not at all in the next (failed). The central heard few advertisements of the ESP32-C5 in general; the cause is NOT MEASURED.

### 7.5 Not measured

- More than one packet per connection event, a phone as the central, links longer than two minutes, a change of the connection interval.
- Sensitivity in dBm, conducted power, a second board.
- Why the threshold of Table 3-5 that is best on one channel opens no connection (Table 3-6).
- The answer gap on the 2M and coded PHYs. Connections on them.
- A start at a programmed time, and a receive window inside a chain.
- What bits [7:4] of `BTMAC+0x200` are for.

## Appendix A: Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did
not measure. How each was learned is in `docs/provenance-gen2.md`.

| Entry | Subject | Sections |
|---|---|---|
| E199 | BTBB location, clock, default and writable bits | 2.3, 3 |
| E200 | Access from firmware, couplings | 3.3 |
| E211 | On air with the stock controller | 7.3 |
| E212 | BTBB reset bits, parts, comparison with C6 and S31 | 2.3, 3.1, 3.2 |
| E213 | BTMAC location, table, command bits | 4.1, 4.4 |
| E214 | BLETMR, interrupt registers, every BTMAC bit against a start | 2.4, 4.1, 5 |
| E215 | Packet timeline, format fields, buffer address | 4.2, 4.3, 4.5 |
| E216 | First advertisement | 4.5, 6.2 |
| E217 | Receive | 4.5, 6.3 |
| E218 | Turnaround through the chain register | 4.2 |
| E219 | Scannable advertising | 6.4 |
| E220 | Radio side of a connection | 6.5 |
| E250 | Receive without the vendor baseband call; every BTBB word against receive | 3.4, D.1 |
| E251 | Full connection on the open controller | 4.5, 6.5, 7.2 |
| E252 | Answer gap on air, output level, every BTBB word against transmit | 3.4, 4.5, 7.2, D.1 |
| E255 | Detection threshold against a sender of known strength, and in connections | 3.4 |
| E256 | Every BTMAC word changed on a working link, both directions | 4.5, D.2 |
| E257 | Link encryption | 4.9 |
| E258 | PHY selection and the packet format fields | 4.5, 4.6 |
| E259 | Access addresses, device address filter, chain bits, search for the signal level | 4.6 to 4.8 |
| E260 | Pairing, encryption and link procedures with a stock central | 7.4 |
| E261 | Signal level of a received packet | 4.10 |
| E254 | The example of Section 6.6, run on an ESP32-C6 | 6.6 |

## Appendix B: Files and open issues

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| `docs/reference/e199-c5-bt-block.txt` | BTBB: default (`PAGEW`) and writable bits (`MASK`) of every word |
| `docs/reference/e212-c5-bt-reset-map.txt` | BTBB reset map |
| `docs/reference/e213-c5-bt-mac-table.txt` | BTMAC: default and writable bits of every word |
| `docs/reference/e214-c5-ble-timer-table.txt` | BLETMR: default and writable bits of every word |
| `docs/reference/e250-c5-baseband-probes.txt`, `e252-c5-sniffer.txt` | BTBB words against receive and transmit, output level, answer gap |
| `examples/bare-radio` | The example of Section 6.6 |
| `components/blecore/gen2.c` | The open controller's radio driver |
| `tools/c5_reference.py` | Writes Appendix D and the listing of Section 6.6 from the files above |
| `tools/trace/e216_adv.py` | Transmit, driven from the host |
| `tools/trace/e218_scan.py`, `e219_adv.py`, `e220_conn.py` | Turnaround, scannable advertising, connection |

| Issue | Subject |
|---|---|
| [#81](https://github.com/simantic-dev/esp-open-radio/issues/81), [#82](https://github.com/simantic-dev/esp-open-radio/issues/82) | Bring-up, advertising and connection from open code on this chip |
| [#88](https://github.com/simantic-dev/esp-open-radio/issues/88) | Receive depends on `esp_btbb_enable()`: answered by Section 3.4 |
| [#89](https://github.com/simantic-dev/esp-open-radio/issues/89) | Turnaround gaps in µs and the register that sets them: answered by Table 4-13 for receive to transmit |
| [#74](https://github.com/simantic-dev/esp-open-radio/issues/74) | The C6 block after its own reset bits |
| [#69](https://github.com/simantic-dev/esp-open-radio/issues/69) | RF level of the bench board |

## Appendix C: Glossary

| Term | Meaning |
|---|---|
| AdvA | Advertiser address field of an advertising PDU |
| BTBB, BTMAC, BLETMR | This document's prefixes for the baseband, MAC and timer blocks |
| CRCInit | CRC initial value of a connection, from the `CONNECT_IND` |
| DUT | Device under test |
| PDU | Protocol data unit: header, length and payload of a packet |
| T_IFS | Inter-frame space, 150 µs |
| Whitening | The scrambling Bluetooth LE applies to header, payload and CRC |

## Appendix D: Every writable register

Every word with writable bits, after the block's reset bits. Written by `tools/c5_reference.py` from the raw files.

### D.1 BTBB, 152 words

"Effect" is what happened when all writable bits were set to ones, to zeros, or inverted, one word at a time: whether packets were
still received (E250) and still sent (E252). "None seen" is not proof that a word does nothing: other values, single
bits and small changes in quality were not tried. Do not change a word marked "stops" without a reason.

**Table D-1: BTBB words**

| Offset | Reset | Writable bits | Effect |
|---|---|---|---|
| `+0x000` | `0x321E0F01` | `0xFFFFFFFF` | receive stops (ones, inverted); transmit stops (ones, inverted) |
| `+0x004` | `0xF5787001` | `0xFFFF7FEF` | receive stops (ones, inverted); transmit stops (ones, inverted) |
| `+0x008` | `0x00000000` | `0xE003FFFF` | none seen |
| `+0x00C` | `0x0199A1A8` | `0xFFFFFFFD` | receive stops (ones, zeros, inverted) |
| `+0x010` | `0x3F0067E1` | `0xFFE1FFFF` | transmit stops (ones, inverted) |
| `+0x014` | `0x00180010` | `0x00FF00FF` | none seen |
| `+0x018` | `0x16102801` | `0xFFFFFFFF` | none seen |
| `+0x01C` | `0x00001100` | `0x00003FE0` | transmit stops (ones, inverted) |
| `+0x020` | `0x00000051` | `0x0000007F` | receive stops (zeros, inverted) |
| `+0x024` | `0x287D8A9E` | `0xFFFFFFFF` | none seen |
| `+0x028` | `0x00133444` | `0x00FFFFFF` | none seen |
| `+0x02C` | `0xC6E6E789` | `0xFFFFFFFF` | none seen |
| `+0x030` | `0x15086143` | `0xFFFFFFFF` | none seen |
| `+0x034` | `0x50665665` | `0xFFFFFFFF` | none seen |
| `+0x038` | `0x56200000` | `0x7FFFFFFF` | receive stops (ones) |
| `+0x03C` | `0x64664555` | `0xFFFFFFFF` | receive stops (ones, zeros) |
| `+0x040` | `0x62800002` | `0xFFFFFFFF` | none seen |
| `+0x044` | `0x81A4A4A4` | `0xFFFFFFFF` | none seen |
| `+0x048` | `0x540C00A4` | `0x7FFC00FF` | none seen |
| `+0x04C` | `0x73390206` | `0xFFFFFFFF` | none seen |
| `+0x050` | `0x54DE0000` | `0xFFFFFFFF` | none seen |
| `+0x054` | `0x81F47D14` | `0xFFFF7FFF` | none seen |
| `+0x058` | `0x1B00C3BC` | `0xFFF0FFFF` | none seen |
| `+0x05C` | `0x20000000` | `0xFFC00000` | none seen |
| `+0x060` | `0x10208280` | `0xFFFFFFC0` | receive stops (ones) |
| `+0x064` | `0x0C518608` | `0xFFFFFFFC` | receive stops (ones, zeros, inverted) |
| `+0x068` | `0x04D9E060` | `0xFFFFF7F0` | none seen |
| `+0x084` | `0x00000000` | `0x000FFFFF` | none seen |
| `+0x094` | `0x80000000` | `0x80000000` | none seen |
| `+0x098` | `0x00000000` | `0xFFFF8000` | none seen |
| `+0x0A4` | `0xF4830300` | `0xFFFFFFC0` | none seen |
| `+0x0A8` | `0xFAC10000` | `0xFFFF0000` | none seen |
| `+0x0AC` | `0x00000000` | `0xFFF00000` | none seen |
| `+0x0B4` | `0x00000000` | `0x00000001` | none seen |
| `+0x0B8` | `0x0B834FB1` | `0xFFFFFFFF` | transmit stops (ones, inverted) |
| `+0x0BC` | `0xC60F4000` | `0xFFFFC000` | none seen |
| `+0x0C0` | `0x00000001` | `0x003FFFFF` | none seen |
| `+0x0C4` | `0x1D07E2C4` | `0xFFFFFFFF` | none seen |
| `+0x0C8` | `0x00000008` | `0x000000FF` | none seen |
| `+0x0D4` | `0x20000000` | `0x01E00000` | none seen |
| `+0x0DC` | `0x02000000` | `0xFFFFE000` | none seen |
| `+0x0E0` | `0x000428B8` | `0xFFFFFFFC` | transmit stops (ones, inverted) |
| `+0x0E4` | `0x4DB1EC60` | `0xFFFFFFFC` | transmit stops (ones, inverted) |
| `+0x0E8` | `0x9CD9C000` | `0xFFFFFC00` | transmit stops (ones) |
| `+0x0EC` | `0xEC5F1C00` | `0xFFFFFC00` | transmit stops (ones) |
| `+0x0F0` | `0x000E6900` | `0xFFFFFF00` | none seen |
| `+0x0F4` | `0x962D3F8F` | `0xFFFFFFFF` | none seen |
| `+0x0F8` | `0x8234F0C0` | `0xFFFFFFE0` | none seen |
| `+0x0FC` | `0x8C0000A6` | `0xFFFF80FF` | none seen |
| `+0x100` | `0x517857C0` | `0xFFFFFFC0` | none seen |
| `+0x104` | `0x08080000` | `0xFFFFC000` | none seen |
| `+0x108` | `0x08080000` | `0xFFFFC000` | none seen |
| `+0x10C` | `0x00000000` | `0xFFFFF840` | none seen |
| `+0x114` | `0x008AA680` | `0x0FFFFFFF` | none seen |
| `+0x118` | `0x80000000` | `0xFFFFE000` | none seen |
| `+0x11C` | `0x00C35000` | `0xFFFFFF00` | receive stops (ones, inverted; seen once) |
| `+0x120` | `0xFF3CAF00` | `0xFFFFFF00` | receive stops (inverted; seen once) |
| `+0x124` | `0x00240680` | `0xFFFFFFC0` | none seen |
| `+0x128` | `0x14140909` | `0xFFFFFFFF` | none seen |
| `+0x12C` | `0x05050E0E` | `0xFFFFFFFF` | none seen |
| `+0x130` | `0x00000001` | `0xFFFFFFFF` | none seen |
| `+0x134` | `0x00020003` | `0xFFFFFFFF` | none seen |
| `+0x138` | `0x00040005` | `0xFFFFFFFF` | none seen |
| `+0x13C` | `0x00060007` | `0xFFFFFFFF` | none seen |
| `+0x140` | `0x00080009` | `0xFFFFFFFF` | none seen |
| `+0x144` | `0x000A000B` | `0xFFFFFFFF` | none seen |
| `+0x148` | `0x000C000D` | `0xFFFFFFFF` | none seen |
| `+0x14C` | `0x000E000F` | `0xFFFFFFFF` | none seen |
| `+0x150` | `0x80080000` | `0xFFFF8000` | none seen |
| `+0x154` | `0x0E040C04` | `0xFFFFFFFF` | none seen |
| `+0x158` | `0x05050C09` | `0xFFFFFFFF` | none seen |
| `+0x15C` | `0x04CCE808` | `0xFFFFFFF8` | none seen |
| `+0x160` | `0x0C040904` | `0xFFFFFFFF` | none seen |
| `+0x164` | `0x48040000` | `0xFC0FC00F` | none seen |
| `+0x170` | `0x00040000` | `0xFFFFFFFF` | receive stops (ones, zeros, inverted; seen once) |
| `+0x174` | `0x0EA60000` | `0xFFFFFB00` | none seen |
| `+0x178` | `0x01770000` | `0xFFFFF000` | none seen |
| `+0x180` | `0x12A20141` | `0xFFFFFFFD` | none seen |
| `+0x184` | `0x00000000` | `0xFFFFC000` | none seen |
| `+0x188` | `0x000000AA` | `0x000000FF` | none seen |
| `+0x1C0` | `0x04000100` | `0xFFFFFF00` | none seen |
| `+0x1C4` | `0x0C100000` | `0xFFF80000` | none seen |
| `+0x1C8` | `0x01884040` | `0x01FFFFFF` | none seen |
| `+0x1FC` | `0x02412050` | `0x3FFFFFFF` | none seen |
| `+0x800` | `0x000EDFFF` | `0x000FFFFF` | none seen |
| `+0x804` | `0x10060201` | `0xFFFFFFFF` | none seen |
| `+0x808` | `0x00804020` | `0x00FFFFFF` | none seen |
| `+0x820` | `0x000000ED` | `0x200001FF` | receive stops (ones, inverted; seen once) |
| `+0x824` | `0x00608101` | `0x0FFFFFFF` | receive stops (zeros; seen once) |
| `+0x828` | `0x00600012` | `0x0FFFFFFF` | none seen |
| `+0x82C` | `0x59038045` | `0xFFFF8FFF` | **`0`: weak senders are received** (Section 3.4) |
| `+0x840` | `0x303A804C` | `0xFFBFE07F` | receive stops (zeros; seen once) |
| `+0x844` | `0x00000C99` | `0x1FFFFFFF` | **`0x1FFFFFFF`: weak senders are received** (Section 3.4) |
| `+0x848` | `0x60600000` | `0xFFFF0000` | none seen |
| `+0x84C` | `0x08700800` | `0xFFFFFFFF` | receive stops (inverted; seen once) |
| `+0x850` | `0x00194000` | `0x0FFFC000` | none seen |
| `+0x854` | `0x32000109` | `0x3FFC01FD` | receive stops (zeros, inverted; seen once) |
| `+0x858` | `0x10203040` | `0x7F7F7F7F` | none seen |
| `+0x85C` | `0x08112727` | `0x7F7F7F7F` | none seen |
| `+0x860` | `0x2BD8C4C9` | `0xFFFFFFFF` | none seen |
| `+0x864` | `0x00000000` | `0xFFFFFFFF` | none seen |
| `+0x868` | `0x60603AB4` | `0xFFFF7FFF` | none seen |
| `+0x86C` | `0x0F000000` | `0xFF000000` | none seen |
| `+0x880` | `0x224211F0` | `0xFFFFFFFF` | receive stops (zeros; seen once) |
| `+0x884` | `0xF4000000` | `0xFF000000` | none seen |
| `+0x888` | `0xC0040000` | `0xE0040000` | none seen |
| `+0x88C` | `0x3F800000` | `0x3FF00000` | receive stops (zeros, inverted; seen once) |
| `+0x894` | `0x00750000` | `0x007FC000` | none seen |
| `+0x898` | `0x3A8019D4` | `0x3FFFFFFF` | none seen |
| `+0x8A0` | `0x249C2001` | `0x3FFFFFFF` | receive stops (zeros, inverted; seen once); **`0x3FFFFFFF`: weak senders are received** (Section 3.4) |
| `+0x8A8` | `0x00003887` | `0x0001FFFF` | **`0x0001FFFF`: weak senders are received** (Section 3.4) |
| `+0x8AC` | `0x00E2AB48` | `0x00FFFFFF` | none seen |
| `+0x8B0` | `0xEA630007` | `0xFFFFE7FF` | none seen |
| `+0x8B4` | `0xE3001500` | `0xFF803F00` | none seen |
| `+0x8B8` | `0x00088740` | `0x000FFFC0` | receive stops (ones; seen once) |
| `+0x8BC` | `0x800000A0` | `0x800001E0` | none seen |
| `+0x8C0` | `0x9C752940` | `0xFFFFFFE0` | none seen |
| `+0x8C4` | `0x9CA7BC00` | `0xFFFFFC00` | none seen |
| `+0x8C8` | `0xFDB4DEB0` | `0xFFFFFFF0` | none seen |
| `+0x8CC` | `0xA0F141E0` | `0xFFFFFFF0` | none seen |
| `+0x8D0` | `0x3C74E140` | `0xFFFFFFF0` | none seen |
| `+0x8D4` | `0x2609C420` | `0xFFFFFFE0` | none seen |
| `+0x8D8` | `0xF0000000` | `0xF0000000` | none seen |
| `+0x8DC` | `0xFD540000` | `0xFFFE0000` | none seen |
| `+0x8E0` | `0x140E0E0F` | `0xFFFFFFFF` | none seen |
| `+0x8E4` | `0x1EECF2F2` | `0xFFFFFFFF` | none seen |
| `+0x8E8` | `0xF1E20C00` | `0xFFFFFC00` | none seen |
| `+0x8EC` | `0x2D28D3D8` | `0xFFFFFFFF` | none seen |
| `+0x8F0` | `0xA6A641C0` | `0xFFFFFFC0` | none seen |
| `+0x8F4` | `0x42885180` | `0xFFFFFF80` | none seen |
| `+0x8F8` | `0x30580C30` | `0xFFFFFFFC` | none seen |
| `+0x8FC` | `0x00800000` | `0x00800000` | none seen |
| `+0x900` | `0x6668A000` | `0xFFFFF000` | none seen |
| `+0x904` | `0x00000000` | `0xFFFFFFFC` | none seen |
| `+0x908` | `0x02401220` | `0x1FFFFFFF` | none seen |
| `+0xC00` | `0x0052E008` | `0xFFFFF03F` | none seen |
| `+0xC04` | `0x0BB84684` | `0xFFFFFFFC` | none seen |
| `+0xC08` | `0x17700BB8` | `0xFFFFFFFF` | none seen |
| `+0xC0C` | `0x5A1E7200` | `0xFFFFFF1F` | none seen |
| `+0xC10` | `0xF254D143` | `0xFFFFFFFF` | none seen |
| `+0xC14` | `0x767B0000` | `0xFFFFFFFE` | none seen |
| `+0xC18` | `0xFC0007A6` | `0xFFFFFFFF` | none seen |
| `+0xC1C` | `0x9BEA0000` | `0x9FFFFFFF` | none seen |
| `+0xC20` | `0x07A12000` | `0xFFFFFF00` | none seen |
| `+0xC24` | `0xF85EDF00` | `0xFFFFFF00` | none seen |
| `+0xC28` | `0xDA620000` | `0xDFFFFFFF` | none seen |
| `+0xC2C` | `0x07A120F1` | `0xFFFFFFFF` | none seen |
| `+0xC30` | `0xF85EDFA3` | `0xFFFFFFFF` | none seen |
| `+0xC34` | `0x7E1FDA00` | `0xFFFFFF00` | none seen |
| `+0xC44` | `0x00000000` | `0xFFFF0000` | none seen |
| `+0xC48` | `0x28600000` | `0xFFE00000` | none seen |
| `+0xCF8` | `0x02411070` | `0x1FFFFFFF` | none seen |

### D.2 BTMAC, 148 words

"No effect seen" means: each bit toggled before a start command changed no event (E214), and the whole word inverted changed neither
the packet's timing (E215) nor its first 8 bytes on air (E216). For receive, each
word was inverted while waiting for a first packet, and only `+0x530` made one arrive (E217). On a working link every word was set to ones, zeros and
inverted in both directions (E256): only words with a function in this table changed anything.

**Table D-2: BTMAC words**

| Offset | Reset | Writable bits | Function (section) |
|---|---|---|---|
| `+0x100` | `0x00000000` | `0x00000001` | Event: Ready (4.1) |
| `+0x104` | `0x00000000` | `0x00000001` | Event: Address (4.1) |
| `+0x10C` | `0x00000000` | `0x00000001` | Event: End (4.1) |
| `+0x110` | `0x00000000` | `0x00000001` | Event: Disabled (4.1) |
| `+0x13C` | `0x00000000` | `0x00000001` | Event: illegal command (4.1) |
| `+0x200` | `0x00000000` | `0x000000FF` | Chain (4.2) |
| `+0x304` | `0x00000000` | `0xF97FFFFF` | Interrupt enable set (4.1) |
| `+0x314` | `0x00000000` | `0x000007FF` | no effect seen |
| `+0x320` | `0x00000000` | `0x000000F7` | no effect seen |
| `+0x508` | `0x00000000` | `0x0000017F` | [6:0] frequency (4.5) |
| `+0x50C` | `0x00000000` | `0x000000FF` | [4:0] output level (4.5) |
| `+0x510` | `0x00000333` | `0x00001FFF` | [3:0] PHY: 1M, 2M, coded (4.6) |
| `+0x514` | `0x60800108` | `0x67DF010F` | Packet format (4.5, 4.6) |
| `+0x518` | `0x000300FF` | `0x0307FFFF` | Packet format, whitening, bit order (4.5) |
| `+0x51C` | `0x00000000` | `0xFFFFFFFF` | Access address 0 (4.3) |
| `+0x520` | `0x00000000` | `0xFFFFFFFF` | Access addresses 1 to 7 (4.7) |
| `+0x524` | `0x00000000` | `0xFFFFFFFF` | Access addresses 1 to 7 (4.7) |
| `+0x528` | `0x00000000` | `0xFFFFFFFF` | Access addresses 1 to 7 (4.7) |
| `+0x52C` | `0x00000000` | `0x00000007` | [2:0] number of the access address to send with (4.7) |
| `+0x530` | `0x00000000` | `0x000000FF` | Receive address enables (4.5) |
| `+0x534` | `0x00000103` | `0x00000303` | [1:0] CRC length (4.5) |
| `+0x538` | `0x0000065B` | `0x00FFFFFF` | CRC polynomial (4.5) |
| `+0x53C` | `0x00555555` | `0x00FFFFFF` | CRC initial value (4.5) |
| `+0x550` | `0x00000000` | `0x80000000` | no effect seen |
| `+0x554` | `0x00000000` | `0x0000007F` | Whitening initial value (4.5) |
| `+0x560` | `0x00000000` | `0x00000FFF` | no effect seen |
| `+0x600` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x604` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x608` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x60C` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x610` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x614` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x618` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x61C` | `0x00000000` | `0xFFFFFFFF` | Device address filter, eight entries (4.8) |
| `+0x620` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x624` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x628` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x62C` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x630` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x634` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x638` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x63C` | `0x00000000` | `0x0000FFFF` | Device address filter, eight entries (4.8) |
| `+0x640` | `0x00000000` | `0x0000FFFF` | Device address filter enables (4.8) |
| `+0x650` | `0x06280064` | `0xFFFF03FF` | [9:0] gap before an answer (4.5) |
| `+0x654` | `0x00000000` | `0x00FFFFFF` | [14:10] start delay (4.2) |
| `+0x660` | `0x00000014` | `0x000000FF` | no effect seen |
| `+0x700` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x704` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x708` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x70C` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x710` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x714` | `0x00000000` | `0x0000007F` | Link encryption (4.9) |
| `+0x718` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x71C` | `0x00000000` | `0x0000007F` | Link encryption (4.9) |
| `+0x720` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x724` | `0x00000000` | `0xFFFFFFFF` | Link encryption (4.9) |
| `+0x728` | `0x00000000` | `0x00000003` | Link encryption (4.9) |
| `+0x730` | `0x00000000` | `0x00000001` | Direction bit of the nonce (4.9) |
| `+0x750` | `0x000F0F0F` | `0x000F0F0F` | no effect seen |
| `+0x800` | `0x00000000` | `0x803FFBFF` | Reaches the radio; [31] changes what a transmit start does (4.5) |
| `+0x808` | `0x00000000` | `0x3FFFFFFF` | no effect seen |
| `+0x80C` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x810` | `0x00000000` | `0x0000FFFF` | no effect seen |
| `+0x814` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x818` | `0x00000000` | `0x0000FFFF` | no effect seen |
| `+0x81C` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x820` | `0x00000000` | `0x0000FFFF` | no effect seen |
| `+0x828` | `0x00000000` | `0x0000000F` | no effect seen |
| `+0x830` | `0x00000000` | `0x000FFFFF` | [19:0] transmit buffer address (4.3) |
| `+0x834` | `0x00000000` | `0x000FFFFF` | [19:0] receive buffer address (4.3) |
| `+0x838` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x83C` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x840` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x844` | `0x3FC00000` | `0xFFF00000` | [31:20] buffer megabyte, both directions (4.3) |
| `+0x848` | `0x00FBFB25` | `0x00FFFF3F` | no effect seen |
| `+0x850` | `0x0000000F` | `0xFFFFFFFF` | Not 0, or nothing is received (4.5) |
| `+0x854` | `0x00000000` | `0xFFFFFFFF` | [15:0] receive window (4.5) |
| `+0x858` | `0x0000000F` | `0xFFFFFFFF` | no effect seen |
| `+0x85C` | `0x00000000` | `0x03FFFFFF` | no effect seen |
| `+0x870` | `0x00000000` | `0x003700FF` | no effect seen |
| `+0x874` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x878` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x87C` | `0x00000000` | `0x0001FFFF` | no effect seen |
| `+0x880` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x884` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x890` | `0x00000000` | `0x0000003F` | no effect seen |
| `+0x894` | `0x00000000` | `0x0003FFFF` | no effect seen |
| `+0x8A0` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x8A4` | `0xFFFFFFFF` | `0xFFFFFFFF` | no effect seen |
| `+0x8A8` | `0xFFFFFFFF` | `0xFFFFFFFF` | no effect seen |
| `+0x8AC` | `0x00000000` | `0x00FF0003` | no effect seen |
| `+0x8FC` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x908` | `0x03F01409` | `0x03FFFFFF` | no effect seen |
| `+0x90C` | `0x00700000` | `0xC07FFFFF` | no effect seen |
| `+0x910` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x914` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x918` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x91C` | `0x000000FF` | `0x000000FF` | no effect seen |
| `+0x920` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x928` | `0x00000004` | `0x78000007` | no effect seen |
| `+0x92C` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x930` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x934` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x940` | `0x00000000` | `0x003FFFFF` | no effect seen |
| `+0x944` | `0x00000000` | `0x800FFFFF` | no effect seen |
| `+0x94C` | `0x00000202` | `0x00001F1F` | no effect seen |
| `+0x950` | `0x00000000` | `0x00FFFFFF` | no effect seen |
| `+0x954` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x958` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x95C` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x970` | `0x00000100` | `0x000001FF` | no effect seen |
| `+0x974` | `0x00000001` | `0x000001FF` | no effect seen |
| `+0x978` | `0x00000000` | `0x000001FF` | no effect seen |
| `+0x980` | `0x00000000` | `0xFF0FFFFF` | no effect seen |
| `+0x98C` | `0x00000044` | `0x000000FF` | no effect seen |
| `+0x990` | `0x00000000` | `0x8FFFFFFF` | [26:16] show in `+0xA90[30:20]`; no effect seen |
| `+0x994` | `0x00000000` | `0x00FFFFFF` | no effect seen |
| `+0x998` | `0x00000000` | `0x000FFFFF` | no effect seen |
| `+0x99C` | `0x00006000` | `0x00007000` | no effect seen |
| `+0x9A0` | `0x00000000` | `0x000FFFFF` | INFERRED: six timed entries |
| `+0x9A4` | `0x00000000` | `0x80000000` | INFERRED: six timed entries |
| `+0x9A8` | `0x00000000` | `0x000FFFFF` | INFERRED: six timed entries |
| `+0x9AC` | `0x00000000` | `0x80000000` | INFERRED: six timed entries |
| `+0x9B0` | `0x00000000` | `0x000FFFFF` | INFERRED: six timed entries |
| `+0x9B4` | `0x00000000` | `0x80000000` | INFERRED: six timed entries |
| `+0x9B8` | `0x00000000` | `0x000FFFFF` | INFERRED: six timed entries |
| `+0x9BC` | `0x00000000` | `0x80000000` | INFERRED: six timed entries |
| `+0x9C0` | `0x00000000` | `0x000FFFFF` | INFERRED: six timed entries |
| `+0x9C4` | `0x00000000` | `0x80000000` | INFERRED: six timed entries |
| `+0x9C8` | `0x00000000` | `0x000FFFFF` | INFERRED: six timed entries |
| `+0x9CC` | `0x00000000` | `0x80000000` | INFERRED: six timed entries |
| `+0x9D0` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0x9D4` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0xA00` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0xA08` | `0x00000000` | `0x8300FF00` | no effect seen |
| `+0xA0C` | `0x00000000` | `0x00FFFFFF` | no effect seen |
| `+0xAF0` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0xAF4` | `0x00000000` | `0x0000FFFF` | no effect seen |
| `+0xAF8` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0xB00` | `0x00000000` | `0xFFFFFFFF` | no effect seen |
| `+0xB10` | `0x00000000` | `0x000007FF` | no effect seen |
| `+0xB14` | `0x00000078` | `0x0000007F` | no effect seen |
| `+0xB20` | `0x00000000` | `0x800FFFFF` | With all bits set a received packet is not written to `+0x834` (4.5) |
| `+0xB24` | `0x000FFFFF` | `0x000FFFFF` | no effect seen |
| `+0xB30` | `0x00000000` | `0x00000001` | no effect seen |
| `+0xB34` | `0x00000100` | `0x000001FF` | no effect seen |
| `+0xFF0` | `0x00000000` | `0x0000000E` | no effect seen |
| `+0xFFC` | `0x02408090` | `0x0FFFFFFF` | Date-like word |
