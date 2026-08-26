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

## Correction: `0x60031000` is not documented as anything, not even "reserved between named blocks"

Before the experiments below, re-checked the public ESP-IDF register headers
(`components/soc/esp32c3/register/soc/reg_base.h`) plus the public ESP32-C3
TRM (fetched from `documentation.espressif.com`, Table 3.3-3 "Module/
Peripheral Address Mapping"). Neither names anything at `0x60031000`. The
TRM's own table marks the whole span `0x6002E000`-`0x60039FFF` "Reserved",
and the nearest publicly *named* radio-adjacent blocks are `DR_REG_FE2_BASE
0x60005000`, `DR_REG_FE_BASE 0x60006000`, `DR_REG_NRX_BASE 0x6001CC00`,
`DR_REG_BB_BASE 0x6001D000` — all some distance away. **We do not know that
`0x60031000` is a Bluetooth block; it could be Wi-Fi, BT, or genuinely
nothing.** Everything below treats that as open, not assumed. (Full TRM text
consulted only for this public address-map table; no vendor binary or
decompiler involved — see `SPEC` citations below.)

## Experiment: does an address the TRM itself calls "Reserved" actually fault?

**Experiment.** `fw/control`: in a loop, read `SYSTEM_DATE_REG` (sanity),
`0x60031000` (our original suspect, TRM "Reserved" `0x6002E000`-`0x60039FFF`),
three addresses from a *second*, much larger TRM "Reserved" gap
(`0x60044000`-`0x600BFFFF`, TRM Table 3.3-3): `0x60050000`, `0x60080000`,
`0x600b0000`; then two addresses with no window at all in the TRM's address
map (Figure 3.2-1 / §3.3.1): `0x20000000` and `0x80000000`.

**Observation.** `SYSTEM_DATE_REG` read `0x02007150` throughout, as before.
`0x60031000`, all three addresses in the second "Reserved" gap, and
`0x20000000` all read `0x00000000` with no fault, repeatably. `0x80000000`
**faulted** on first read:
```
Guru Meditation Error: Core 0 panic'ed (Load access fault). Exception was unhandled.
MCAUSE: 0x00000005  MTVAL: 0x80000000
```
(MCAUSE 5 = Load access fault, per the standard RISC-V privileged spec
`SPEC`.) The board rebooted cleanly afterward and resumed passing.

**Conclusion.** `MEASURED` — this SoC's bus fabric *can* and *does* fault on
some addresses (`0x80000000`), so faulting is possible here and a no-fault
result is not vacuous in general. But `0x60031000`, a second TRM "Reserved"
gap, and even `0x20000000` (outside any documented window whatsoever) all
read zero with no fault. `INFERRED` — the crossbar's decode range is broad
(at least covering low addresses through `0x60031000` and beyond, but ending
somewhere before `0x80000000`); *within* that broad range, "read zero, no
fault" is the generic answer for an unanswered bus transaction, used
identically for real "Reserved" gaps and for addresses with no documented
meaning at all. **This retires the original hypothesis that "0x60031000
doesn't fault" is evidence a block is decoded there** — it isn't; nothing
in this broad range faults except addresses entirely outside the crossbar.

## Experiment: coarse peripheral-space survey (0x60000000-0x6004FFFF, 0x600C0000-0x600CFFFF)

Reused the sim lane's own `components/regprobe/` harness (copied verbatim
from `$HOME/dev/simantic/.worktrees/openble-sim-b2/components/regprobe/`
— our own tooling, not RE output) into `fw/survey-baseline/components/regprobe/`,
`fw/survey-powerdomain/...`, `fw/survey-phy/...`. It reads a fixed address
list at boot, and if a read faults, the panic-triggered reboot is detected
via `esp_reset_reason() == ESP_RST_PANIC` plus state kept in RTC no-init
memory, so it resumes with the next address instead of looping forever on
the fault. **This confirms, for the first time on real hardware, the
fault-survive-and-resume path the sim lane flagged as unvalidated under sim**
(sim hangs after the fault rather than completing the reboot) — see below.

**Experiment.** Generated a 96-entry address list: one word (page offset 0)
per 4 KB page across `0x60000000`-`0x6004FFFF` (80 pages) and
`0x600C0000`-`0x600CFFFF` (16 pages). Ran it with no Bluetooth/Wi-Fi API
called at all (`fw/survey-baseline`).

**Observation.** All 96 reads completed with `FAULT count = 0` across 7
repeated passes in one capture — nothing in this whole span faults at page
granularity. 20 of the 96 pages read non-zero. Cross-referencing against the
TRM's Table 3.3-3 and the public `reg_base.h`:

- **Live pages that match a named, TRM-tabulated block** (sanity check that
  survey methodology is sound): `0x60000000` (UART0), `0x60008000`
  (RTCCNTL/"Low-Power Management"), `0x60009000` (IO MUX), `0x60010000`
  (UART1), `0x6001f000`/`0x60020000` (Timer Group 0/1), `0x60023000`
  (System Timer), `0x60026000` (SYSCON), `0x6002b000` (TWAI), `0x60040000`
  (ADC), `0x60043000` (USB Serial/JTAG — unsurprising, that's our own
  console), `0x600c0000` (System Registers), `0x600ce000` (Assist Debug).
- **Live pages absent from the TRM's Table 3.3-3 but named in the public
  `reg_base.h` header** (the TRM table under-documents its own headers):
  `0x6000e000` (`DR_REG_RTC_I2C_BASE`, inside a span Table 3.3-3 calls
  "Reserved" `0x6000A000`-`0x6000FFFF`), `0x600c4000`/`0x600c5000`
  (`DR_REG_EXTMEM_BASE`/`DR_REG_MMU_TABLE`, inside a span the table calls
  "Reserved" `0x600C4000`-`0x600CBFFF`).
- **Live pages with no name anywhere in the public headers or TRM table** —
  the actual undocumented-block leads: **`0x60035000`** (inside the same
  "Reserved" `0x6002E000`-`0x60039FFF` gap as our original `0x60031000`
  target — see next experiment), `0x60042000` (between ADC and USB
  Serial/JTAG), `0x600c6000` and `0x600c7000` (next to the EXTMEM/MMU pages).

`0x60031000` itself: still `0x00000000`.

**Conclusion.** `MEASURED`, high confidence in the method (named blocks
correctly identified as live). `INFERRED` — `0x60035000`, `0x60042000`,
`0x600c6000`/`0x600c7000` are genuine undocumented live hardware, not noise;
`0x60031000` remains dead at this coarse granularity too.

## Experiment: is 0x60035000 a free-running counter, and what shape is the block around it?

**Experiment.** `fw/survey-fine`: 192-entry list, 0x100-byte granularity
across the whole `0x6002E000`-`0x60039FFF` gap (still baseline state, no
bring-up). Then `fw/counter-check`: back-to-back timestamped reads of
`0x60035000` alone; back-to-back timestamped reads of `0x60035000`,
`0x60035400`, `0x60035800`, `0x60035c00`; full word-granularity (4-byte)
sweeps of `0x60034FE0`-`0x60035040` and `0x600353E0`-`0x60035440`.

**Observation.**
- Fine sweep: non-zero values appear at exactly `0x60035000`, `0x60035400`,
  `0x60035800`, `0x60035c00` — i.e. every `0x400` (1024) bytes, 4 instances,
  nothing before `0x60035000` or after `0x60035c00`+`0x3ff` in this gap.
  0 faults across 5 passes.
- Same-address repeated reads of `0x60035000`, with `esp_timer_get_time()`
  timestamps in the same line: e.g. `t=6682019us -> 0x00696903`,
  `t=6682151us -> 0x00696987` (Δt=132us, Δvalue=132), `t=6682283us ->
  0x00696a0b` (Δt=132us, Δvalue=132), `t=6685976us -> 0x00697879`
  (Δt=3693us, Δvalue=3694). The value tracks elapsed wall-clock time 1:1,
  within ±1 count.
- The four "alias" addresses, each read once per pass at a different real
  timestamp, each carried a value consistent with that read's own
  timestamp on the same 1-count-per-microsecond scale (not four independent
  values, and not four copies of one snapshot — each is what a live,
  running 1 MHz counter would read at the moment of that specific read).
- Word-level sweep around each block base showed identical structure at
  both `+0x000` (the counter) and `+0x400` (repeat): non-zero, apparently
  static (same across passes, not advancing with time) words at offsets
  `+0x024` (`0x024e01ff`), `+0x028` (`0xb0000000`), `+0x02c` (`0x00000002`),
  `+0x030` (`0x00000064`), `+0x03c` (`0x00000064`), and `+0x3f8` (last word
  of the 1 KB block, `0x02001141`); everything else in each 1 KB block read
  zero.

**Conclusion.** `MEASURED` — a free-running counter, incrementing at
1 count per microsecond within measurement error, sits at `0x60035000`; the
same counter (or four independent, synchronized ones) recurs at `0x60035400`,
`0x60035800`, `0x60035c00` — a repeating, 4-instance, 1 KB-per-instance
structure with a small set of static, non-zero configuration-looking fields
at fixed offsets in each instance. This is genuine, previously undocumented,
*already running at boot with no Bluetooth/Wi-Fi API called at all* hardware,
sitting inside the same "Reserved" TRM gap as `0x60031000`, about 16 KB away
from it. `INFERRED` — the 1 MHz rate and "already running before any
bring-up" property are consistent with a general-purpose or radio-scheduling
timebase (plausibly used to timestamp radio events for MAC/link-layer
scheduling), but this session found no direct evidence tying it specifically
to Bluetooth vs. Wi-Fi vs. something unrelated — recorded as a lead, not a
conclusion.

## Experiment: power domain, not just clock gates

Per the ESP32-C3 TRM (§9, Table for `RTC_CNTL_DIG_PWC_REG`, register
0x0088 of `RTCCNTL`, `SPEC`): the digital "wireless" block sits behind
`RTC_CNTL_WIFI_FORCE_PD`/`RTC_CNTL_WIFI_FORCE_PU` bits (documented in TRM
prose as controlling "wireless" power) in a register `periph_module_enable()`
never touches. The public `soc/rtc_cntl_reg.h` header additionally defines
`RTC_CNTL_BT_FORCE_PD`/`PU` bits at the same register — present in the
auto-generated header but **not** mentioned anywhere in the TRM's low-power
chapter prose, which only ever talks about a single, undifferentiated
"wireless" switch. The sanctioned public API for this is
`esp_wifi_bt_power_domain_on()`, declared in the public
`esp_phy/include/esp_phy_init.h` (part of the public `esp_phy` component
headers, same tier as `periph_module_enable()`). Its implementation in the
public, Apache-2.0-licensed `esp_phy/src/phy_init.c` (read directly — this
is Espressif's own published open-source component, not a decompiled
binary; distinct from the forbidden `libphy.a`/`libbtdm_app.a` blobs) shows
that on ESP32-C3 (`SOC_PM_SUPPORT_WIFI_PD=1`, `SOC_PM_MODEM_PD_BY_SW=1`) it
clears only `RTC_CNTL_WIFI_FORCE_PD` and calls an internal
`wifi_bt_common_module_enable()`; it does not touch the header-only
`BT_FORCE_PD`/`PU` bits.

**Experiment.** `fw/powerdomain`: read `RTC_CNTL_DIG_PWC_REG` (raw, plus
each force bit decoded) and the `0x60031000`-`0x6003107c` window, before and
after calling `esp_wifi_bt_power_domain_on()`. Then `fw/survey-powerdomain`:
the same 96-page coarse survey as above, but after calling
`esp_wifi_bt_power_domain_on()` first.

**Observation.** `RTC_CNTL_DIG_PWC_REG` read `0x00000800` after the call —
`WIFI_FORCE_PU=0`, `WIFI_FORCE_PD=0`, `BT_FORCE_PU=0`, `BT_FORCE_PD=1` (the
"before" value was not captured due to the capture-timing anomaly above, but
independently the register defaults to `WIFI_FORCE_PU=1`/`BT_FORCE_PU=1` at
reset per the public header's documented reset values, so something changes
these bits during normal system boot before our own code even runs). The
`0x60031000`-`0x6003107c` window stayed all-zero, all 32 words, across 5+
passes. Diffing the 96-page coarse survey against the baseline survey, 8
pages changed from `0x00000000` to non-zero (or changed value):
`0x60006000` (`0→0x06828040`, this is publicly-named `DR_REG_FE_BASE`, RF
front-end), `0x6001c000` (`0→0x00008826`, the page containing publicly-named
`DR_REG_NRX_BASE 0x6001CC00`, narrowband RX), `0x6001d000`
(`0→0x07e08001`, publicly-named `DR_REG_BB_BASE`, baseband), **`0x60034000`
(`0→0xff10b3e7`, undocumented, immediately below the `0x60035000` counter
block found above)**, plus `0x60035000`, `0x60043000`, `0x600c6000`,
`0x600c7000` changing value (all already non-zero at baseline; consistent
with the running counter and other already-live registers simply having
advanced/changed by this point). `0x60031000` did not appear in this diff —
it was zero before and after.

**Conclusion.** `MEASURED` — `esp_wifi_bt_power_domain_on()` wakes up
real, publicly-named radio hardware (`FE`, `NRX`, `BB` pages), which is a
strong sanity check that this call does something genuine on this board, not
a no-op. It also wakes up the previously-dead, undocumented `0x60034000`
page — a second lead, immediately adjacent to the `0x60035000` counter
block, both inside the same "Reserved" gap that contains `0x60031000`.
`0x60031000` itself remains dead. `SPEC`-tagged: `RTC_CNTL_DIG_PWC_REG`
layout and the "wireless" switch description are from the TRM directly.
`INFERRED`: the header-only `BT_FORCE_PD`/`PU` bits are either vestigial on
this chip (a single shared radio power domain, not independently-switchable
Wi-Fi/BT domains, matching this SoC being single-radio) or controlled by
some other path this session didn't exercise — not resolved.

## Experiment: esp_phy_enable(PHY_MODEM_BT)

`esp_phy_enable()` is this project's sanctioned PHY/RF boundary call (see
`README.md`, "What 'open' means here, precisely" — PHY/RF bring-up is out of
scope for the clean-room controller itself, and calling the vendor's
published API for it is explicitly not a clean-room violation).

**Experiment.** `fw/survey-phy`: the same 96-page coarse survey, after
`esp_wifi_bt_power_domain_on()` **and** `esp_phy_enable(PHY_MODEM_BT)`.
`fw/fine-bringup`: word-granularity sweep of `0x60034000`-`0x600340ff` (the
new lead from the previous experiment) and a full recheck of the original
`0x60031000`-`0x6003107c` window, both before and after
`esp_wifi_bt_power_domain_on()` + `esp_phy_enable(PHY_MODEM_BT)`.

**Observation.** `esp_phy_enable(PHY_MODEM_BT)` returned without crashing;
no probe faults (`FAULT count = 0` across 7 passes). Diffing the coarse
survey against the post-power-domain-only survey: 11 pages changed value
further, all a strict superset/continuation of the previous diff's pages
(`0x60006000` FE, `0x60008000` RTCCNTL, `0x6000e000` RTC I2C, `0x6001d000`
BB, `0x60023000` System Timer, `0x60034000`, `0x60035000`, `0x60042000`,
`0x60043000`, `0x600c6000`, `0x600c7000` — no *new* pages went from zero to
non-zero at this coarse granularity; PHY enable perturbs already-live
registers rather than waking new ones, at page-offset-0 granularity).
`0x60031000` did not appear in either diff. The fine word-sweep of
`0x60034000`-`0x600340ff` (all 64 words) showed **every single word
different from every other word**, high-entropy-looking 32-bit values with
no repeating pattern, no counter-like relationship to elapsed time (unlike
`0x60035000`), and no static/constant words anywhere in the page — the
entire page looks like noise. The explicit `0x60031000`-`0x6003107c`
word-by-word recheck, after both `esp_wifi_bt_power_domain_on()` and
`esp_phy_enable(PHY_MODEM_BT)`, still read all 32 words as `0x00000000`,
across 5 passes.

**Conclusion.** `MEASURED` — `0x60031000` stays dead through every bring-up
step this session tried (clock gates, power domain, PHY enable), at both
page and word granularity, before and after. This is now a solid negative
result for that specific address. `MEASURED` — `0x60034000` is populated
with genuinely different data on every word, contrasting with `0x60035000`'s
clean 1 MHz counter signature. `INFERRED` — the all-different, no-pattern
character of `0x60034000` is consistent with raw RF/ADC-derived samples or
noise (the public `esp_random()` implementation, in
`esp_hw_support/hw_random.c`, documents that ESP32-C3's actual named RNG
register, `WDEV_RND_REG` at the *different*, already-public address
`0x600260b0`, draws "extra entropy from a hardware randomness source...
provided WiFi or BT are enabled" — so a second, RF-derived noise-like
source elsewhere on the chip, gated by the same bring-up, would not be
architecturally surprising) — but this is a hypothesis, not confirmed. Not
resolved this session: what `0x60034000` actually is.

## Summary: where things stand after this session

- `0x60031000` (the original guess): dead — reads `0x00000000` — in every
  state tried (baseline, clock-gated, power-domain-on, PHY-enabled), at
  both page and full-word granularity. `MEASURED`, high confidence.
- `0x60035000`-`0x60035fff`: a real, previously undocumented, 4×1KB
  repeating structure containing at least one free-running ~1MHz counter
  per instance, already running before any bring-up call. `MEASURED`.
- `0x60034000`-`0x60034fff`: dead at baseline, alive with noise-like,
  every-word-different data once `esp_wifi_bt_power_domain_on()` is called
  (and further perturbed by `esp_phy_enable()`). `MEASURED` that it wakes
  up with bring-up; `INFERRED`, not confirmed, that it's RF-noise-derived.
- `0x60042000`, `0x600c6000`, `0x600c7000`: undocumented, live at baseline
  already, not yet fine-swept or characterized. Flagged as leads for next
  session.
- Correction to the sim lane's open question: the panic-print-reboot
  mechanism `components/regprobe/` depends on
  (`CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT`) is now `MEASURED` on real
  hardware — `fw/control`'s read of `0x80000000` faulted, printed the Guru
  Meditation dump, and the board rebooted cleanly and resumed running.
  However, **regprobe's own RTC-noinit resume logic was never actually
  exercised this session** — every address in every `regprobe`-based survey
  list (baseline, power-domain, PHY) came back `FAULT count = 0`, so the
  "detect a mid-list panic and resume with the next entry" path specifically
  is still unvalidated on hardware. Left for next session: include a
  deliberately-faulting address (e.g. `0x80000000`) in a `regprobe` list and
  confirm it reports `FAULT` and resumes rather than looping.
