# What the simulator's BLE core model must do

This is a **specification written from our own bench measurements**, so that the
simulator's radio model can be corrected without anyone in this project
reading it. That direction matters: see `CONTRIBUTING.md`, "The simulator
firewall". Facts may flow **out** of here into the model. Nothing flows back.

Every item below cites the firmware that measured it. Anything not in this file
is not something we have measured, and the model should not be changed on our
say-so without a measurement to point at.

## Why this list exists

`tools/sim_regress.sh` boots `fw/selftest` under the simulator and checks L0 and
L1. It checks only those two because the model diverges from silicon in ways
that make the rest meaningless. Each fix below unlocks a specific additional
check, named in its entry. **A model is never an oracle** -- passing under it
means our firmware has not regressed and nothing more -- but a model that
diverges from silicon cannot even do that job.

---

## 1. VERSION must be gated on the BT power domain

**Priority: highest. This one is not a detail; it is the whole of L0.**

- `MEASURED` (`experiments/phyup`, `components/blecore/bringup.c`): on silicon,
  `+0x004` reads `0x00000000` until the BT power domain is powered and
  de-isolated. It reads `0x09001b00` only afterwards.
- The gate is `RTC_CNTL_DIG_PWC` (`0x60008088`) bit 11 `BT_FORCE_PD` and
  `RTC_CNTL_DIG_ISO` (`0x6000808C`) bit 22 `BT_FORCE_ISO`, both of which must be
  **clear**. Measured cold values on our board: `DIG_PWC = 0x00020800`,
  `DIG_ISO = 0x10400080`.
- `MEASURED` (`fw/selftest` under sim): the model currently returns
  `0x09001b00` immediately, before any bring-up.

**Why it matters:** firmware that forgets to power the domain passes in the
simulator and fails on the bench. That is the exact inversion of what a
regression test is for.

**Unlocks:** nothing new -- L0 already passes -- but it makes the L0 pass *mean*
something.

## 2. The BASETIMECNT capture handshake must self-clear

- `MEASURED` (`components/blecore/timebase.c`, and the whole of L3): both
  counters read zero on a plain read. Software must write bit 31 of `+0x01C`,
  which **latches both counters together and then self-clears**. Only after it
  clears do the counters read live values.
- `MEASURED` (`fw/selftest` under sim): the model never clears the bit, so
  `blecore_time_now()` spins to its 100 000-iteration bound and L3 cannot run at
  all. Each iteration is a modelled bus access, so the run also becomes very
  slow.

**Unlocks:** L3 in `sim_regress.sh`.

## 3. Timebase rates

- `MEASURED`: `+0x01C` `BASETIMECNT` is a **27-bit** counter that ticks every
  **312.5 µs** -- a half-slot. Measured 312.5054 µs over 5 s on the bench, and
  312.5531 µs over 1 s against `esp_timer` in `fw/selftest`.
- `MEASURED`: `+0x020` `FINETIMECNT` is a **0.5 µs DOWN-counter spanning 624..0**,
  reloading exactly once per base tick. 625 × 0.5 µs is exactly one base tick.
- **These are deliberately NOT the RivieraWaves licensee datasheet values.** The
  datasheets describe a 625 µs slot counter and a 1 µs up-counter. Both are wrong
  for this core. If the model follows the datasheet it will disagree with
  silicon by a factor of two.

**Unlocks:** the rate assertion inside L3 (currently a 2 % band around 312.5 µs).

## 4. The Exchange Memory mapping table

- `MEASURED` (`experiments/vendordelta`, `experiments/vendorem`, `components/blecore/em.c`):
  **56 entries**, at `+0x204..+0x2C0` (48) and `+0x2E0..+0x2FC` (8). Not 57 --
  `+0x2C4` is writable but is used for something else.
- Encoding, verified bit-for-bit against a working controller's own table:

  ```
  EM offset = (reg >> 18) << 2
  RAM       = ((reg & 0x3FFFF) << 2) | 0x3FC00000
  ```

  Ground-truth vectors, read out of the vendor while advertising:

  | EM offset | RAM target | register word |
  |---|---|---|
  | `0x0000` | `0x3FCA0504` | `0x00028141` |
  | `0x0400` | `0x3FCA0658` | `0x04028196` |

- `MEASURED`: the table is **content-addressed, not indexed**. An entry's own
  offset field names the page; its position in the table does not. The vendor's
  entry 2 carries EM offset `0x0C00`, which is page 3.
- `MEASURED`: the RAM behind an entry is **sized to the structure, not to a 1 KB
  page**. The vendor's entries 0 and 1 are `0x154` apart.
- `MEASURED`: all 56 entries are writable and read back what is written.

**Unlocks:** a real L1 check rather than the encoder-only one we have.

## 5. `+0x100`, stated exactly as measured and no further

This one has already been over-claimed once in this project, so the wording is
deliberately narrow. **Model only what is listed here.**

- `MEASURED` (`experiments/sched`, `experiments/hijack`): the **low nibble is a writable slot
  index**. Write 5, read 5; write 6, read 6.
- `MEASURED`: writing all-ones reads back `0x8000000F` -- bit 31 plus a four-bit
  field, i.e. a 16-slot ring.
- `MEASURED`: **bit 31 latches only when `RWBLE_EN` is set**, and then
  self-clears faster than a read-back loop can observe. With `RWBLE_EN` clear it
  never latches.
- `MEASURED` (`experiments/vendorem`): on a running controller the low nibble **tracks the
  schedule, advancing one slot per advertising interval** (101.2 / 100.6 /
  103.8 ms measured).
- `MEASURED` (`experiments/hijack`): writing it while the link layer is **idle** raises
  `INTRAWSTAT` bit `0x0100` and a hardware FSM error. Writing it while the link
  layer is **active** produces no observable effect at all.
- `MEASURED` (`experiments/clone`): ringing `slot | 0x80000000` on a stopped-but-live
  machine, with a byte-exact clone of an entry the hardware has accepted,
  reproducibly raises `INTRAW` bits 0 and 8 and **toggles bit 5 of both halves of
  `+0x2cc`**, which then holds. Measured across three boots:
  `00340034 -> 00140014`, `001c001c -> 003c003c`, `00000000 -> 00200020`.
  **Re-read after E13** (see item 12): `+0x2cc` is read-only, so this is the
  hardware's own response, not our value persisting -- and every one of those
  six values is an IDLE state. The doorbell nudges the idle counter; it never
  enters the event sequence.
- `MEASURED`: writing the BARE slot index does none of that. Nothing moves.
- **Superseded by item 15 (E54):** this item once said the ring must not be
  modelled as reading the exchange table. E54 measured the core rewriting the
  entry's status byte `0x02 -> 0x0a` on START, so the core does fetch the
  entry named by the slot. What remains unmeasured is only the earlier claim
  that a bare ring on a clone entry starts an event (next bullet).
- **NOT TRUE, and previously claimed here in error:** that the ring starts an
  event. It does not. `+0x2d8` bit 15 is never set by it and five seconds of
  ~1 ms sampling afterwards shows no further change.

## 6. The loaded-event mirror registers

- `MEASURED` (`experiments/vendorem`, on a running controller): the scheduler copies the
  entry it has loaded into registers.

  | Register | Holds |
  |---|---|
  | `+0x104` | start time of the entry at the slot named by `+0x100` |
  | `+0x108` | that entry's `+0x06` fine field |
  | `+0x0EC` | the **next** armed event's start time |
  | `+0x0F0` | the next event's fine field (624) |
  | `+0x10C` | a snapshot equal to `BASETIMECNT` |

- Ground truth: with `+0x100 = 0x0A`, exchange-table slot 10 at EM `0x00A0` held
  start time `0x1811`, and `+0x104` read `0x1811`. Byte for byte.
- `MEASURED`: `+0x0EC` leads the next event by about three half-slots.

## 7. Interrupt bit `0x0100` is undocumented and real

- `MEASURED` (`experiments/hijack`): ringing `+0x100` with the link layer idle sets
  `INTRAWSTAT` bit 8. It is **not in the inherited interrupt table**, which lists
  `0x0002` TX done, `0x0004` RX done, `0x0020` event end, `0x0040` scheduler
  skip, `0x0080` AES, `0x0200`/`0x0400`/`0x0800` timers, `0x1000` software.
- `MEASURED`: unmasking `INTCNTL` while bit `0x0100` is still pending delivers it
  and the vendor's own handler asserts. It must be acknowledged via `+0x018`
  first.

## 8. The schedule is firmware-driven

- `MEASURED` (`experiments/hijack` stage 6): with **three valid future entries queued** in
  the exchange table and the firmware masked for 375 ms, the ring pointer never
  advanced (started slot 6, ended slot 6, bitmap `0x0040`) and `+0x104` never
  changed. The queue matters: an earlier version of this test masked interrupts
  without pre-filling, and since the firmware fills slots just-in-time there was
  nothing to walk to, so it could not have distinguished the two hypotheses.
- `MEASURED`: consequently **the vendor's firmware writes `+0x100` on every
  event** -- the nibble advances once per interval on a running controller, and
  does not advance at all without firmware.
- So the model must **not** implement a scheduler that walks the exchange table
  on its own. The hardware does not.

---

## What is still needed for full CI, beyond correctness

**A PHY stub.** `fw/selftest` currently compiles the PHY stage out under sim
(`OPENBLE_SKIP_PHY`) because `esp_phy_enable()` spins on analog registers the
model does not implement. A stub that satisfies the blob's polls well enough for
the call to return would let the complete self-test run in CI instead of two
thirds of it. This is the largest single item on this list and the only one that
is not a small correction.

**The mask ROM.** The simulator's image script (`esp32c3_build_image.py`) needs Espressif's raw
C3 mask ROM, which is not redistributable. CI has to supply it from a cache or a
secret; the script already documents the constraint.

**A pinned simulator version.** `sim_regress.sh` takes `$SIM` from the
environment. CI should pin an exact build, so that a model change shows up as a
deliberate bump rather than as a mysterious regression in our firmware.

## A standing caveat

Fixing items 5, 6 and 7 would let the simulator reproduce our L4 experiments.
**That would prove nothing about silicon.** The model would then be encoding our
current beliefs, and running L4 against it would confirm what we already think
rather than test it. Use it to catch regressions in our own code; never to
discover anything about the hardware. Every claim in
`docs/measured-behaviour.md` comes from a devkit and must continue to.


## 9. The exchange-table entry format, from entries the hardware accepted

- `MEASURED` (`experiments/clone`, sampling the entry at the slot `+0x100` has just
  advanced to, on three consecutive advertising events):

  ```
  slot 11: 0a 28 e8 13 00 00 70 02 00 02 bd 08 00 0c 00 0f
  slot 12: 0a 28 2c 15 00 00 70 02 00 02 bd 08 00 0c 00 0f
  slot 13: 0a 28 8c 16 00 00 70 02 00 02 bd 08 00 0c 00 0f
  ```

  Byte 0-1 `0x280a` -- byte 0 is the status the CORE has already rewritten,
  see item 15; 2-5 start time in half-slots; 6-7 fine `0x0270`
  (624); 8-9 CS pointer in halfword units; 10-11 `0x08bd`; 12-13 `0x0c00`;
  14-15 `0x0f00`.
- `MEASURED`: **only the start time varies between events.** Everything else is
  structure.
- `MEASURED`: intervals of `0x14e` half-slots = 104.4 ms, matching the
  programmed advertising interval -- an independent check that these are real
  accepted entries and not stale table contents.
- `MEASURED`: at the moment the nibble advances to slot N, `+0x104` still holds
  the PREVIOUS event's time and slot N's entry holds the NEXT one. Same
  one-event lead `experiments/evtwatch` timed at 877 us, measured a different way.

## 10. `+0x2d8` bit 15 is read-only

- `MEASURED` (`experiments/clone`): writing `rd(+0x2d8) | 0x8000` reads back
  `0x0000001e`. The hardware sets the bit for an event's span; software cannot.
  A model that lets software set it would let firmware that fakes an event pass
  in the simulator.

## 11. Stopping advertising leaves the machine set up

- `MEASURED` (`experiments/clone`, all 256 registers photographed in three states and
  diffed): the ONLY register-state difference between advertising and
  advertising-stopped is **INTCNTL bit 11 and the `+0x100` slot pointer**.
  `+0x108` (`0x270`), `+0x110` (`0x165`), `+0x32c` (`0x4000000d`) and `+0x370`
  (`0x8e89bed6`) are set up by advertising and survive the stop.
- `MEASURED`: `+0x370` holds the advertising access address and persists after
  the stop, which is why a baseband diagnostic reading `8e89bed6` proves nothing
  about whose event is loaded.
- `MEASURED`: INTCNTL bit 11 is SET in the steady advertising state and cleared
  by the vendor only for the span of an event.

## 12. `+0x2cc` is a read-only event sequencer

- `MEASURED` (`experiments/e13` rung A, three boots, three different starting values):
  writing `0xffffffff` then `0x00000000` leaves the register unchanged. The
  writable mask is `0x00000000`. **Software cannot write it.** A model that lets
  firmware drive the sequencer would let a fake event pass in the simulator.
- `MEASURED` (`experiments/e13` rung B, read-only sampling at 0.16 us across nine
  consecutive vendor advertising events): both 16-bit halves carry the same
  state number, latched separately -- they disagree for about 0.2 us across a
  transition and agree otherwise. Which half leads is not consistent in the
  data, so **do not model one as "current" and the other as "next".**
- `MEASURED`: an advertising event walks a fixed itinerary.

  | state | duration | meaning |
  |---|---|---|
  | `0x00XX` | ~90 ms | idle; 6-bit counter mod `0x40`, +4 per event |
  | `0x0100`-`0x010b` | ~0.2 us each | setup (12 states; sampled at the instrument floor) |
  | `0x0500`-`0x0503` | ~0.2 us each | setup |
  | `0x0900` / `0x0901` / `0x0902` | 77 / 28 / 67 us | **channel block, repeated 3x -- the three advertising channels** |
  | `0x0043` / `0x0049` | 384 us | inter-channel gap; blocks start 632 us apart |
  | `0x0105`, `0x0115`, `0x0116` | ~0.2 us each | teardown |

  Absolute figures carry a ~14% systematic under-estimate (the timebase is
  calibrated on a tighter loop than the one it times); relative structure does
  not.

  **Superseded by item 14 (E15):** the three literal state numbers
  `0x0900`/`0x0901`/`0x0902` above were measured at one specific payload and
  are not fixed FSM state IDs -- E15's length sweep found the channel block
  visits a *different number* of differently-numbered sub-states depending on
  AD-data length (two sub-states at 8 bytes, four at 16, etc.). Item 14 gives
  the payload-length-independent model (entry/mid/exit) that generalizes.
- **Model note:** entry into the `0x01xx` group is the signature that an event
  has actually started. It is the correct read-only witness for a simulator to
  expose, and the correct thing for a bench to assert on.

## 13. `+0x2d8` bit 15 does NOT bracket an event

- **NOT TRUE, and previously claimed here and in `measured-behaviour.md` in
  error:** that `+0x2d8` bit 15 is set for the span of an event.
- `MEASURED` (`experiments/e13` rung B): across four events in one window, bit 15 was seen
  set for a **single sample, at the end of a burst**, and not at all in the other
  three. It is not the event bracket. Item 10 (it is read-only) stands; only the
  bracketing claim is withdrawn.

## 14. Channel-block duration model, by AD-data length (E15)

`MEASURED` (`experiments/e15`, one boot, LE Set Adv Data lengths {0, 8, 16, 24, 31}
bytes, `+0x2cc` polled alone and self-timed around the same capture loop it
measures). A channel block is not three fixed states -- it is a
payload-length-dependent run of sub-states, all with `(state >> 8) >= 0x09`
(idle/setup/teardown states never reach that range). Split every such run
into its first sub-state (`entry`), its last (`exit`), and everything between
(`mid`):

| AD length (B) | entry (us) | mid (us) | exit (us) | total (us) |
|---|---|---|---|---|
| 8  | 89.17 (n=12) | 0.00 (n=12)   | 75.96 (n=12) | 165.13 (n=12) |
| 16 | 88.30 (n=12) | 63.98 (n=12)  | 76.82 (n=12) | 229.09 (n=12) |
| 24 | 89.12 (n=9)  | 127.89 (n=9)  | 77.06 (n=9)  | 294.07 (n=9)  |
| 31 | 88.59 (n=12) | 191.63 (n=12) | 69.02 (n=12) | 349.24 (n=12) |

Least-squares slope over these four lengths: **entry -0.012 us/byte** (flat),
**mid +8.288 us/byte**, **exit -0.258 us/byte** (flat, dominated by one point
-- see below), **total +8.018 us/byte**.

**The model to build:**
- `entry` is a fixed ~89 us setup cost, independent of PDU length.
- `mid` is the on-air transmission of the AD-data-dependent part of the PDU:
  zero when there is no room for a `mid` sub-state (8-byte AD data) and
  growing linearly at ~8.3 us/byte, matching the BLE 1M PHY bit rate
  (1 bit/us => 8 us/byte) to within a few percent. **This is the
  transmission.**
- `exit` is ~76-77 us at AD lengths 8/16/24 and drops to ~69 us at the
  31-byte cap (tight spread at every length, so the drop is real, not
  noise) -- consistent with an RX window or inter-frame gap that gets
  truncated near the maximum PDU size. The mechanism for the truncation is
  **not measured**; treat it as an open question, not a second linear term.
- `total = entry + mid + exit`; its slope tracks `mid`'s because `entry` and
  `exit` are both close to flat.

**Anomaly, not modeled:** at AD length 0, no state with `(state >> 8) >= 0x09`
appeared in three consecutive advertising events. The FSM instead spent
287.5 us in `0x0043` and 730.1 us in `0x0049` (one occurrence each per event)
before teardown -- durations far larger than the fitted trend predicts at
x=0 (~102 us extrapolated from the four-point fit), so this is not simply the
low end of the same line. It is a real, repeatable, structurally different
path through the sequencer at zero payload, left **unexplained** here. Do not
extrapolate the linear `entry`/`mid`/`exit` model below 8 bytes of AD data;
a length-0 duration model needs its own measurement.

## 15. Entry status byte lifecycle (E54)

- `MEASURED` (experiments/e54, four arms x four cycles): the **firmware** writes byte 0
  of an entry as `0x02` (word 0 stored last, 16-bit, value `0x2802`). On
  START of that slot the core rewrites it `0x0a` (fetched), then `0x12` at
  event start and `0x1a` at completion. A START naming an entry whose byte 0
  is already `0x0a`/`0x1a` (or an unused slot) is refused with
  `ERRORTYPESTAT = 0x00400010` (`EVT_SCHDL_EMACC_ERROR` + bit 22) and nothing
  runs. The model must implement exactly this: accept `0x02` only, mark
  `0x0a` on fetch, and raise `0x00400010` otherwise.
- Every earlier item that quotes an entry with byte 0 = `0x0a` (item 9,
  `measured-behaviour.md` E18) is quoting the post-fetch value.

16. **Mapping-valid masks `+0x2c4` / `+0x2c8`** (`MEASURED` E68, silicon,
    2026-09-10): one bit per mapping entry (`+0x2c8` from entry 32). An EM
    access through an entry whose bit is clear is refused. The observable
    on the core we measured: an advertising event whose TX descriptor's
    payload lies in a block with the bit clear starts normally (`02 -> 0a
    -> 12`, `+0x2cc` through `01xx`, `05xx`) and fails the instant the
    sequencer enters the on-air state `0x0900` with `ERRORTYPESTAT` bit 21,
    bit 9 about 1 ms later, the entry left at `0x12`. With the bits set the
    event completes (`0x1a`) and the core runs the following events. The
    blob sets bit i by read-modify-write right after programming entry i;
    the ROM EM allocator sets bit 7 at SET_ADV_DATA. The model must gate
    every EM access on the mask and raise exactly this failure.

17. **Model debt after simulator issue 247** (`MODELED SIMPLIFICATION`, not measured,
    2026-09-12, audited against simulator `682511d`): the model implements
    items 1, 4, 8, 10, 12, 13, 14, 15 and 16, the entry field decode of
    item 9, and runs `examples/advertise` (E73/E74 on silicon) with the same
    on-air result. Still missing, all `MEASURED` on silicon: item 5's
    `+0x100` read-back (`0x8000000F`, bit 31 gated on `RWBLE_EN`, `INTRAW`
    bit 8 on an idle ring; the model reads `0`); item 6's mirror registers
    `+0x104/+0x108/+0x10C` (never written by the model); item 7's interrupt
    bit `0x0100`; item 2's latched pair (reads are live, never zero before a
    capture); `BASETIMECNT` is masked to 28 bits, item 3 measured 27; the
    item 16 refusal is raised only on the advertising TX-descriptor path. And `+0x024 = 0x1000`
    (E74, reproduced 2026-09-14): a 14-write `core.c` build without it
    transmits on one advertising channel on silicon (the S3 receiver hears
    it at 0.9 reports/s instead of 2.7, the sniffer sees only channel 37),
    while the model transmits the same image on all three.
    Six stand-ins remain in its event engine, each labelled in the source
    and each a silicon experiment away from being a measurement:
    - an event may outrun its programmed duration;
    - advertising channel-block spacing is a constant 384 us where E15
      measured about 632 us;
    - TX happens inside the channel block instead of as its own sequencer
      state;
    - a refused EM access (item 16) produces no END;
    - the setup and teardown sequencer states take zero time;
    - an exchange-table entry that was never programmed resolves to nothing.
    Also unmeasured: the RF register `0x6001c08c` the vendor PHY polls for a
    PLL-calibration done bit. On the model the IDF PHY logs `pll_cal exceeds
    2ms` and continues; the bit's silicon value across `esp_phy_enable` is
    one tracer load-trace run (`experiments/e65`, load mode).

18. **Analog-I2C master `0x6000e000`, the PLL-calibration done bit**
    (`MEASURED` E80, silicon, 2026-09-14): `wait_rfpll_cal_end` polls BBPLL
    register 7 through the ROM's `rom_chip_i2c_readReg`: `+0x004 <-
    0x04000000 | reg << 8 | block`, then reads of `+0x004` return bit 25 set
    once (busy, data byte stale) and then bit 25 clear with the register
    byte in bits [23:16]. For block `0x62` register 7 that byte is `0x00`
    for ~170 us after calibration starts, `0x01`, then `0x03`; the PHY
    exits on bit 1. `+0x048` reads `0x0001fe04`. The model returns 0 for
    every read of `+0x004`, so the PHY's 100 x 20 us wait times out five
    times per `esp_phy_enable` (`pll_cal exceeds 2ms`). Closes the last open
    item of 17.
