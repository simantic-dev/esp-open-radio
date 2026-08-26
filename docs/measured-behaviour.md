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

## Experiment: minimal no-BT app boots and prints

**Experiment.** Built `fw/probe` (ESP-IDF v5.4.4, target `esp32c3`), an app that
calls no Bluetooth/Wi-Fi API at all — `app_main()` just `printf()`s a counter
and `vTaskDelay()`s in a loop. Flashed it over USB-Serial-JTAG at
`/dev/cu.usbmodem1201` (VID:PID `303a:1001`) and read the port with a plain
`pyserial` script.

**Observation.** The board enumerates, flashes, and after the port is opened
prints `baseline alive: N`, `N+1`, ... once a second, indefinitely. Repeated
across several flash/reopen cycles with no failure.

**Conclusion.** `MEASURED` — this app is a working, from-scratch (no vendor BT
init) baseline and recovery image. It is committed at `fw/probe/main/main.c`
history and can always be reflashed to get a known-good, enumerating board
back.

## Experiment: does anything respond at 0x60031000?

**Experiment.** Extended the probe app to read a single 32-bit word at
`0x60031000` with `*(volatile uint32_t *)0x60031000`, printing immediately
before and after (with `fflush(stdout)` and a `vTaskDelay` in between, so a
fault would still leave the "about to read" line on the wire) then falling
into an idle loop that keeps re-printing the value it got.

**Observation.** No crash, no reset, no panic output. The idle loop printed
`0x60031000 -> 0x00000000` on every iteration, for as long as it was left
running (multiple runs, several seconds each).

**Conclusion.** `MEASURED` — a plain 32-bit load from `0x60031000` on this
board, in this power/clock state (fresh boot, no Bluetooth/Wi-Fi API called),
completes without a load-access-fault trap and returns `0x00000000`.

## Experiment: sweep 0x60031000-0x6003107c, read-only, twice

**Experiment.** Read all 32 words from `0x60031000` to `0x6003107c` (offsets
`0x00`-`0x7c`, step 4) in a loop, twice per pass with ~1.5 s between passes,
comparing each word to its value from the previous pass and flagging any
change.

**Observation.** Every word at every offset in this range read back as
`0x00000000`, on every pass, across many passes (6+ consecutive passes
captured in one run). No offset ever differed from its previous value — i.e.
nothing here is free-running or counting.

**Conclusion.** `MEASURED` — the entire swept window reads as constant zero,
both across offsets and across time. `INFERRED` — whatever answers reads in
this address range is either an unimplemented/unmapped region that this bus
returns zero for rather than faulting on, or a real register block that is
currently held in reset / clock-gated to constant zero. The sweep alone
cannot distinguish these; see the next experiment.

## Experiment: does enabling the public BT peripheral clocks change the readback?

**Experiment.** Before touching the sweep, called `periph_module_enable()`
(the public function declared in ESP-IDF's `esp_private/periph_ctrl.h`, part
of the public `esp_hw_support` component) on each of `PERIPH_BT_MODULE`,
`PERIPH_WIFI_BT_COMMON_MODULE`, `PERIPH_BT_BASEBAND_MODULE`, and
`PERIPH_BT_LC_MODULE` — the four BT-related entries in the public
`soc/periph_defs.h` `periph_module_t` enum — then re-swept the same
`0x60031000`-`0x6003107c` window repeatedly.

**Observation.** After calling `periph_module_enable()` on all four modules,
the window still read back all zero on every offset, across 5+ passes taken a
couple of seconds apart. (The pre-enable state was not re-captured in this
same run due to a host-side capture-timing miss — see the anomaly below — but
it was independently measured as all-zero in the previous experiment, under
identical reset conditions.)

**Conclusion.** `MEASURED` — enabling these four public, BT-named
`periph_module_enable()` clock gates does not change the readback of
`0x60031000`-`0x6003107c`; it stays all zero either way. `INFERRED` — if this
window is in fact a BLE controller register block, whatever gates it (if
anything does) is not one of these four public `periph_module_t` entries, at
least not sufficient on its own — there may be additional gating (e.g. a PHY
enable, a separate reset deassert, or something not exposed as a named
`periph_module_t` at all) still needed. This is a real open question, not
resolved by this session.

## Sanity check: is the read/print pipeline itself trustworthy?

**Experiment.** In the same run as the previous experiment, alongside the
`0x60031000` read, also read `SYSTEM_DATE_REG` (`0x600c0ffc`,
`DR_REG_SYSTEM_BASE + 0xFFC`, from the public `soc/system_reg.h` header) —a
register with a known non-zero reset value — using the exact same
read/format/print code path.

**Observation.** `SYSTEM_DATE_REG` consistently read back `0x02007150` on
every pass, while `0x60031000` in the same pass, same loop iteration, read
back `0x00000000`.

**Conclusion.** `MEASURED` — the all-zero result at `0x60031000` is not an
artifact of the probe's read/print/format code: the identical code path
correctly returns a non-zero, stable value for a known register at the same
time. Confidence that the zero readback is a genuine property of that address
range, not a tooling bug: high.

## Anomaly: serial capture can miss the first ~1-2s of output after flashing

**Experiment.** None deliberately — noticed while trying to capture the
`0x60031000` sweep's earliest output lines.

**Observation.** A `pyserial` script started immediately after `idf.py flash`
returns (which itself ends with `Hard resetting via RTS pin`) frequently
captured nothing during its first second, then picked up mid-stream at a
non-zero pass/iteration count. Increasing the script's own read window (up to
15 s) did not recover the missing early lines — they were gone, not delayed.
Rerunning the exact same script against the exact same running firmware later
did reliably capture full passes.

**Conclusion.** `INFERRED` — Python interpreter/module-import startup latency
(observed roughly 1-3 s from process launch to the `pyserial` port actually
being open and draining) is enough, combined with the board's fast boot time,
to miss the first several seconds of output after a flash/reset. This is a
bench/tooling property, not a hardware finding, but it materially affects
what "the board printed nothing" can be trusted to mean in this project's
future experiments — a false "silence" from a slow-to-attach capture script
looks identical to genuine absence of output. Mitigation used here: make the
probe app repeat its readings in a loop rather than printing once, so a
late-attaching capture script still sees the data on a later pass.
