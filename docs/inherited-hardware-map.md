# Inherited hardware map — Tier 3, pending re-verification

Structural facts about the C3's BLE core established by an earlier
reverse-engineering effort on this same silicon: register addresses, memory
architecture, and structure field offsets.

> **Status: usable, pending re-verification.** These are prior *measurements*,
> admitted under the tiered policy in `inherited-observations.md`. Implementation
> may be guided by this file. When we confirm an item on our own board it moves
> to `measured-behaviour.md` with our experiment behind it and is deleted here.

## Why this is admissible

Facts about how hardware behaves are not anyone's copyrightable expression.
"The register at `+0x1C` is a slot counter with a capture handshake in bit 31"
describes silicon; it does not become vendor property because a decompiler is
what led someone to look there. In a clean room the specification side may study
the original and record *facts*; the implementation side works from that
specification. The spec crossing the wall is the method, not a leak in it.

What stays out is **expression**: function bodies, control flow as the vendor
wrote it, symbol names, ROM addresses. None of it appears here, and none of it
is needed — it describes one firmware's opinion of the hardware rather than the
hardware.

**We do not operate a decompiler.** That rule is about our conduct and is
unchanged (`CONTRIBUTING.md`).

## What is deliberately excluded, on relevance rather than policy

The prior effort mapped the vendor firmware's own RAM structures — its
per-connection environment and the link-layer routines that maintain it. Those
are **not** recorded here, for a reason the prior work itself supplies: that
structure is populated under one IDF version and **never** under another. It is
firmware state, not hardware — and it is precisely the layer this project
replaces. Anything whose answer depends on how Espressif's code is written is
not a fact about the C3.

---

## 1. Exchange Memory is page-mapped, not an aperture

**This answers `experiment-queue.md` E8 — "the single most important structural
question."**

Exchange Memory is **not** an MMIO window. It is ordinary SRAM, reached through
a page-mapping table inside the BLE core register block.

- `EM_BASE_REG[i]` at **`0x60031204 + i*4`** (and `0x60031220 + i*4` for
  `i >= 0x30`), **56 entries**
- each entry encodes:
  - `EM offset  = (reg >> 18) << 2`
  - `RAM address = ((reg & 0x3ffff) << 2) | 0x3fc00000`
- offsets resolve by **1 KB page** (`offset >> 10`)
- unmapped entries read back `0x3fc00000`
- ~27 of 56 entries were mapped during a live connection
- **index 1 → EM offset `0x0400` → the connection control structure array**

### The invariant, and why it matters more than any address

Read under two different IDF versions:

| | v4.4 | v6.0.2 |
|---|---|---|
| EM offset map, all 56 entries | identical | identical |
| mapped-entry count | 17 | 17 |
| RAM target of every entry | differs | differs |

**The offset map is hardware; the RAM targets are allocation.** A controller
that hardcodes a RAM address works on one board, on one boot, until it doesn't.
Resolve through the table.

## 2. Connection control structure (CS)

An array at **EM offset `0x400`**, stride **`0x5a`** (90 bytes), **8 link
slots**. Slot 0 is the advertising / scanning / initiating CS and carries the
fixed advertising access address `0x8E89BED6`.

| Offset | Field |
|---|---|
| `+0x02` | control word. Low bits carry the **link index** (matches slot number). Bit 11 set on in-use slots, clear on free ones — the better valid/enable candidate. Bit 8 RX-crypt, bit 9 TX-crypt. |
| `+0x04` | PHY rate: bits[1:0] TX, bits[3:2] RX |
| `+0x0c` | **session access address** |
| `+0x16` | channel[5:0], hopIncrement[12:8], SCA bit14, valid bit15 |
| `+0x1a` | RX window widening, half-µs, recomputed every event |
| `+0x1c` | TX descriptor ring pointer (EM offset; 14-byte nodes) |
| `+0x1e` | **unidentified.** Reads a constant 76 at establishment (5/5) while `+0x44` sweeps. Not the WinOffset. |
| `+0x22..0x26` | 37-bit channel map |
| `+0x2c` | session key (byte-reversed) |
| `+0x3c` | IV |
| `+0x44` | **WinOffset, 1.25 ms units.** Written at establishment, held unchanged for the connection's life. |
| `+0x4a` | packet counter |
| `+0x50` | event counter |

**`+0x44` is the strongest result in the inherited corpus.** It was joined
against sniffer `CONNECT_IND` captures by session access address — a key needing
no clock alignment between board and sniffer — and matched **5/5 exactly across
a 3..39 spread**. That is `experiment-queue.md` **E9**, already performed, by
the method E9 proposes.

**Event-kind discriminator:** advertising, scanning and initiating all use the
fixed AA `0x8E89BED6`; a connection uses its session AA. This survives a link
teardown, which a latched role flag does not.

## 3. Interrupts

All BLE core sources aggregate onto **one** CPU line (RWBLE, source 8). The
demux is software; the hardware raises a single wire.

| Bit | Source |
|---|---|
| `0x0002` | TX done |
| `0x0004` | RX done |
| `0x0020` | event end |
| `0x0040` | **scheduler skip** |
| `0x0080` | AES / crypt complete |
| `0x0200` | 10 ms kernel timer |
| `0x0400` | coarse (half-slot) timer |
| `0x0800` | fine (half-µs) timer |
| `0x1000` | software interrupt |
| `0x80000000` | event-program go |

A diagnostic register at **`0x6003138C`** participates in the software-interrupt
path. The software interrupt is the **BLE core's own doorbell** — the core
raises its own status bit and it arrives on the same RWBLE line. It is *not* the
RISC-V core-local software interrupt.

## 4. Event scheduler (`sch_prog`)

A **16-slot ring**. Programming an event hands a filled slot to hardware by
writing `slot | 0x80000000` to the event-program register. **The start time is
not in the register** — it is in the slot.

| Offset | Field |
|---|---|
| `+2..+5` | 28-bit start time, CLKN slot count (625 µs), split lo16 / hi12 |
| `+6` | `624 − µs` into that slot — the same complement `FINETIMECNT` reads |
| `+8` | CS pointer |
| `+10` | duration |
| `+12` | priorities |

Slot status lives in bits **[5:3]** of a status halfword: init/end = 3/4/5,
**skip = 6**, rx/tx active = 2.

**Hardware does not run a past-due event.** When a programmed start falls at or
behind the current clock, the scheduler declares it unserviceable and raises the
skip indication rather than running it late. The trigger is a scheduling
deadline, not a radio conflict.

## 5. Register semantics the public datasheet cannot give us

These are C3-specific or encoding details absent from the RivieraWaves
licensee documentation in `rw-ble-public-map.md`.

- **`BASETIMECNT` bit 31 is a capture handshake.** OR it in, write back, then
  spin until it clears before trusting the value.
- **`FINETIMECNT` is stored as a complement:** `elapsed = 624 − reg`. 625 counts
  span one 312.5 µs half-slot.
- **AES:** the 128-bit key is written in **memory order, no byte swap**. The
  pointer register takes an **EM offset**, not an address. The engine writes
  ciphertext **one block past** the plaintext. Completion raises interrupt bit 7.
- **`VERSION` reads `0x09001b00`** — confirmed on our own board, see
  `measured-behaviour.md`.
- **Coexistence PTI at `0x60031530`** — outside the `0x400` window. Identified by
  function only; no bitfield meaning established.
- **Hardware surface size:** the IDF v5.0 / v5.4.4 / v6.0.2 controllers touch an
  *identical* set of **492 registers**, none exclusive to any one of them; v4.4
  touches **282**, a strict subset. Three major versions of vendor churn add no
  hardware surface — a useful bound on how much there is to cover.

## 6. The `transmitWindowDelay` identity

The single most useful behavioural insight in the inherited corpus.

Because the link layer derives the WinOffset it advertises from the anchor it
just computed, the two collapse:

```
window_start = anchor + transmitWindowDelay        ... identically
```

**The link layer programs the establishment event exactly one
`transmitWindowDelay` before the window it advertised, and the radio applies the
offset.** `transmitWindowDelay` is 1.25 ms / 4 half-slots for an uncoded PHY
(Core Vol 6 Part B §4.5.3) — a spec constant, not a fitted one.

This is a **division of labour between firmware and hardware**: the firmware
computes a grid-snapped slot; the hardware owns the spec's window offset. An
implementation that treats "programmed slot start" as "anchor" will transmit one
`transmitWindowDelay` early on exactly one event per connection — enough to fail
establishment against a spec-compliant peer, intermittently.

## 7. Method notes that cost real time to learn

- **A busy-wait probe silently prevents the thing being measured.** A tight
  polling loop on `esp_rom_delay_us` never yields; at 50 µs the device connected
  *zero* times, at 1000 µs it tripped the task watchdog. Probes must block —
  `vTaskDelay(1)` with `CONFIG_FREERTOS_HZ=1000`.
- **Two controller firmwares are a differential oracle.** Silicon runs several
  IDF versions correctly, so anything *any* of them depends on is hardware we
  owe. Where two diverge, a gap is forced into the open that neither alone would
  reveal.
- **Resolve the mapping table and read through it in the same halt.** Halting
  mid-connection can drop the link and trigger a re-init, which reallocates EM —
  a base captured in an earlier halt reads as garbage.
- **Check what the peer is actually advertising before trusting a null result.**
