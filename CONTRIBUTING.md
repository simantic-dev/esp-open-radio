# Contributing

## Clean-room rule — non-negotiable

**Do not decompile or disassemble Espressif's ROM, `libbtdm_app.a`, or any other
vendor binary while working on this repository.** Not with Ghidra, not with
IDA, not with `objdump`, not with a decompiler MCP tool, not "just to check".

This project implements a BLE controller from a **behavioural specification** —
`docs/ble-core-register-map.md` plus the Bluetooth Core Specification — and from
observations of hardware. That separation is what makes the result ours to
license. Reading vendor code while writing the replacement destroys it, and no
amount of after-the-fact rewriting puts it back.

### What you may use

- `docs/ble-core-register-map.md` — register offsets, bitfields, and the
  behaviour each one drives.
- The Bluetooth Core Specification (Vol 6 for the link layer).
- Anything you measure yourself on hardware: register reads, sniffer captures,
  logic-analyser traces, timing.
- Behaviour observed from the outside — what the radio does on air, what a
  register reads back, how long something takes.

### What you may not use

- Decompiler or disassembler output, in any form, from any vendor binary.
- ROM function names, addresses, or internal symbol names as a guide to
  structure. (They appear in the register map as *provenance* — a record of how
  each fact was originally established. They are not an implementation guide,
  and nothing new should be derived from them here.)
- Vendor source that is not published under a licence permitting its use.

### If you think you need the decompiler

You do not. State the question as "what does the hardware do when I write X?"
and answer it by writing X on a devkit and measuring. That answer is worth more
anyway, because it is about silicon rather than about one firmware's opinion of
silicon.
