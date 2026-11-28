# Adding a role or a chip

Both are measurement projects first and code second. The rule in `CONTRIBUTING.md`
(clean room, no vendor binaries) applies to everything below.

## Where things live

| You want to change | Look at |
|---|---|
| HCI commands and events | `components/blecore/hci.c`, `hci_priv.h` |
| Advertising | `adv.c` |
| Scanning | `scan.c` |
| A connection (events, retransmit, LL procedures, channel selection) | `conn.c` |
| Which activity runs when, RX draining, the controller task | `ctrl.c` |
| Encryption | `crypto.c` |
| Registers and exchange-memory layout | `blecore_regs.h`, `em.c`, `core.c` |
| Clocks, power domains, interrupt wiring | `bringup.c` |
| Host glue | `components/blecore_nimble/` |
| Tests | `tests/host/` (no hardware), `tools/gate.sh` (build, boot in the simulator) |

## Adding a role (for example the central)

Today only the peripheral role exists. A role is a new activity beside advertising and
scanning, plus the HCI commands that start it.

1. **Measure first.** Find out what the hardware does for the new role: run Espressif's
   controller in that role against a sniffer and record what it writes to exchange memory
   (the method behind E156). Put it in `measured-behaviour.md` before writing code.
2. **Add the activity.** A central needs an initiator (scan for the target, send
   CONNECT_IND at the right moment) and master-side connection events (the master sets the
   anchor; the peripheral code follows it). Mirror the structure of `adv.c` and `conn.c`.
3. **Schedule it.** `ctrl.c` runs one activity at a time; a new role needs a mode there.
4. **Add the HCI commands** (`LE Create Connection` and friends) and their events to
   `hci.c`, and declare them in the supported-commands answer so a host only uses what
   exists.
5. **Prove it.** Host tests for the pure logic; a bench run against a stock peripheral;
   `spec_check.py` over a sniffer capture; an E-entry. Do not claim the role until the
   entry exists.

## Adding a chip

1. **Read the core.** Flash a minimal program that brings up the BLE clocks and reads the
   core VERSION (what `bringup.c` does on the C3). Record the chip, silicon revision and
   VERSION in an E-entry. This decides everything below.
   - **Same VERSION and layout as the C3:** a port is mostly bring-up (memory map, clocks,
     power domain, interrupts). The link layer may carry over; the bench decides.
   - **Different:** this is a new measurement campaign. Reuse the method, the tools and the
     HCI layer; plan to rewrite the register code.
2. **Split chip code from link-layer code** the first time a second chip needs it. Move
   `blecore_regs.h`, `em.c` and `bringup.c` behind a per-chip directory and keep the link
   layer chip-neutral. Do this with the second chip in hand, not before.
3. **Build and run the matrix** (7.5, 15, 30 and 50 ms, with and without encryption) with
   the sniffer, and add a row to the table in [`chips.md`](chips.md).
4. **State the revision** of the silicon in every entry. A board is evidence for one
   silicon revision and one core revision.

## Roles and chips we expect people may want

Central role; the ESP32-S3 (same IDF family as the C3, issue #25); the ESP32-S31 (our next
validation target, with Classic and BLE 5); 2M and Coded PHY; extended advertising;
multiple links. Each one starts with a measurement.
