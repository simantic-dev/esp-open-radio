# ESP32-C5 Bluetooth Subsystem Register Reference

**Bluetooth baseband, MAC and timer blocks, with programming sequences**

By Ahnaf Shahriar, Simantic. An esp-open-radio document, measured on one board. Not an Espressif publication.

## Contents

1. [Overview and scope](#1-overview-and-scope)
2. [System integration](#2-system-integration): blocks, memory map, clocks and resets, interrupts
3. [Bluetooth baseband block (BTBB)](#3-bluetooth-baseband-block-btbb)
4. [Bluetooth MAC block (BTMAC)](#4-bluetooth-mac-block-btmac): commands and events, packet timeline, buffers, registers
5. [Bluetooth timer and other clocks](#5-bluetooth-timer-and-other-clocks)
6. [Programming sequences](#6-programming-sequences)
7. [Bench verification](#7-bench-verification)
- [Appendix A: Evidence index](#appendix-a-evidence-index)
- [Appendix B: Files and open issues](#appendix-b-files-and-open-issues)
- [Appendix C: Glossary](#appendix-c-glossary)

## 1. Overview and scope

This document describes the Bluetooth LE register blocks of the ESP32-C5 as far as they have been measured: where
they are, how they are clocked and reset, what each known register does, and the register sequences that send and
receive packets. The vendor publishes no reference for these blocks; its controller is a closed library.

No open controller runs on this chip yet. What exists is a polling proof of concept with interrupts masked. The Link
Layer is not implemented.

### 1.1 Status summary

**Table 1-1: What has been demonstrated**

| Capability | Result | Section | Confidence |
|---|---|---|---|
| Transmit `ADV_NONCONN_IND` on channels 37, 38, 39 | 54 to 58 of about 60 frames per second received with a good CRC (channel 37) | 6.2 | MEASURED |
| Receive advertisements on channels 37, 38, 39 | 100 of 100 starts, 99 to 100 with a good CRC | 6.3 | MEASURED |
| Scannable advertising, response decided by firmware | 36 of 36 scan requests answered; 843 of 843 unwanted responses cancelled | 6.4 | MEASURED |
| Radio side of a connection (peripheral) | 200 of 200 events received and replied to, in three connections | 6.5 | MEASURED |
| Link Layer control procedures | none | n/a | NOT IMPLEMENTED |

### 1.2 What still depends on vendor calls

> [!WARNING]
> The register writes in this document are the project's own. Three ESP-IDF calls are still required around them, and
> what they set is not yet known at register level.

**Table 1-2: Vendor calls still required**

| Call | Needed for | What is known |
|---|---|---|
| `modem_clock_module_enable(PERIPH_BT_MODULE)` | all access from firmware | Sets the clock enables of Section 2.3 |
| `esp_phy_enable(PHY_MODEM_BT)` | transmit and receive | Brings up the RF front end. Not characterised at register level in this document |
| `esp_btbb_enable()` | receive only | Without it nothing is received; transmit works without it. Which BTBB registers it sets is an open question |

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
| [7:4] | | | | NOT MEASURED |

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

The `0x07` write has to land while the receive is running; how late it may come is NOT MEASURED. The gap from a
received packet to the response, and which register sets it, are also NOT MEASURED; `BTMAC+0x654[14:10]` is a
candidate.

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
| `+0x130` | W0C | | Event: CRC good | 4.1 | MEASURED |
| `+0x134` | RO | | Reads `0x10` after a start refused by `+0x650` | 4.5 | MEASURED; meaning NOT MEASURED |
| `+0x13C` | W0C | | Event: illegal command | 4.1 | MEASURED |
| `+0x200` | R/W | | Chain | 4.2 | MEASURED, [3:2] INFERRED |
| `+0x304`, `+0x308`, `+0x30C` | R/W, WO, RO | | Interrupt enable set, enable clear, pending | 4.1 | MEASURED |
| `+0x400` | RO | | 1 when the received CRC was good | 4.5 | MEASURED |
| `+0x40C` | RO | | CRC as received, first bit on air in bit [23] | 4.5 | MEASURED |
| `+0x508` | R/W | | [6:0] frequency | 4.5 | MEASURED |
| `+0x50C` | R/W | | [4:0] output level | 4.5 | MEASURED |
| `+0x514` | R/W | | Packet format | 4.5 | INFERRED from timing; confirmed on air |
| `+0x518` | R/W | | Packet format, whitening, bit order | 4.5 | MEASURED |
| `+0x51C`, `+0x524` | R/W | | Access address | 4.3 | MEASURED |
| `+0x52C` | R/W | | Selects among several addresses | 4.5 | MEASURED, not characterised |
| `+0x530` | R/W | | Receive address enables | 4.5 | MEASURED |
| `+0x534` | R/W | | [1:0] CRC length | 4.5 | INFERRED from timing; confirmed on air |
| `+0x538` | R/W | `0x00065B` | CRC polynomial | 4.5 | MEASURED |
| `+0x53C` | R/W | `0x555555` | CRC initial value | 4.5 | MEASURED |
| `+0x554` | R/W | | Whitening initial value | 4.5 | MEASURED |
| `+0x650` | R/W | | Start condition | 4.5 | MEASURED, meaning NOT MEASURED |
| `+0x654` | R/W | | [14:10] start delay | 4.2 | MEASURED |
| `+0x728` | R/W | | [0] encrypt the payload and add a 4-byte check | 4.5 | MEASURED, not characterised |
| `+0x800` | R/W | | Reaches the radio; [31] changes what a transmit start does | 4.5 | MEASURED, not characterised |
| `+0x830`, `+0x834`, `+0x844` | R/W | `+0x844`: `0x3FC00000` | Buffer addresses | 4.3 | MEASURED |
| `+0x854` | R/W | | [15:0] receive window | 4.5 | MEASURED |
| `+0x860` | RO | | Receive end status | 4.5 | MEASURED |

A blank Reset cell means the value is in the reference file of Appendix B and is not repeated here.

### 4.5 Register and field definitions

**Table 4-8: `BTMAC+0x508` frequency and `BTMAC+0x50C` output level**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x508` | [6:0] | Frequency = 2402 MHz + value in MHz. Channels 37, 38, 39: 0, 24, 78. Data channel k: 2 + 2k for k below 11, 4 + 2k from 11 | MEASURED |
| `+0x50C` | [4:0] | Output level. Acts on the front end at a transmit start | MEASURED |

**Table 4-9: Output level against `BTMAC+0x50C`, at the sniffer of Section 7.1**

| Value | Level at the sniffer |
|---|---|
| `0x00`..`0x0B` | Nothing received |
| `0x0C` | −89 dBm |
| `0x0D` | −87 dBm |
| `0x0E` | −84 dBm |
| `0x0F` | −82 dBm |
| `0x10`..`0x1E` | Nothing received |
| `0x1F` | One frame at −90 dBm |

**Table 4-10: `BTMAC+0x514` packet format**

| Bits | Field | Value for Bluetooth LE | Confidence |
|---|---|---|---|
| [3:0] | Width of the length field, in bits | 8 | INFERRED from timing; confirmed on air |
| [8] | First header byte present | 1 | INFERRED from timing; confirmed on air |
| [25:24] | Preamble | | INFERRED from timing |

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
| `+0x860` | | Receive end status: `0x00` good, `0x10` bad CRC, `0x01` window ran out | MEASURED |

**Table 4-13: `BTMAC+0x650` start condition**

| Condition | Effect | Confidence |
|---|---|---|
| `[31:24] < 4`, or `[9:0] == 0` | Either start command ends at once: `+0x110` = 1, `+0x134` = `0x10` | MEASURED |
| Meaning of the two fields | | NOT MEASURED |

> [!NOTE]
> **HW QUIRK.** A packet whose access address differs in one bit is still received.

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
| 2 | `esp_phy_enable(PHY_MODEM_BT)` | RF front end |
| 3 | `esp_btbb_enable()` | Receive only (Table 1-2) |
| 4 | Set then clear `0x600A9C10[15]` | BTMAC to its default |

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
of `fw/poke` runs this. No control PDU is answered.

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

### 7.2 Results

**Table 7-2: Results**

| Test | Result | Evidence |
|---|---|---|
| Transmit, channel 37 | 54 to 58 of about 60 frames per second with a good CRC, at −82 dBm | E216 |
| Receive, channels 37, 38, 39 | 100 of 100 starts, 99 to 100 good; each also heard by the sniffer | E217 |
| Turnaround, channel 37 | A Mac reported the scan response; 5 of 7 reports carried the response byte | E218 |
| Scannable advertising | 36 of 36 requests answered; 843 of 843 unwanted responses cancelled | E219 |
| Connection events | 200 of 200 in each of three connections, interval 30 ms | E220 |

### 7.3 RF level

> [!WARNING]
> **HW QUIRK.** This board transmits and receives about 30 dB low in both directions with the stock controller.
> The project's own advertisement reaches the sniffer at the level of the stock controller's (−82 dBm against −80
> to −86 dBm), which points to the board's RF path and not to a register setting. Until the cause is found, a sniffer
> has to sit next to the board.

**Table 7-3: Levels with the stock controller**

| Measurement | Value |
|---|---|
| Stock `ADV_IND` at the sniffer | −80 to −82 dBm on channel 39, −84 to −86 on 38, −88 to −89 on 37 |
| Strongest advertisement the C5 reports as a scanner | −83 dBm |
| Strongest the sniffer reports in the same room | −52 dBm |

NOT MEASURED: the distance between the two boards, the antenna, conducted power, a second ESP32-C5, and why channel
39 is 8 dB above channel 37.

### 7.4 Not measured

- More than one packet per connection event, payloads from the peripheral, control procedures, supervision time-out,
  intervals other than 30 ms.
- A start at a programmed time, and a receive window inside a chain.
- Which BTBB registers `esp_btbb_enable()` sets.
- Bits [7:4] of `BTMAC+0x200`.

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

## Appendix B: Files and open issues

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
