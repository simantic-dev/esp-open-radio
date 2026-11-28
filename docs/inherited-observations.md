# Inherited observations — pending re-verification

Observations carried over from an earlier reverse-engineering effort on the same
hardware, **admitted under a tiered policy** (see below).

> **Nothing in this file is a finding of this project.** These are prior
> observations we believe to be true and intend to re-measure ourselves. When we
> confirm one on our own board, it moves to `measured-behaviour.md` with our
> experiment behind it and is deleted from here. Implementation may be *guided*
> by this file; it may not cite it as authority.

## The tiered policy

The prior effort used a decompiler. Its output is not uniformly contaminated —
facts about how hardware behaves are not anyone's copyrightable expression, and
a recording of a radio transmission is not a copy of code. What follows are the
tiers and what we do with each.

| Tier | What | Policy |
|---|---|---|
| **1** | **On-air observations** — sniffer captures of radio emissions. Anyone with a sniffer can capture the same thing; no code involved. | **Admitted.** Re-verify when cheap. |
| **2** | **Direct hardware measurements** — values read from a running board, rates, growth patterns. Facts about a device. | **Admitted.** Re-verify before promoting. |
| **3** | **Structure layouts and register addresses** — where to look. The decompiler is what pointed at the offset, but the offset was then **confirmed by measurement on silicon**. | **Admitted.** Recorded in `inherited-hardware-map.md`. Re-verify before promoting. |
| **4** | Function bodies, algorithms as the vendor expressed them, ROM addresses, symbol names. | **Banned.** Not recorded anywhere. |

This follows standard clean-room practice: a specification may carry *facts*
learned from studying a system; it may not carry *expression*.

## Why Tier 3 is admitted

A decompiler pointing at an offset does not make the hardware at that offset
Espressif's property. Where a pointer was followed by a **measurement on the
running chip**, what we hold is a corroborated fact about silicon — and facts
are exactly what the specification side of a clean room exists to carry across.
The algorithm we build on top of those facts is then **ours, derived from
observed silicon behaviour**, not a transcription of anyone's code.

The line is *fact vs. expression*, not *how the fact was first noticed*:

- **Admitted:** where a register is, what it does, what a field means, how the
  hardware responds. All of it describes the chip.
- **Banned:** function bodies, control flow as the vendor wrote it, symbol
  names, ROM addresses. All of it describes one firmware's *opinion* of the
  chip, which is both protected and less useful than the chip.

Unchanged: **we do not operate a decompiler.** That is a rule about our own
conduct, and it was never a claim that facts already established are unusable.

---

# Tier 1 — on-air observations

Captured with an external BLE sniffer (single clock, ~1 µs packet-start
timestamps) watching two commercial-firmware C3s. These are recordings of public
radio emissions.

## T1.1 — Transmit window: size

`WinSize` was **2** (2.5 ms, 8 half-slots) on all 14 establishments observed.
Confirmed three times independently across separate capture sessions.

## T1.2 — Transmit window: the master transmits inside the window it advertised

Across 14 establishments, end to end:

```
first master TX − CONNECT_IND end = (1 + WinOffset)*1.25 ms + [698 .. 2172] µs
                                     \___ window start __/    \_ inside the _/
                                                                [0, 2500] µs
                                                                window, 14/14
```

**14/14 transmissions landed inside the advertised window.** The in-window
offset does **not** track WinOffset, and aims at neither the window start nor
its centre — it jitters **+2.2 .. +7.0 half-slots** after window start.

*Why this matters:* a spec-compliant peer may not accept a transmission that
arrives before the window opens, so a controller that transmits early will fail
to establish connections against commercial peers, intermittently and
confusingly.

## T1.3 — WinOffset varies per connection

Measured ranges across separate capture sessions: **4 .. 34**, and **13 .. 38**,
and in a five-sample set: **3, 15, 18, 25, 39**.

A real initiator emits a different WinOffset for each connection. A controller
emitting a constant (especially 0) is outside the distribution real hardware
produces.

## T1.4 — A full CONNECT_IND, as transmitted

One captured example, all parameters as seen on air:

```
WinSize=2  WinOffset=30  Interval=40  Timeout=256  HopSca=0x0E
```

## T1.5 — Multiple PDU pairs per connection event

Counted one row per PDU actually transmitted, across 11 connections,
522 connection events, 1596 PDUs, all at `conn_itvl=40` (50 ms):

| PDUs in one connection event | count |
|---|---|
| 1 (sniffer miss) | 9 |
| 2 — one PDU pair | 253 |
| 3 | 1 |
| 4 — two pairs | 239 |
| 6 — three pairs | 19 |
| 8 — four pairs | 1 |
| **events carrying ≥2 pairs** | **259 / 522 (49.6 %)** |

**Roughly half of all connection events carry more than one exchange.** A
controller doing one pair per event burns about twice the wake-ups for the same
work — this is a power characteristic, not only a throughput one.

## T1.6 — What continuation actually buys (a correction to an intuitive guess)

**Not** request-and-response in the same event. Of **233 ATT requests captured,
zero** were answered in the event that carried them — the responder must receive
and process first, so the reply always lands in a later event.

What is packed is **consecutive PDUs from the same sender**. The most repeatable
instance, seen on **8 of 11** captured connections, always in this order:

```
event N:  [WriteRsp] [Notify]      both peripheral -> central, same event
```

Also observed: `[FindInfoReq][FindInfoReq]`, `[FindInfoRsp][FindInfoRsp]`,
`[Notify][ReadReq]`.

*Consequence:* a controller restricted to one pair per event cannot emit
`WriteRsp` and `Notify` in the same event, so it splits them and delivers them
in the opposite order from real hardware. That ordering difference is visible to
applications.

## T1.7 — Establishment reliability of commercial firmware

Over a 90-second capture of repeated connect/disconnect cycles:

```
Connection established   18
Flow complete            18
Disconnect               18
```

**18/18.** Real hardware does not fail to establish intermittently. Any
intermittency we see in our own controller is ours, not the environment's.

## T1.8 — A negative result worth keeping

In one session all 8598 captured packets were on advertising channels only — no
connection ever formed. Cause was a peer mismatch (the peripheral had drifted to
advertising a different service UUID), **not** a controller fault. The capture
diagnosed it in one line.

*Method note:* check what the peer is actually advertising before trusting a
null result.

---

# Tier 2 — direct hardware measurements

Values read from running boards. Where a measurement required knowing an address
to read, **the address itself is Tier 3** — it appears in `experiment-queue.md`
as something to establish, and the value below is what we expect to find, not
something we assert.

## T2.1 — The BT clock is per-chip and free-running

Two boards in the same connection read **785** and **800** for their own clock.
The clock counts from each radio's own initialisation.

*Consequence for implementation and for testing:* nothing that compares absolute
clock values across two devices can work. Only within-node deltas, and values
carried on air, are comparable.

## T2.2 — Receive-window widening grows and collapses

A per-connection field was observed to track, on a peripheral, across
consecutive events where nothing was heard:

```
peripheral   1337   1387   1437   ...   then 97
central      30 (constant)
```

It grows by **exactly 50 per event that goes unheard**, and **collapses the
moment a packet is received** and timing re-syncs. A central, being the timing
reference, never widens.

**Unit derivation:** 500 ppm combined sleep-clock accuracy over a 50 ms interval
is 25 µs of accumulated uncertainty per event. 50 units = 25 µs, therefore
**one unit is half a microsecond**. *(Inference, consistent with every
observation, not independently demonstrated.)*

## T2.3 — Skipped-versus-late: hardware does not run a past-due event

Sampled on a peripheral at 200 µs resolution through an establishment window,
consistent across 20 peripheral and 21 central cycles:

```
clk=1366  anchor=1422  lead=+56   event not yet run
clk=1424  anchor=1423  lead=-1    sync point moved forward
clk=1425  anchor=1423  lead=-2    clock now PAST the anchor
clk=1426  anchor=1583  lead=+157  event skipped; anchor advanced one interval
```

When a programmed event's start time falls at or behind the current clock, the
hardware **declares it unserviceable and raises a skip indication** rather than
running it late. The trigger is a scheduling deadline, not a radio conflict — no
overlapping event is required, and a lead-time check confirmed every event
programs with healthy positive lead.

## T2.4 — The first connection event is always skipped, and that is normal

Measured at establishment, both roles, **28/28 connections**:

```
anchor − sync == interval − 2      (constant, while WinOffset swings 12..152)
event-increment == 1
```

The window anchor is cancelled exactly once and the anchor lands on the periodic
grid. **No arithmetic is needed to force this** — program the window anchor, let
the skip happen, and the result is correct.

## T2.5 — Establishment completes inside one connection event

At the moment the connection becomes visible to the host:

```
central     event counter = 1
peripheral  event counter = 1
```

Commercial firmware completes both chained control procedures within connection
event 1. (A controller needing 4 events for the same work is doing one exchange
per event — see T1.5.)

## T2.6 — Reference timing values are not slot-aligned

An establishment reference value was checked for slot alignment. Four samples
suggested it was aligned; ten samples gave `mod 4 = 0,0,1,3,3,1,1,1,3,1`.

**Do not add an alignment step.** This is recorded specifically because the
small-sample result was convincing and wrong.

---

# What is deliberately absent

- **All Tier 3 material** — structure layouts, field offsets, register
  addresses. These are in `experiment-queue.md` as experiments, never as facts.
- **All Tier 4 material** — no function bodies, algorithms, ROM addresses or
  symbol names appear anywhere in this repository.
- **PHY behaviour** — out of scope for this project entirely. See "What open means" in `docs/status.md`.
