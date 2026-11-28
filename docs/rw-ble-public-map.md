# RW-BLE core register map, from public documentation

The C3's BLE core is a licensed **RivieraWaves RW-BLE** block. Other licensees
document the same core publicly. This file is the register map as published by
Dialog/Renesas for the **DA14585** (§28.3, rev 3.4), cross-checked against the
**DA14531** (rev 3.6), which agrees on every offset it lists.

**Provenance: public third-party datasheet.** No Espressif binary, ROM, or
decompiler output is involved in anything on this page. See
`reference/rw-ble/README.md` for sources and checksums.

**This is not yet a C3 register map.** It is the IP core's map. The C3's base
address, and which of these its core revision implements, must be measured on
our own board — that is what makes it ours. Every row below is *where to look*,
at a much higher confidence than a guess.

**Bitfield-level detail** — every bit, symbol, description, and reset value for
these registers, plus the datasheet's documented deep-sleep and bring-up
sequences, and the DA14585-vs-DA14531 divergences — is in
[`rw-ble-registers.md`](rw-ble-registers.md).

## The published map

| Offset | Register | Description |
|---|---|---|
| `0x000` | `RWBLECNTL` | Core control (contains `RWBLE_EN`) |
| `0x004` | `VERSION` | Core identity, read-only |
| `0x008` | `RWBLECONF` | Configuration |
| `0x00C` | `INTCNTL` | Interrupt mask |
| `0x010` | `INTSTAT` | Interrupt status (masked) |
| `0x014` | `INTRAWSTAT` | Interrupt raw status |
| `0x018` | `INTACK` | Interrupt acknowledge |
| `0x01C` | `BASETIMECNT` | Base time reference counter |
| `0x020` | `FINETIMECNT` | Fine time reference counter |
| `0x024` | `BDADDRL` | Device address, LSB |
| `0x028` | `BDADDRU` | Device address, MSB |
| `0x02C` | `CURRENTRXDESCPTR` | RX descriptor pointer, chained list |
| `0x030` | `DEEPSLCNTL` | Deep-sleep control |
| `0x034` | `DEEPSLWKUP` | Deep-sleep duration before wake, LP clock cycles |
| `0x038` | `DEEPSLSTAT` | Duration of last deep-sleep phase |
| `0x03C` | `ENBPRESET` | Time in low-power oscillator cycles |
| `0x040` | `FINECNTCORR` | Phase correction |
| `0x044` | `BASETIMECNTCORR` | Base time counter correction |
| `0x050` | `DIAGCNTL` | Diagnostics |
| `0x054` | `DIAGSTAT` | Diagnostics status |
| `0x058` | `DEBUGADDMAX` | Memory zone upper limit |
| `0x05C` | `DEBUGADDMIN` | Memory zone lower limit |
| `0x060` | `ERRORTYPESTAT` | Error type status |
| `0x064` | `SWPROFILING` | Software profiling |
| `0x070`–`0x07C` | `RADIOCNTL0..3` | Radio interface control |
| `0x080` | `RADIOPWRUPDN` | RX/TX power up/down phase |
| `0x090` | `ADVCHMAP` | **Advertising channel map** |
| `0x0A0` | `ADVTIM` | **Advertising packet interval** |
| `0x0A4` | `ACTSCANSTAT` | Active scan |
| `0x0B0` | `WLPUBADDPTR` | Whitelist, public devices |
| `0x0B4` | `WLPRIVADDPTR` | Whitelist, private devices |
| `0x0B8` | `WLNBDEV` | Whitelist device count |
| `0x0C0` | `AESCNTL` | AES start |
| `0x0C4`–`0x0D0` | `AESKEY31_0 .. AESKEY127_96` | 128-bit key, four words |
| `0x0D4` | `AESPTR` | Pointer to block to encrypt/decrypt |
| `0x0D8` | `TXMICVAL` | AES/CCM plain MIC |
| `0x0DC` | `RXMICVAL` | AES/CCM plain MIC |
| `0x0E0`–`0x0E8` | `RFTESTCNTL`, `RFTESTTXSTAT`, `RFTESTRXSTAT` | RF test |
| `0x0F0` | `TIMGENCNTL` | Timing generator control |
| `0x0F4` | `GROSSTIMTGT` | Gross timer target |
| `0x0F8` | `FINETIMTGT` | Fine timer target |
| `0x0FC` | `SAMPLECLK` | Clock sampling |
| `0x100` | `COEXIFCNTL0` | Coexistence interface control |
| `0x104` | `COEXIFCNTL1` | Coexistence interface control |
| `0x108` | `BLEMPRIO0` | Coexistence priority |
| `0x10C` | `BLEMPRIO1` | Coexistence priority |

### `VERSION` (`0x004`), read-only

| Bits | Symbol | Meaning | DA14585 |
|---|---|---|---|
| 31:24 | `TYP` | BLE core type | `0x07` |
| 23:16 | `REL` | Major release | `0x01` |
| 15:8 | `UPG` | Upgrade number | `0x00` |
| 7:0 | `BUILD` | Build number | `0x00` |

## Comparison against the inherited C3 map

An earlier reverse-engineering effort produced a 19-register map of the C3 block
(at base `0x60031000`). That map is Tier 3 under
`inherited-observations.md` — search hints, never cited as fact. Comparing it
against public documentation is exactly the control that was missing.

### Agreements — the whole timing and interrupt core

`RWBLECNTL`, `VERSION`, `INTCNTL`, `INTSTAT`, `INTRAWSTAT`, `INTACK`,
`BASETIMECNT`, `FINETIMECNT` and `DEEPSLSTAT` land on **identical offsets**,
with the same names and the same bitfield widths (`FINETIMECNT[9:0]`,
`VERSION.TYP[31:24]`).

Nine registers, independently derived, matching a document neither effort had.
That is strong evidence both that the inherited map is broadly sound and that
the C3 core is this IP.

### Disagreements — and they are systematic, not random

Above roughly `0x0B0` the inherited map sits **exactly `0x10` below** the public
one, in two independent register groups:

| Function | Public | Inherited C3 | Δ |
|---|---|---|---|
| AES control | `0x0C0` | `0x0B0` | −`0x10` |
| AES key words | `0x0C4`–`0x0D0` | `0x0B4`–`0x0C0` | −`0x10` |
| AES pointer | `0x0D4` | `0x0C4` | −`0x10` |
| Gross timer target | `0x0F4` | `0x0E4` | −`0x10` |
| Fine timer target | `0x0F8` | `0x0EC` | −`0x10`/−`0x0C` |

A constant shift across two unrelated groups is the signature of a **core
revision difference**, not of an error — the C3 reports `TYP=0x09` where
DA14585 reports `TYP=0x07`, and four bytes fewer somewhere below `0x0B0` (the
whitelist group is the obvious candidate) would shift everything after it.

Two offsets conflict outright rather than shifting: `0x024` (public `BDADDRL`
vs. an inherited timing register) and `0x100` (public `COEXIFCNTL0` vs. an
inherited event-program doorbell). Both are open questions, and both are
resolvable by reading the register on our own board.

### What the public map adds that we did not have at all

- **`ADVCHMAP` (`0x090`) and `ADVTIM` (`0x0A0`)** — advertising channel map and
  advertising interval. These are the M1 registers. We had no equivalent.
- **`RADIOCNTL0..3` (`0x070`) and `RADIOPWRUPDN` (`0x080`)** — the radio
  interface, i.e. the boundary with the PHY.
- **`CURRENTRXDESCPTR` (`0x02C`)** — the RX descriptor chain head.
- **`DEEPSLCNTL`/`DEEPSLWKUP`/`ENBPRESET`** — the sleep path, which is where
  power efficiency lives.
- **`COEXIFCNTL0/1`, `BLEMPRIO0/1`** — coexistence, previously identified only
  by function.
- Full bitfield tables for all of the above.

54 documented registers against 19 inherited ones, from a source we can cite.

## Next step

One read settles it: **`base + 0x004` should return a `VERSION` word with a
plausible `TYP`/`REL`/`UPG` decode.** If it does, the base is confirmed by our
own measurement, the core revision is identified from its own identity register,
and this map becomes the working specification with a public provenance.
