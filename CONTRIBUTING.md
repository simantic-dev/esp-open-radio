# Contributing

## Clean-room rule — non-negotiable

**Do not decompile or disassemble Espressif's ROM, `libbtdm_app.a`, or any other
vendor binary while working on this repository.** Not with Ghidra, not with
IDA, not with `objdump`, not with a decompiler MCP tool, not "just to check".

This project implements a BLE controller from a **behavioural specification** —
public documentation plus our own measurements — never from vendor code. That
separation is what makes the result ours to license. Reading vendor code while
writing the replacement destroys it, and no amount of after-the-fact rewriting
puts it back.

### What you may use

- **Public documentation of the RivieraWaves RW-BLE IP core.** The C3's BLE
  core is licensed IP, and other licensees publish its register map in full.
  See `docs/rw-ble-public-map.md` and `docs/reference/rw-ble/`. This is ordinary
  third-party documentation with no Espressif involvement, and it is the
  preferred source for register layout.
- The ESP32-C3 TRM and any other Espressif *documentation*.
- Public ESP-IDF headers and source — it is Apache-2.0 and published as source.
- The Bluetooth Core Specification (Vol 6 for the link layer).
- Anything you measure yourself on hardware: register reads, sniffer captures,
  logic-analyser traces, timing. `docs/measured-behaviour.md` is that record,
  and it outranks every other source when they disagree.
- Behaviour observed from the outside — what the radio does on air, what a
  register reads back, how long something takes.

### What you may not use

- Decompiler or disassembler output, in any form, from any vendor binary.
- ROM function names, addresses, or internal symbol names as a guide to
  structure.
- Vendor source that is not published under a licence permitting its use.

### Observing the vendor stack: where the line is

Running Espressif's controller and watching what happens is a legitimate and
valuable technique — it is how we establish which hardware is real. But it has
a boundary, and the boundary is about *resolution*.

**Allowed — black-box observation.** Bringing the vendor controller up through
its published API and then observing the *effects*: which memory regions become
live, what a register reads back, what appears on air, how long something takes.
This is the same category as pointing a sniffer at the antenna. The oracle is
the hardware's observable state, not the vendor's code.

**Not allowed — reconstructing the algorithm.** Capturing the ordered sequence of
register writes the blob performs, single-stepping it, or tracing its control
flow. That recovers the vendor's expression by a route other than a decompiler,
and it is a clean-room violation for the same reason a decompiler is.

The test: *would this experiment give the same answer if a completely different
firmware were driving the hardware?* If yes, you are measuring silicon. If the
answer depends on how Espressif's code happens to be written, you are copying it.

### If you think you need the decompiler

You do not. State the question as "what does the hardware do when I write X?"
and answer it by writing X on a devkit and measuring. That answer is worth more
anyway, because it is about silicon rather than about one firmware's opinion of
silicon.
