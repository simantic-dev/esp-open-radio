# ESP32-C3 BLE core: what we have measured ourselves

This document is built **only** from experiments run against a real ESP32-C3 by
this project. Nothing is carried over from any prior reverse-engineering effort,
and nothing here is derived from vendor code, vendor symbols, or a decompiler.

It starts empty. It grows one experiment at a time.

## Why it starts empty

An earlier reverse-engineering effort produced a detailed picture of this
hardware, but that work used a decompiler. Restating its conclusions in
behavioural language would not make them ours — the provenance would still run
through vendor code, and provenance is the whole point of a clean room.

So the register map gets rebuilt from scratch, from measurement. This is slower.
It is also the only version of this document that can be published without a
caveat, and the only one that makes the implementation ours to license.

## The rule for adding to this document

Every entry must record:

1. **The experiment** — what was written, read, or transmitted, precisely enough
   that someone else can repeat it on their own board.
2. **The observation** — what the hardware actually did. Raw values, not
   conclusions.
3. **The conclusion** — what we now believe, and **how confident we are**:
   - `MEASURED` — directly observed, repeatably.
   - `INFERRED` — consistent with observation but not itself demonstrated.
     A hypothesis awaiting a test, never a foundation.
   - `SPEC` — required by the Bluetooth Core Specification; cite the section.

A conclusion with no experiment behind it does not belong here. If an
experiment's result is confusing, record the confusion — a documented anomaly is
worth more than a tidy guess.

## Bench

| Item | Detail |
|---|---|
| Target | One ESP32-C3, USB-Serial-JTAG |
| Air oracle | nRF52840 BLE sniffer |
| Resolve ports by | USB VID:PID — C3 `303a:1001`, sniffer `1915:522a`. **Never** by remembered `usbmodem` numbers; they move between sessions. |

Known bench property: **opening the C3's serial port resets the board.** macOS
asserts DTR/RTS on open regardless of the settings requested beforehand, and the
USB-Serial-JTAG treats that as a chip reset — the chip reports reset cause
`0x15 (USB_UART_CHIP_RESET)`. Every serial run therefore observes a fresh boot,
never the state the board was already in. The sniffer is the only
non-perturbing observer available on this bench.

## Method notes

- **Print, never halt.** Halting the core changes the timing being measured.
  Read into RAM now, print later.
- **Sample transients on a timer**, not at whatever callback is convenient — a
  callback usually fires after the value of interest has been overwritten.
- **Encode the expected value in the probe** and print a match flag. An
  impossible number is a louder signal than a merely surprising one.
- **Design the cheapest experiment that could prove you wrong**, and run it
  before building instrumentation. Instrumentation built to confirm a hypothesis
  usually succeeds at confirming it.

---

# Findings

*(none yet)*
