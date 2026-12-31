# Experiment queue

Experiments to run on our own board.

**Tier 3 is now admitted** — see `prior-hypotheses.md`. The structural
facts the prior effort established live in `prior-hypotheses.md` and may
be implemented against. This file is what remains genuinely *open*: questions
whose answers we do not have, plus re-verifications worth doing.

Answering one produces a finding for `measured-behaviour.md`, with our
experiment behind it.

For radio hypotheses, bench procedures and the results so far, see the [research notes](radio-research-notes.md) ([PDF](radio-research-notes.pdf)).
Keep interpretations there until a repeatable board result supports the specific claim.
When updating the register reference, link the experiment and its raw evidence. Record the
outcome in the notes, including any interpretation the experiment ruled out.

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

## E13 — Is `+0x2cc` the thing that actually starts an event?

**Why this register, and not another.** Of the eleven registers that move during
a vendor event (`experiments/evtwatch`), `+0x2cc` moves 25 times — more than the other ten
combined. Our doorbell toggles bit 5 of it and the new value HOLDS, which is the
only persistent effect any write of ours has ever had on this block. And we have
never written it. Everything else that moves per-event is either measured
read-only (`+0x2d8` bit 15), already tested (`+0x100`, `+0x0ec`, INTCNTL bit 11),
or free-running (`+0x178`/`+0x17c`, which move with advertising stopped).

**What is already measured about it:**

- Every value ever observed has its two 16-bit halves EQUAL: `00340034`,
  `003c003c`, `001c001c`, `00070007`, `00040004`, `00200020`, `00100010`,
  `00030003`. So treat it as one 16-bit field, not a current/next pair — an
  earlier note in this project guessed a pair, and the data does not support it.
- The doorbell toggles bit 5, in both directions, across three boots:
  `34 -> 14` (clear), `1c -> 3c` (set), `00 -> 20` (set).
- With advertising stopped it sits still; during advertising it is the busiest
  register in the block.

### The design, and its falsifier

**Do not guess values.** The one approach that has produced ground truth in this
project is E0's: read what the hardware itself uses and replay it. Apply that
here rather than writing plausible-looking constants — a value fitted until
something happened would be exactly the patched bench CLAUDE.md forbids.

**Rung A — writability mask. One boot, advertising stopped, and cheap.**
Read `+0x2cc`, write all-ones, read; write all-zeros, read; restore. This yields
the writable bit mask.
*Falsifier:* if it reads back unchanged, `+0x2cc` is status like `+0x2d8` bit 15,
E13 is dead in one boot, and the next candidate gets the slot. **A cheap
falsifier first is the point of the ordering.**

**Rung B — capture the state trajectory of a real event.**
Sample `+0x2cc` in a tight loop through three complete vendor events, recording
each distinct value with a timestamp relative to the `+0x100` slot advance. This
gives the actual sequence of states the hardware passes through, and — the part
that matters — **the value it holds at the instant an event begins**, which is
the value we would need to write. Read-only, so it cannot perturb anything.
*Guard:* record how many samples fall between consecutive changes. If the
trajectory has transitions faster than the sample interval, we are aliasing it,
and Rule 3 says say so rather than trusting the sequence.

**Rung C — drive it, on a quiet machine.**
Advertising stopped, cloned entry in a free slot, `+0x100` bare nibble. Write the
begin-event value from rung B into `+0x2cc`. Watch `+0x104`, `+0x2d8`, `INTRAW`
and the air for 5 s.
*Reads:* `+0x104` moving to OUR entry's start time — and not to `rang+3`, which
is the hardware's own lead and the coincidence that fooled us once already — is
the signal. The sniffer is the arbiter.

**Rung D — drive it with the link layer active.**
Only if C does something. Same as C but advertising running, event placed
mid-gap at ~52 ms where a burst cannot hide inside a vendor one. Interrupts stay
live; the vendor's assert is the only decoder we have for a refusal.

### Controls this experiment needs

- **One write per boot.** The first ring wedges the machine; a second arm in the
  same boot runs against a state the first one altered. Already learned twice,
  in `experiments/hijack` stage 7 and `experiments/clone` run 3.
- **No UART between computing a time and writing.** ~6 ms at 115200.
- **Two runs with different values before believing any positive.** A single run
  cannot separate "it took our value" from "our value equalled what it would
  have done anyway."
- **State the machine's condition before each transition**, and void the arm if
  it is not what was assumed.

### If E13 dies

The remaining register candidates are `+0x108`, `+0x110`, `+0x32c`, `+0x370`,
`+0x0f0`, `+0x10c` and the unexamined bits of `RWBLECNTL`. But E13 dying without
a successor would also raise the real alternative, which is that **the trigger is
not a register write at all** — that an entry has to be linked into a structure
in EM that the core walks, and that everything we have been doing at `+0x100` is
downstream of a step we have not found. `experiments/hijack` stage 6 is evidence against a
hardware table walk, but it tested a walk of the EXCHANGE TABLE specifically; it
says nothing about a list somewhere else in EM.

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

# E14 — re-run every trigger candidate against the sequencer oracle

**Status: designed 2026-08-27, ready to run. Supersedes E13, which rung A killed.**

E13 rung B established that `+0x2cc` reports an event sequencer, and that entry
into the `0x01xx` group is the signature of an event actually starting. It is
read-only (rung A), local, and resolves 0.16 us. Every trigger experiment this
project has run asked the sniffer "did anything go on air?" — seconds per trial,
and a negative that cannot distinguish "no event started" from "an event started
and did not transmit." The oracle splits exactly that.

**A — re-read the negatives we already have.** Ring each candidate we have
already tried, with the oracle watching: the `+0x100` bit-31 doorbell, the bare
nibble, and the `+0x0ec` write. Each is already known not to transmit. The new
question is whether the sequencer moved at all. *This changes nothing about the
hardware and everything about what we know:* if none of them enters `0x01xx`, all
three failed strictly before the sequencer, and the entire class of "the event
started but the radio did not" explanations dies at once.

**B — sweep the unexplored registers with the oracle as detector.** `+0x108`,
`+0x110`, `+0x32c`, `+0x370`, `+0x0f0`, `+0x10c`, and the unexamined `RWBLECNTL`
bits. Writability mask first for each, exactly as rung A — cheap falsifier
before anything expensive. Then, for whatever is writable, the value the
hardware itself holds, never an invented one.

**Controls.** One candidate per boot; `quiet_check()` before each transition; the
oracle's reference itinerary re-measured on the same boot, so a "did not enter
`0x01xx`" is read against a sequencer we have just watched work.

**If every candidate fails the oracle**, that is not another null result — it is
the strongest evidence yet for the standing alternative that the trigger is not a
register write at all, and the next work is in EM, not in the register block.

# E15 — which sequencer state is the transmission?

**Status: designed 2026-08-27.**

The channel block is `0x0900` (77 us) -> `0x0901` (28 us) -> `0x0902` (67 us).
One of those spans is the PDU on air. Rather than fit the numbers to a guessed
PDU length, **change the length and see which span moves**: send `LE Set Adv
Data` at several payload lengths and re-measure the block. A span that scales at
1 us per byte is the transmission; spans that do not are setup and the receive
window.

This is a length-*sweep*, not a constant fitted until one number matched, and it
yields an on-air timing model measured with no sniffer at all. It also gives the
simulator its first real per-state duration model for an advertising event.

## After E32: getting the error code to discriminate

The scheduler fetch of our entry fails instantly with `ERRORTYPESTAT =
0x00400010` (bit 4 `EVT_SCHDL_EMACC_ERROR`, bit 22 unknown). The vendor's fetch
of a byte-identical entry in the same table succeeds. Every experiment below
is chosen so that each possible outcome names a cause; none is a sweep.

**E33 -- when does each error bit appear?** Read `+0x060` before the mask, at
the timer, after each write in the sequence, and after START. Outcomes: bit 22
present before START -> it is raised by something we do earlier (the ack, the
INTCNTL write) and is a precondition of the failure, not a symptom; bit 22
only with START -> both bits are the fetch's verdict. One boot.

**E34 -- what does the vendor's own `+0x060` read across its programming?**
Add `+0x060` to the 0.5 us poll of E18. Outcomes: `0x00400000` normal in the
vendor's flow -> bit 22 is a status, not an error, and only bit 4 matters;
zero throughout -> bit 22 is ours to explain.

**E37 -- is START fine on the vendor's entry?** (the pivot; run before E35)
Do not mask. Let the vendor program its entry, detect status 0x0a on the next
slot at 0.5 us, and immediately write `+0x100 <- slot | START` ourselves for
that same slot. Outcomes: no error and the event runs -> START is correct and
the fault lies in our entry or its addressing (go to E35); the same error ->
a second START on an armed scheduler faults, so the vendor's START was the
arming and our E31 failure is upstream of the write (go to E36).

**E35 -- which property of the entry makes the fetch fail?** One boot each,
error code read ~50 ns after START; the code is the readout, nothing has to
run. (a) START pointing at the vendor's *previous* slot (status 0x1a, T past).
(b) START at an untouched slot (status 0x18, zeros). (c) our entry with T in
the past. (d) our entry with T = `+0x0ec`+3 but written *after* START.
(e) our entry copied from the vendor's previous one *including* word 0, then
only T patched, written as one 16-byte block. A code that differs between
(a)/(b) and our case names the field the scheduler validates; a code that is
the same for all names an addressing or state cause independent of content.

**E36 -- is it the CPU state?** The only remaining difference between us and
the vendor's ISR is that we hold the CPU mask through the fetch. Fire START
with the CPU mask released but INTCNTL = 0 (vendor cannot program, cannot
assert). Outcomes: fetch succeeds -> the EM path needs something the masked
CPU withholds (then find it: the assist-debug PC registers are a non-halting
trace); same error -> CPU state is exonerated.

**E38 -- writable masks of `+0x2d8` and `+0x02c`** (rung-A style, quiet
machine). `+0x2d8` was written blind in E30 and must not be again until its
mask is known; `+0x02c` is public `CURRENTRXDESCPTR` whose top half is
`ETPTR`, the table base the scheduler fetches from -- read it, resolve it
through the mapping table, and confirm it is the table we write.

Order: E33, E34 (one boot each, cheap), then E37 (decides the branch), then
E35 or E36 by its outcome, E38 alongside.

## State of the L4 question after E50 (2026-09-02)

**Retired.** The whole "getting the error code to discriminate" block above is
answered and closed: E33/E34 (the bits are the fetch's verdict, and never appear
in the vendor's own flow), E35 (no property of the entry discriminates -- not
content, status byte, T, or write order), E36 (CPU/interrupt state exonerated),
E38 (`+0x2d8` mask `0x1e`, `+0x02c` mask `0x8000ffff`, ETPTR = 0 so one fixed
table at EM 0), E39/E40 (no same-value rewrite anywhere in the core arms it),
E48/E49 (slot collision retired; the entry is irrelevant to the error), E50 (no
tail step causes it), and the CORRECTION in `measured-behaviour.md` withdrawing
E45's ordering claim.

**What that leaves, stated exactly.** A START issued with the vendor's software
held off raises `EVT_SCHDL_EMACC_ERROR` within microseconds, for any slot, any
entry or none, any tail or none. Exactly one configuration has ever been
accepted with an event running: E37 -- a START issued *inside the vendor's ISR
window*, after it wrote its entry and before its own START. Every CPU-visible
register and every EM word in that window has been diffed, same-value
rewritten, and replayed in the vendor's own order without reproducing it.

**E51 (built, `experiments/e51`, not yet run).** Bisect from the positive to the
negative rather than hypothesising about the gap. Five variants, one boot each:
(1) E37 reproduction as the control -- if it does not reproduce the boot is
VOID and nothing else may be reported against it; (2) take the CPU mask the
instant `0x0a` is seen, before the START; (3) START our own entry in a distant
slot at the same instant; (4) START 200 us late; (5) trigger on the entry bytes
rather than the status byte. Each outcome names one cause.

Instrument rule carried forward from the E45 correction: **a clean
`0x00000000` is a positive and needs the same scepticism as a negative.** Read
`+0x060` twice -- immediately and again ~20 us later -- and believe only a value
that is clean at both.

**E15 (built, `experiments/e15`, not yet run).** Independent of the above: sweep the
advertising payload across five lengths and find which of `0x0900`/`0x0901`/
`0x0902` scales at ~8 us/byte. That names the PDU on air with no sniffer and
gives the simulator its first measured per-state duration model. "No state
scaled" is a valid result and must be reported as one.

Both are blocked only on hardware: all three Espressif USB-JTAG units left the
bus mid-session.

## L4 closed (2026-09-03)

E53 removed the last false positive (E52's burst was the vendor's own
event). E54 then closed the question: the firmware's status byte is `0x02`,
not the `0x0a` E18 sampled (that is the core's post-fetch mark), and a START
on a `0x02` entry runs a full advertising event with `ERRORTYPESTAT` clean.
See `measured-behaviour.md` E53/E54. The E51 bisection is moot and will not
be re-run.

**Next.** Reproduce E54 arm 1 in `components/blecore` with the blob unlinked,
then bisect the vendor's sequence downward: which of `R/W 0x32C x4`,
`W 0x38C = 0x800`, the two base-time captures and the INTCNTL rewrite are
load-bearing. One removal per arm, null arm included, self-certified.

## E55/E56 recorded under emulation (2026-09-03)

`docs/blob-trace.md`: the vendor's enable-time register sequence (271 writes,
`docs/reference/e55-enable-sequence.txt`) and, by one-parameter-per-build
differentials, where each advertising parameter lands -- the control
structure at EM `0x0400`, the TX descriptor at `0x1400`, the payload at
`0x2400`, the channel map and PDU type bytes, the per-event duration field.
Silicon has confirmed none of it yet; E57 (replay in blecore, blob unlinked)
is the next silicon experiment and the sniffer is needed only from E59.

## E57/E58 (2026-09-03): replay accepted, not launched; model gap found

E57: bringup replay without the vendor controller -> START accepted (`02 ->
0a`, error clean), event never launches. E58: four-way whole-chip diff and a
phase-resolved poll show the blob takes a different init path on silicon
than on the simulator because the model returns `RWBLECONF = 0` (silicon
`0x0f22d0b0`) and zero defaults in the `0x60011000` baseband block. Filed
against the simulator with the measured values. **Next:** once the model answers
those from silicon, re-run `tools/trace/e55_run.py`, regenerate
`experiments/e57/main/e57_table.h`, and repeat E57. The sniffer is still not needed.

## E66/E67 (2026-09-10): the replay launches; the event dies going on air

Arm 10 (silicon table) launched: `02 -> 0a -> 12`, `+0x2cc` through `01xx`,
`05xx` to `0900` (on air, channel 37), then `ERRORTYPESTAT` bit 21 at that
instant, bit 9 ~1 ms later, stuck. Null clean. The tracer was ISR-blind
(`tcontrol.MTE`); fixed and certified, the vendor's per-event sequence and
its exchange memory are on silicon (`docs/reference/e67-silicon-store-trace.txt`).
Replaying everything from silicon (arm 15), the per-event BB `+0x0e0` bit
(13) and the fire-time `+0x2d8` write (17) change nothing. Arm 19's at-rest
diff after the silicon replay was clean. The blob's *loads* (E68) found it:
`+0x2c4/+0x2c8` are the mapping-valid masks (bit per entry), the replay was
installing the vendor's over our mapping, and EM `0x2400` (the TX payload)
was not valid on our machine. **Arm 20 (masks for all our pages): the event
completes -- three channels, no error, entry `0x1a`, and the core keeps
advertising; null clean.** `blecore_em_map()` now sets the masks.

Next: (1) bisect the silicon table down to what the core needs and move the
bringup + per-event sequence into `components/blecore` (L4/L5); (2) **the
sniffer, now** -- the M1 gate is an ADV_IND from the open controller seen
on air.

## E69 (2026-09-10): M1 -- ADV_IND from the open controller received on air

An ESP32-S3 running the vendor stack as a scanner (`experiments/e69`) reports the
C3's packets: ADV_IND, `14:63:93:xx:xx:xx`, payload `E65RUN`, RSSI -47, 23
reports in 20 s while the C3 (arm 22) completes 300/300 events. Next: bisect
the silicon table with E69 as the oracle; move bringup and the per-event
sequence into `components/blecore`; then the HCI-shaped API.

## Plan to the claim (week of 2026-09-11)

The claim: **an open controller advertises on the C3, and the same firmware
advertises on the emulator.** Steps, each with its check:

1. **E70 bisect** -- DONE 2026-09-11: 14 writes (`core.c`), by the on-air
   oracle; the on-chip oracle alone is not enough (E72).
2. **E71 the advertiser as code** -- DONE: `adv.c`, on air (33 reports over
   the replay, 6 over `core.c` alone; rate is the open item).
3. **An HCI-shaped API** -- DONE (E73): `hci.c`, `examples/advertise`, on
   air with `OPENBLE`; the link check needs the `libbtbb` decision.
4. **Emulator parity**: the simulator implements `docs/simulator-model-spec.md`
   items 15-16, the reset values, the `+0x0f8` walk and the `+0x2d8`
   handshake (simulator issue 217); the example app advertises on the simulator and the
   model's sequencer trace matches E69's. Check: the bench in CI.
5. Cleanup and the write-up: the replay table leaves the product path
   (instruments keep it), README/architecture milestone, tag.

Out of scope for the claim: scan responses, connections, the `libbtbb`
link-policy question (recorded), sleep clocks.

## Decision needed: `libbtbb.a` (2026-09-11)

`tools/verify_no_bt_link.sh` fails on every binary that enables the PHY for
BT, including `examples/advertise`. Measured cause (map file, no library
contents opened): `libphy.a(phy_tx_gain.o)` references `bt_txdc_cal`, the
BT transmit DC-offset calibration, defined in `libbtbb.a(bt_bb_v2.o)`; that
member's other symbols are baseband front-end setters (`bt_bb_gain_set`,
`bt_bb_set_rx_sense`, `bt_bb_filter_sel`, ...), and 84 of the 103 baseband
stores in the silicon trace come from its code page. It is shipped inside
the `esp_phy` component next to `libphy.a`. Enabling the PHY for Wi-Fi
instead (arm 28) links it just the same.

Options: (a) treat `libbtbb.a` as part of the PHY, in scope like `libphy.a`
(the controller we replace is `libbtdm_app.a`), and let the
link check allow members pulled in by `libphy.a`; (b) provide our own
`bt_txdc_cal` and the baseband writes from the silicon trace, and measure
what the missing DC calibration costs on air. Recommendation: (a) for the
claim, with (b) on the queue.

Resolved by the README as already written ("Not open, for now: PHY and RF
bring-up ... lives in Espressif's `libphy.a` / `libbtbb.a`"): (a).
`tools/verify_no_bt_link.sh` now allows `libbtbb.a` members that only
`libphy.a` refers to, and CI reads the linker maps (it had been handed ELF
files, which pass vacuously). (b) stays on the queue.

---

## Q-payload — notification payload axis (small vs DLE-251) of the E147+ matrix

The bench-central build has no payload knob; the existing `tput-dle` stage sends 240-byte notifications and the staged reads are small. A separate small-payload and a 251-byte run needs a BENCH_PAYLOAD variable in `tools/bench-central/main/main.c` (a feature, out of scope for E147+). Until then the matrix covers interval x encryption only.
