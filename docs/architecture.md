# How a BLE controller works, and how this one is built

Written for someone who has not worked on Bluetooth silicon before. It explains
what part of the Bluetooth stack this project replaces, how the ESP32-C3's radio
hardware actually works, and why the code is layered the way it is.

If you read one section, read **"The hardware is an event engine"** — almost
every wrong intuition about this chip comes from not knowing that.

---

## 1. Where we sit in the stack

A Bluetooth LE system is split into two halves, with a standard interface
between them:

```
   Application            "tell me when the heart rate changes"
 ──────────────────
   HOST                   GAP · GATT · ATT · L2CAP · Security Manager
 ═══════ HCI ═══════      ← the standard boundary
   CONTROLLER             Link Layer          ←  THIS PROJECT
                          PHY                 ←  out of scope
 ──────────────────
   Radio / antenna
```

**The Host** is the part that already has good open-source implementations:
NimBLE, Zephyr's host, BlueZ. It deals in services, characteristics and
connections-as-abstractions.

**The Controller** is the part that talks to the radio — it decides what goes on
air and exactly when. On almost every chip it is closed firmware. That is what
we are replacing.

**HCI** is the byte protocol between them, standardised by the Bluetooth
specification. NimBLE uses our transport adapter and TrouBLE uses our
`bt-hci` adapter. Both send commands and data to the same controller.

![NimBLE and TrouBLE connect through blecore_nimble and blecore_bthci to the same blecore HCI interface.](assets/host-adapters.svg)

### What we are *not* doing: the PHY

The PHY is the analog front end — the oscillator, mixers, filters and power
amplifier. Before the radio can transmit at all, it must be calibrated: VCO and
PLL setup, DC-offset trim, TX power tables, temperature compensation. That is an
analog problem requiring RF instrumentation, not a digital-register one.

We call Espressif's `esp_phy_enable()` and say so plainly. This is the same
boundary the esp32-open-mac Wi-Fi project holds. Calling a vendor blob's
published API copies none of its code.

---

## 2. What a link layer actually has to do

Seven jobs. Any controller, on any chip, must cover all of them:

| | Job | What it means |
|---|---|---|
| 1 | **State machine** | Standby, Advertising, Scanning, Initiating, Connection — and the legal transitions between them |
| 2 | **Air packet handling** | Access address, PDU header, CRC, data whitening |
| 3 | **Timebase & scheduling** | Deciding *when* the radio turns on, to microsecond accuracy |
| 4 | **ARQ** | Sequence numbers (SN/NESN), retransmitting what wasn't acknowledged |
| 5 | **Channel selection** | Frequency hopping across the 37 data channels |
| 6 | **Encryption** | AES-CCM on the link |
| 7 | **HCI transport** | Talking to the host |

Job 3 is the hard one. BLE is a **time-division** protocol: two devices agree to
wake up at the same instant, exchange packets, and sleep. Miss the instant and
the connection drops. Everything difficult about a controller is a consequence
of that.

---

## 3. The hardware is an event engine

**This is the single most important idea in the project.**

The C3's BLE core is a licensed RivieraWaves RW-BLE block. It is *not* a radio
you poke once per packet. It is an autonomous engine that executes **scheduled
radio events**.

> You never "send a packet." You **describe an event in shared memory**, then
> tell the scheduler *"run slot N at time T."* The hardware wakes the radio at
> exactly that moment, transmits, listens for the reply, checks the CRC, and
> raises an interrupt telling you what happened.

The division of labour:

| The **hardware** does | The **firmware** (us) does |
|---|---|
| keeps the timebase | decides which events to run, and when |
| executes an event at an exact time | fills in the structures describing them |
| access-address match, CRC, whitening | pushes timed slots into the scheduler |
| TX/RX descriptor handling | handles the interrupt and reacts |
| AES | runs the state machine and LLCP |

This explains something that confused this project early on: a register map
alone was never going to be enough. **The registers are a control panel; the
actual work is described in memory structures the hardware reads.**

![Firmware fills a control structure and a scheduler slot in exchange memory. The RW-BLE core reads both and reports whether the event ran.](assets/c3-event-engine.svg)

### The four mechanisms

Everything the firmware does goes through one of these:

```
 1. Register block at 0x60031000    the control panel
 2. Exchange Memory (EM)            shared memory the hardware reads
 3. Control Structure (CS)          "what is this link / event"
 4. sch_prog ring                   "run this event at this time"
    + interrupts                    "here is what happened"
```

**Exchange Memory is page-mapped, not a flat window.** This surprises everyone.
EM is ordinary SRAM, reached through a table of mapping registers inside the
core. An EM offset is resolved through that table to a RAM address — and *the
RAM addresses are allocated per boot while the offset map is fixed in hardware*.
Code that hardcodes a RAM address works on one board, on one boot.

**A Control Structure** is a ~90-byte record describing one link: its access
address, current channel, hop increment, channel map, encryption keys, receive
window widening, and its transmit descriptor ring. There are 8 slots. Slot 0 is
the advertising/scanning/initiating structure.

**The scheduler** is a 16-slot ring. You fill a slot with a start time (in
625 µs units plus a sub-slot offset), a pointer to the CS, a duration and a
priority, then write the slot number with the high bit set to hand it over.
Crucially, **the start time is not in a register — it is in the slot.**

**Interrupts** all arrive on a single CPU line (`ETS_RWBLE_INTR_SOURCE`, source
8). One handler reads a status word and demultiplexes: TX done, RX done, event
end, event skipped, AES complete, three timers, software doorbell.

### One consequence worth internalising early

**The hardware refuses to run a past-due event.** If a programmed start time has
already gone by, the scheduler declares the event unserviceable and raises a
*skip* — it does not run it late. A controller that assumes "late is better than
never" will be wrong about this chip.
On the ESP32-S3 such an entry also blocks every later one until the chip is reset (E238), so
`blecore_conn_late()` and the advertising loop check the time before each event.

Related, and equally counter-intuitive: the link layer programs a connection's
first event exactly one `transmitWindowDelay` (1.25 ms) *before* the window it
advertised on air, and **the radio applies that offset itself**. Treat the
programmed slot start as the anchor and you transmit 1.25 ms early on exactly
one event per connection — which is enough to fail connection establishment
against a compliant peer, intermittently and confusingly.

---

## 4. How the code is layered

Each layer is independently testable, and **nothing below L4 can transmit** —
which means the whole foundation can be built and verified without the radio
ever keying up.

```
 L0  core bring-up     power, clock, verify VERSION           no radio
 L1  EM access         resolve offsets through the map table  no radio
 L2  interrupts        one ISR, demultiplex the status bits   no radio
 L3  timebase          read the clock, handle the handshake   no radio
 ───────────────────────────────────────────────────────────────────
 L4  scheduler         push a slot, handle skip / end         radio wakes
 L5  advertising       fill the adv CS, program events        → M1  (reached 2026-09-11, E73)
```

Each has a pass/fail test, not a judgement call:

| Layer | Test |
|---|---|
| L0 | `VERSION` reads `0x09001b00` with no vendor BT linked |
| L1 | resolve an EM offset and read back a structure the hardware populated |
| L2 | an interrupt fires and our handler identifies which one |
| L3 | the clock advances at the rate `esp_timer` independently says it should |
| L4 | a programmed event completes, and a deliberately past-due one is skipped |
| L5 | a sniffer captures one well-formed `ADV_IND` from our address |

### A note on method: subtract, don't add

For L0 the real question is *what is the minimum sequence that clocks the core?*
The tempting approach — enable one thing, test, enable another — gives a long
run of identical failures carrying no information.

**Start from a state that works and remove pieces one at a time.** Each removal
that still passes is a fact; the first that fails names a requirement. That
turns a search into a bisection, and every step yields information.

---

## 5. Where our knowledge comes from

Four sources, deliberately kept distinct, because provenance decides what we may
do with a fact:

| Source | What it gives | Document |
|---|---|---|
| **Public datasheets** of other RivieraWaves licensees | register offsets, bitfields — the IP core is licensed to several vendors and they document it | `rw-ble-public-map.md`, `rw-ble-registers.md` |
| **Public ESP-IDF headers** | peripheral IDs, interrupt source numbers, power/clock APIs | — |
| **The ESP32-C3 TRM** | address map, clocks, power domains, interrupt matrix — everything *around* the BLE core, which it does not document | `reference/esp32c3/README.md` |
| **Our own measurements** | anything we confirmed on our board. **Outranks everything else.** | `measured-behaviour.md` |
| **Prior measurement on this silicon** | memory architecture, structure layouts, confirmed on hardware | `prior-hypotheses.md` |

No vendor code is copied. See `CONTRIBUTING.md` for where the code comes from.

---

## 6. Glossary

| Term | Meaning |
|---|---|
| **Access address** | 4-byte value identifying a connection. Advertising uses the fixed `0x8E89BED6`; each connection gets its own. |
| **Anchor point** | The reference instant of a connection event. Everything in a connection is timed from it. |
| **ARQ** | Automatic Repeat reQuest — the acknowledge-and-retransmit scheme, driven by two bits, SN and NESN. |
| **CLKN** | The native Bluetooth clock, counting 625 µs slots. |
| **Connection event** | One scheduled wake-up where two connected devices exchange packets. |
| **CS** | Control Structure — the per-link record the hardware reads. |
| **EM** | Exchange Memory — shared memory between firmware and the BLE core. |
| **LLCP** | Link Layer Control Protocol — how two controllers negotiate parameters. |
| **PDU** | Protocol Data Unit — one packet. |
| **Slot** | 625 µs. A *half-slot* is 312.5 µs, the unit most timing is expressed in. |
| **Whitening** | Scrambling the bitstream so it has no long runs, applied by hardware. |
| **WinOffset / WinSize** | The transmit window: how long after a `CONNECT_IND` the first connection event may start, and how wide it is. |
