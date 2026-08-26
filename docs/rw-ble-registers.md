# RW-BLE core registers, bitfield level

**This is the RivieraWaves RW-BLE IP core's own documentation, transcribed from
public third-party datasheets. It is NOT a verified ESP32-C3 register map.**

The C3's base address for this block, and which registers its core revision
(`VERSION.TYP = 0x09`) actually implements at which offsets, must be measured on
our own hardware before anything here is implemented against. See
`docs/rw-ble-public-map.md` for the offset-level cross-check against the
inherited C3 observations, including the suspected constant `0x10` offset shift
above roughly `0x0B0` on the C3. Treat everything below `~0x0B0` as higher
confidence, and everything above it — `AESCNTL` onward — as provisional until a
register read confirms it on the board.

**Sources**: DA14585 datasheet (Dialog/Renesas, rev 3.4, 14-Mar-2022), §28.3
"Bluetooth® LE Core Registers", Tables 70–125 — **primary**. Cross-checked
against DA14531 (rev 3.8, 10-Jul-2025), same section, Tables 64–110, which is a
later core revision (BT 5.1 vs. DA14585's BT 5.0). Both are gitignored locally;
see `docs/reference/rw-ble/README.md` for provenance and checksums. Facts below
(offsets, bit positions, field names, reset values) are transcribed from the
datasheet tables; prose descriptions are written in our own words, not copied.

Register mode key: **R** read-only, **W** write-only, **RW** read/write, **R0/W**
read returns 0 / self-clearing write-1-to-pulse, **W1C** write-1-to-clear.

---

## Documented procedures

These sequences are the highest-value content in this file — worth more than
the bit tables, because they are exactly the kind of ordering a register map
alone won't tell you.

### Clock select must be set before `RWBLE_EN`

`BLE_CNTL2_REG[BLE_CLK_SEL]` (`0x200`, bits 14:9) — the BLE master clock
frequency in MHz — **"must be modified and set only during the initialization
time, i.e. before setting `BLE_RWBLECNTL_REG[RWBLE_EN]` to 1."** (DA14585 §26,
around Table 125; identical wording in DA14531.) `RWBLECONF.CLK_SEL` (`0x008`,
read-only) reports the operating frequency the core is actually configured for
and should agree with whatever `BLE_CLK_SEL` was set to.

`BLE_CNTL2_REG` is at `0x200`, well above the `0x0B0` provisional line and not
in our priority list — noted here only because the sequencing fact matters
even though the register itself is unconfirmed on the C3.

### Deep-sleep entry (DA14585 §26.2.2, DA14531 equivalent)

1. Program the timing of `BLE_WAKEUP_LP_IRQ` generation via `ENBPRESET`
   (`TWIRQ_SET`, `TWIRQ_RESET`, `TWEXT` — see below).
2. Program the desired sleep duration into `DEEPSLWKUP.DEEPSLTIME`.
3. Set `DEEPSLCNTL.DEEP_SLEEP_ON = 1`.
4. The core switches its 625 us timing reference to the low-power clock
   (32.0/32.768 kHz). Software must poll `BLE_CNTL2_REG[RADIO_PWRDN_ALLOW]`
   (`0x200`, bit 8) to detect completion of the transition.
5. Once the low-power clock is driving the base time reference, software must
   gate off the BLE clocks (`ble_master1_clk`, `ble_master2_clk`,
   `ble_crypt_clk`) via `CLK_RADIO_REG[BLE_ENABLE]` (a clock-gating register
   outside the BLE core register block).
6. Optionally power down the radio subsystem via `PMU_CTRL_REG[RADIO_SLEEP]`.

### Deep-sleep exit / wake-up IRQ sequence (DA14585 §26.2.1, §26.2.4)

**"Once the Bluetooth LE core switches to Deep Sleep mode the only way to
correctly exit from this state is by initially generating the
`BLE_WAKEUP_LP_IRQ` and consecutively the `BLE_SLP_IRQ`."** This ordering holds
regardless of why deep sleep ended (timer expiry or software wake request).

`BLE_WAKEUP_LP_IRQ` assert/deassert timing is entirely controlled by
`ENBPRESET` fields:
- `TWIRQ_SET` — LP clock cycles *before* timer expiry at which the IRQ asserts.
  Datasheet recommends this exceed XTAL16M trim-settle time plus IRQ handler
  execution time, or the actual sleep duration (`DEEPSLSTAT`) will exceed the
  programmed one (`DEEPSLWKUP`).
- `TWIRQ_RESET` — LP clock cycles before expiry at which the IRQ deasserts.
  Recommended value: 1.
- `TWEXT` — high-period of the IRQ for an *external* wake event
  (`GP_CONTROL_REG[BLE_WAKEUP_REQ]`). Minimum `TWIRQ_RESET + 1`.

Minimum legal `DEEPSLWKUP.DEEPSLTIME` is `max(TWIRQ_SET + 1, SW execution time
from DEEP_SLEEP_ON to WFI)`. Programming a shorter value can fire the wake IRQ
handler before the CPU has even executed WFI — an explicit software-instability
warning in the datasheet.

On wake: software brings the XTAL16M up, then enables BLE clocks
(`CLK_RADIO_REG[BLE_ENABLE]`) and powers the radio domain
(`PMU_CTRL_REG[RADIO_SLEEP]`, polling `SYS_STAT_REG[RAD_IS_UP]`). The core will
not actually exit deep sleep until it detects the core is powered — so if
software is slow to power up, the measured `DEEPSLSTAT` duration silently grows
past what was programmed. Once the timer expires and clocks/power are up, the
core exits deep sleep and asserts `BLE_SLP_IRQ`.

### No documented `ADVCHMAP`/`ADVTIM` bring-up sequence

Neither datasheet describes step-by-step advertising-event setup (e.g. "program
`ADVCHMAP` then `ADVTIM` then set some enable bit"). Advertising in this IP is
driven through the Exchange Table / Control Structure mechanism
(`CURRENTRXDESCPTR.ETPTR`, `RWBLECNTL.RWBLE_EN` = "enable Exchange Table
pre-fetch"), which is a data-structure-driven event scheduler rather than a
register-poke sequence — the datasheet documents the *registers* that feed it
(`ADVCHMAP`, `ADVTIM`, `RADIOCNTL0..3`, `RADIOPWRUPDN`) but the actual event
program lives in a memory structure this datasheet doesn't lay out. This is a
real gap: getting one `ADV_IND` out requires reconstructing that structure from
behavior, not from this document alone.

---

## 1. `RWBLECNTL` (`0x000`) — core control

Core enable, soft resets, and per-feature disable bits. **`RWBLE_EN` is not
what its name implies** — read the datasheet text carefully: it is documented
as the *Exchange Table pre-fetch* enable, not a general "turn the core on" bit.
Table 71 (DA14585) / Table 65 (DA14531) — bitfields identical between the two.

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31 | R0/W | `MASTER_SOFT_RST` | Write 1: reset entire BLE core except registers and timing generator. Self-clears. | 0x0 |
| 30 | R0/W | `MASTER_TGSOFT_RST` | Write 1: reset the timing generator only. Self-clears. | 0x0 |
| 29 | RW | `REG_SOFT_RST` | Write 1: reset the entire register block. **Does not clear `INTSTAT`** — software must also write `INTACK` after this reset. Self-clears. | 0x0 |
| 28 | R0/W | `SWINT_REQ` | Write 1: force a `ble_sw_irq` (if unmasked). Self-clears. | 0x0 |
| 27 | — | reserved | — | — |
| 26 | R0/W | `RFTEST_ABORT` | Write 1: abort current RF test per CS-FORMAT. TX: finishes current byte + CRC. RX: stops at end of current packet (if access address detected) or immediately. Self-clears. | 0x0 |
| 25 | R0/W | `ADVERT_ABORT` | Write 1: abort the current advertising event. Self-clears. | 0x0 |
| 24 | R0/W | `SCAN_ABORT` | Write 1: abort the current scan window. Self-clears. | 0x0 |
| 23 | — | reserved | — | — |
| 22 | RW | `MD_DSB` | 0: normal MD-bit management. 1: allow a single TX/RX exchange regardless of MD bits (SW forces value from TX descriptor; RX descriptor just records what was seen). | 0x0 |
| 21 | RW | `SN_DSB` | 0: normal sequence-number handling. 1: SN management disabled (SW forces TX value; RX SN errors not reported). | 0x0 |
| 20 | RW | `NESN_DSB` | 0: normal ack handling. 1: NESN scheme disabled (SW forces TX value; RX NESN errors not reported). | 0x0 |
| 19 | RW | `CRYPT_DSB` | 0: encryption/decryption enabled. 1: disabled. If CS-CRYPT_EN is also set, MIC is still generated but data is sent in the clear. | 0x0 |
| 18 | RW | `WHIT_DSB` | 0: whitening enabled. 1: disabled. | 0x0 |
| 17 | RW | `CRC_DSB` | 0: CRC stripped from RX stream (normal). 1: CRC stripping on RX disabled; TX CRC replaced with `0x000`. | 0x0 |
| 16 | RW | `HOP_REMAP_DSB` | 0: frequency-hopping remap algorithm enabled. 1: disabled. | 0x0 |
| 15:14 | — | reserved | — | — |
| 13:12 | RW | — (unnamed) | Reserved in both datasheets — present as a field but no symbol given. | 0x0 |
| 11:10 | — | reserved | — | — |
| 9 | RW | `ADVERTFILT_EN` | 0: core reports all RX errors on advertising channels to software. 1: core reports only correctly-received packets (errors filtered). | 0x0 |
| 8 | RW | **`RWBLE_EN`** | 0: disable Exchange Table pre-fetch mechanism. 1: enable it. **This is the pre-fetch enable, not a core master-enable** — see note above. | 0x0 |
| 7:4 | RW | `RXWINSZDEF` | Default RX window size in us, used as connected master on the second receipt. 0 is invalid; recommended value 10. | 0x0 |
| 3 | — | reserved | — | — |
| 2:0 | RW | `SYNCERR` | Max bit errors tolerated when recognizing the sync word (access address). | 0x0 |

**DA14585 vs. DA14531**: identical bit layout, names, and reset values.

## 2. `VERSION` (`0x004`), read-only — Table 72 / 66

| Bits | Symbol | Meaning | DA14585 reset | DA14531 reset |
|---|---|---|---|---|
| 31:24 | `TYP` | BLE core type | 0x7 | 0x7 |
| 23:16 | `REL` | Major release | 0x1 | 0x1 |
| 15:8 | `UPG` | Upgrade number | 0x0 | 0x0 |
| 7:0 | `BUILD` | Build number | 0x0 | 0x0 |

Both public datasheets agree at `TYP = 0x07`. The C3 reports `TYP = 0x09` — a
genuinely different, undocumented core revision; treat everything downstream
of `TYP` as a hint, not a given.

## 3. `RWBLECONF` (`0x008`), read-only — configuration — Table 73 / 67

| Bits | Symbol | Description | DA14585 | DA14531 |
|---|---|---|---|---|
| 29:24 | `ADD_WIDTH` | `RW_BLE_ADDRESS_WIDTH` parameter, as a binary count | **0x10 (16)** | **0xF (15)** |
| 23 | — | reserved | 0x0 | 0x0 |
| 22:16 | `RFIF` | Radio interface ID | 0x2 | 0x2 |
| 14 | — | reserved | 0x0 | 0x0 |
| 13:8 | `CLK_SEL` | Operating frequency, MHz | 0x0 | 0x0 |
| 7 | — | reserved | 0x0 | 0x0 |
| 6 | `DECIPHER` | 0: AES deciphering not present | 0x0 | 0x0 |
| 5 | `DMMODE` | 0: core used as standalone BLE device | 0x0 | 0x0 |
| 4 | `INTMODE` | 1: interrupts are level-triggered, stay asserted until acknowledged | 0x1 | 0x1 |
| 3 | `COEX` | 1: WLAN coexistence mechanism present | 0x1 | 0x1 |
| 2 | `USEDBG` | 1: diagnostic port instantiated | 0x1 | 0x1 |
| 1 | `USECRYPT` | 1: AES-CCM block present | 0x1 | 0x1 |
| 0 | `BUSWIDTH` | 1: 32-bit processor bus | 0x1 | 0x1 |

**Divergence, flagged**: `ADD_WIDTH` reset differs (16 vs. 15) between the two
published revisions. Both parts otherwise report an identical configuration
signature. This is address-width metadata for the Exchange Table pointer
arithmetic, not something behavior-visible on its own, but it is a genuine
revision-dependent field, and it is worth checking what the C3 reports here.

## 4. Interrupt group: `INTCNTL` (`0x00C`), `INTSTAT` (`0x010`), `INTRAWSTAT` (`0x014`), `INTACK` (`0x018`)

Four parallel registers, same 10 event bits in each, at the same bit positions.
Tables 74–77 (DA14585) / 68–71 (DA14531) — **identical between both datasheets**
in every bit, name, and reset value.

| Bit | Event | `INTCNTL` (mask, RW) | `INTSTAT` (masked status, R) | `INTRAWSTAT` (raw status, R) | `INTACK` (ack, R0/W1-pulse) | `INTCNTL` reset |
|---|---|---|---|---|---|---|
| 15 | Event-count-during-event mask | `CSCNTDEVMSK` | — | — | — | 0x1 |
| 14:10 | reserved | — | — | — | — | 0x0 |
| 9 | SW-triggered interrupt | `SWINTMSK` | `SWINTSTAT` | `SWINTRAWSTAT` | `SWINTACK` | 0x0 |
| 8 | End-of-event / anticipated pre-fetch abort | `EVENTAPFAINTMSK` | `EVENTAPFAINTSTAT` | `EVENTAPFAINTRAWSTAT` | `EVENTAPFAINTACK` | 0x1 |
| 7 | Fine target timer | `FINETGTIMINTMSK` | `FINETGTIMINTSTAT` | `FINETGTIMINTRAWSTAT` | `FINETGTIMINTACK` | 0x0 |
| 6 | Gross target timer | `GROSSTGTIMINTMSK` | `GROSSTGTIMINTSTAT` | `GROSSTGTIMINTRAWSTAT` | `GROSSTGTIMINTACK` | 0x0 |
| 5 | Error | `ERRORINTMSK` | `ERRORINTSTAT` | `ERRORINTRAWSTAT` | `ERRORINTACK` | 0x0 |
| 4 | Encryption engine (crypt) | `CRYPTINTMSK` | `CRYPTINTSTAT` | `CRYPTINTRAWSTAT` | `CRYPTINTACK` | 0x1 |
| 3 | End of event (adv/scan/connection) | `EVENTINTMSK` | `EVENTINTSTAT` | `EVENTINTRAWSTAT` | `EVENTINTACK` | 0x1 |
| 2 | Sleep mode (end of deep sleep) | `SLPINTMSK` | `SLPINTSTAT` | `SLPINTRAWSTAT` | `SLPINTACK` | 0x1 |
| 1 | RX (packet reception) | `RXINTMSK` | `RXINTSTAT` | `RXINTRAWSTAT` | `RXINTACK` | 0x1 |
| 0 | 625us base time ref (CSCNT/CLKN) | `CSCNTINTMSK` | `CSCNTINTSTAT` | `CSCNTINTRAWSTAT` | `CSCNTINTACK` | 0x1 |

`INTCNTL` mask semantics: 1 = interrupt generated (unmasked), 0 = suppressed —
i.e. it is an *enable* mask, not a *disable* mask, despite the "MSK" naming.
`INTACK` bits are R0/W: software writes 1 to acknowledge/clear the
corresponding `*STAT`/`*RAWSTAT` pair; the bit self-clears once the
acknowledgment is processed (documented as write-1-to-pulse, which is the same
mechanical behavior as W1C for this purpose). `INTSTAT` is the masked view of
`INTRAWSTAT` — an event can be pending in `INTRAWSTAT` while invisible in
`INTSTAT` if its `INTCNTL` mask bit is 0.

`REG_SOFT_RST` (in `RWBLECNTL`) does **not** clear `INTSTAT` — the datasheet
explicitly calls this out and says to follow it with an `INTACK` write.

Default reset state leaves most sources unmasked (`INTCNTL` bits 8,4,3,2,1,0 =
1) — i.e. crypt, event, sleep, RX, and base-time interrupts are live by
default; error, gross/fine-timer, and SW-triggered interrupts start masked.

## 5. `BASETIMECNT` (`0x01C`), `FINETIMECNT` (`0x020`), `SAMPLECLK` (`0x0FC`)

Tables 78, 79, 120 (DA14585) / 72, 73, and DA14531's table for `SAMPLECLK` —
identical in both.

**`BASETIMECNT` (`0x01C`)**, R:

| Bits | Symbol | Description | Reset |
|---|---|---|---|
| 26:0 | `BASETIMECNT` | Value of the 625us base-time reference counter. | 0x0 |

**`FINETIMECNT` (`0x020`)**, R:

| Bits | Symbol | Description | Reset |
|---|---|---|---|
| 9:0 | `FINECNT` | Value of the current 1us fine-time reference counter. | 0x0 |

**`SAMPLECLK` (`0x0FC`)**, mostly W:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:1 | — | — | reserved | 0x0 |
| 0 | R0/W | `SAMP` | Write 1: latch the current base-time counter value into `BASETIMECNT` (and, per `FINETIMECNT`'s own text, into `FINETIMECNT` too). Self-clears. | 0x0 |

**The sampling handshake, as documented**: both `BASETIMECNT` and `FINETIMECNT`
are described as "updated each time `SAMPCLK` is written" — i.e. neither counter
free-runs as directly-readable live state; software must pulse
`SAMPLECLK.SAMP` to latch a coherent snapshot of both counters before reading
them, which is how it stays synchronized with the hardware's own internal
timing. `FINETIMECNT` additionally states this exists specifically so software
can obtain a precise sleep-duration measurement.

`FINCNTCORR` (`0x040`, 9:0 RW) and `BASETIMECNTCORR` (`0x044`, 26:0 RW) hold
correction offsets applied to these counters — phase correction in us for the
fine counter, and a base-time correction value — but the datasheet does not
describe a handshake for when these are applied beyond deep-sleep-wake
correction (`DEEPSLCNTL.DEEP_SLEEP_CORR_EN`, see below).

## 6. `ADVCHMAP` (`0x090`) — advertising channel map — Table 100 / 91

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:3 | — | — | reserved | 0x0 |
| 2:0 | RW | `ADVCHMAP` | One bit per advertising channel, index 37–39 (`ADVCHMAP[i]` → channel `i+37`). 0: don't use, 1: use. | 0x7 |

Reset value `0x7` = all three advertising channels (37, 38, 39) enabled by
default. Identical in both datasheets.

## 7. `ADVTIM` (`0x0A0`) — advertising packet interval — Table 101 / 92

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:14 | — | — | reserved | 0x0 |
| 13:0 | RW | `ADVINT` | Time interval between consecutive `ADV_xxx` packets. | 0x0 |

**Units: microseconds**, per the datasheet text verbatim ("Value is in us"),
identical wording in both DA14585 and DA14531. 14 bits gives a max programmable
value of `0x3FFF` = 16383 us (~16.4 ms) — notably *below* the Bluetooth Core
Spec's `advInterval` range floor concerns; the datasheet notes the value to
program depends on the advertising PDU type and device filtering policy, but
does not give a formula. (For contrast, the Core Spec's minimum non-directed
`advInterval` is 20 ms = 20000 us, which would not fit in 14 bits at 1us
resolution — worth resolving on hardware whether this field encodes something
other than a raw 1us count, e.g. 625us slots, before relying on it. This is
flagged as an open question, not resolved by the datasheet text.)

## 8. `INTCNTL`/`INTSTAT`/`INTRAWSTAT`/`INTACK` — see §4 above (reordered for priority list correspondence)

## 9. `RADIOCNTL0..3` (`0x070`–`0x07C`), `RADIOPWRUPDN` (`0x080`) — PHY boundary

**Divergence, flagged**: DA14531's own register map (Table 64) **does not list
`RADIOCNTL0`, `RADIOCNTL2`, or `RADIOCNTL3` at all** — only `RADIOCNTL1`
survives at `0x074`. This is either a later-revision core simplification (radio
interface fixed/hardened, no longer needing 4 control words) or those fields
moved into `RADIOCNTL1`/elsewhere and DA14531 just doesn't repaginate the gap.
Either way it's a real structural difference between the two published core
revisions, and matches the "the layout changes above `~0x0B0`... actually
starting closer to `0x074`" pattern worth checking directly on the C3.

**`RADIOCNTL0` (`0x070`)** — DA14585 only (Table 95). Reset `0x0` except bit 1 =
`0x1`. No bit is named — every field is documented only as `-`, reserved/opaque
to the datasheet:

| Bits | Mode | Reset |
|---|---|---|
| 31:24 | — | 0x0 |
| 23:18 | RW | 0x0 |
| 17:7 | — | 0x0 |
| 6:5 | RW | 0x0 |
| 4:2 | — | 0x0 |
| 1 | RW | 0x1 |
| 0 | R0/W | 0x0 |

**`RADIOCNTL1` (`0x074`)** — Table 96 / 89, identical in both:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:21 | — | — | reserved | 0x0 |
| 20:16 | RW | `XRFSEL` | Extended radio selection field. **Must be set to 2.** | 0x0 |
| 15:0 | — | — | reserved (not tabulated) | — |

**`RADIOCNTL2` (`0x078`)** — DA14585 only (Table 97). Entirely undocumented as
a bulk field:

| Bits | Mode | Description | Reset |
|---|---|---|---|
| 31:0 | RW | no symbol given | 0x0 |

**`RADIOCNTL3` (`0x07C`)** — DA14585 only (Table 98). Same shape:

| Bits | Mode | Description | Reset |
|---|---|---|---|
| 31:0 | RW | no symbol given | 0x40 |

Note the nonzero reset (`0x40`) on `RADIOCNTL3` despite no field being named —
whatever this drives, it is not "off" at reset.

**`RADIOPWRUPDN` (`0x080`)** — Table 99 / 90, identical in both, values in us:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31 | — | — | reserved | 0x0 |
| 30:24 | RW | `RTRIP_DELAY` | Round-trip delay = TX data latency + RX data latency, in us. | 0x0 |
| 23:16 | RW | `RXPWRUP` | RX power-up phase length, us. | 0xD2 (210) |
| 15:12 | — | — | reserved | 0x0 |
| 11:8 | RW | `TXPWRDN` | TX power-down phase length, us. | 0x3 (3) |
| 7:0 | RW | `TXPWRUP` | TX power-up phase length, us. | 0xD2 (210) |

## 10. `CURRENTRXDESCPTR` (`0x02C`) — Table 82 / 76, identical

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:16 | RW | `ETPTR` | Exchange Table pointer — start of the Exchange Table. | 0x0 |
| 15 | — | — | reserved | 0x0 |
| 14:0 | RW | `CURRENTRXDESCPTR` | RX descriptor pointer — start of the RX buffer chained list. | 0x0 |

This is the register that ties together the event-scheduling structure
(`ETPTR`) and the receive path (`CURRENTRXDESCPTR`); neither datasheet
describes the layout of the structures these point into beyond naming them
"Exchange Table" and "Rx Descriptor chained list" — that layout is not covered
by §28.3 at all (it would be in an architecture/programming chapter this
datasheet doesn't publish for third parties).

## 11. `DEEPSLCNTL` (`0x030`), `DEEPSLWKUP` (`0x034`), `DEEPSLSTAT` (`0x038`), `ENBPRESET` (`0x03C`)

All four identical between DA14585 (Tables 83–86) and DA14531 (Tables 77–80).

**`DEEPSLCNTL` (`0x030`)**:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31 | RW | `EXTWKUPDSB` | 0: core can be woken by external wake-up. 1: cannot. | 0x0 |
| 30:16 | — | — | reserved | 0x0 |
| 15 | R | `DEEP_SLEEP_STAT` | 0: not in deep sleep. 1: in deep sleep (only low-power clock running). | 0x0 |
| 14:5 | — | — | reserved | 0x0 |
| 4 | RW | `SOFT_WAKEUP_REQ` | Write 1 while asleep: wakes the core. Self-clears. | 0x0 |
| 3 | R0/W | `DEEP_SLEEP_CORR_EN` | Write 1 on wake: enables fine/base-time counter integer+fractional correction. Self-clears. | 0x0 |
| 2 | R0/W | `DEEP_SLEEP_ON` | 0: active mode. 1: request deep sleep. Auto-resets on `DEEP_SLEEP_STAT` falling edge. | 0x0 |
| 1:0 | RW | `DEEP_SLEEP_IRQ_EN` | Always set to 3 (binary `11`) when `DEEP_SLEEP_ON=1`; controls `BLE_WAKEUP_LP_IRQ` generation. | 0x0 |

**`DEEPSLWKUP` (`0x034`)**:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:0 | RW | `DEEPSLTIME` | Time to spend in deep sleep, in low-power-clock cycles, before waking. Max ~37h16m at 32kHz / ~36h16m at 32.768kHz. | 0x0 |

**`DEEPSLSTAT` (`0x038`)**, R:

| Bits | Symbol | Description | Reset |
|---|---|---|---|
| 31:0 | `DEEPSLDUR` | Actual duration of the last deep-sleep phase, in low-power-clock cycles. Zeroed at sleep entry, incremented each LP clock cycle until sleep ends. | 0x0 |

**`ENBPRESET` (`0x03C`)** — see the wake-up sequence above for the meaning of
each field; all three are in low-power-oscillator cycles:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:21 | RW | `TWEXT` | External-wakeup IRQ high-period. Min `TWIRQ_RESET+1`, recommended same. Range [0...64ms]@32kHz, [0...62.5ms]@32.768kHz. | 0x0 |
| 20:10 | RW | `TWIRQ_SET` | Cycles before timer expiry to assert `BLE_WAKEUP_LP_IRQ`. Min `TWIRQ_RESET+1`. Same range. | 0x0 |
| 9:0 | RW | `TWIRQ_RESET` | Cycles before expiry to deassert the IRQ. Recommended = 1. Range [0...32ms]@32kHz, [0...31.25ms]@32.768kHz. | 0x0 |

## 12. `AESCNTL` (`0x0C0`), `AESKEY31_0..127_96` (`0x0C4`–`0x0D0`), `AESPTR` (`0x0D4`)

All identical between DA14585 (Tables 106–111) and DA14531 (Tables 97–102).
**Above the `~0x0B0` provisional line** — treat offsets as unconfirmed on C3.

**`AESCNTL` (`0x0C0`)**:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:2 | — | — | reserved | 0x0 |
| 1 | RW | `AES_MODE` | 0: cipher. 1: decipher. | 0x0 |
| 0 | R0/W | `AES_START` | Write 1: start AES-128 (de)ciphering. Self-clears when the process completes (`ble_crypt_irq`, even if masked). | 0x0 |

**`AESKEY31_0` / `AESKEY63_32` / `AESKEY95_64` / `AESKEY127_96`** at `0x0C4`,
`0x0C8`, `0x0CC`, `0x0D0` respectively — each 31:0 RW, holding one 32-bit slice
of the 128-bit key (bits 31:0 through 127:96 across the four words), reset
`0x0`.

**`AESPTR` (`0x0D4`)**:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 31:16 | — | — | reserved | 0x0 |
| 15:0 | RW | `AESPTR` | Pointer to the memory block to cipher/decipher. | 0x0 |

`TXMICVAL` (`0x0D8`) and `RXMICVAL` (`0x0DC`), both 31:0 R, hold the plain
AES-CCM MIC value once computed (TX) or extracted (RX) — reset `0x0`, identical
in both datasheets.

## 13. `COEXIFCNTL0` (`0x100`) / `COEXIFCNTL1` (`0x104`), `BLEMPRIO0` (`0x108`) / `BLEMPRIO1` (`0x10C`)

Identical between DA14585 (Tables 121–124) and DA14531. Above the `0x0B0`
provisional line; `0x100` is also one of the two outright-conflicting offsets
against the inherited C3 map (see `rw-ble-public-map.md`), so treat this whole
group as the least-confirmed material in this document.

**`COEXIFCNTL0` (`0x100`)**:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 21:20 | RW | `WLCRXPRIOMODE` | RX priority-indication mode: `00` excludes RX power-up delay, `01` includes it, `10` = RX high-priority indicator, `11` n/a. | 0x0 |
| 17:16 | RW | `WLCTXPRIOMODE` | Same shape for TX. | 0x0 |
| 7:6 | RW | `WLANTXMSK` | How `wlan_tx` affects BLE TX/RX: `00` no impact, `01` can stop BLE TX only, `10` can stop BLE RX only, `11` can stop both. | 0x0 |
| 5:4 | RW | `WLANRXMSK` | How `wlan_rx` affects BLE TX/RX, same code shape. | 0x1 (can stop BLE TX only) |
| 1 | RW | `SYNCGEN_EN` | 0: `ble_sync` pulse not generated. 1: generated. | 0x0 |
| 0 | RW | `COEX_EN` | 0: coexistence interface disabled. 1: enabled. | 0x0 |

**`COEXIFCNTL1` (`0x104`)**:

| Bits | Mode | Symbol | Description | Reset |
|---|---|---|---|---|
| 28:24 | RW | `WLCPRXTHR` | RX priority threshold (used when `WLCRXPRIOMODE=10`): high priority if `ble_pti > WLCPRXTHR`. | 0x0 |
| 20:16 | RW | `WLCPTXTHR` | Same for TX, `WLCTXPRIOMODE=10`. | 0x0 |
| 14:8 | RW | `WLCPDURATION` | How long (us) priority info is held; `0x00` means it's held until TX/RX enables deassert. | 0x0 |
| 6:0 | RW | `WLCPDELAY` | Delay (us) from TX/RX enable rising edge to when BLE priority must be presented. | 0x0 |

**`BLEMPRIO0` (`0x108`)** — fixed per-message-class priority values, `BLEM0`
highest through `BLEM7` lowest by convention of the reset defaults:

| Bits | Symbol | Message class | Reset |
|---|---|---|---|
| 31:28 | `BLEM7` | Passive scanning | 0x3 |
| 27:24 | `BLEM6` | Non-connectable advertising | 0x4 |
| 23:20 | `BLEM5` | Connectable advertising | 0x8 |
| 19:16 | `BLEM4` | Active scanning | 0x9 |
| 15:12 | `BLEM3` | Initiating (scanning phase) | 0xA |
| 11:8 | `BLEM2` | Data channel TX | 0xD |
| 7:4 | `BLEM1` | LLCP | 0xE |
| 3:0 | `BLEM0` | Initiating — connection-request response | 0xF |

**`BLEMPRIO1` (`0x10C`)**:

| Bits | Symbol | Description | Reset |
|---|---|---|---|
| 31:28 | `BLEMDEFAULT` | Default priority for any BLE message not covered by `BLEMPRIO0`. | 0x3 |
| 27:0 | — | reserved | 0x0 |

---

## Registers documented at bitfield level but outside the priority list

Transcribed while reading through §28.3 in offset order; included for
completeness since they were already read.

**`BASETIMECNTCORR` (`0x044`)**, 26:0 RW `BASETIMECNTCORR`, base-time correction
value, reset `0x0`.

**`FINECNTCORR` (`0x040`)**, 9:0 RW `FINECNTCORR`, fine-counter (625us
reference) phase correction in us, reset `0x0`.

**`DIAGCNTL` (`0x050`)** — 5 pairs of `DIAGn_EN`/`DIAGn` fields selecting what
drives each of 4 diagnostic-port outputs (`DIAG0`–`DIAG3`), all RW, all reset
`0x0`. Field widths: `DIAG3` 29:24, `DIAG2` 21:16, `DIAG1` 13:8, `DIAG0` 5:0;
each preceded by its own `_EN` bit (31, 23, 15, 7).

**`DIAGSTAT` (`0x054`)** — read-only mirrors of the 4 diagnostic outputs,
`DIAG3STAT`/`DIAG2STAT`/`DIAG1STAT`/`DIAG0STAT` each 8 bits, reset `0x0`.

**`DEBUGADDMAX` (`0x058`)** / **`DEBUGADDMIN` (`0x05C`)** — each split
31:16 `REG_ADDMAX`/`REG_ADDMIN` (register-zone limit) and 15:0
`EM_ADDMAX`/`EM_ADDMIN` (exchange-memory-zone limit), all RW, reset `0x0`.

**`ERRORTYPESTAT` (`0x060`)**, all R, reset `0x0` — 18 sticky one-bit error
flags, bits 0–17: `TXCRYPT_ERROR`, `RXCRYPT_ERROR`, `PKTCNTL_EMACC_ERROR`,
`RADIO_EMACC_ERROR`, `EVT_SCHDL_EMACC_ERROR`, `EVT_SCHDL_ENTRY_ERROR`,
`EVT_SCHDL_APFM_ERROR`, `EVT_CNTL_APFM_ERROR`, `WHITELIST_ERROR`,
`IFS_UNDERRUN`, `ADV_UNDERRUN`, `LLCHMAP_ERROR`, `CSFORMAT_ERROR`,
`TXDESC_EMPTY_ERROR`, `RXDESC_EMPTY_ERROR`, `TXDATA_PTR_ERROR`,
`RXDATA_PTR_ERROR`, `CONCEVTIRQ_ERROR`. Worth a second pass if advertising
comes up silently broken — `ADV_UNDERRUN` (bit 10) and `IFS_UNDERRUN` (bit 9)
in particular are exactly the failure modes an under-tuned `ADVTIM`/timing
setup would trigger.

**`SWPROFILING` (`0x064`)**, 31:0 RW `SWPROFVAL`, free-form software profiling
value mirrored to the diagnostic port, reset `0x0`.

**`BDADDRL`** (`0x024`, 31:0 RW `BDADDRL`) / **`BDADDRU`** (`0x028`: bit 16 RW
`PRIV_NPUB` — 0 public/1 private address — and 15:0 RW `BDADDRU`), both reset
`0x0`. Note `BDADDRL`/`BDADDRU` at `0x024` is one of the two offsets that
outright conflicts with the inherited C3 map rather than merely shifting — see
`rw-ble-public-map.md`.

**`WLPUBADDPTR`** (`0x0B0`) / **`WLPRIVADDPTR`** (`0x0B4`), each 15:0 RW,
pointer to the public/private whitelist start address, reset `0x0`.

**`WLNBDEV`** (`0x0B8`): 15:8 RW `NBPRIVDEV`, 7:0 RW `NBPUBDEV` — device counts
in each whitelist, reset `0x0`.

**`ACTSCANSTAT`** (`0x0A4`), both R: 24:16 `BACKOFF` (active-scan backoff
counter init value, reset `0x1`), 8:0 `UPPERLIMIT` (active-scan upper-limit
counter, reset `0x1`).

**`RFTESTCNTL`** (`0x0E0`) — RF test mode configuration: `INFINITERX` (31),
`RXPKTCNTEN` (27), `INFINITETX` (15), `TXLENGTHSRC` (14), `PRBSTYPE` (13),
`TXPLDSRC` (12), `TXPKTCNTEN` (11), `TXLENGTH` (8:0) — all RW, reset `0x0`.
**`RFTESTTXSTAT`** (`0x0E4`) / **`RFTESTRXSTAT`** (`0x0E8`) — 31:0 R,
`TXPKTCNT`/`RXPKTCNT`, valid only when the corresponding `*PKTCNTEN` bit was
set, reset `0x0`.

**`TIMGENCNTL`** (`0x0F0`) — `APFM_EN` (31, RW, reset `0x1` — anticipated
pre-fetch abort mechanism enable), `PREFETCHABORT_TIME` (25:16, RW, reset
`0x1FE`, us), `PREFETCH_TIME` (8:0, RW, reset `0x96`, Exchange Table pre-fetch
instant in us).

**`GROSSTIMTGT`** (`0x0F4`), 22:0 RW `GROSSTARGET`, reset `0x0` — coarse
(10ms-precision) timer target; interrupt fires only when
`GROSSTARGET == BASETIMECNT[26:4]` and `BASETIMECNT[3:0] == 0`.

**`FINETIMTGT`** (`0x0F8`), 26:0 RW `FINETARGET`, reset `0x0` — fine
(625us-precision) timer target; interrupt fires when `FINETARGET ==
BASETIMECNT`.

---

## Not yet transcribed at bitfield level

`BLE_CNTL2_REG` (`0x200`), `BLE_EM_BASE_REG` (`0x208`), `BLE_DIAGCNTL2_REG`
(`0x20C`), `BLE_DIAGCNTL3_REG` (`0x210`) — all well past the `~0x0B0`
provisional line and not in the priority list. `BLE_CNTL2_REG` is referenced
above only for its documented role in the `RWBLE_EN` bring-up ordering and the
deep-sleep `RADIO_PWRDN_ALLOW` poll bit; its full bitfield table (including
`BLE_RSSI_SEL`, `WAKEUPLPSTAT`, `BLE_PTI_SOURCE_SEL`, `BLE_CLK_SEL`,
`RADIO_PWRDN_ALLOW`, `MON_LP_CLK`) was read in DA14585 §26 text but not
formally transcribed here since it's outside both the priority list and the
`0x000`–`0x10C` register block this file otherwise covers.

---

## Summary of DA14585-vs-DA14531 divergences found

1. **`RWBLECONF.ADD_WIDTH`** (`0x008`, bits 29:24): reset `0x10` (DA14585) vs.
   `0xF` (DA14531). Both are read-only IP-parameter reports, not something
   firmware sets — but a real, confirmed textual difference.
2. **`RADIOCNTL0`/`RADIOCNTL2`/`RADIOCNTL3`** (`0x070`, `0x078`, `0x07C`):
   present with full tables in DA14585; **absent entirely** from DA14531's
   register map (Table 64) and table-of-contents. Only `RADIOCNTL1` (`0x074`)
   survives in both. This is the most significant structural divergence found
   — it says the radio-control register group shrank between these two core
   revisions, which bears directly on interpreting the C3's own `TYP=0x09`
   layout in that same address range.
3. Every other register cross-checked (`RWBLECNTL`, `VERSION`, `INTCNTL`,
   `INTSTAT`, `INTRAWSTAT`, `INTACK`, `BASETIMECNT`, `FINETIMECNT`, `BDADDRL`,
   `BDADDRU`, `CURRENTRXDESCPTR`, `DEEPSLCNTL`, `DEEPSLWKUP`, `DEEPSLSTAT`,
   `ENBPRESET`, `FINECNTCORR`, `BASETIMECNTCORR`, `ERRORTYPESTAT`,
   `SWPROFILING`, `RADIOCNTL1`, `RADIOPWRUPDN`, `ADVCHMAP`, `ADVTIM`,
   `ACTSCANSTAT`, `WLPUBADDPTR`, `WLPRIVADDPTR`, `WLNBDEV`, `AESCNTL`,
   `AESKEY*`, `AESPTR`) matched bit-for-bit and reset-value-for-reset-value
   between the two datasheets, including the bring-up-order note about
   `BLE_CLK_SEL` preceding `RWBLE_EN`.
