# Experiment queue

Experiments to run on our own board.

**Tier 3 is now admitted** — see `inherited-observations.md`. The structural
facts the prior effort established live in `inherited-hardware-map.md` and may
be implemented against. This file is what remains genuinely *open*: questions
whose answers we do not have, plus re-verifications worth doing.

Answering one produces a finding for `measured-behaviour.md`, with our
experiment behind it.

**Already answered by the inherited map — do not re-derive from scratch:**

| Experiment | Status |
|---|---|
| E1, E2 | **Answered on our own board.** `0x60031000` reads zero until the controller is clocked, then returns `VERSION = 0x09001b00`. See `measured-behaviour.md`. |
| E5 | **Answered.** `VERSION` at `+0x004`, `TYP=0x09 REL=0x00 UPG=0x1b BUILD=0x00`. |
| E7 | **Answered.** Event programming is index-based: `slot \| 0x80000000`, parameters in the slot, not the register. |
| E8 | **Answered.** EM is page-mapped through `EM_BASE_REG[]`, not a flat aperture. The offset map is hardware; RAM targets are per-boot allocation. |
| E9 | **Answered.** `CS+0x44` is the WinOffset, joined against sniffer `CONNECT_IND`s by session AA, 5/5 across a 3..39 spread. |

What follows is still open, or worth confirming ourselves.

Ordered roughly cheapest-and-most-falsifying first.

---

## E1 — Does a register block respond in the `0x60031000` region at all?

**Method.** Read 32-bit words across the region and print them. Distinguish
three outcomes: a load fault, all-zeroes, and plausible varied data.

**Why it may fault or read zero.** An unclocked or unpowered peripheral does
not respond. If nothing comes back, E2 is the next step, not a dead end.

**Answers:** whether the block exists, and whether it needs enabling first.

---

## E2 — What has to be enabled before the block responds?

**Method.** Public ESP-IDF headers expose peripheral clock/power gating
(`periph_module_enable` and the module enumerations in `soc/periph_defs.h`).
Enable the Bluetooth-related modules **without** initialising the vendor
controller, then repeat E1.

**Constraint.** Use only public headers and enumerations. Do not call
`esp_bt_controller_*`.

**Answers:** the minimum bring-up sequence, which is the first real deliverable.

---

## E3 — Is there a free-running counter, and what is its rate?

**Method.** Once reads are stable, sweep the window repeatedly and diff
successive reads. A register that advances on its own with no writes is a clock.
Measure its rate against a known time source (`esp_timer`, which is public).

**Expected order of magnitude** *(hint only)*: a Bluetooth base clock counts
625 µs slots, i.e. ~1600 ticks/s. If we measure something near that, we have the
time base. If we measure something else, we record what we actually measured.

**Watch for:** a counter that needs a capture handshake — a value that reads
stale or garbage until a control bit is set and polled. If reads look
inconsistent, suspect this before suspecting the address.

---

## E4 — Is there a sub-slot counter, and is it stored inverted?

**Method.** Sample candidate registers rapidly alongside the E3 counter. A
sub-slot counter wraps every time the slot counter increments.

**Test for inversion:** if the value *decreases* as time advances within a slot,
it is stored as a complement. Determine the modulus from where it wraps.

---

## E5 — Is there a constant identity register?

**Method.** Read the window after reset. A register holding the same value on
every boot, and unaffected by anything we write, is an identity/version
register. Record the value verbatim.

**Value:** cheap, and it confirms the block is what we think it is before any
effort goes into the harder questions.

---

## E6 — Is there an interrupt status / mask / acknowledge group?

**Method.** Look for the classic signature: one register whose bits set
themselves, a second that gates the first (masked vs raw), and a third that is
write-1-to-clear. Confirm by writing a bit to the candidate acknowledge register
and observing the status bit drop.

**Do this read-mostly.** Write only to the candidate acknowledge register, and
only after the read pattern supports the hypothesis.

---

## E7 — Is event programming index-based rather than address-based?

**Method.** If a register accepts a small integer plus a high "go" bit, and the
event's actual parameters are *not* in any register, then parameters live in
memory and the register only names a slot.

**Test:** vary the index and observe whether behaviour follows a corresponding
memory region.

**Implication if true:** the timing-critical parameters are in shared memory,
and finding that memory becomes the main task (E8).

---

## E8 — Is the shared memory a flat aperture or indirected?

**Method.** Two competing hypotheses, and they are easy to tell apart:

- **Flat:** a fixed base address, same on every boot and every firmware.
- **Indirected:** a table of entries that map offsets to RAM addresses, where
  the RAM addresses differ between boots.

**Test:** capture whatever base the hardware is using across two boots and two
different firmware builds. **If the targets move but the offsets do not, it is
indirected**, and an implementation must resolve through the table rather than
hardcode an address.

This is the single most important structural question, because getting it wrong
produces a controller that works on one board and one boot.

---

## E9 — Find the per-connection structure using the air as the key

**This is the cleanest experiment available to us, and it needs no prior
knowledge of any layout.**

**Method.** Capture a `CONNECT_IND` with the sniffer. It carries, in the clear:
the session access address, WinOffset, WinSize, interval, timeout, channel map
and hop increment. Then **search the shared memory region for those values.**

- The **session access address** is a 4-byte value that is unique per connection
  and appears nowhere else — an ideal search key.
- Once found, the surrounding bytes are the per-connection structure. The other
  captured parameters locate further fields by the same method.
- Repeat across several connections: fields that track their on-air counterpart
  every time are identified; fields that do not are not.

**Why this is legitimate and strong:** the oracle is a radio capture anyone can
make, and the method is a memory search. It establishes both the structure's
location and its field meanings without reference to anyone's code — and the
join key needs no clock alignment between board and sniffer.

**Also determines:** whether there are multiple such structures (one per link),
and their stride, by looking for repeated patterns.

---

## E10 — Transmit descriptor ownership: what does the "done" bit mean?

**Method.** Once a transmit structure is located, sample it across a connection
event while capturing on air. Determine whether the bit changes state at the
moment of **transmission** or at the moment of **acknowledgement** — the sniffer
timestamps distinguish these unambiguously.

**Why it matters more than it looks:** if the bit means *acknowledged*, then
retransmission requires no extra machinery (an unconfirmed descriptor is simply
reused), and the acknowledgement decision belongs to the hardware rather than to
our sequence-number logic. Getting this backwards produces a controller that
believes unheard packets were delivered.

---

## E11 — Is there an AES block, and what is its input/output convention?

**Method.** Known-answer test. Write a known key and plaintext, trigger, and
look for the expected ciphertext. Determine byte ordering by trying the obvious
conventions. Determine where output lands by searching the region for the
expected result.

**Cheap and self-verifying** — AES has exactly one right answer, so there is no
ambiguity about whether the experiment succeeded.

---

## E12 — Does the receive window widen symmetrically?

**Method.** Open question even in the prior work. Once a connection runs,
determine whether the receiver opens early only, or early and late, by timing
deliberately-shifted transmissions from a peer and recording which are received.

**Status:** genuinely unknown. Not a re-verification — a real experiment.

---

# Known-unknowns carried forward

Questions the prior effort did **not** answer. These are not re-verification;
nobody knows the answers.

| Question | Status |
|---|---|
| Purpose of a per-connection field reading constant 76 at establishment, 73 mid-connection | Unknown. Not the WinOffset — that was measured and excluded. |
| Two per-connection bytes that change every connection event | Unknown. |
| Bitfields of the Wi-Fi/BT coexistence priority register | Identified by function only; no bitfield meaning established. |
| Symmetric vs early-only receive widening | Unknown (E12). |
| Behaviour with multiple simultaneous connections | Unmeasured. All prior work is single-connection. |
| Event slot priority field layout | Unknown. |
