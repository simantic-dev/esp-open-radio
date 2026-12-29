# Open PHY: where the radio's calibration lives, by register

Status 2026-12-02, issue #52. Boards: ESP32-C3 rev v0.4 (where the bring-up touches), ESP32-S3 rev v0.2 (our own writes).
Temperature compensation is left out on purpose.

This note says **where** each part of the bring-up acts and what **our own writes** to those registers do. It holds no value
written by vendor code and no value read back after vendor code ran: those are the vendor's choices, not the chip's
(CONTRIBUTING.md). Three kinds of statement:

- **WHERE** (C3 silicon, E175): which addresses and analog registers the bring-up touches. Counts are in
  `docs/reference/e174-c3-silicon-access.txt`.
- **GROUPING** (simulator, `docs/reference/e177-sim-phy-phases.txt`): which registers are active together. A hypothesis: the
  simulator's analog side answers nothing, so only the grouping carries over, not any length or value.
- **OURS** (E178, E208, E209): what the hardware does when we write the register ourselves, from power-on, with no vendor code.

No name below comes from the vendor library. "Synthesiser", "DC offset" and the like are our guesses at purpose.

## The shape of the bring-up

One call, about 36 ms on silicon, in eight stretches:

| Stretch | Where it acts | Our reading |
|---|---|---|
| A | analog 0x62 (registers 3, 4, 8, 9, 10, 0), 0x63.1, 0x64 (4, 8), 0x67.2; RTC `OPTIONS0` and `ANA_CONF`; SYSTEM and SYSCON clock words; temperature sensor | power, clocks, fixed analog configuration |
| B | analog 0x62 and 0x63 only, no memory-mapped word; then 0x67 registers 4 to 56 | calibration 1, first pass |
| C | front end `+0x104` / `+0x110`, `+0x0c8` / `+0x0cc` | loading a table |
| D | analog 0x6b registers 1, 2, 9 with front end `+0x040` | calibration 2 |
| E | analog 0x67 registers 0, 28 to 31 with front end `+0x040`, `+0x104` / `+0x110`; then `+0x014..+0x020` and `+0x180..+0x1bc` | calibration 3 |
| F | analog 0x62 and 0x63 again, with the RF block | calibration 1, second pass |
| G | front end `+0x144` with `+0x15c`, `+0x160`, `+0x164`, `+0x174`; RF `+0x02c` | calibration 4 |
| H | front end `+0x024..+0x030`; RF, baseband and SYSCON words | results stored, radio left ready |

## Two mechanisms

| Mechanism | Where | OURS |
|---|---|---|
| Analog-I2C | `0x6000e004` (E75, E178) | complete: every block, select bit and power bit, from the host |
| Front-end port | `+0x104` with `+0x110` | S3: `+0x110` bit 31 reads one while any of bits 14:1 of `+0x104` is set; bit 30 is set by the first write. What it reaches is unknown: the largest single unknown here |
| Front-end pair | `+0x0c8` with `+0x0cc` | S3: both read back as written; if it is an index and data pair, the table cannot be read back this way |

## Calibration 1: the synthesiser

| Role (GROUPING) | Where | OURS (S3, E208) |
|---|---|---|
| start value | 0x62 register 1 | shows in register 5 for a read or two; the loop then moves it |
| code in use | 0x62 register 5 | at the top of its range at rest |
| loop on | 0x63 register 3 bit 1 | the code settles by itself, from any start value |
| hold | 0x62 register 0 bit 7 | the code reads steady |
| forced code | 0x62 register 2 bit 7 with the code in its low bits | register 6 bits 3:0 show the code |
| result of a step | 0x62 register 12 | three levels while the loop runs |
| finished | 0x62 register 7 bit 1 (E75) | not measured under our own loop |

The one calibration that is the analog block talking to itself: no memory-mapped register is involved, and it runs from
download mode. Open: whether the code it settles on is right for a channel (needs a receiver on air), which register selects
the channel, and what the bring-up's two passes differ in.

**C6 (E243, from download mode).** The same block with a different start: the code in use is `0x62` register 5, eight bits,
and reads a preset at rest. A search runs when `0x62` register 0 goes from a disabled value to `e0`; the result stays
latched with no separate hold bit, and it ends on one of three codes one bit apart. `0x63` register 3 bit 1, the S3's loop
bit, only changes what the search settles on. Forced codes: `0x62.2` shows in `0x62.6`, `0x62.15` in `0x62.14`, `0x62.18` in
`0x62.17`. The same opens as on the S3: no frequency was measured.

## Calibration 2: the 0x6b pair

| Role (GROUPING) | Where | OURS (S3, E209) |
|---|---|---|
| two codes | 0x6b registers 1 and 2 | plain storage, all eight bits hold; nothing follows them at rest |
| mode | 0x6b register 9 bit 7 | holds; nothing follows it at rest |
| trigger and readback | front end `+0x040`, `+0x104` / `+0x110` | no bit of `+0x040` moves anything at rest |

Purpose unknown; a filter or bias trim is the usual thing with this shape. Opens only with the radio running: set the two
codes by hand and see what changes on air and in reception.

**With the receiver running (S3, E244):** 17 values in each of registers 1 and 2, and register 9 bit 7 both ways, change
nothing in the received samples in noise. Not a receive-path trim at that gain; a transmit-side trim fits what is left
(on the C6 the block is powered by the transmit power bit, E243).

## Calibration 3: the 0x67 quartet

| Role (GROUPING) | Where | OURS (S3, E209) |
|---|---|---|
| mode | 0x67 register 0 bit 6 | nothing follows it at rest |
| four results | 0x67 registers 28 to 31 | plain storage at rest |
| trigger and readback | front end `+0x040`, `+0x104` / `+0x110`, `+0x07c` | `+0x07c` holds all bits but 15:14 |
| stored afterwards | front end `+0x014..+0x020`, `+0x180..+0x1bc` | not written by us yet |

Two pairs suggest an I and a Q correction for two things; a DC offset correction is the usual thing with this shape. Whether it
belongs to transmit or receive is unknown. Opens only with the radio running, quiet antenna against a strong signal.

**With the receiver running (S3, E244):** the quartet (17 values each), the mode bit and the stored words `+0x014..+0x020`
and `+0x180..+0x1bc` change nothing in the received samples in noise, so this is not the receive DC offset. The receive
corrections are switched in the front-end port instead: `+0x104` bit 28 and `+0x110` bits 22 and 23 switch a DC offset loop
that tracks by itself (I and Q halves), and `+0x07c` bit 27 switches an I/Q imbalance correction whose coefficients were
not found. Transmit side not measured.

## Calibration 4: the measurement loop

| Role (GROUPING) | Where | OURS (S3, E209) |
|---|---|---|
| trigger | front end `+0x144`, `+0x140` | no bit starts anything at rest, PLL clock on |
| three results, read only | front end `+0x15c`, `+0x160`, `+0x164` | read zero at rest |
| status | front end `+0x174`, `+0x118`, `+0x11c` | read zero at rest |
| stimulus or gain step | `+0x0c8` / `+0x0cc`; RF `+0x02c` | no bit of RF `+0x02c` moves anything at rest |
| saturation check | RF `+0x08c` | not measured |
| stored afterwards | front end `+0x024..+0x030` | among the words that differ from boot to boot (E174) |

Three numbers per measurement fits an I sum, a Q sum and a power. Opens only with the radio running.

**With the receiver running (S3, E244):** no single bit of `+0x140`, `+0x144`, `+0x0c8` or `+0x0cc` changes the received
samples, and the stored words `+0x024..+0x030` do nothing at the one gain index the receiver sat at.

## What a baseline of our own has to do, in order

1. Calibration 1 from first principles: the loop runs from our own writes (E208). Missing: the channel select and an on-air
   check of the frequency.
2. A running radio without the vendor's values: the public RF-test calls (E207) give a known transmit or receive state; our
   own writes go on top, one register at a time, with a receiver on air.
3. Calibrations 2 to 4, each opened against that running radio. None of them may be replaced by a stored copy of what the
   vendor's code arrived at: the results have to come from our own procedure.
4. The front-end port (`+0x104` / `+0x110`), which 2 to 4 all use.

Cold start and the analog bus are settled (E178): clear and set the `RTC_CNTL_ANA_CONF` power bits. A reset through a UART
bridge restores every analog block (E209); a reset over USB serial/JTAG does not, and leaves a few memory-mapped words too (E210).
