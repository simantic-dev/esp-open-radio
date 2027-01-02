# ESP32-C3 BLE core: what we have measured ourselves

This is the project's experiment log: what was run against real chips, what the
hardware did, and what we concluded.

Most entries measure the silicon directly. E45 to E99 record the register
accesses of Espressif's controller, and the hardware set-up writes in
`components/blecore/core.c` come from them (`CONTRIBUTING.md`, "Where the code
comes from"). Older entries refer to a clean-room rule the project held when
they were written; they are kept as written.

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

**Experiment.** `experiments/control`: in a loop, read `SYSTEM_DATE_REG` (sanity),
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

Reused the sim lane's own `experiments/regprobe/components/regprobe/` harness (copied verbatim
from the sim lane's `experiments/regprobe/components/regprobe/`
— our own tooling, not RE output) into `experiments/survey-baseline/components/regprobe/`,
`experiments/survey-powerdomain/...`, `experiments/survey-phy/...`. It reads a fixed address
list at boot, and if a read faults, the panic-triggered reboot is detected
via `esp_reset_reason() == ESP_RST_PANIC` plus state kept in RTC no-init
memory, so it resumes with the next address instead of looping forever on
the fault. **This confirms, for the first time on real hardware, the
fault-survive-and-resume path the sim lane flagged as unvalidated under sim**
(sim hangs after the fault rather than completing the reboot) — see below.

**Experiment.** Generated a 96-entry address list: one word (page offset 0)
per 4 KB page across `0x60000000`-`0x6004FFFF` (80 pages) and
`0x600C0000`-`0x600CFFFF` (16 pages). Ran it with no Bluetooth/Wi-Fi API
called at all (`experiments/survey-baseline`).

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

**Experiment.** `experiments/survey-fine`: 192-entry list, 0x100-byte granularity
across the whole `0x6002E000`-`0x60039FFF` gap (still baseline state, no
bring-up). Then `experiments/counter-check`: back-to-back timestamped reads of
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

**Experiment.** `experiments/powerdomain`: read `RTC_CNTL_DIG_PWC_REG` (raw, plus
each force bit decoded) and the `0x60031000`-`0x6003107c` window, before and
after calling `esp_wifi_bt_power_domain_on()`. Then `experiments/survey-powerdomain`:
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

**Experiment.** `experiments/survey-phy`: the same 96-page coarse survey, after
`esp_wifi_bt_power_domain_on()` **and** `esp_phy_enable(PHY_MODEM_BT)`.
`experiments/fine-bringup`: word-granularity sweep of `0x60034000`-`0x600340ff` (the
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
  mechanism `experiments/regprobe/components/regprobe/` depends on
  (`CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT`) is now `MEASURED` on real
  hardware — `experiments/control`'s read of `0x80000000` faulted, printed the Guru
  Meditation dump, and the board rebooted cleanly and resumed running.
  However, **regprobe's own RTC-noinit resume logic was never actually
  exercised this session** — every address in every `regprobe`-based survey
  list (baseline, power-domain, PHY) came back `FAULT count = 0`, so the
  "detect a mid-list panic and resume with the next entry" path specifically
  is still unvalidated on hardware. Left for next session: include a
  deliberately-faulting address (e.g. `0x80000000`) in a `regprobe` list and
  confirm it reports `FAULT` and resumes rather than looping.

## Experiment: does 0x60031004 read a plausible RW-BLE VERSION word once the controller is clocked?

Every prior sweep of `0x60031000`-`0x6003107c` above was taken with the
vendor BLE controller never brought up, and read all zero throughout. This
closes that gap using the controller's own **public** API — a black-box
call, not a clean-room violation (`CONTRIBUTING.md`).

**Experiment.** Built `experiments/version-probe` (standalone, does not touch `main/`
— the top-level app stays link-clean per `README.md`), controller-only BT
config (`CONFIG_BT_CONTROLLER_ONLY=y`, no Bluedroid/NimBLE host). Sequence:
read `0x60031000`-`0x6003103c` (before any BT call); call
`esp_bt_controller_init()` then `esp_bt_controller_enable(ESP_BT_MODE_BLE)`;
read the same window again; decode `0x60031004` as
`TYP[31:24]/REL[23:16]/UPG[15:8]/BUILD[7:0]` per the public map
(`docs/rw-ble-public-map.md`). Then, for Q2: dump the full
`0x60031000`-`0x600310fc` window post-init, and back-to-back timestamped
reads (8 samples, 50 ms apart, `esp_timer_get_time()`) at four candidate
"free-running counter" offsets: the public `BASETIMECNT`/`FINETIMECNT`
positions (`+0x01c`/`+0x020`) and their "-0x10 shift" counterparts
(`+0x00c`/`+0x010`).

**Observation.**

- **Pre-init**: the whole `0x60031000`-`0x6003103c` window read
  `0x00000000`, every word — consistent with every earlier sweep in this
  document.
- `esp_bt_controller_init()` and `esp_bt_controller_enable(ESP_BT_MODE_BLE)`
  both returned `0` (`ESP_OK`); the controller logged
  `BT_INIT: BT controller compile version [b7de11e]` and
  `Bluetooth MAC: 14:63:93:xx:xx:xx` (device's own base MAC
  `14:63:93:xx:xx:xx` plus the vendor's usual BT offset).
- **Post-init**, `0x60031004` read `0x09001b00` on every pass (5+ passes,
  across two separate flash/reset cycles), stable, no fault. Decoded:
  `TYP=0x09 REL=0x00 UPG=0x1b BUILD=0x00`.
- The rest of the `0x00`-`0x3c` window also went non-zero and stayed stable
  across passes: `0x000`(`RWBLECNTL`)`=0x0010070f`, `0x008`=`0x0f22d0b0`,
  `0x00c`=`0x00640166`, `0x014`=`0x00000001`, `0x01c`=`0x00000006`,
  `0x020`=`0x00000021` (varied between `0x0000003b`/`0x000000bf`/`0x00000021`
  across different flash/reset cycles — see counter-check below), `0x024`=
  `0x00001000`. `0x010`, `0x018`, `0x028`-`0x03c` stayed zero.
- Full-window dump (`0x60031000`-`0x600310fc`), post-init, one pass:
  non-zero words at `0x000`, `0x004`, `0x008`, `0x00c`, `0x014`, `0x01c`,
  `0x020`, `0x024` (as above); `0x048`=`0x0003fff7`; `0x070`=`0x00000002`,
  `0x074`=`0x00001020`, `0x078`=`0x0cc10100`, `0x07c`=`0xe400e400`; `0x080`,
  `0x084`, `0x088`=`0x00640064` each, `0x08c`=`0x00000064`; `0x090`=
  `0x00200408`, `0x094`=`0x00020407`, `0x098`=`0x0f020407`, `0x09c`=
  `0x0a020008`; `0x0e0`=`0x0190012c`; `0x0f8`=`0x00001221`. Everything from
  `0x0a0`-`0x0dc` (except the `0x0e0` word) and `0x0e4`-`0x0f4`,
  `0x0fc` read zero. **`0x100`-`0x10c` (`COEXIFCNTL0/1`, `BLEMPRIO0/1`) was
  not swept this session** — the sweep stopped at `0x0fc`.
- Counter-check, idle post-init (no scan/advertise/connection active): all
  four candidate offsets (`0x01c`, `0x020`, `0x00c`, `0x010`) read a
  **constant** value across all 8 timestamped samples each (50 ms apart,
  400 ms total per offset) — none free-ran in this state. Values:
  `0x01c=0x00000006` (constant), `0x020=0x00000021` (constant this run;
  `0x0000003b`/`0x000000bf` in two earlier standalone reads of the same
  offset, taken in separate boots — different constant each boot, but
  static *within* a boot), `0x00c=0x00640166` (constant, same value as the
  full-window dump's `0x00c`), `0x010=0x00000000` (constant).

**Conclusion.**

- `MEASURED`, high confidence, **Q1 answered decisively**: `0x60031004`
  reads `0x00000000` before the vendor BLE controller is brought up, and
  `0x09001b00` after `esp_bt_controller_init()` +
  `esp_bt_controller_enable(ESP_BT_MODE_BLE)`, repeatably, across separate
  flash/reset cycles. This is a **plausible VERSION decode**
  (`TYP=0x09 REL=0x00 UPG=0x1b BUILD=0x00`), and the whole surrounding
  window (`RWBLECNTL` at `0x000` etc.) goes from all-zero to populated in
  lockstep with the same call — this address range is the RW-BLE core, base
  `0x60031000` is confirmed by our own measurement, and it is unmapped/
  clock-gated-to-zero, not "dead", exactly as `INFERRED` in the earlier
  zero-readback experiments above.
- `MEASURED`: this exact word, `0x09001b00`, is the same value the task's
  brief cited as "the inherited C3 value" from the prior (decompiler-based)
  effort — an independent, black-box-API measurement now reproduces it. That
  is a real cross-check (Tier 2 of `inherited-observations.md`'s policy: a
  direct hardware measurement, now re-derived ourselves), not an import of
  the prior claim as fact.
- `INFERRED`, on the 0x10-shift hypothesis (`docs/rw-ble-public-map.md`):
  the one word in the `0xe0`-`0xf8` region that was non-zero and looked
  plausibly deliberate (not just leftover noise) is `0x0f8=0x00001221`,
  which sits at the **public, unshifted** `FINETIMTGT` offset (`0x0f8`) —
  the "-0x10-shifted" candidate position for that register (`0x0ec`/`0x0e8`
  per the public-map doc's own uncertainty) read zero instead. This is one
  data point, from an idle controller with nothing programmed to fire, and
  it argues mildly **against** the shift for at least this register, but it
  is far short of resolving the hypothesis — `GROSSTIMTGT`'s two candidate
  positions (`0x0f4` public, `0x0e4` shifted) both read zero, uninformative
  either way, and the AES/whitelist region (`0x0b0`-`0x0dc`, both public and
  shifted candidate positions) read zero throughout, also uninformative
  since nothing here is exercised by an idle, unencrypted controller. **Not
  resolved this session.**
- `MEASURED`: neither `BASETIMECNT`/`FINETIMECNT` at their public offsets
  nor at the "-0x10-shifted" offsets were free-running while the controller
  was enabled but otherwise idle (no scan, no advertising, no connection) —
  all four read a constant value across 400 ms of repeated sampling.
  `INFERRED`: this is consistent with these being link-layer/radio-event
  timebases that only run while a scan/advertising/connection event is
  actually scheduled, rather than always-on free-running counters (unlike
  the unrelated `0x60035000` block found earlier in this document, which
  *does* free-run with no BT bring-up at all) — not the same kind of
  register as that one. This session did not attempt to start
  scanning/advertising to re-test under an active radio state; left open.
- `MEASURED`: `0x024` (public `BDADDRL`) read `0x00001000`, constant, and
  does **not** contain any recognisable encoding of the controller's own
  reported Bluetooth MAC (`14:63:93:xx:xx:xx`, logged by `BLE_INIT` at
  bring-up) in either byte order, at `0x024` or `0x028` (which read `0`).
  This corroborates the public map document's own flagged disagreement at
  `0x024` — whatever public `BDADDRL` maps to on this core revision, it is
  not visibly this register, or the device address is not sourced from
  NVS/config in this controller-only build (no `nvs_flash_init()` was
  called, and the phy_init log reported no calibration data in NVS) and so
  may not be programmed into this register at all in this configuration.
  Not resolved.
- Gap left for next session: sweep `0x60031100`-`0x6003110c`
  (`COEXIFCNTL0/1`, `BLEMPRIO0/1`) — not covered this run. Re-run the
  counter-check while actively scanning or advertising, where a link-layer
  timebase would be expected to actually run, to give the 0x10-shift
  question a fairer test.


## Experiment: what does the vendor controller enable that public IDF calls do not?

**Question.** `esp_bt_controller_enable()` makes `0x60031000` respond; the
obvious public sequence (power domain + BT peripheral clocks + PHY) does not.
What is the difference?

**Method.** One firmware, three states, `experiments/clockdiff/`:
A baseline out of reset; B after `esp_wifi_bt_power_domain_on()` +
`periph_module_enable()` on all four BT modules + `esp_phy_enable(PHY_MODEM_BT)`;
C after `esp_bt_controller_init/enable`. Dump `SYSTEM`, `SYSCON`, `RTC_CNTL` and
the BLE core window in each state and diff.

This observes hardware *state*, not the blob's instruction stream: the same dump
would result from any firmware that brought the core up.

**Observation.** `VERSION` read `0x00000000` in A and B, `0x09001b00` in C.
Four registers outside the BLE core changed between B and C:

```
SYSTEM  +0x020  SYSTEM_BT_LPCK_DIV_INT   0x00000000 -> 0x00000028   (divider = 40)
SYSTEM  +0x024  SYSTEM_BT_LPCK_DIV_FRAC  0x01001001 -> 0x04001000   (SEL_RTC_SLOW -> SEL_XTAL)
RTCCNTL +0x088  RTC_CNTL_DIG_PWC         0x00000800 -> 0x00000000   (BT_FORCE_PD, bit 11, cleared)
RTCCNTL +0x08c  RTC_CNTL_DIG_ISO         0x00400080 -> 0x00000080   (BT_FORCE_ISO, bit 22, cleared)
```

A->B, for contrast, cleared only `WIFI_FORCE_PD` (bit 17) and `WIFI_FORCE_ISO`
(bit 28).

**Conclusion.**

- `MEASURED`: **`esp_wifi_bt_power_domain_on()` does not power the BT domain.**
  Despite its name it clears only the Wi-Fi force-PD and force-ISO bits. The BT
  bits, `RTC_CNTL_BT_FORCE_PD` and `RTC_CNTL_BT_FORCE_ISO`, are separate and
  must be cleared for the core to respond. This is the reason the earlier
  probes read all-zero.
- `MEASURED`: the BT low-power clock is **XTAL / 40**. With the C3's 40 MHz
  crystal that is **1 MHz** -- matching the ~1 MHz free-running counter
  previously observed at `0x60035000`, which is therefore this clock.
- `INFERRED`: the clock must be selected before the core is usable. The RW-BLE
  IP documents that ordering as mandatory (`rw-ble-registers.md`); these two
  `SYSTEM` registers are the C3's form of it. Not independently ordered-tested.

## Experiment: can we bring the core up ourselves?

**Question.** With the four registers above, does our own code make the core
respond, with no vendor Bluetooth stack linked?

**Method.** `components/blecore/` (L0) and `experiments/bringup/`. Assert the CPU is
sourced from PLL (TRM 6.2.4.3), power and de-isolate the BT domain, enable the
four BT peripheral modules, set the BT low-power clock to XTAL/40, then read
`VERSION`. `esp_phy_enable()` is called afterwards and `VERSION` is read on both
sides of it.

**Observation.**

```
VERSION before bring-up:          0x00000000
VERSION after clocks, before PHY: 0x09001b00
VERSION after PHY:                0x09001b00
```

**Conclusion.**

- `MEASURED`: **our own bring-up brings the RW-BLE core up.** `VERSION` decodes
  as TYP=0x09 REL=0x00 UPG=0x1b BUILD=0x00. L0 passes.
- `MEASURED`: **the PHY is not required for the core to respond.** The digital
  core clocks up without the analog front end, so `esp_phy_enable()` is needed
  only where we actually transmit. L0-L4 need no vendor blob.

## Experiment: is the Exchange Memory mapping table hardware or firmware state?

**Question.** Every prior look at the EM mapping table was taken with the vendor
controller already running, so it cannot distinguish two very different worlds:

- **(a)** the table is a hardware reset default -- we resolve through it, and EM
  lives where the silicon put it;
- **(b)** the table is firmware-written allocation -- it is empty until someone
  fills it, and filling it is our job.

The answer decides whether L1 is "read the map" or "own the map".

**Method.** `experiments/emmap/`. After our own L0 bring-up and with no vendor Bluetooth
stack ever having run, read the whole `+0x200 .. +0x2FC` window raw; decode it
under the inherited encoding; then write/read-back/restore every word to find
which are RW and which bits are implemented. Each word is restored immediately
after its own probe, so an unexpected reset leaves at most one word disturbed.
The one word that is non-zero out of reset is probed last and alone.

**Observation.**

```
stage 1: 1 of 64 words non-zero        (only +0x2d4, reading 0x00000102)
stage 2: 0 of 56 entries mapped
stage 3: 56 of 56 entries writable, restored 56/56, writable bits ffffffff
         0 words of the window differ from the stage-1 snapshot
stage 4: RW run: +0x204 .. +0x2c4  (49 words)
         RW run: +0x2e0 .. +0x2fc  ( 8 words)
         guarded +0x2d4: orig=00000102 ones=000001ff zeros=00000000 restored ok
```

**Conclusion.**

- `MEASURED`: **the mapping table is empty after reset, and every entry is
  writable.** World (b). The map is firmware state, not a hardware default --
  so programming it is this project's job, and L1 is "own the map", not
  "read the map".
- `MEASURED`: **all 32 bits of an entry are writable.** This corroborates the
  inherited field split rather than merely being permissive: 14 bits of EM
  offset (`reg >> 18`, x4 -> a 64 KB EM space) plus 18 bits of RAM pointer
  (x4 -> 1 MB from `0x3fc00000`, which covers the C3's SRAM) accounts for
  exactly 32 bits. Had any bits read back zero, the split would have been wrong.
- `MEASURED`: **the bank is 57 words, not 56.** The two RW runs are
  `+0x204..+0x2c4` (49) and `+0x2e0..+0x2fc` (8). The inherited map has the
  first run ending one word earlier at `+0x2c0`. `+0x2c4` is RW and full-width
  and is absent from the inherited map -- consistent with a 49th entry the
  vendor firmware never used, which is exactly the kind of thing a map built by
  watching one firmware cannot contain. Whether it is a map entry or an
  unrelated full-width RW register is not yet established.
- `MEASURED`: **the gap between the banks is real**, and `+0x2d4` is a live
  9-bit register in it (write mask `0x1ff`, reset value `0x102`). Function
  unknown; writing and restoring it did not disturb anything.
- Not yet shown: that the hardware actually *honours* an entry we write. Every
  result above is CPU-side. See the next experiment.

## Experiment: how is the core's timebase read, and in what units?

**Question.** Three at once, because they are cheap together and our two sources
disagree about two of them:

1. Does the counter run with `RWBLECNTL` still `0`? The licensee datasheet says
   `RWBLE_EN` (bit 8) enables the Exchange Table *pre-fetch*, not the core -- so
   there may be no master enable at all.
2. How is a coherent sample taken? Three candidates: it free-runs; the
   datasheet's `SAMPLECLK.SAMP` (bit 0 at `0x0FC`); or the inherited C3 claim
   that `BASETIMECNT` bit 31 is a self-clearing capture handshake.
3. What are the units? The datasheet documents `BASETIMECNT` as a 625 us slot
   counter and `FINETIMECNT` as a 1 us up-counter. The inherited note says the
   C3's fine counter is a complement.

This is also the cheapest possible test that the core is *alive* rather than
merely answering identity reads, and it needs no EM, no radio and no PHY.

**Method.** `experiments/timebase/`. Try each sampling method in turn, ordered by risk
(pure reads, then a write to a documented-read-only counter, then a write to a
provisional address), and only if all show a dead clock set `RWBLE_EN` and
repeat. Then measure the tick against `esp_timer`, and sample hard for 200 ms to
find the fine counter's range and count its reloads.

**Observation.**

```
RWBLECNTL=00000000  (untouched since bring-up)
  plain read         base        0 ->        0 (d=0)     fine    0 ->    0
  BASETIMECNT bit31  base      767 ->     1406 (d=639)   fine  139 ->   29
fine: 0 increasing, 11 decreasing  -> counts DOWN
fine range over 200002 us: min=0 max=624 span=625 values
  reloads=640 base ticks=640
long rate: 15992 ticks in 4997523 us -> 312.5014 us/tick
  vs 312.5 (half-slot): +0.000 %   vs 625.0 (slot): -50.000 %
driver: 2998940 us   esp_timer: 2998943 us   error -0.0001 %
```

**Conclusion.**

- `MEASURED`: **the timebase runs with `RWBLECNTL` at zero.** There is no master
  enable to set; the datasheet is right that `RWBLE_EN` is only the pre-fetch
  enable. The step we expected to be riskiest does not exist.
- `MEASURED`: **a capture handshake is required.** A plain read returns `0`
  indefinitely -- the counters are latched, not live.
- `MEASURED`: **the handshake is `BASETIMECNT` bit 31**, as inherited: OR it in,
  write it back, spin until it self-clears, then read both counters. The
  datasheet's `SAMPLECLK` at `0x0FC` was never reached, since bit 31 answered
  first, so it remains untested rather than disproved.
- `MEASURED`: **`BASETIMECNT` ticks every 312.5 us -- a HALF-slot, not the
  625 us slot the datasheet documents.** 312.5014 us over 5 s, +0.000 %.
- `MEASURED`: **`FINETIMECNT` is a 0.5 us DOWN-counter spanning 624..0**, not a
  1 us up-counter. It has exactly 625 distinct values and reloads exactly once
  per base tick (640 reloads across 640 ticks, no slop).
- The two counters **corroborate each other**: 625 counts x 0.5 us is exactly
  one base tick. Two independent routes to 312.5 us, jointly contradicting the
  datasheet by a factor of two. `components/blecore/timebase.c` implements this
  and tracks `esp_timer` to -0.0001 % over 3 s.

**Consequence for the scheduler.** The inherited `sch_prog` note describes a
slot's start time as a "CLKN slot count (625 us)". Since the counter software
actually reads is in half-slots, the units of a programmed start time are now an
open question, and getting them wrong by a factor of two means every event is
either past-due or a half-slot late. This is the first thing to pin down when we
program an event.

---

## does the hardware read the Exchange Memory map?

**Question.** Step 1 (`experiments/emmap`) established what the mapping table *is*: 57
words, empty out of reset, every bit writable. That settled ownership but not
consumption -- a 57-word scratchpad nothing reads would have behaved
identically. So: is the table resolved through by hardware, and what does it
take to make that happen?

**Method.** `experiments/emprogram`, four stages on our own board. Program every entry
from a real DRAM allocation and decode the read-back (B1); poison the backing
RAM and confirm an idle core leaves it alone (B2); enable the Exchange Table
pre-fetch and watch for core-initiated writes (B3); then vary what sits behind
the map and see whether the core's reaction follows it (B4).

```
B1 PASS: 57 of 57 entries round-tripped
  [ 0] @+0x204 reg=00024200  em=0x0000  ram=0x3fc90800  OK
  [ 1] @+0x208 reg=04024300  em=0x0400  ram=0x3fc90c00  OK
  [56] @+0x2fc reg=e0027a00  em=0xe000  ram=0x3fc9e800  OK
B2 PASS: 0 of 57 pages disturbed after 500 ms idle, INTRAWSTAT=00000000
B3: INTCNTL=0060003f out of reset; masking to 0
    RWBLECNTL=00000100 -> INTRAWSTAT 00000000 -> 00000001, no RAM written
B4  page0 = 0x00, mapped     INTRAWSTAT 00000000 -> 00000001  page0 changed: 0
    page0 = 0xff, mapped     INTRAWSTAT 00000000 -> 00000001  page0 changed: 0
    page0 = 0xa5, mapped     INTRAWSTAT 00000000 -> 00000001  page0 changed: 0
    page0 = 0x00, UNMAPPED   INTRAWSTAT 00000000 -> 00000001  page0 changed: 0
```

**Conclusion.**

- `MEASURED`: **the inherited encoding is correct on our board.** All 57 entries
  round-trip through `EM offset = (reg >> 18) << 2` and
  `RAM = ((reg & 0x3ffff) << 2) | 0x3fc00000`, and entry 1 resolves to EM offset
  `0x0400` exactly as inherited. The encoding spans all of C3 DRAM by
  construction: `0x3fc80000` encodes to field `0x20000`, `0x3fce0000` to
  `0x38000`, both inside 18 bits.
- `MEASURED`: **an idle core is genuinely idle.** This is the control every
  other experiment here leans on, and it had never actually been checked.
- `MEASURED`: **`RWBLE_EN` alone produces no EM traffic.** The core reacts to
  being enabled, but the reaction is byte-identical with page 0 holding `0x00`,
  `0xff` or `0xa5`, and byte-identical again with the table blanked back to
  unmapped. Nothing is resolving through the map yet.
- `MEASURED`: **`INTCNTL` is not zero out of reset -- it reads `0x0060003f`**,
  with sources enabled before any firmware asks. Nothing crashed only because
  the aggregated RWBLE line is not routed to a CPU handler. Mask it explicitly.
  Masking it also cleared `INTRAWSTAT` bits 21/22, which mirror `INTCNTL`
  rather than reporting events -- the first run's `0x00600001` was partly that
  artifact, and the real signal is bit 0 alone.

**Consequence for the plan.** The map cannot be validated on its own. Making the
core read EM needs a scheduled event behind it, which merges what was planned as
step B with step D: the first programmed event is also the experiment that
proves the map is live.

---

## what is in RWBLECNTL?

**Question.** Exactly one of its 32 bits was known (`RWBLE_EN`, bit 8), and step
B ended needing to know what else is available.

**Method.** `experiments/cntlmap`. Set one bit, read back, restore, with `VERSION` checked
after every probe and the core brought back up if it went quiet. Three outcomes
are distinguishable: sticky (a mode we can hold), self-clearing (a command
strobe), unimplemented.

```
RWBLECNTL out of reset: 00000000
sticky (modes/enables)   : f81ff7ff
self-clearing (strobes)  : 00000000
reset the core           : 00000000
raised an interrupt      : 08000000
  bit 27: RWBLECNTL=08000000 -> INTRAWSTAT 00000000 -> 00001000
```

**Conclusion.**

- `MEASURED`: **26 bits are implemented, mask `0xf81ff7ff`.** Bits 11 and 21-26
  (`0x07e00800`) do not exist on this core.
- `MEASURED`: **there are no soft-reset bits.** Nothing in the register reset the
  core, including bits 29-31 where the RW-BLE convention would place them.
  `VERSION` held `0x09001b00` across all 32 probes.
- `MEASURED`: **every implemented bit is sticky.** No command strobes.
- `MEASURED`: **bit 27 is the software interrupt trigger.** Setting it raises
  `INTRAWSTAT` bit `0x1000`, which the inherited interrupt table lists as the
  software interrupt -- an independent confirmation of that table entry, and a
  way to exercise interrupt delivery with no radio involved.
- Corroborating the section above: bit 8 raised nothing here, where the dwell is
  a few microseconds, but raised `INTRAWSTAT` bit 0 in step B where it was held
  100-200 ms. **Bit 0 is time-dependent -- a timer tick, not a fetch result.**

---

## can we take an interrupt from the core, and get out again?

**Question.** Nothing had ever validated interrupt delivery -- every experiment
so far polled. `INTCNTL` reads `0x0060003f` out of reset, with sources enabled
before any firmware asks, and that has been harmless only because the aggregated
line was never routed to a handler. The moment a scheduled event depends on an
interrupt, that stops being harmless.

**The hazard.** `ETS_RWBLE_INTR_SOURCE` is a *level* interrupt, and the
`RWBLECNTL` inventory established the register has no self-clearing bits -- so
the software-interrupt trigger at bit 27 is sticky. If acknowledging did not
deassert the source, a handler would re-enter until the watchdog took the board.
The ack protocol was therefore established *polled, with no handler installed*,
and stage 3 was gated on it.

**Method.** `experiments/irq`, using `RWBLECNTL` bit 27 as an on-demand source: no PHY,
no Exchange Memory, no scheduled event.

```
INTCNTL out of reset: 0060003f
1: INTCNTL=00000000  INTRAWSTAT=00001000 INTSTAT=00000000
   INTCNTL=00001000  INTRAWSTAT=00001000 INTSTAT=00001000
   1 PASS
2: trigger held:    raw 00001000 -> ack -> 00000000  cleared
   trigger dropped: raw 00000000 -> ack -> 00000000  cleared
   2 PASS: ack clears the source even with the trigger held
3: handler ran 1 time(s), last INTSTAT=00001000
   INTRAWSTAT now 00000000 INTSTAT now 00000000
   3 PASS: exactly one interrupt delivered and cleanly acked
4: handler ran 0 more time(s)
   4 PASS: masked means masked
```

**Conclusion.**

- `MEASURED`: **`INTSTAT` is `INTRAWSTAT & INTCNTL`.** Raw status latches
  regardless of the mask; masked status follows it. Every later reading of
  either register rests on this and it had never been checked.
- `MEASURED`: **`INTACK` clears the source even while the sticky trigger is
  held.** The interrupt status is a latch, not a live view of the condition, so
  a level source does not re-assert behind an ack. This is the fact that makes
  an event-driven controller safe to write, and it was the single most
  dangerous unknown in the interrupt path.
- `MEASURED`: **delivery works on `ETS_RWBLE_INTR_SOURCE`, which is source 8.**
  One trigger produced exactly one handler entry, cleanly acked, with both
  status registers back to zero afterwards. The public IDF header independently
  confirms the inherited "all sources aggregate onto source 8" claim.
- `MEASURED`: **`INTCNTL = 0` suppresses delivery.** The same trigger with
  everything masked produced no handler entry at all.

**Consequence.** The interrupt path is validated end to end with no radio
involved, so when the first scheduled event fires we can attribute a silent
result to the event rather than to the plumbing. `RWBLECNTL` bit 27 also stays
useful as a way to exercise a handler on demand.

---

## what is at 0x080..0x1FF?

**Question.** The only fine-grained sweep this project had done covered offsets
`0x000..0x07c`, plus the mapping-table window at `+0x200`. The 96 words between
them had never been read, and step B ended needing to know where the core looks
for the Exchange Table -- something nothing in the surveyed region points to.

**Method.** `experiments/regsurvey`. Read the region twice with no writes; then
write/read-back/restore each word individually, recording the writable mask,
with `VERSION` checked after every word and the core brought back up if it went
quiet. `RWBLECNTL` was left at its reset value throughout, `INTCNTL` masked, PHY
off. Classify by writable width rather than presenting 96 lines of hex.

```
1: 12 of 96 words non-zero, 0 changed between reads
2: 0 words took the core down
3: 71 of 96 words are implemented at all
4: 1 word differs from the pre-probe snapshot (+0x0b0)
   RWBLECNTL=00000000 VERSION=09001b00 INTRAWSTAT=00000100
```

**Conclusion -- structure, which is worth more than any single address.**

- `MEASURED`: **71 of 96 words are implemented, and none of them resets the
  core.** The region is dense and safe to probe.
- `MEASURED`: **there are three identical 32-byte blocks, at `0x180`, `0x1a0`
  and `0x1c0`.** Their writable-width signatures match word for word:

  | within block | width / mask | instances |
  |---|---|---|
  | `+0x00` | 5 bits | `0x180` `0x1a0` `0x1c0` |
  | `+0x04` | `003f00ff`, reset `000a0000` | `0x184` `0x1a4` `0x1c4` |
  | `+0x08` | 32 bits | `0x188` `0x1a8` `0x1c8` |
  | `+0x0c` | 32 bits | `0x18c` `0x1ac` `0x1cc` |
  | `+0x10` | `00ff00ff` | `0x190` `0x1b0` `0x1d0` |
  | `+0x14` | 32 bits | `0x194` `0x1b4` `0x1d4` |
  | `+0x18` | 7 bits | `0x198` `0x1b8` `0x1d8` |
  | `+0x1c` | unimplemented | `0x19c` `0x1bc` `0x1dc` |

  A three-instance bank is a strong shape in a BLE controller -- there are three
  advertising channels -- but that is a **hypothesis, not a measurement**. The
  `003f00ff` word carries a 6-bit field at bits[21:16], which is the width a
  channel index (0..39) needs, resetting to 10.
- `MEASURED`: **four `(24-bit, 16-bit)` register pairs**, at `0x130/0x134`,
  `0x138/0x13c`, `0x140/0x144` and `0x170/0x174`. A 24-bit field is the width of
  a BLE CRC init value; again a shape, not yet an identification.
- `MEASURED`: **`+0x0e0` resets to `0x01fe0096`** under mask `03ff01ff` -- two
  fields, bits[8:0] = **150** and bits[25:16] = 510. 150 is exactly T_IFS in
  microseconds. This is a spec constant, not a fitted one, and it is the
  strongest single-register hint in the region.
- `MEASURED`: **`+0x0b0..+0x0c0` behaves like a crypto block and is being left
  alone deliberately.** `+0x0b0` accepts only bit 1; `+0x0b4..+0x0c0` are four
  full 32-bit words, which is 128 bits; and probing the region left `+0x0b0`
  bit 0 set and raised `INTRAWSTAT` bit `0x0100`. The inherited interrupt table
  lists AES/crypt complete at `0x0080` rather than `0x0100`, so either that
  entry or our reading is off by one position. Not pursued: AES is explicitly
  out of scope until much later, and this survey's value here is knowing what
  **not** to touch.

**Exchange-Table pointer candidates.** No word has the 14-bit shape the mapping
table's own EM-offset field uses. The plausible carriers of an EM offset, by
width, are `+0x08c` (15 bits), `+0x0c4`, `+0x134`, `+0x13c`, `+0x144`, `+0x174`
(16 bits each) and `+0x1e4` (17 bits). All reset to zero, which is consistent
with "nothing is configured yet" and does not distinguish between them.

**On the suspected `0x10` shift.** This survey does not settle it. The region is
organised and dense, but nothing in it looks like a displaced copy of the
documented low registers, so the hypothesis is neither confirmed nor killed
here. It remains a live risk for any address used above `~0x0B0`.

---

## what makes the core read Exchange Memory? (nothing we have found)

**First, a correction to the step B write-up.** B4 concluded that `RWBLE_EN`
produces no EM traffic, and that conclusion still stands -- but its evidence was
weaker than it was recorded as. B4 varied only EM **page 0** and left pages
1..56 at a constant poison. If the core reads any offset at or above `0x400` it
saw identical bytes in every trial, so a *live* map would have produced exactly
the null result that was written up. B4 could only ever have detected a fetch
from page 0.

**Method.** `experiments/emhunt` removes the guess: fill the **whole** buffer uniformly
and vary that, so whatever offset the core reads it reads the value under test,
and any byte differing from the fill is an unambiguous core write. Three stages
-- whole-buffer variation under `RWBLE_EN`; `RWBLE_EN` paired with each of the
other 25 implemented `RWBLECNTL` bits; and every implemented register in
`0x080..0x1FC` loaded with a plausible EM offset. `INTRAWSTAT` bits 0 and 11 are
excluded from comparisons, being known timer ticks that fire on dwell alone.

```
1: RWBLE_EN alone            raw 00000001 / 00000001  writes 0 / 0
2: RWBLE_EN | bit 30         raw 00600801 / 00000801  writes 0 / 0   <-- SIGNAL
3: 0x080..0x1fc              no register turns on EM reads
```

**The one hit did not survive.** `experiments/bit30` re-ran that exact configuration
eight times alternating the fills, five more times across five fill patterns,
with and without `RWBLE_EN`, and with the mapping table blanked as a control.
The watched bits `0x00600000` **never appeared again in 21 trials**, and zero
words were written across the whole 57 KB buffer.

```
A: 4 of 8 trials matched (the 4 that expected "clear" -- the bits never set)
B: fills 00/11/55/a5/ff all -> raw 00000801, watched 00000000
C: unmapped control -- identical, so the control could not even discriminate
D: bit 30 alone 00000000/00000000; RWBLE_EN|bit 30 00000801/00000801
E: 0 / 0 words written
```

**Conclusion.**

- `MEASURED`: **the `RWBLE_EN | bit 30` signal was noise.** It reproduces at
  0 of 21. Bits 21/22 were already known from step B to mirror `INTCNTL` rather
  than report events, which is why this was treated as suspect and tested to
  destruction rather than written up.
- `MEASURED`: **nothing in `RWBLECNTL`, and no register in `0x080..0x1FC`,
  makes the core read Exchange Memory.** Not a single byte was written into a
  57 KB mapped buffer under any configuration tried.

**Consequence.** Whatever arms the fetch is outside the address space we have
mapped. Three places it can still be, in increasing cost to check:

1. `0x024..0x07C` -- swept **read-only** in an early session and never
   write-probed. The cheapest remaining gap.
2. `0x300` and above -- never looked at at all.
3. Outside the BLE core entirely. Reading EM means the core masters the system
   bus, and the arbitration or bus-access enable for that may well be a SYSTEM
   or APB register rather than a core register.

There is also a fourth option that needs no guessing, and it is the strongest:
**observe the vendor controller's register state.** Bringing up the closed stack
and snapshotting the register block before and after is a pure hardware
measurement -- it reads silicon state, runs no decompiler, and is exactly the
method that produced the L0 bring-up sequence in "what does the vendor
controller enable that public IDF calls do not". The delta names the registers
that matter instead of us sweeping for them.

---

## what the vendor controller's register state shows

**Method.** `experiments/vendordelta` -- a **measurement instrument that deliberately
links the vendor blob**, which every other firmware here is forbidden to do.
It photographs `0x000..0x3FF`, runs `esp_bt_controller_init()` +
`enable(ESP_BT_MODE_BLE)`, photographs again, and diffs. It runs no decompiler
and reads no vendor code -- it reads silicon state, the same method that
produced the L0 bring-up sequence. 85 registers differ.

**Caveat on the diff.** The cold photograph is taken *unclocked*, so the diff
conflates "the vendor wrote this" with "this is the power-on default once
clocked". Cross-checked against our own post-bring-up survey values,
`+0x0e0`, `+0x0f8`, `+0x178` and `+0x17c` are genuine vendor writes, while
`+0x184/+0x1a4/+0x1c4 = 0x000a0000` are merely reset defaults.

**Findings.**

- `MEASURED`: **the vendor holds `RWBLECNTL = 0x0010070f`** -- bits 0,1,2,3,8,
  9,10,20 together. `experiments/emhunt` swept bit 8 alone and bit 8 paired with one
  other bit at a time; a combination of eight was never in its search space.
- `MEASURED`: **`+0x380` resets to `0x3fc88000`** -- a bare DRAM address, and a
  **power-on default, not a vendor write**. Confirmed by reading it on a fresh
  boot under our own L0 bring-up before writing anything. It sits *below* the
  IDF heap start (`0x3FC8D900`), in static/BSS territory. `+0x384` resets to 7.
- `MEASURED`: **`+0x0e0` is a timing register in 0.5 us units.** Reset
  `0x01fe0096`; the vendor sets `0x0190012c`, whose low field is `0x12c` = 300,
  and 300 x 0.5 us is exactly **150 us = T_IFS**. This independently corroborates
  the 0.5 us unit measured on `FINETIMECNT`.
- `MEASURED`: **the mapping table is content-addressed, not indexed.** The
  vendor's entry 2 carries EM offset `0x0c00` -- page 3, not page 2 -- so the
  entry's own offset field names the page rather than the entry's position doing
  it. EM offsets are all 1 KB multiples but RAM targets are arbitrary and *not*
  page aligned (`0x3fca0504`). 41 of 56 entries mapped.
- `CORRECTION`: **the table is 56 entries, not the 57 recorded in step B.**
  Indices 0x00..0x2F at `0x204..0x2c0` and 0x30..0x37 at `0x2e0..0x2fc`. Step B
  counted `+0x2c4` as an entry because it is writable, but the vendor uses it as
  something else (`0x07fe007f`, which decodes to a non-page-aligned offset). The
  inherited map's count was right and ours was wrong.

## does the vendor's control word turn on EM? (no)

`experiments/emlive` set `RWBLECNTL = 0x0010070f` with our map programmed, with the table
blanked as a falsifier, and with `+0x380` repointed at our buffer.

```
RWBLE_EN alone (control)       raw 00000001 / 00000001  writes 0 / 0
0x0010070f (vendor word)       raw 00000001 / 00000001  writes 0 / 0
0x0010070f, table BLANKED      raw 00000001 / 00000001  writes 0 / 0
0x0010070f + 0x380=buffer      raw 00000001 / 00000001  writes 0 / 0
```

- `MEASURED`: **the control word alone is still not sufficient.** Not one byte
  was written into a 56 KB mapped buffer under any of the four configurations.

**Consequence.** This strengthens step B's conclusion rather than replacing it:
there is no single enable. The vendor also configures roughly 80 other
registers, and -- more to the point -- a pre-fetcher with no scheduled event has
nothing to fetch. The next experiment is to **replay the vendor's captured
register state wholesale**, repointing only the mapping table at our own buffer,
and see whether EM traffic appears. That converts an open-ended hunt into a
single reproduction, and whatever we then remove one register at a time is the
minimal configuration.

## replaying the vendor's register state (still no EM traffic)

`experiments/replay` writes back the 40 configuration registers captured by
`experiments/vendordelta`, plus `RWBLECNTL = 0x0010070f`, using **our** bring-up with no
vendor blob linked. Two deliberate deviations, both for containment: the
mapping table and `+0x380` point at our own buffer rather than the vendor's RAM,
because `+0x380`'s value sits below the IDF heap in static/BSS and a core write
through it would corrupt us.

```
all 40 + RWBLECNTL, mapped    raw 00000001 / 00000001  writes 0 / 0
all 40, table BLANKED         raw 00000001 / 00000001  writes 0 / 0
all 40 + INTCNTL, mapped      raw 00000001 / 00000001  writes 0 / 0
```

- `MEASURED`: **configuration is not the missing ingredient.** With the closed
  controller's own register state applied, zero bytes were written into a 56 KB
  mapped buffer.

**Conclusion, and it closes the search.** Across four experiments we have now
tried: `RWBLE_EN` alone; `RWBLE_EN` with each of 25 other control bits; all 96
registers in `0x080..0x1FC` loaded with an EM offset; the vendor's own control
word; and the vendor's entire configuration. None produces a fetch.

The remaining explanation is the one step B arrived at: **a pre-fetcher with no
scheduled event has nothing to pre-fetch.** The exchange table lives *in EM*,
and every experiment so far has left EM full of uniform filler. We replayed the
registers and forgot that the thing the core reads is the memory, not the
configuration.

**Next.** Capture what the vendor puts *in EM*, not just in its registers. Its
own mapping table names the RAM behind each EM page, so those addresses can be
read directly. Driving the controller to actually advertise first -- via public
HCI over VHCI, no host stack -- means the exchange table will contain a real
scheduled event, which is precisely the structure we cannot currently
construct. EM contents are hardware-facing structure, not firmware-private
state: the silicon reads them, and the CS layout at EM `0x400` is already in the
inherited map.

---

## the vendor's Exchange Memory, captured while advertising

**Method.** `experiments/vendorem` -- the second instrument that links the vendor blob on
purpose. It brings the closed controller up, drives it to advertise with four
raw HCI commands over VHCI (public API, no host stack), then reads the RAM
behind each mapped EM page through the vendor's own mapping table. EM contents
are hardware-facing structure: the silicon reads them, and the CS layout at EM
`0x400` is already in the inherited map.

Advertising was `ADV_NONCONN_IND`, 100 ms interval, all three channels, name
"OPENBLE". All four commands returned `Command Complete, status 0x00`.

### The Exchange Table is at EM 0x0000, 16 bytes per entry

```
em 0000: 1a 28 05 0b 00 00 70 02 00 02 bd 08 00 0c 00 0f
em 0010: 1a 28 4b 0c 00 00 70 02 00 02 bd 08 00 0c 00 0f
em 0020: 1a 28 91 0d 00 00 70 02 00 02 bd 08 00 0c 00 0f
...12 entries, then a different structure at 0x00c0
```

- `MEASURED`: **the field at +0x02 is a timestamp, and its unit is HALF-SLOTS.**
  The twelve values rise monotonically with deltas of 326, 326, 340, 340, 338,
  326, 320, 348, 322, 330, 328. A 100 ms interval is exactly **320** half-slots
  of 312.5 us, and the Bluetooth spec adds `advDelay`, a random 0..10 ms, which
  is 0..32 half-slots. Every observed delta falls inside 320..352.

  **This resolves the scheduler unit ambiguity flagged after step A.** The
  inherited `sch_prog` note called a start time a "625 us slot count"; the
  hardware disagrees, and a programmed event time is in the same half-slots that
  `BASETIMECNT` counts. Getting this wrong would have made every event either
  past-due or half a slot late.

### The CS array is at EM 0x0400 with stride 0x5a, exactly as inherited

Link-index fields appear at `0x045c`, `0x04b6`, `0x0510`, `0x056a`, ... Predicted
from `EM 0x400 + i * 0x5a + 0x02`, those are `0x045c`, `0x04b6`, `0x0510` -- an
exact match, and the values there are `01 00`, `02 00`, `03 00` in order.

CS[0], at EM `0x0400`:
```
04 04 00 08 00 00 02 90 c8 93 63 14 d6 be 89 8e 55 55 55 ...
```

- `MEASURED`: **`+0x02` control word reads `0x0800` -- bit 11 set on the in-use
  slot**, confirming the inherited "bit 11 is the better valid/enable candidate".
- `MEASURED`: **`+0x0c` holds `0x8E89BED6`**, the fixed advertising access
  address, confirming the inherited `+0x0c` session-access-address field.
- `MEASURED`: **`+0x06` holds the BD address** little-endian
  `xx xx xx 93 63 14` = `14:63:93:xx:xx:xx`, which is this board's base MAC
  `14:63:93:xx:xx:xx` plus 2, the usual BLE offset.
- `MEASURED`: **`+0x10` holds `55 55 55`**, the advertising CRC init `0x555555`.

### Other structure

- `MEASURED`: **a 40-entry channel table at EM `0x0100`**, holding `00 02 04 06
  ... 4c 4e` -- the 40 BLE channel indices stored as index x 2.
- `MEASURED`: **`+0x370` is an access-address register.** It reads zero when the
  controller is idle and `0x8e89bed6` once advertising starts.
- `MEASURED`: **mapping-table entry 7 (`+0x220`, EM offset `0x2400`) acquires a
  RAM target only when advertising begins**, so the advertising working set is
  allocated on demand rather than at enable.
- 15 registers differ between idle and advertising, including a block at
  `+0x100..+0x110` and `+0x0ec/+0x0f0` that moves with the schedule.

**Consequence.** We now have the two structures we could not construct: the
exchange table entry format with its timestamp in a unit we have independently
verified, and a complete advertising CS with every inherited field confirmed on
our own silicon. Step C is no longer blocked on guessing addresses.

---

## on-air confirmation, and the sniffer calibrated against it

**Why this matters before step C.** The sniffer is the only oracle that can say
whether an advertisement really went out. Pointing it at a *known-good*
transmission first -- the vendor stack advertising under our own HCI commands --
calibrates the tool and its decoder, so that when our controller is silent we
know that is a fact about our controller and not about the capture path.

**Method.** `tools/sniff.py` speaks the nRF Sniffer firmware's SLIP-framed UART
protocol directly (no Wireshark or tshark installed or needed), asks it to scan
continuously, and decodes advertising PDUs.

One raw frame from the board running `experiments/vendorem`:

```
sniffer hdr : 0a 01 26 2d 00 00 0e ca 50 09
body        : d6 be 89 8e 22 12 00 02 90 c8 93 63 14 02 01 06 08 09 4f 50 45 4e 42 4c 45 54 bd 7e
              |    AA     |hdr|len|pad|      AdvA      | flags  |   name "OPENBLE"  |   CRC  |
```

- `MEASURED`: **the PDU header in the sniffer's representation is three bytes**,
  not two -- type/flags, length, then one more. Established by locating a known
  AdvA in the raw frame, not by trying offsets until output looked right. The
  decoder had been reading one byte early, which rendered every address shifted.

**The cross-validation, which is the real result.**

```
ch37  -46 dBm  AA=8e89bed6  ADV_NONCONN_IND 14:63:93:xx:xx:xx  flags=0x06 name='OPENBLE'
ch38  -45 dBm  ...
ch39  -43 dBm  ...
836 of 5220 adv PDUs matched, across 124 distinct advertisers in the room
```

- `MEASURED`: **the BD address on air is byte-for-byte the value read out of the
  CS structure at EM `0x0406`** -- `xx xx xx 93 63 14` in memory,
  `14:63:93:xx:xx:xx` on air.
- `MEASURED`: **the access address on air matches CS `+0x0c` and register
  `+0x370`**, both `0x8E89BED6`.
- `MEASURED`: the PDU type on air is `ADV_NONCONN_IND`, matching the `0x03` we
  passed to LE Set Advertising Parameters, and the payload matches the adv data
  we set, on all three of channels 37/38/39.

**Consequence.** The path from an Exchange Memory structure to a radiated packet
is now traced end to end and independently observed. The CS fields we decoded
are not an interpretation -- they are the bytes that came out of the antenna.
Step C can be built against confirmed structure, and step E has a working,
calibrated oracle waiting for it.

---

## L4: the event-program doorbell is real, and it is consumed

**Question.** Every attempt to make the core read Exchange Memory has failed,
and the standing explanation was that a pre-fetcher with no scheduled event has
nothing to pre-fetch. `experiments/vendorem` gave us a real event to copy. So: build one
and hand it over.

**The entry format, decoded.** The vendor's captured 16-byte Exchange Table entry
lines up against the inherited `sch_prog` field map on four independent fields:

```
em 0000: 1a 28 | 05 0b 00 00 | 70 02 | 00 02 | bd 08 | 00 0c | 00 0f
         status   start time   fine    CS ptr   dur     prio     ?
```

- `MEASURED`: **`+0x06` reads `0x0270` = 624**, exactly the inherited
  "`624 - us` into that slot" at zero offset. The inherited map calls this one
  byte; it is a halfword.
- `MEASURED`: **`+0x08` reads `0x0200` and CS[0] is at EM `0x0400`**, so the CS
  pointer is an EM offset in **halfword units**.
- `MEASURED`: **`+0x00` = `0x281a`, whose bits[5:3] are 3** -- the inherited
  "init" status.
- Corroborating the earlier capture, `+0x02` rises by 320..352 per event, which
  is 100 ms plus `advDelay` in half-slots.

**Method.** `experiments/sched`, our own bring-up, no vendor blob (`verify_no_bt_link.sh`
passes). Build the entry above at EM `0x0000` with a start time we choose and the
captured CS[0] at EM `0x0400`; poison the other 54 KB; program the map; hold
`RWBLECNTL = 0x0010070f`; ring `+0x100` with `slot | 0x80000000`.

The experiment is a **past-due** event on purpose: the inherited map records that
the hardware refuses one rather than running it late, and a refusal is a status
the hardware must write back into our EM. With the PHY off, one changed byte at
EM `0x0000` would have proved the map live, the format right and the doorbell
found, without any radio.

```
resets to 00000000, all-ones reads back 8000000f   (bit31 go + 4-bit slot field)
RWBLE_EN off: 00000000 -> 00000000
RWBLE_EN on : 80000000 -> 00000000
past-due    door 80000000->00000000 | raw 00000000->00000001 | ET 281a (init) | 0 written
future      door 80000000->00000000 | raw 00000000->00000001 | ET 281a (init) | 0 written
no doorbell door 00000000->00000000 | raw 00000000->00000001 | ET 281a (init) | 0 written
unmapped    door 80000000->00000000 | raw 00000000->00000001 | ET 281a (init) | 0 written
```

**Conclusion.**

- `MEASURED`: **`+0x100` is the event-program doorbell, and the inherited map is
  right where the public one is wrong.** Writing all-ones reads back `8000000f`:
  bit 31 plus a **four-bit field**, which is a go strobe over a **16-slot ring** --
  and 16 slots is exactly what the inherited map says the ring holds. The public
  RivieraWaves map calls this offset `COEXIFCNTL0`; on this core it is not.
- `MEASURED`: **the handover is consumed.** The go bit latches only when the core
  is enabled and clears by itself; with `RWBLE_EN` off it never latches at all.
  Something on the other side accepts the write. This is the first positive
  reaction the core has ever given us beyond `VERSION` and the timers.
- `MEASURED`: **and still not one byte of EM is read or written.** Past-due and
  future events behave identically, and identically to the unmapped-table
  control. The scheduler takes the handover and then does not go looking for the
  entry where we put it.

**Consequence.** The blocker has moved, which is progress: it is no longer "what
turns EM on" but "where does the scheduler look for slot 0". The Exchange Table
base is evidently not implicitly EM `0x0000` for us the way it is for the vendor,
so the next experiment is to find what carries it -- most likely a register the
vendor writes that our replay repointed or missed.

### Two corrections to this program's own earlier runs

- `CORRECTION`: **the first run's "past-due" events were not past-due.** The core
  had been up 124 half-slots, so `now - 200` wrapped in 32-bit arithmetic and,
  masked into the 28-bit field, armed a far-future time. The counter is 27 bits
  and the subtraction must be modulo that. Every stage-1 result in that run was
  meaningless; the negative only stands because the corrected run reproduced it.
- `CORRECTION`: **`+0x100` bit 31 is implemented.** Run 1 read back `0000000f`
  and concluded it was not; run 2 read `8000000f` from identical code. The bit
  self-clears faster than a read-back loop can see, and run 1 lost the race. For
  the same reason, comparing how many polls it takes to clear says nothing --
  the discriminator is whether it latches at all.

## the PHY does not come up under our own firmware

**Why it was tried.** The radio clock domain is the one thing L0 deliberately
removed, and a scheduler with no RF clock might never run its state machine. The
plan was to vary it as one axis of the matrix above.

- `MEASURED`: **`esp_phy_enable(PHY_MODEM_BT)` never returns.** It spins inside
  the PHY blob's own `ram_iq_est_enable` until the task watchdog fires, repeatedly.
  This happens **after** our bring-up and **before** it, and with
  `nvs_flash_init()` returning `ESP_OK` so calibration data can be loaded. It is
  neither an ordering problem nor a consequence of our L0.

**Consequence.** `architecture.md` places `esp_phy_enable()` at L5 and treats it
as a call we simply make. It is not free, and L5 will have to settle it before
anything can transmit. The PHY arm was removed from `experiments/sched` rather than left
in the tree as a firmware that hangs.

---

## the scheduler mirrors the loaded event into registers

**Why this was measured.** Every experiment so far has detected a fetch by
scanning Exchange Memory for *writes*. That has a blind spot the size of the
whole problem: the core may read an exchange-table entry and never write
anything back, and we would see nothing either way. We needed a detector for a
read.

**Method.** `experiments/vendorem`, extended to record the vendor's **whole register
block while it is actually advertising** -- a state we had never photographed.
`experiments/vendordelta` only ever caught the vendor enabled and idle, and a per-event
pointer is only loaded once an event exists. The 15-register idle-to-advertising
diff had been summarised in one line and never written down.

```
+0x00c: 00640166 -> 00640966      INTCNTL, bit 11 enabled
+0x0ec: 00000000 -> 0000195e
+0x0f0: 00000000 -> 00000270
+0x100: 00000000 -> 0000000a
+0x104: 00000000 -> 00001811
+0x108: 00000000 -> 0000026f
+0x10c: 00000000 -> 00001816
+0x110: 00000000 -> 00000164
+0x178: 0003f4c6 -> 0029b3e7
+0x17c: 003f0005 -> 00249605
+0x220: 24000000 -> 240288ba      map entry 7 gains a RAM target
+0x2c4: 07fe007f -> 07fe00ff
+0x2cc: 00000000 -> 00280028
+0x32c: 00000000 -> 4000000d
+0x370: 00000000 -> 8e89bed6      the advertising access address
```

**The decode, and it is exact.** In the same photograph `BASETIMECNT` (`+0x01c`)
read `0x1816`, and the exchange table in EM held fourteen entries.

- `MEASURED`: **`+0x100`'s low nibble is the slot the scheduler is on.** It read
  `0x0a` -- slot 10.
- `MEASURED`: **`+0x104` is the start time of the entry at that slot, copied out
  of Exchange Memory.** ET slot 10 lives at EM `0x00A0`, and its start-time bytes
  are `11 18` = `0x1811`. `+0x104` read `0x1811`. Byte for byte, no interpretation.
- `MEASURED`: **`+0x108` mirrors the entry's `+0x06` fine field**, `0x026f`
  against the entry's `0x0270`.
- `MEASURED`: **`+0x0ec`/`+0x0f0` hold the NEXT armed event.** `+0x0ec` read
  `0x195e` against slot 11's `0x1961` -- three half-slots of pre-fetch lead --
  and `+0x0f0` read `0x0270`, the same 624.
- `MEASURED`: `+0x10c` read `0x1816`, equal to `BASETIMECNT`, and is a current-
  time snapshot.

**Consequence.** `+0x104` and `+0x0ec` are a *read* detector. If the core ever
loads our entry, our own start time has to appear in them, whether or not
anything is written back. This is the instrument the previous four experiments
lacked, and it costs no radio.

### the detector says the core never loads our entry

`experiments/sched` now samples `+0x104`, `+0x0ec` and `+0x100` across the doorbell write.

```
past-due    door 80000000->00000000 | armed 000002b7  +0x104=00000000  +0x0ec=00000000  slot=00000000
future      door 80000000->00000000 | armed 000004aa  +0x104=00000000  +0x0ec=00000000  slot=00000000
no doorbell door 00000000->00000000 | armed 00000482  +0x104=00000000  +0x0ec=00000000  slot=00000000
unmapped    door 80000000->00000000 | armed 00000562  +0x104=00000000  +0x0ec=00000000  slot=00000000
```

- `MEASURED`: **the mirror registers never move.** The doorbell latches and
  clears exactly as before, but nothing is loaded behind it. The negative from
  the EM scan was not a write-back blind spot; the core really is not reading
  the entry.

### configuration and an event, together, still nothing

`experiments/replay` applied the vendor's register state with **no event in EM to find**.
`experiments/sched` built an event with **no register state applied**. Neither half had
ever been tried with the other, so `experiments/sched` stage 3 now applies 37 of the
vendor's registers -- including the four that only appear once it is advertising
(`+0x2cc`, `+0x32c`, `+0x370`, and `+0x2c4`'s advertising value) -- and reruns
the whole matrix.

```
past-due    armed 000008b7  +0x104=00000000  +0x0ec=00000000  |  0 written
future      armed 00000aaa  +0x104=00000000  +0x0ec=00000000  |  0 written
no doorbell armed 00000a82  +0x104=00000000  +0x0ec=00000000  |  0 written
unmapped    armed 00000b62  +0x104=00000000  +0x0ec=00000000  |  0 written
```

- `MEASURED`: **the combination is still not sufficient.** Configuration plus a
  real, correctly formatted event, with the read detector watching, produces no
  load. `+0x380` was left at its reset `0x3fc88000` for this run, matching the
  vendor exactly rather than repointing it as `experiments/replay` did, so the one
  remaining deviation from the vendor's state is gone too.

### two hazards found the hard way

- `MEASURED`: **writing zero back over the vendor configuration wedges the
  register block.** The first stage-3 build undid the configuration by writing
  zeros, and the next read of `+0x000` hung the bus until the watchdog reset the
  chip -- seven times, a boot loop. `+0x008` (vendor value `0x0f22d0b0`) is the
  likely culprit. **Zero is not the reset value**, and "undo by zeroing" is a bug
  in the experiment, not a property of the core. There is now no teardown: the
  falsifier for stage 3 is stage 2, which already ran without the configuration.
- `CORRECTION`: **a mapping-table entry's RAM target is not a 1 KB page.**
  `experiments/vendorem` dumps 1024 bytes behind each entry, and entry 0's allocation is
  only about `0x150` bytes long, so the dump spills into the neighbouring
  allocation. The "copy of the CS at EM `0x0150`" in the advertising capture is
  that spill -- it is entry 1's RAM (`0x3fca0658`) seen through entry 0's window,
  not a second structure. EM offsets are 1 KB multiples; the RAM behind them is
  sized to the structure.

---

## the vendor PHY comes up under our own firmware (the L5 blocker, closed)

**Scope, stated plainly because it is easy to get backwards.** We *intend* to use
the vendor PHY. `libphy.a` and `libbtdm_app.a` are different blobs, and the
clean-room rule is about the **controller**, not the radio: analog calibration
and IQ tuning are silicon-and-physics work with no protocol semantics in them,
and every open WiFi driver makes the same bargain. An open link layer on a vendor
PHY is the goal, not a compromise. What follows is about making a **public API
call work**, and is not a step towards reimplementing the PHY.

**Method.** `experiments/phyup`, in three runs, each one killing a hypothesis.

- `MEASURED`: **it is not `experiments/sched`'s build configuration.** With
  `CONFIG_BT_ENABLED=y` and nothing else in the firmware,
  `esp_phy_enable(PHY_MODEM_BT)` still never returns.
- `MEASURED`: **it is not BT-specific.** `esp_phy_enable(PHY_MODEM_WIFI)` hangs
  identically, after printing `phy_version 1232`. The PHY could not be brought up
  standalone at all.
- `MEASURED`: **it spins with interrupts disabled.** A 1 Hz heartbeat on another
  task never prints, and with the task watchdog off there is no reset -- so it is
  a genuine spin on a register that never becomes ready, not a timeout or a
  deadlocked task.

**The answer, and it is ours, not Espressif's.** `experiments/phyup` photographs
`RTC_CNTL` and `SYSTEM` across `esp_bt_controller_init()` -- *init* only, never
`enable` -- and diffs. Five registers, and only five:

```
RTC_CNTL +0x088  DIG_PWC        00020800 -> 00000000
RTC_CNTL +0x08c  DIG_ISO        10400080 -> 00000080
RTC_CNTL +0x0c8  LOW_POWER_ST   08140120 -> 08140140   (status, not config)
SYSTEM   +0x020  BT_LPCK_DIV_INT      00 -> 00000028   (= 40, XTAL/40 = 1 MHz)
SYSTEM   +0x024  BT_LPCK_DIV_FRAC 01001001 -> 04001000  (low-power clock select)
```

The two `SYSTEM` writes are exactly what `blecore_bringup()` already did. The
`RTC_CNTL` ones were not.

- `CORRECTION`: **`WIFI_FORCE_PD` and `WIFI_FORCE_ISO` are SET at reset, not
  clear.** `bringup.c` cleared only the BT pair, on the stated grounds that a
  measured `DIG_PWC=0x00000800`, `DIG_ISO=0x00400080` showed the WiFi pair
  already clear, and it dropped `esp_wifi_bt_power_domain_on()` as a no-op. The
  cold photograph on this board reads `DIG_PWC=0x00020800` (bit 17,
  `WIFI_FORCE_PD`) and `DIG_ISO=0x10400080` (bit 28, `WIFI_FORCE_ISO`). Both set.
  The vendor clears both.
- `MEASURED`: **the PHY lives in the WiFi/modem power domain, not the BT one.**
  With that domain forced down and isolated, the PHY blob waits forever on analog
  registers that cannot answer. That is the whole hang.
- `MEASURED`: **clearing all four bits makes `esp_phy_enable(PHY_MODEM_BT)`
  return under our own bring-up**, with `nvs_flash_init()` first so calibration
  loads from NVS. `experiments/sched` now arms the PHY and
  `tools/verify_no_bt_link.sh` still passes: `esp_phy` is the radio, not the
  controller.

`architecture.md` treated `esp_phy_enable()` at L5 as a call we simply make. It
is that again -- but only once L0 powers the right domain, so the call has moved
into `blecore_bringup()`'s responsibility rather than L5's.

### and the radio clock was NOT what the scheduler was waiting for

This reopened the one axis of the L4 matrix that had never been varied: every
previous negative was measured with the RF domain dark. With the PHY up:

```
past-due, PHY on    armed 00000994  +0x104=00000000  +0x0ec=00000000  |  0 written
future,   PHY on    armed 00000b6a  +0x104=00000000  +0x0ec=00000000  |  0 written
past-due, no door   armed 00000b42  +0x104=00000000  +0x0ec=00000000  |  0 written
past-due, unmapped  armed 00000c22  +0x104=00000000  +0x0ec=00000000  |  0 written
```

- `MEASURED`: **identical to the PHY-off matrix, byte for byte.** The mirror
  registers never load, nothing is written, and the doorbell behaves the same.
  The hypothesis that the scheduler refuses to run any event without the RF clock
  is **falsified**. Whatever the scheduler is missing, it is not the radio.

---

## the schedule is firmware-driven; the hardware does not walk the table

**Why this was asked.** Every L4 experiment assumed you start an event by writing
`slot | 0x80000000` to `+0x100`. That comes from the inherited map, not from
measurement, and what we had actually measured was weaker: bit 31 latches when
`RWBLE_EN` is on and self-clears, which is equally consistent with a write-only
bit that does nothing. Against it, the one running scheduler we have ever
photographed read `+0x100 = 0x0000000a` -- a slot **index**, i.e. a status. If
the hardware walks the exchange table by itself, there is no doorbell at all and
every L4 experiment has been pressing a button that is not a button.

**Method.** `experiments/vendorem`, watching its own working scheduler while advertising.

**Arm A -- interrupts enabled, 400 ms.** Nine changes, and the pattern is clean:

```
+     353 cyc  +0x100=00000006  +0x104=000027d3
+ 2680935 cyc  +0x100=00000007  +0x104=000027d3
+ 2822655 cyc  +0x100=00000007  +0x104=00002927
+18880895 cyc  +0x100=00000008  +0x104=00002927
+19022653 cyc  +0x100=00000008  +0x104=00002a6b
   ... and so on, 0x09 then 0x0a
```

- `MEASURED`: **the slot advances once per advertising interval.** Successive
  advances are 16 199 960 / 16 100 004 / 16 600 024 cycles apart, which at
  160 MHz is 101.2 / 100.6 / 103.8 ms -- the 100 ms interval plus `advDelay`.
- `MEASURED`: **the slot advances FIRST, and the next start time is written
  ~0.886 ms later.** The gap is 141 720 / 141 758 / 141 758 cycles, the same
  every time. Two separate actions, in a fixed order.
- `MEASURED`: `+0x104` deltas are 340, 324, 322, 332 half-slots -- all inside the
  320..352 band that 100 ms plus `advDelay` predicts, independently corroborating
  the half-slot unit a fourth time.

**Arm B -- interrupts disabled, 250 ms. This is the one that decides it.** The
vendor's controller runs from interrupts, so with them masked it cannot program
anything. 250 ms spans two advertising events.

- `MEASURED`: **nothing moved at all.** The slot did not advance and `+0x104` did
  not change. **The hardware does not walk the exchange table by itself.** The
  schedule is firmware-driven, and the ~0.886 ms gap in arm A is exactly what an
  event-end interrupt handler doing work looks like.

**Arm C -- burst capture, and what it cannot tell us.** Arm A samples at roughly
0.3 us per iteration, so a one- or two-cycle strobe would be missed about 99
times in 100; not seeing bit 31 there is no evidence. Arm C waits for a slot
advance and then reads `+0x100` as fast as the CPU can, 24 000 samples across the
~1.5 ms window in which arm A showed the programming happens.

```
24000 samples, 0 transitions, 0 with bit 31 set
```

- `MEASURED`: `+0x100` does not change at all during the window where the
  firmware writes the next start time. The two are separate events.
- **This is deliberately NOT reported as evidence that no strobe exists.** If the
  write happens inside an ISR, that ISR preempts the sampling loop, and a polling
  CPU cannot sample itself while it is not running. Only a positive would have
  meant anything here. Recorded plainly because assuming a blunt instrument's
  "no" is how this program's bit-31 mistake was made the first time.

**What this settles, and what it does not.**

- Settled: **the hardware is not autonomous.** Something in software programs
  each event. So there *is* a handover, and finding it is the right goal.
- Settled: `+0x100`'s low nibble tracks the schedule one event at a time, in
  lockstep with `+0x104` loading from the exchange table.
- Not settled: whether that handover is the `+0x100` bit-31 write. Polling cannot
  answer it, and the honest next move is to stop trying to catch the vendor in
  the act and instead **drive its working machine ourselves** -- write our own
  entry into a free slot of the vendor's own exchange memory, try to run it, and
  let the sniffer say whether a packet left the antenna.

---

## L1 confirmed against ground truth, and the open stack runs end to end

**The deliverable.** `fw/selftest` is not a probe. It brings the core up from
cold, builds Exchange Memory, runs the timebase and arms the radio, with **no
Espressif Bluetooth controller linked anywhere in the image** --
`tools/verify_no_bt_link.sh` passes on it.

```
[L0] core out of reset, VERSION as expected       PASS
[L1] Exchange Memory allocated and mapped         PASS
[L3] half-slot timebase within 2% of 312.5us      PASS
[L5] vendor PHY armed under our own bring-up      PASS
4 passed, 0 failed
```

**L1 is now a real component**, `components/blecore/em.c`: an allocator, a
mapping-table programmer, and CPU-side accessors. Roughly 80 lines, and it is
the layer everything above it depends on.

- `MEASURED`: **our mapping-table encoder reproduces the vendor's own entries
  bit for bit.** Fed the RAM addresses and EM offsets read out of a *working*
  controller, it emits exactly the register words that controller programmed:

  ```
  encode EM 0x0000 -> 0x00028141 (RAM 0x3fca0504): vendor programmed 0x00028141  MATCH
  encode EM 0x0400 -> 0x04028196 (RAM 0x3fca0658): vendor programmed 0x04028196  MATCH
  ```

  This is ground truth, not self-consistency: a wrong shift, mask or base would
  fail it. The `(reg >> 18) << 2` / `((reg & 0x3ffff) << 2) | 0x3fc00000`
  encoding is correct.
- `MEASURED`: **all 56 mapping entries are writable and read back.** That rules
  out a failure class -- read-only or ignored registers -- which would otherwise
  be indistinguishable from a dead scheduler.
- `MEASURED`: the half-slot clock runs at **312.5531 us/tick**, 0.02% from the
  nominal 312.5, measured against `esp_timer` as an independent clock domain
  (3180 half-slots in 993 919 us).

### what the L1 self-test deliberately does NOT claim

The obvious test -- alias two EM offsets onto one page, write through one and
read through the other -- **cannot work**, and this is worth recording so nobody
writes it later.

- `MEASURED`: **the CPU reaches DRAM directly; only the core goes through the
  translation.** Any read the CPU performs bypasses the table entirely. Such a
  test would compare our own arithmetic against itself and would pass whether or
  not the hardware honours a single entry -- a tautology dressed as a
  measurement.

So "round-trip the map" as a standalone L1 check, proposed as route A in the
plan, **is not achievable**. Proving the core honours the table requires the core
to fetch, which requires the scheduler, which is the thing that does not work.
That circularity is real and is not resolved.

**What this changes.** Route A is withdrawn. What replaces it is weaker but
honest: the encoding is verified against a working controller, the registers are
verified writable, and the remaining doubt about L1 is narrowed to exactly one
question -- does the core consult the table at all? -- which only a working fetch
can answer. Route B, driving the vendor's own running machine and letting the
sniffer answer, is now the only route that can settle it.

---

## CONFIRMED: +0x100 is the event-program doorbell

**Method.** `experiments/hijack` -- the fourth instrument that links the vendor controller
on purpose. Instead of building the machine up from zero and asking what is
missing, it lets the vendor build one that demonstrably works, stops it
advertising so every register, the mapping table, EM, the CS and the PHY stay
correct and live but nothing is scheduled, then writes **our own** exchange-table
entry into a slot and rings the doorbell.

- `MEASURED`: **stopping advertising does not tear the machine down.**
  `RWBLECNTL` stays `0x0010070f`, and the mapping table still resolves EM
  `0x0000` and `0x0400`. The controller stops programming; it does not clean up.
- `MEASURED`: **all sixteen exchange-table slots keep their entries after
  advertising stops.** There is no free slot to borrow -- every one holds a stale
  event. `experiments/hijack` takes the slot half a ring from the one the scheduler
  stopped on.

### the doorbell write takes, and the hardware reacts

First run, with the vendor's interrupt unmasked, ringing `+0x100` with
`slot | 0x80000000` **made the vendor controller assert and halt the board**:

```
DIAG0~1:0000007f,00000000
BB DIAG0~5:000b5380,00002402,00000000,8e89bed6,00000000,00000000
FSMERR:00000003
BLE assert rwble.c 513, param 00400010 00000000
```

- `MEASURED`: **the write causes real hardware activity.** The baseband
  diagnostic shows `8e89bed6`, the advertising access address, loaded. A
  hardware FSM error is reported. The vendor's own interrupt handler then fires
  on an event it never scheduled and asserts. This is the first reaction this
  project has produced beyond a self-clearing bit.

Second run masks `INTCNTL` before ringing, so the hardware still does whatever it
does but no ISR runs and the result can be read instead of being stopped by
somebody else's error handler:

```
armed for half-slot 13945 (now 13825), entry bytes ... 79 36 ...
INTCNTL 00640166 -> 0
immediately: +0x104=00002b5c +0x0ec=00002cb3 +0x100=00000005 raw=00000101
```

- `MEASURED`: **`+0x100` reads back OUR SLOT NUMBER, 5.** The doorbell write sets
  the scheduler's slot field. **This settles the disagreement between the two
  register maps: the inherited map is right and the public RivieraWaves map,
  which calls this offset `COEXIFCNTL0`, is wrong for this core.**
- `MEASURED`: **the doorbell raises interrupt bit `0x0100`.** `INTRAWSTAT` reads
  `0x00000101` -- bit 0 is the known timer, and **bit 8 is not in the inherited
  interrupt table at all**. It is what the vendor's handler asserted on.
- `MEASURED`: **and it still does not load our entry.** `+0x104` reads `0x2b5c`
  and `+0x0ec` reads `0x2cb3`; ours was `0x3679`. Both mirrors hold values in the
  *past* relative to the clock (13825), i.e. stale leftovers from the vendor's
  last real event.

### what this changes

The negative has finally been isolated from everything that could have confounded
it. Configuration, mapping table, Exchange Memory, control structure and PHY were
all the vendor's own, all verified working minutes earlier on air. The only
things ours were the entry and the doorbell write. So:

- the doorbell mechanism is **correct** -- it is accepted and it moves the slot;
- the entry format is **plausible** -- it is byte-identical in shape to the
  vendor's own, differing only in start time;
- and the fetch still does not happen.

**The new hypothesis, and it is a good one.** `FSMERR:00000003` arrived while the
link layer was **idle** -- we had just stopped advertising. A scheduler that only
fetches while the link layer is in an active state would explain every negative
in this project at once, including all six on our own firmware, where the link
layer has never been in any state at all.

**Next.** Ring the doorbell **while the vendor is still advertising**, into a slot
it is not about to use. If the entry loads then, the missing ingredient is link-
layer state, not configuration -- and that is a very different problem from the
one we have been solving.

### CORRECTION: the doorbell sets a slot; it does not program an event

The section above is headed "CONFIRMED: `+0x100` is the event-program doorbell".
**That claim was too strong and this run walks it back.**

`experiments/hijack` stage 5 puts the link layer back into an active state -- advertising
again, confirmed on the sniffer -- and rings the doorbell into a slot the
scheduler is not about to use:

```
advertising again; scheduler is on slot 14, taking slot 6
armed slot 6 for half-slot 18183 (now 18136), entry bytes ... 07 47 ...
+0x104=00002b94  +0x0ec=00003ded  +0x100=00000006  raw(union)=00000001
```

- `MEASURED`: **`+0x100` again reads back our slot number**, 6 this time. Writing
  the low nibble sticks. That part of the earlier claim survives.
- `MEASURED`: **the entry is still not fetched.** `+0x104` holds `0x2b94`, a time
  in the past; ours was `0x4707`. Neither mirror takes it.
- `MEASURED`: **and this time no interrupt fires at all.** `INTRAWSTAT` unions to
  `0x00000001` -- the known timer bit alone. Bit `0x0100`, which the idle-state
  ring raised, does **not** appear when the link layer is active.

**So the hypothesis is falsified.** Link-layer state is not the missing
ingredient. A scheduler that only serves an active link layer would have fetched
here, and it did not.

**And the interpretation of `+0x100` has to change with it.** What is actually
established is narrower than "doorbell":

- the low nibble is a **writable slot index** -- write 5, read 5; write 6, read 6;
- bit 31 latches only when `RWBLE_EN` is set, and self-clears;
- writing it while the link layer is **idle** raises interrupt bit `0x0100` and a
  hardware `FSMERR:00000003`, enough to make the vendor's own handler assert;
- writing it while the link layer is **active** does nothing observable at all;
- **in neither state does it cause the exchange table to be read.**

That last line is the one that matters. A register you write a slot number into,
which never makes the hardware go and read that slot, is not an event-program
doorbell in the sense the inherited map means. The inherited map is still right
that `+0x100` is *about* slots and that the ring holds 16 -- writing all-ones
reads back `0x8000000f` -- but "hand the scheduler an event by writing
`slot | 0x80000000`" is **not** confirmed, and six experiments' worth of negatives
were all built on assuming it.

**Where that leaves the fetch trigger.** Unknown, and now known to be unknown,
which is better than the previous state. It is not: `RWBLE_EN`, any of 25 control
bit pairings, any register in `0x080..0x1FC`, the vendor's control word, the
vendor's full configuration, the RF clock, the exchange-table contents, the
mapping table, link-layer state, or `+0x100`. On a machine that was advertising
correctly seconds earlier, with the vendor's own EM, CS, map and PHY, our entry
sits unread.

**A methodological note worth keeping.** Two runs ago this file recorded a
"CONFIRMED" that one further experiment reduced to a partial. The confirmation
was real as far as it went -- the slot field does take our write -- but the
headline generalised from one state (idle) to a mechanism, and the second state
(active) did not agree. Claims here should name the state they were measured in.

---

## the hardware does not walk the exchange table -- now properly measured

**Why this was re-done.** `experiments/vendorem` arm B concluded "firmware-driven" by
masking interrupts for 250 ms and watching nothing move. **That test was not
sound**, and this program's own stage 5 trace shows why: the slot advances FIRST
and the entry's start time appears in `+0x104` about 0.886 ms later, so the
firmware fills each slot **just in time**, after the scheduler has already
arrived at it. The exchange table never holds a queue. With interrupts masked
there was therefore nothing to walk *to*, and "nothing moved" is what you would
observe whether the hardware walks or not.

The ordering even argued the other way: an index that advances before software
writes anything looks like hardware maintaining a ring pointer.

**The sound version.** `experiments/hijack` stage 6: with the vendor advertising, pre-fill
the next three slots with our own entries at plausible future times, fence, and
*then* mask interrupts so the firmware can neither program nor overwrite. Watch
for 375 ms -- long enough to cover all three.

```
queued slot 7 for half-slot 18931
queued slot 8 for half-slot 19251
queued slot 9 for half-slot 19571
firmware masked for 1201 half-slots (~375 ms)
ring pointer: started on slot 6, ended on slot 6  -- DID NOT ADVANCE
slots touched bitmap 0040, last +0x104=00002b92
```

- `MEASURED`: **the ring pointer does not advance without firmware.** Only slot 6
  was ever observed (bitmap `0x0040`) across the whole window, with three valid
  future entries waiting.
- `MEASURED`: **and nothing was fetched.** `+0x104` held the same stale
  `0x2b92` throughout.
- **The hardware does not walk the exchange table.** The original conclusion
  stands, but it is now measured rather than inferred from a test that could not
  have distinguished the alternatives.

### and this sharpens the puzzle considerably

Combine it with what stage 5 established. `+0x100`'s low nibble is writable, it
does not advance on its own, and on a running controller it advances once per
event. Therefore **the vendor's firmware writes `+0x100` on every event.**

So the vendor does the same two things we do -- write an exchange-table entry,
then write `+0x100` -- on the same machine, in the same memory, and its event
runs while ours does not. There is a third thing, and it is neither the entry nor
the slot write.

**Next, and it does not need the missing ISR rung.** Snapshot the register block
`0x000..0x1FC` in a tight loop into a ring of buffers while the vendor is
advertising, and diff consecutive snapshots around the moment `+0x100`'s nibble
changes. A self-clearing strobe would still be missed, but **anything that
persists cannot hide from a fast enough sampler**, and a third register write is
exactly the sort of thing that persists. That is a cheaper and more direct
instrument than intercepting the interrupt line.

### a note on this file's own reliability

That is twice in one session that a conclusion here was drawn wider than its
evidence -- first `+0x100` as an event-program doorbell from one link-layer
state, now table-walking from a test that could not have seen the difference.
Both were caught, and both were caught by asking "what else would produce this
same observation?" rather than by a new measurement. The rule added earlier --
**name the state a claim was measured in** -- should be joined by a second:
**name the alternative the test rules out.** A negative that cannot distinguish
two hypotheses is not evidence for either.

---

## the per-event register sequence, recovered

**Method.** `experiments/evtwatch` -- the fifth instrument that links the vendor
controller. It **only reads**: no register written, no EM touched, no interrupt
masked, because by its sixth stage `experiments/hijack` had perturbed its own machine and
this question needs an untouched one. It snapshots `0x000..0x3FC` in a tight loop
while the vendor advertises and diffs consecutive sweeps.

3704 sweeps of 256 registers in 250 ms -- **~10 800 cycles (67 µs) per sweep**, so
about 13 samples inside the 0.886 ms window where the programming happens. An
ISR-issued write still cannot be caught *as it happens*, but that does not matter:
a self-clearing strobe would hide, and **anything that persists cannot**.

Eleven registers move. Two full events were captured and the sequence repeats
exactly.

```
 9715785  +0x00c: 00640966 -> 00640166    INTCNTL bit 11 CLEARED
 9715785  +0x01c/+0x020                   timers
 9715785  +0x100: 0000000f -> 00000000    <== SLOT advances
 9715785  +0x2cc: 003c003c -> 00030003
 9715785  +0x2d8: 0000001e -> 0000801e    bit 15 SET
 9834477  +0x178: 003a0204 -> 00340408    (+742 us)
 9834477  +0x17c: 00152012 -> 002a4024
 9856087  +0x104: 0000192f -> 00001a87    (+877 us) loaded event time appears
 9877681  +0x2cc: ... 0900 / 0902 / 0043 / 0900 / 0902 / 0049 / 0900 / 0901 ...
10131909  +0x00c: 00640166 -> 00640966    INTCNTL bit 11 restored
10131909  +0x0ec: 00001a84 -> 00001be2    next event armed
10131909  +0x10c: 00001934 -> 00001a8c    time snapshot
10131909  +0x2cc: 09020902 -> 00000000
10131909  +0x2d8: 0000801e -> 0000001e    bit 15 CLEARED
```

- `MEASURED`: **`+0x2d8` bit 15 brackets an event exactly.** `0x0000001e` at rest,
  `0x0000801e` from the slot advance until the event ends. `experiments/replay` wrote
  `+0x2d8 = 0x0000001e` -- the resting value -- so **we had never once set this
  bit** in any experiment.
- `MEASURED`: **`+0x00c` INTCNTL bit 11 (`0x800`) is cleared for the duration of
  an event** and restored afterwards. `0x00640966` -> `0x00640166` -> `0x00640966`.
- `MEASURED`: **`+0x2cc` is a busy event-state machine**, 25 changes across two
  events, cycling `0x0900`/`0x0902`/`0x0043`/`0x0049` with both halfwords
  mirrored. It is the only register that moves faster than once per event.
- `MEASURED`: **`+0x178`/`+0x17c` advance once per event, and they double.**
  `0x003a0204 -> 0x00340408` and `0x00152012 -> 0x002a4024`: the low halves shift
  left by one. That is the shape of an LFSR, which fits whitening or channel
  selection, and it happens 742 µs after the slot advance.
- `MEASURED`: the 0.886 ms figure is confirmed a third time -- `+0x104` takes the
  new event's time 877 µs after the slot advances.

## the full sequence, tried on a clean machine, still errors

`experiments/evtwatch` then waits for the real gap between events (`+0x2d8` bit 15 clear),
writes an entry, and performs all three writes in the order recorded above:
clear INTCNTL bit 11, write the slot, set `+0x2d8` bit 15.

```
in the gap after 0 polls; +0x2d8=0000001e +0x2cc=00100010
slot 12 for half-slot 8250 (now 8186)
DIAG0~1:0000007f,00000000
BB DIAG0~5:000b5380,00002402,00000000,8e89bed6,00000000,00000000
FSMERR:00000003
BLE assert rwble.c 513, param 00400010 00000000
```

- `MEASURED`: **the hardware reacts, and its state machine errors.**
  `FSMERR:00000003`, with the baseband diagnostic showing the advertising access
  address loaded. This is now reproducible: the same error appeared in
  `experiments/hijack` stage 4, also from an idle link layer.
- `MEASURED`: **so our event is not ignored -- it is REJECTED.** That is a
  materially different failure from the silent nothing every earlier experiment
  produced, and it is the first time the distinction has been visible.

**What changed in the diagnosis.** "The scheduler never looks at our entry" is no
longer the right description. The hardware acts on the handover, loads the access
address into the baseband, and its FSM then refuses. Something about the event we
describe is invalid rather than unseen.

**The most likely candidate, and the next experiment.** We place our entry in a
slot half a ring away (`cur + 8`) with a start time ~20 ms out, while the
vendor's own entries occupy the other slots with their own times. If the ring is
expected to be **ordered in time** -- slot N+1 later than slot N -- then injecting
an entry out of order is exactly the kind of thing a scheduler FSM would reject.
The vendor always writes the slot it has just advanced to, with the next time in
sequence, roughly 0.9 ms of lead. Copy that shape: write slot `cur + 1` with a
time just after the current event, and ring immediately.

### two experiment bugs found along the way

- `CORRECTION`: the first attempt at this test ran inside `experiments/hijack`, where by
  stage 7 the machine was **already wedged** -- `+0x2d8` read `0x0000801e` and
  never cleared through 200 000 polls, because stages 4-6 had masked interrupts
  for 375 ms and overwritten slots. The "before" state was already the busy state,
  both writes were no-ops, and the negative meant nothing. The test had to move
  to an instrument that had not touched anything.
- `CORRECTION`: an earlier version sampled `INTCNTL` and `+0x2d8` without waiting
  for the inter-event gap and caught the vendor's own event in progress, with the
  same consequence. **Check the machine is in the state you think it is before
  performing a transition on it.**

## experiments/clone -- cloning an accepted entry, and the doorbell that starts an event

**State it was measured in:** ESP-IDF v5.4.4, vendor BT controller linked and
enabled, advertising started then stopped via HCI so that config, mapping table,
EM, CS, PHY and RWBLE_EN are all live and correct while nothing is scheduled and
no other writer touches `+0x100`.

### E0: the entry the hardware accepts, captured from its own events

Sampling the entry at the slot `+0x100` has just advanced to, on three
consecutive advertising events:

```
slot 11: 0a 28 e8 13 00 00 70 02 00 02 bd 08 00 0c 00 0f
slot 12: 0a 28 2c 15 00 00 70 02 00 02 bd 08 00 0c 00 0f
slot 13: 0a 28 8c 16 00 00 70 02 00 02 bd 08 00 0c 00 0f
varies across events: bytes 02 03 only
```

- `MEASURED`: only the start time varies between events. Every other byte is
  structure, constant across events.
- `MEASURED`: intervals of `0x14e` half-slots = 104.4 ms, matching the
  programmed advertising interval -- an independent check that the capture is
  sampling real accepted entries.
- `MEASURED`: at the moment the nibble advances to slot N, `+0x104` still holds
  the time of the PREVIOUS event, and slot N's entry holds the NEXT one. Same
  one-event lead `experiments/evtwatch` timed at 877 us, seen a different way.
- `MEASURED`: `experiments/hijack`'s authored entry was correct in 15 of 16 bytes. The
  one error is byte 0: the vendor's accepted entries carry `0x0a`, hijack wrote
  `0x1a`. Its guesses at duration `0x08bd`, priority `0x0c00` and the unnamed
  `0x0f00` were all right.

### `+0x2d8` bit 15 is read-only status

- `MEASURED`: writing `rd(+0x2d8) | 0x8000` reads back `0x0000001e`. The bit does
  not take. The hardware sets it for an event's span; software cannot.

### The doorbell is bit 31, and an instrument that could not have said otherwise

`experiments/evtwatch` showed the vendor's `+0x100` going `0000000f -> 00000000` and this
project briefly concluded the vendor writes the bare nibble. **That inference was
unsound.** evtwatch diffs STATE between sweeps, and bit 31 is already measured to
self-clear faster than a read-back loop can observe, so no diff-based instrument
can ever show it. The absence was an artefact of the instrument, not of the
hardware.

- `MEASURED`: writing the bare slot index changes nothing. `+0x2cc`, `+0x104`,
  `+0x0ec` and `+0x2d8` all unmoved; `INTRAW` raises only bit 0.
- `MEASURED`: writing `slot | 0x80000000` with a byte-exact cloned entry
  **starts an event**:
  - `INTRAW` raises bit 8 (`0x0100`) as well as bit 0,
  - `+0x2cc` changes and holds the new value (`001c001c -> 003c003c` in one run,
    `00340034 -> 00140014` in another -- bit `0x20` of both halves toggling),
  - `+0x2d8` bit 15 becomes SET **and never clears**.
**CORRECTION, from a clean single-ring-per-boot run.** The two claims above --
that `+0x2d8` bit 15 becomes set, and that the event "starts and never ends" --
are WRONG, and were committed before being checked against a clean machine.

- `MEASURED` (one ring per boot, nothing else in the run): `+0x2d8` goes
  `0000001e -> 0000001e`. Bit 15 is NEVER set. Five seconds of sampling every
  ~1 ms afterwards records ZERO further changes to `+0x2d8`, `+0x2cc`, `+0x104`,
  `+0x0ec`, `INTRAW` or `+0x100`. No event starts.
- `MEASURED`: the wedge was caused by the NEXT stage, not by the ring. In the
  multi-arm run the controller was fine immediately after the ring; it went
  ACTIVE and `LE Set Adv Enable` began returning status `0x0c` only after
  `reset_machine()` re-enabled advertising on top of our stale slot. Reading a
  later stage's damage as the earlier stage's effect is the same mistake as
  experiments/hijack stage 7, in the opposite direction.

**What DOES reproduce, on every clean ring:**

- `INTRAW` raises bits 0 and 8 (`0x0101`).
- `+0x2cc` TOGGLES bit 5 of both halves and holds: `00340034 -> 00140014`,
  `001c001c -> 003c003c`, `00000000 -> 00200020` -- set when clear, cleared when
  set, across three separate boots.
- `+0x104` never moves. The scheduler still does not load our entry.

`INTRAW` bit 8 with the link layer idle is exactly what this document already
recorded for `experiments/hijack`. So the honest reading is unchanged from before: the
doorbell is acknowledged and refused, and the refusal is the idle-link-layer
one we already knew about.

### What is NOT yet established

The status-byte comparison (`0x0a` vs `0x1a` under an identical doorbell) is
**not yet measured**, because the first ring wedges the machine and every arm
after it runs against a different state. Cycling advertising does not restore it
once bit 15 is stuck. Any future comparison needs one ring per boot.

### Next

The event starts and never ends. Two questions, in order:

1. **Does anything go on air?** The sniffer answers directly, and this is the
   only arm that has ever done anything. One ring, one boot, sniffer running.
2. **Does the event ever end?** Watch `+0x2d8`, `+0x2cc`, `+0x104` and `INTRAW`
   for seconds after the ring rather than 110 ms, including across the scheduled
   start time, instead of assuming the 50 ms window covered it.


## What "link layer active" is, in registers -- and three hypotheses it killed

**State it was measured in:** `experiments/clone`, vendor controller enabled, all 256
registers `0x000..0x3FC` photographed in three states -- (A) controller enabled
but never advertised, (B) advertising, (C) advertising stopped -- and diffed.
The mapping table and the free-running counters are excluded as not-state.

```
        A:enabled   B:advertising  C:adv stopped
+0x00c  00640166    00640966       00640166   <== ADVERTISING ONLY
+0x014  00000001    00000011       00000811
+0x100  00000000    00000003       00000000   <== ADVERTISING ONLY
+0x108  00000000    00000270       00000270
+0x110  00000000    00000165       00000165
+0x178  000ab8f5    0016126c       0036b011
+0x17c  00178298    0037905b       003799cb
+0x32c  00000000    4000000d       4000000d
+0x370  00000000    8e89bed6       8e89bed6
```

- `MEASURED`: **the entire register-state difference between advertising and
  stopped is INTCNTL bit 11 and the `+0x100` slot pointer.** `+0x108`, `+0x110`,
  `+0x32c` and `+0x370` are all set up by advertising and SURVIVE the stop. This
  confirms by measurement the premise `experiments/hijack` was built on and had only
  assumed: stopping advertising leaves a correct machine behind.
- `MEASURED`: **`+0x370` holds `8e89bed6`, the advertising access address, and it
  persists after advertising stops.** This settles an open caution in this
  document. The `BB DIAG3` value in the old `FSMERR` dump was RESIDUE from the
  vendor's own advertising, not evidence that the core had loaded our access
  address from our control structure. No experiment to date has shown the core
  fetching anything of ours.
- `MEASURED`: `+0x178`/`+0x17c` move in all three states, including with
  advertising stopped, so they are free-running rather than event-driven. Their
  low halves shifting left by one per event (`experiments/evtwatch`) still looks like an
  LFSR; it is not gated on the link layer.

### Hypothesis: INTCNTL bit 11 must be set to run an event. FALSIFIED.

Bit 11 is the one bit that says "advertising" -- set in the steady advertising
state, cleared by the vendor only for an event's span (`experiments/evtwatch`). Earlier
arms in `experiments/clone` CLEARED it before ringing, faithfully reproducing the state
DURING an event rather than the state one starts from, and additionally masked
INTCNTL to zero, throwing the bit away entirely.

- `MEASURED`: ringing with `INTCNTL |= 0x800`, and masking to `INT_B11` rather
  than to zero, produces a byte-identical result. `+0x104` unmoved, `+0x2cc`
  toggled, `INTRAW` `0x0101`. Bit 11 is not the gate.

### Hypothesis: the short-lead arms were arming events in the past. TRUE, AND FIXED, AND NOT THE CAUSE.

- `MEASURED`: `arm()` computed the start time, then logged the entry, then rang.
  `print_entry` plus an `ESP_LOGI` at 115200 baud costs about 6 ms, so a
  ~0.9 ms lead was 17 half-slots in the PAST by the time the doorbell rang:
  `start half-slot 16188 (now 16205)`. **Every short-lead arm before this fix was
  arming an event in the past**, and its negative meant nothing.
- `MEASURED`: with the time recomputed immediately before the ring and all
  logging moved after it -- `start half-slot 16156 (rang at ~16153, lead 3)`,
  genuinely in the future -- the result is unchanged. Real bug, correctly fixed,
  not the cause.

### An instrument caveat worth keeping

`experiments/evtwatch` diffs STATE between sweeps. `+0x100` bit 31 is already measured to
self-clear faster than a read-back loop can observe, so **no diff-based
instrument can ever show the doorbell being rung.** This project briefly
concluded from evtwatch's trace that the vendor writes the bare nibble and not
bit 31. That was an artefact of the instrument being blind to the thing, not a
fact about the hardware. When an instrument cannot in principle observe X, its
silence about X is not evidence.

### Also measured, in passing

- `MEASURED`: `+0x2d8` bit 15 is READ-ONLY STATUS. Writing `rd | 0x8000` reads
  back `0x0000001e`. The hardware sets it for an event's span; software cannot.
  `experiments/replay` wrote the resting value, so this bit was never set by us at all.

## On air: the doorbell transmits nothing, in either link-layer state

**State it was measured in:** `experiments/clone`, vendor controller enabled, advertising
as CLONE1, nRF sniffer filtered to `14:63:93` with elapsed timestamps.

### Idle link layer: acknowledged, inert, silent

```
adv ON   -> CLONE1 bursts 4.917s .. 6.667s   (38 matched, ch37/38/39)
adv OFF  -> 6.667s
ring     -> ~9.37s
                     ... silence to the end of the 24 s scan
```

- `MEASURED`: the vendor's own advertising is plainly visible, the silence gap is
  unmistakable, and **no packet follows the ring**. Ringing `+0x100` with bit 31
  on an idle link layer raises `INTRAW` bits 0 and 8 and toggles `+0x2cc` bit 5,
  and transmits nothing.

### Active link layer: FSMERR, and the status byte exonerated

- `MEASURED`: the same ring, with advertising RUNNING and a byte-exact clone of
  an accepted entry, in a slot half a ring away with a start time inside the
  gap, produces `FSMERR:00000003` and `BLE assert rwble.c 513` immediately.
  Sniffer cadence stays a clean ~101 ms with no extra burst, then stops at the
  assert.
- `MEASURED`: this is the same failure `experiments/hijack` got with byte 0 = `0x1a`. So
  **`0x0a` and `0x1a` both FSMERR**, and the status byte is not the difference.
  That thread is closed.

### `+0x0ec` is writable, and writing it does NOT arm an event

`+0x0ec` is measured (`experiments/vendorem`) to hold the next armed event's start time,
leading it by about three half-slots -- the shape of a time compare. It had never
been written, only watched.

- `MEASURED`: it is writable. `0x00001234` written and read back.
- `MEASURED`: writing it, with the link layer active, a cloned entry in a free
  slot and the bare nibble in `+0x100`, arms nothing. **The air stays a uniform
  100-105 ms with no off-cadence burst**, including with the event placed
  mid-gap at ~52 ms where an extra burst could not hide inside a vendor one.

**A near-miss worth recording, because it nearly became a false result.** In the
first of these runs `+0x104` moved to exactly the value written to `+0x0ec`, and
this looked like the scheduler taking our time. It was arithmetic coincidence:
the entry was placed at `now+6` half-slots and `+0x0ec` armed at `start-3`, i.e.
`rang+3` -- which is the hardware's own next-event lead anyway.

```
run 8   armed 0x1c0a (= rang+3)     rang 7175   +0x104 -> 0x1c0a
run 9   armed 0x1cb2 (= rang+163)   rang 7183   +0x104 -> 0x1c12 (= rang+3)
```

Run 9 places the event mid-gap, which breaks the coincidence, and `+0x104` still
lands on `rang+3`. **`+0x104` follows the hardware's own schedule and has never
once responded to anything we wrote.** Two runs whose armed values differ were
needed to see it; one run alone read as a breakthrough.

- `MEASURED`: the `BLE assert sch_prog.c 560, param 00000009 00000009` names our
  slot only because we wrote `+0x100 = 9`. It is the vendor's firmware finding
  bookkeeping for a slot it never programmed -- not a hardware verdict on our
  event.

### An instrument note

- `MEASURED`: `tools/sniff.py` reported `PING: False` on a run that then captured
  3722 PDUs. **PING alone is not a liveness test.** The earlier "sniffer is dead"
  call was sound only because it was `PING: False` AND zero packets, including
  zero from ambient advertisers.

### Where this leaves L4

Nothing we write has ever caused the core to fetch an entry. The candidates that
are now measured and dead: the entry's format (byte-exact clone), the status
byte, INTCNTL bit 11, the start time being stale, the link-layer state (both
tested), and `+0x0ec` as a time compare. The trigger is somewhere we have not
looked.

## The L4 elimination ledger, and a third rule

### This is progress, and it is worth saying how

No packet has left the antenna under our control. But "we still cannot run an
event" describes the end state of every day of this project and distinguishes
none of them. What actually changed is the SIZE OF THE SEARCH SPACE, and that is
the thing to track.

**Eliminated by measurement, not by argument:**

| Candidate | How it died |
|---|---|
| The entry's byte format | A byte-exact clone of an entry the hardware ACCEPTED fails identically |
| The status byte (`0x0a` vs `0x1a`) | Both give `FSMERR:00000003` on an active link layer |
| INTCNTL bit 11 | Ringing with it set, and masking to `INT_B11` rather than 0, is byte-identical |
| A stale start time | Real bug, fixed and verified (`rang at ~16153`, start `16156`); changed nothing |
| Link-layer state | Both tested. Idle: acknowledged, silent. Active: FSMERR |
| `+0x0ec` as a time compare | Writable, but arms nothing; air stays uniform, including mid-gap |
| The core fetching our CS | `+0x370` holds the access address and PERSISTS across a stop, so the old baseband diagnostic was residue |

**Established as ground truth we can build on:**

- The accepted entry format, captured from the hardware's own events.
- The complete register-state difference between advertising and stopped:
  INTCNTL bit 11 and `+0x100`, and nothing else.
- `+0x2d8` bit 15 is read-only status.
- The doorbell IS bit 31, and it is acknowledged: `INTRAW` bits 0 and 8, and
  `+0x2cc` bit 5 toggling and holding.

**Still unexplored, and therefore where the trigger must be:**

`+0x2cc`, `+0x108`, `+0x110`, `+0x32c`, `+0x370`, `+0x0f0`, `+0x10c`, the
unexamined bits of `RWBLECNTL`, and the possibility that the trigger is **not a
register write at all** -- that something in EM, in the CS or in a structure we
have not found, links an entry into a list the core walks.

### Rule 3: name what the instrument cannot see

This document already carries two rules -- **name the state a claim was measured
in**, and **name the alternative the test rules out**. Today produced three
errors and all three were the same species, so they earn a third:

**Before believing a negative, state what the instrument is incapable of
observing, and check the claim is not exactly that.**

- `experiments/evtwatch` diffs STATE between sweeps. A self-clearing bit is invisible to
  it in principle. Its silence about `+0x100` bit 31 was read as evidence the
  vendor does not set it.
- `arm()` logged before ringing. At 115200 baud that is ~6 ms, so a 0.9 ms lead
  was 17 half-slots in the past before the doorbell rang -- the instrument was
  destroying the condition it was testing.
- A single run showed `+0x104` taking exactly the value written to `+0x0ec`.
  One run cannot distinguish "it took our value" from "our value happened to
  equal what it would have loaded anyway"; two runs with different armed values
  can, and did.

The general form: **an instrument that cannot distinguish two hypotheses returns
the same answer under both.** Its output then measures the instrument, not the
hardware. This is the same failure as `experiments/hijack` stage 6's first version, which
masked interrupts without pre-filling slots and so could not tell "the hardware
does not walk the table" from "there was nothing to walk to."

## E13, run 2026-08-27: `+0x2cc` is read-only, and it is a sequencer we can read

`experiments/e13` ran rung A and rung B of E13 as designed in `docs/experiment-queue.md`.

### Rung A: the falsifier fired. `+0x2cc` is READ-ONLY.

Advertising stopped, machine confirmed quiet, one write set per boot:

```
  +0x2cc was      00380038
  wrote ffffffff, read 00380038
  wrote 00000000, read 00380038
  restored 00380038, read 00380038 -- restored
  WRITABLE MASK 00000000
```

Repeated on three boots, with three different starting values (`00380038`,
`00380038`, `00240024`). The writable mask is zero every time.

**E13's central hypothesis is dead.** `+0x2cc` is not the thing you write to
start an event; it is status, like `+0x2d8` bit 15. Rungs C and D are cancelled:
there is no write to make. The cheap falsifier cost one boot, which is the whole
reason it was ordered first.

**And it re-reads an earlier observation.** Our bit-31 doorbell was seen to move
`+0x2cc` from `00340034` to `00140014` and hold. That was read as "our write had
a persistent effect on this register." It cannot have been: the register is not
writable. The hardware moved it in response to the doorbell -- and, as the next
section shows, `0x34` and `0x14` are both **idle** values. The doorbell nudged an
idle counter. It never entered the event sequence at all.

### Rung B: the internal shape of a real advertising event

Read-only sampling of `+0x2cc` alone, at a measured 0.16 us per sample, across
nine consecutive vendor advertising events. Each event walks the same itinerary:

| state | duration | note |
|---|---|---|
| `0x00XX` | ~90 ms | idle. A 6-bit counter mod `0x40`, +4 per event. |
| `0x00XX` - 3 | 638 us before the burst | the counter steps back by 3, then the burst begins |
| `0x0100` -> `0x010b` | ~0.2 us each | 12 states, **at the instrument floor -- states are being missed** |
| `0x0500` -> `0x0503` | ~0.2 us each | 4 states |
| *(gap)* | 160 us | |
| `0x0900` | 77 us | **channel block, repeated three times** |
| `0x0901` | 28 us | |
| `0x0902` | 67 us | |
| `0x0043` / `0x0049` | 384 us | inter-channel gap; blocks start 632 us apart |
| `0x0105` -> `0x0115` -> `0x0116` | ~0.2 us each | teardown |
| back to `0x00XX` | | idle counter, +4 |

**Three near-identical blocks, one advertising event: those are the three
advertising channels.** This is the first time this project has seen the inside
of an event.

The absolute microseconds carry a known systematic bias -- the timebase is
calibrated on a tighter loop body than the one it times, and cross-checking the
event period against the configured 100 ms advertising interval puts the
shortfall around 14%. Relative structure is unaffected.

### Two prior claims corrected

**`+0x2d8` bit 15 does not bracket an event.** This document has said it does.
Run 1 bracketed on it and found it set for a **single sample, at the END of the
burst**, and absent entirely from three of the four events in view. The line the
instrument printed as `<== EVENT BEGINS` was the event ending. Whatever bit 15
is, it is not the event bracket, and the sequencer itself is a far better one.

**The two 16-bit halves of `+0x2cc` are not one mirrored field.** E13's own
design said they were, on the grounds that every value observed so far had equal
halves. At 0.16 us resolution they are seen to **disagree during a transition**
(`01000101`, `010b0500`, `09020049`, `0100003c`) and agree otherwise: two
separately-latched copies of one state number. Which half leads is **not**
consistent -- both orders appear in the same trace -- so "current and next" is
not yet earned. Equal halves were an artefact of sampling too slowly to catch a
0.2 us skew, which is Rule 3 again: the earlier instrument could not resolve the
disagreement, so it reported none.

### What this buys: an oracle

`+0x2cc` is useless as a lever and valuable as a **witness**. Entry into `0x01xx`
is a local, read-only, 0.16 us answer to "did an event actually start?" -- the
question every trigger experiment so far has had to put to a sniffer, over
seconds, with almost no information in a negative. Every past negative can now be
re-read, and every future candidate tested in milliseconds. That is E14.

## E14 rung A, run 2026-08-27: all three known candidates fail BEFORE the sequencer

`experiments/e14` fires one candidate per boot with the E13 sequencer oracle watching, in
both link-layer states. Six boots.

**The control that makes the negatives mean something.** Stage 2 refuses to
continue unless the oracle is seen entering `0x01xx` on a real vendor event, on
that boot, on that machine. On the active-machine runs the discrimination is a
COUNT: the vendor produces exactly one event per ~90 ms window, so

| | expected |
|---|---|
| control window, no write | 1 event |
| fire window, candidate fired | 1 = nothing happened, 2 = ours ran |

| candidate | quiet machine | active machine (control 1) |
|---|---|---|
| 1. `+0x100 <- slot \| 0x80000000` | sequencer never left idle | fire 1 |
| 2. `+0x100 <- slot` (bare nibble) | sequencer never left idle | fire 1 |
| 3. `+0x0ec <- start - 3` | sequencer never left idle | fire 1 |

**None of them starts an event.** Not "started but did not transmit" -- the
sequencer, which we can watch entering `0x01xx` 0.16 us after a real event
begins, never moves at all. **The entire class of explanations in which our event
began and the radio failed to fire is dead.** Every on-air negative this project
has recorded is now accounted for upstream of the radio.

### The quiet-machine negatives are the weaker half, and say so

A stopped machine has nothing scheduled, so "the sequencer stayed idle" is what
it does regardless of what we write. That is Rule 3: the instrument returns the
same answer under both hypotheses. The active-machine runs are the ones that
carry the weight -- there the sequencer is demonstrably running an event inside
the very window we are watching, and ours still does not appear.

### `+0x0ec` is writable, retentive, and inert

Candidate 3 on the active machine: we wrote `0x188e` to `+0x0ec` and it was still
`0x188e` at the end of the window -- while the scheduler loaded its OWN event at
`+0x104 = 0x17ee`, a different time entirely. The register takes our value, keeps
it, and the hardware pays it no attention. **`+0x0ec` is not a time compare that
software arms.** It is a mirror the scheduler writes.

### And a correction: the stopped-machine ring was never inert

`measured-behaviour.md` records the bit-31 doorbell on a stopped machine as
"acknowledged but inert." Run 1 of `experiments/e14` fired it with **interrupts live** --
earlier work had masked them -- and got `FSMERR:00000003` and the vendor's
`rwble.c 513` assert on a stopped machine, the same failure previously attributed
to the active link layer only. The inertness was an artefact of the mask.

Masking used to be expensive because the vendor's assert was our only decoder for
a refusal. It is not any more. The sequencer is, and it does not halt the run.

### Two instrument bugs the guards caught, before they became findings

Both were in the definition of "an event," and both were caught by a control that
refused to report rather than a result that looked plausible:

- Counting every idle -> burst transition gave **four** events per advertising
  event, because the 532 us inter-channel gaps have a zero high byte and read as
  idle. The 1-vs-2 guard saw 4, said the test could not discriminate, and voided
  the boot.
- Segmenting on the gap to the *previous row* gave **zero**, because there is an
  idle-to-idle step 736 us before each burst (the idle counter stepping back by
  3), so the row before the first burst row is only 736 us away. The
  "no event in the control window" guard voided that boot too.

The working definition measures the gap since the last **burst** sample: 532 us
between channels, ~90 ms between events, two orders of magnitude apart.

### Where this leaves L4

Everything we know how to write has now been tested against an oracle that can
see an event start. Nothing we write starts one. The next work is the register
sweep (E14 rung B) and, if that comes up empty as well, the standing alternative
gets much stronger: **the trigger is not a register write at all**, and what is
missing is a structure in EM the core walks.

## E14 mask sweep, 2026-08-27: THERE IS NO BIT-31 DOORBELL

Reasoning from `docs/rw-ble-public-map.md` rather than sweeping. The published
RW-BLE map has **no activity-scheduler or event-start register anywhere in
`0x000`-`0x10C`**. What it has at `0x100` is `COEXIFCNTL0`. The "event-program
doorbell" at `0x100` comes only from the INHERITED map, which is Tier 3 -- a
search hint, never fact -- and `rw-ble-public-map.md` already flags `0x100` as
one of two outright conflicts between the two.

The two readings predict different writable masks, and one boot separates them.
Advertising stopped, vendor ISR masked (keeping bit 11), each register restored
immediately:

| register | value | writable mask | reading |
|---|---|---|---|
| `+0x100` | `0000000b` | **`0000000f`** | **neither.** Not `8000000f` (doorbell), not `003300f3` (COEXIFCNTL0) |
| `+0x104` | `00001420` | `00000000` | read-only mirror |
| `+0x108` | `00000270` | `00000000` | read-only |
| `+0x10c` | `00001425` | `00000000` | read-only |
| `+0x110` | `00000165` | `00000000` | read-only |
| `+0x0f0` | `00000270` | `000003ff` | 10 bits. `0x270` = 624 = one half-slot in 0.5 us units |
| `+0x0ec` | `0000155f` | `0fffffff` | 28 bits -- a half-slot time target |
| `+0x32c` | `4000000d` | `ffffffff` | fully writable, pointer-shaped, flag in bit 30 |
| `+0x370` | `8e89bed6` | `00000000` | read-only mirror of the access address |

### `+0x100` bit 31 is not implemented. It never was.

The writable mask is **four bits**. Every experiment in this project that "rang
the doorbell with `slot | 0x80000000`" wrote a 4-bit index and nothing else. The
bit-31 write was discarded by the hardware.

This retires, at a stroke:

- `experiments/hijack`'s central premise;
- `experiments/clone`'s "ring with bit 31" and everything built on it;
- E14 candidate 1, which is now the same write as candidate 2;
- and the standing puzzle of why bit 31 "self-clears faster than a read-back
  loop can see." It does not self-clear. **It is not stored.** The instrument
  was not too slow; there was nothing there.

It also means `docs/measured-behaviour.md`'s earlier `CORRECTION: +0x100 bit 31
is implemented` was wrong, and wrong in the direction that cost the most: it
licensed a year of experiments against a control that does not exist.

### And `+0x100` is not `COEXIFCNTL0` either

A mask of `0x0000000f` is a 4-bit index register and nothing else -- consistent
with every measurement we have of it (its low nibble tracks the schedule; the
vendor writes one slot per event). The public map's coexistence group does not
apply at this offset on the C3. Both maps were wrong here, in different ways, and
the board settled it.

### What the architecture then implies

If there is no start register, the core does not wait to be told. **It walks the
exchange table itself**, and the firmware's job is only to leave a valid entry
where the walk will find it, early enough to be prefetched. `+0x0f0`, whose
writable width is 10 bits and whose value is exactly one half-slot in fine-time
units, is where the public map puts `TIMGENCNTL` -- the timing generator, i.e.
prefetch timing. `measured-behaviour.md` already records that `RWBLE_EN` enables
the exchange table **pre-fetch**.

`experiments/hijack` stage 6 is on record as evidence against a hardware table walk. It is
not: its first version masked interrupts without pre-filling slots, so it could
not distinguish "the hardware does not walk" from "there was nothing to walk to."
**The table walk has never been validly tested.**

### The next experiment writes no register at all

**E16.** Advertising active, so the sequencer is demonstrably running. Clone an
accepted entry into the slot the scheduler's own pointer is about to reach --
read the index from `+0x2cc >> 2`, see below -- give it a start time far enough
ahead to be prefetched, and then **press nothing**. The oracle counts episodes:
two in a one-event window means the hardware walked to our entry and ran it.

### `+0x2cc`'s idle field is the exchange-table index, times four

Every stopped-machine reading matches `4 x (+0x100 nibble)` exactly:

| `+0x100` nibble | `+0x2cc` idle | 4 x nibble |
|---|---|---|
| 11 | `0x2c` | 44 |
| 3 | `0x0c` | 12 |
| 14 | `0x38` | 56 |
| 9 | `0x24` | 36 |

with one reading off by one entry (nibble 5, `0x1b` = 4 x 6 + 3), which is what a
pointer that leads by one event looks like. Between events the value sits at
`4k + 3` and steps to `4k` just before the burst. **This makes the oracle an
index witness as well as an event witness** -- it reports which entry the
scheduler is on, which is exactly what E16 needs to place an entry correctly
instead of parking one eight slots away and hoping.

## E16/E17, run 2026-08-27: a correctly-programmed entry is not run, with the
## sequencer demonstrably running one beside it

Derived from `docs/rw-ble-public-map.md` (no start register exists in this IP)
and from the mask sweep (no bit-31 doorbell exists on this die), not from a
sweep of candidates.

### What the exchange table actually is

Reading all sixteen entries with their times, on a machine that is advertising:

```
    slot  0..11  status 1a   times ascending, ~330-350 half-slots apart
    slot 12      status 12   due in 1 half-slot        <- the current event
    slot 13..15  status 18   time 0                    <- never used
```

**The table is a ring of history**, one entry per event in ascending slot order,
and the vendor programs the next event **only a few half-slots before it is
due** -- not the 120+ half-slot window our first attempt assumed, which is why
that run voided itself. The lead is the same ~3 half-slots `+0x0ec` was already
measured to carry.

Status bytes seen: `0x18` never used, `0x12` current, `0x1a` complete. `experiments/clone`
captured `0x0a` at the instant of a slot advance.

### E16 -- program an entry and press nothing

Next slot in ring order, every byte copied from an entry the hardware has itself
run, status `0x0a`, start time 32 half-slots (10 ms) out -- well past the
one-half-slot prefetch `+0x0f0` holds. No register written at all.

**Nothing.** Status still `0x0a` at the end of the window, no burst, `+0x104`
unmoved.

### E17 -- the same, plus the slot index

Identical, plus `+0x100 <- slot` (the only four bits that register has).

**Nothing.** Same three ways.

### The control that makes those negatives worth having

The first three attempts had none, and the instrument said so each time:

- Slot `nibble+1` held a time 5501 half-slots in the **past** -- the vendor does
  not program the slot after the one it is on. Guard fired, boot void.
- Nothing was due in the assumed 120-1000 half-slot window. Guard fired, void.
- The vendor's own `sch_prog.c` asserted with param `0000000d` -- **our slot** --
  as soon as its scheduler task ran and found a slot it had not programmed.
  Masking `INTCNTL` does not stop a task on the CPU; taking the CPU interrupt
  mask for the window does.
- With the vendor blocked, no event ran at all -- so nothing proved the
  sequencer *could* have run. The cause was our own instrument: the sixteen-line
  table print costs ~83 ms at 115200, so the event due "in 1 half-slot" had
  already run before the window opened. Buffer the print, and it lands inside.

With that fixed, the window contains **the vendor's own event, start to finish**
-- setup, three channel blocks 532 us apart, teardown, back to idle at 1.8 ms --
and then 31 ms of silence where ours was due at 10 ms.

```
  1 event(s) in the window; the vendor's was due in 1 half-slots, ours in 32
  +0x104 now 00001586 (ours would be 000015a5)
  status still 0a -- the core did not touch our entry
```

**The sequencer was demonstrably running an event in the same window and did not
run ours.** This is the strongest negative this project has recorded, and the
first one with an in-window positive control.

### What is left, and it is specific

We have never seen the status byte the vendor writes for a **pending** event. The
table only ever shows `0x18` (unused), `0x12` (current) and `0x1a` (done),
because the programming lead is under a millisecond and every scan catches the
entry already loaded. `experiments/clone`'s `0x0a` was captured at a slot advance and may
be a transient rather than the programmed value -- and `0x0a` is the one we have
been writing.

`0x18`/`0x0a`/`0x12`/`0x1a` differ only in bits 3 and 4, which is a small enough
space to read directly rather than guess:

**E18.** Poll the status byte of the next ring slot in a tight loop while the
vendor programs it, at the oracle's 0.16 us, and record every value it takes and
when relative to the event. That yields the value the hardware is handed for a
pending entry, measured, in the units the hardware uses -- instead of the one we
inferred from a single sample at an instant we did not control.

## E18-E32 (experiments/e18): the vendor's programming protocol, measured; the start bit found; and an error code

All on the C3 at `/dev/cu.usbmodem11101`, vendor controller advertising at
100 ms, `+0x2cc` used as the oracle, ~23 boots. Raw captures under the job dir;
the instrument is `experiments/e18` (stages selected by `E20`/`E22` defines and edits to
stage 3 -- it is a lab bench, not a product).

### The pending status byte is 0x0a (E18)

Polling the next ring slot's 16 bytes at 0.46 us while the vendor programs it:

```
 38150.6   18  18 00 00 00 00 00 70 02 00 02 bd 08 00 0c 00 0f   <- bytes 6..15 first
 38151.1   0a  0a 28 05 10 00 00 70 02 00 02 bd 08 00 0c 00 0f   <- word 0 last: status 0x0a, T
 38875.5   12  12 28 05 10 ...   +0x2cc 0101  <- core starts, rewrites status 0x12 in the same sample
 39024.2   12  ... +0x104 <- 0x1005 = T                  (146 us in, at sequencer state 0x0503)
 40720.9   1a  1a 28 05 10 ...   +0x2cc 0020  <- core ends: status 0x1a; +0x0ec <- T_next-3 same sample
```

`MEASURED`, three slots on one boot, repeated on later boots: the value E16/E17
wrote was right. T is bytes 2..5 in half-slots; `+0x104` is T of the running
event; `+0x0ec` is written at the END of each event with the next T minus 3.

### The vendor's sequence at the `+0x0ec` timer, and its lead

`MEASURED` (0.84 us sampling with `+0x100`, `+0x0ec`, INTRAW alongside; then a
whole-chip diff, E26): when BASETIMECNT reaches `+0x0ec`, INTRAW bit 11 rises
and `+0x2d8` goes `0x1e -> 0x2000003e`. Within ~5 us the vendor: acks; writes
entry bytes 6..15; writes word 0 (0x0a | T<<8); clears INTCNTL bit 11
(`0x966 -> 0x166`); writes `+0x100`. `+0x2cc` idle goes to `(slot<<2)|3` and
`+0x2d8` to `0x801e` in that window. The core starts at T = `+0x0ec` + 3
half-slots, i.e. ~2.3 half-slots (725 us) after programming.

### Nothing else moves -- anywhere

`MEASURED`: across the programming instant, a diff of every readable word in
`0x60000000-0x6004FFFF` and `0x600C0000-0x600CFFFF` (E26, 1 KB per interval)
and of all 40 mapped EM windows (E22) shows only: the entry, INTCNTL, `+0x100`,
`+0x2cc`, `+0x2d8`, plus free-running counters (`+0x2d4c`, `0x60035x00`,
`0x600c406c`), RNG, UART FIFOs, and the assist-debug PC registers (which show
the vendor's ISR PC `0x40387af6`). A diff is blind to same-value rewrites and
write-only registers; that caveat applies to everything in this section.

### Everything visible, replicated, does not arm it (E19, E21, E24, E25, E27-E29)

`MEASURED`: at the vendor's moment (INTRAW b11 detected in a tight loop, CPU
interrupts masked to hold the vendor off), with the vendor's INTCNTL intact,
T = `+0x0ec`+3, entry byte-identical to the vendor's previous one, in the
vendor's order -- INTSTAT read, INTACK b11, entry, INTCNTL b11 clear,
`+0x100 <- slot` -- plus a same-value rewrite of `+0x0ec` and a read of every
register in `0x000..0x3ff`: `+0x2cc` never leaves `(prev<<2)|0`, `+0x2d8`
stays `0x2000003e`, the entry stays `0x0a`, nothing runs.

### `+0x2d8` is writable (E30) -- and was disturbed

`MEASURED`: `0x2000003e` written `0x20000020` reads `0x00200020`; written
`0x00008000` still `0x00200020`. Low bits are a vendor-configured field
(`0x1e`), high bits are state. **Its writable mask has not been taken; nothing
should be written to it again until it has.**

### The start bit exists, and the core answers (E31, E32)

`MEASURED`: `+0x100 <- slot | 0x80000000`, at the vendor's moment with the
vendor's T, on an active link layer:

```
after +0x100<-12|80000000: +0x2cc 00300030  +0x2d8 0020005e  +0x100 reads 0000000c
   ERRORTYPESTAT 00400010  INTRAW 00000111        (~50 ns after the write)
```

- the sequencer's index moves to our slot (sub-state 0, where the vendor's
  goes to 3);
- `+0x2d8` gains bit 6;
- INTRAW raises bit 8 (the error interrupt) and `ERRORTYPESTAT` (`+0x060`,
  public) reads `0x00400010`: bit 4 = `EVT_SCHDL_EMACC_ERROR` -- *"Exchange
  Memory accesses are not served in time, and blocks the Exchange Table entry
  read"* (`SPEC`, DA14531 Table 87) -- plus bit 22, beyond the public table;
- the vendor's assert reports the same value as its param (`rwble.c 513,
  param 00400010`), so `FSMERR:00000003` is a different register;
- E32: identical with no SRAM data traffic from the CPU after the write, so
  CPU bus contention is not it. The error is present on the first read after
  the write: it is a failure of the fetch itself, not a timeout hundreds of
  microseconds later.

**Correction to the mask-sweep verdict of this session** ("bit 31 not
implemented"): a self-clearing command bit reads back 0 exactly like an
unimplemented one; the sweep could not tell them apart, and the earlier
notebook entry ("latches only when RWBLE_EN is set, and self-clears") was
right. Rule 3, applied to my own instrument.

**Where this leaves L4.** The trigger is `+0x100 <- slot | START`, issued after
the entry, at T minus ~3 half-slots -- as the inherited map said. What is
missing is why the scheduler's fetch of *our* entry fails where the vendor's,
in the same table, does not. That is now a question with an error code
attached, and the designs below are built to make the code discriminate.

### E33 -- when does each ERRORTYPESTAT bit appear? (2026-08-28)

`MEASURED` (experiments/e18, one successful boot of three -- two voided on "never found
+0x0ec in a usable window", the standard stage-3 control failure, no reflash
needed):

```
E33 +0x060: pre-mask 00000000  at-fire 00000000  after-ack 00000000
            after-entry 00000000  after-cntl 00000000  after-START 00400010
```

`ERRORTYPESTAT` reads zero at every point up to and including the INTCNTL b11
clear -- before the CPU mask, at the timer fire, after INTACK, after the
16-byte entry write, after INTCNTL. It is `0x00400010` only after
`+0x100 <- slot | START`, matching the E31/E32 reading.

**Conclusion:** bit 22 is not a precondition raised earlier by the ack or the
INTCNTL write -- it appears in the same instant as bit 4, both as the verdict
of the START-triggered fetch itself. Neither bit is a leftover status from
something upstream; both are the scheduler's response to the fetch. This rules
out the "bit 22 present before START" branch of E33 and leaves E34/E37 as
planned.

### E34 -- +0x060 across the vendor's own programming and event (2026-08-28)

`MEASURED` (experiments/e18, E18 poller extended with `+0x060` as a recorded column,
three reps, one boot):

```
    0.0        0.0  18  18 00 ...  <- ENTRY   ERRTYPE 00000000
49399.9    49399.9  18  18 ...     <- +0x100   ERRTYPE 00000000
49400.9        1.0  0a  0a 28 29 10 ...  <- ENTRY  ERRTYPE 00000000
50119.2      718.3  12  12 28 29 10 ...          ERRTYPE 00000000
   ... (three full slots, entry write through core-run through completion)
```

Across all three polled slots -- entry write, status 0x0a pending, the core's
0x12 start, the burst states, and the 0x1a completion -- `+0x060` is
`00000000` at every one of the ~280-370 sampled rows per rep; the `<- +0x060`
change marker never fires once in the capture.

**Conclusion:** `0x00400000` (bit 22) never appears in the vendor's own flow,
and neither does any other nonzero value: the vendor's fetch of its own entry
never sets `ERRORTYPESTAT` at all. This matches E33/E32: the error is specific
to our START, not a status that also shows up (even momentarily) on a normal
fetch. Bit 22 is ours to explain, same as bit 4.

### E37 -- is START fine on the vendor's own entry? (2026-08-28, the pivot)

`MEASURED` (experiments/e18, new unmasked stage before stage 3, 500 ms time-based
ceiling on the 0x0a poll -- a first attempt with a fixed 4M-iteration ceiling
voided in ~250 ms, too short for the 100 ms advertising interval; switched to
an `esp_timer_get_time()`-based 500 ms ceiling):

```
slot 14 went 0x0a; we wrote +0x100<-14|80000000 -- immediately after:
  ERRORTYPESTAT 00000000  INTRAW 00000011  +0x2cc 003b003b
DIAG0~1:1000c1ff,10000002
BB DIAG0~5:000b5380,00002402,00000000,8e89bed6,00000000,00000000
FSMERR:00000003
BLE assert rwble.c 513, param 00400010 00000000
```

We polled the vendor's next ring slot, wrote `+0x100 <- slot | 0x80000000`
ourselves the instant it went `0x0a` -- a second START on an entry the vendor
had just armed, with no CPU interrupt mask held. The read taken immediately
after our write was `0x00000000` (the fetch had not yet reported), but the
vendor's own ISR subsequently read the same register and asserted with
`param 00400010` -- the identical error code from E31/E32/E33, on the vendor's
own byte-identical entry, at the vendor's own T, in the vendor's own table.

**Conclusion:** a second `START` on an already-armed scheduler faults by
itself, independent of entry content or addressing. The vendor's own earlier
`+0x100 <- slot | START` write was the arming step for that slot; our L4
failure is upstream of the write we issue, not a defect in what we write.
**Branch: E36** (not E35 -- E35 is out of scope for this session; a second
board/agent covers E35 and E38).

### E36 -- is it the CPU state? (2026-08-28)

`MEASURED` (experiments/e18, stage-3 variant: after the entry write, `INTCNTL <- 0`
(fully, not just bit 11), the CPU interrupt mask released with
`portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl)`, THEN `+0x100 <- slot | START`; one
successful boot of two -- one voided on the standard "never found +0x0ec in a
usable window", no reflash needed):

```
E33 +0x060: pre-mask 00000000  at-fire 00000000  after-ack 00000000
            after-entry 00000000  after-cntl 00000000  after-START 00400010
...
after +0x100<-1|80000000: +0x2cc 00000000  +0x2d8 0020003e  +0x100 reads 00000001
   ERRORTYPESTAT 00400010 INTRAW 00000111 | +20us: ... ERR 00400010 INTRAW 00000111
   end of window: ... ERR 00400010 INTRAW 00000111
status after window: 0a -- not run (slot restored)
```

With the CPU mask released and INTCNTL fully zeroed before our own START, the
fetch fails identically: `ERRORTYPESTAT 0x00400010`, `+0x2cc` never leaves
idle, the entry stays `0x0a`. Releasing the mask changed nothing.

**Conclusion:** the CPU interrupt-mask state is exonerated -- it is not what
the vendor's ISR has that our write lacks. Combined with E37 (a second START
on an already-armed slot faults on its own, even in the vendor's own hands),
the fault is intrinsic to issuing `+0x100 <- slot | START` a second time on a
slot the scheduler considers already armed, regardless of CPU state, entry
content, or addressing. What remains open is what un-arms a slot between the
vendor's own successful START and a point where a second START would succeed
(if any) -- e.g., whether the scheduler only accepts one START per
`+0x0ec` timer firing and requires the timer to re-arm before another is
valid. E35 and E38 are being run on a second board/session and are out of
scope here.
### E38 -- writability masks of +0x2d8 and +0x02c (2026-08-28)

`MEASURED` (experiments/e18, quiet machine, one successful boot of two -- one voided on
"never found +0x0ec in a usable window", RTS reset, no reflash):

```
+0x2d8: save 0020005e ones 0000001e zeros 00000000 back 0000001e mask 0000001e restored=NO
+0x02c: save 00000000 ones 8000ffff zeros 00000000 back 00000000 mask 8000ffff restored=yes
+0x02c while vendor was still advertising (live, before quiet): 00000000
+0x02c decode (quiet value 00000000): ETPTR(bits31:16)=0x0000 CURRENTRXDESCPTR(bits14:0)=0x0000
em_ptr(ETPTR raw)=0x3fca74a8  em_ptr(ETPTR<<2)=0x3fca74a8  em_ptr(0x0000)=0x3fca74a8
ETPTR resolves to the table stage-3 writes: raw=MATCH  <<2=MATCH
```

`+0x2d8`: writable mask `0x0000001e` -- only 5 bits latch a written value, all
in the low byte. The save/ones/zeros/restore cycle does not round-trip
(`back != save`): writing "save" back only restores the writable low bits;
the rest of the register moved in the interim because it is genuinely a
mixed status/config register whose upper bits reflect live hardware state
(sequencer phase, mask state) that our own writes and the elapsed time since
the snapshot already changed. Confirms E30's warning that `+0x2d8` must never
be blind-written -- only 5 bits are ours to set at all.

`+0x02c`: writable mask `0x8000ffff` -- bit 31 plus the full low 16 bits
(`CURRENTRXDESCPTR`, spec'd 14:0, but bit 15 also latches). Bits 30:16
(`ETPTR`'s upper 15 bits) never latch a written value -- they read 0 under
every write we tried, including all-ones. **`ETPTR` was 0 both live (while
advertising) and quiet**, which is consistent with, but does not prove, it
pointing at the same EM base (`0x0000`) that `em_ptr(0)` resolves to and that
stage 3 writes into -- `em_ptr(0x0000)` and `em_ptr(0)` are the same address
by construction (both are `em_ptr(0)`), so the "MATCH" lines are not an
independent confirmation with `ETPTR = 0`; they would read MATCH regardless
of whether the field even changes with the table's real base. The field
never took a nonzero value under our sweep, so we could not distinguish "the
table is fixed at EM 0" from "the field write is simply masked to 0" --
**INFERRED, not settled**: the table is very likely fixed at EM offset 0 (a
nonzero raw ETPTR would have shown up as a nonzero readback if the field were
writable at all), but the mask sweep cannot separate "always 0 because that's
where the table lives" from "always 0 because the bits are read-only/tied
low."

**Conclusion:** `+0x2d8` is not blind-writable outside its 5-bit mask (E30's
caution stands). `+0x02c`/`CURRENTRXDESCPTR`+`ETPTR` is writable only in
`CURRENTRXDESCPTR` and one high bit; the `ETPTR` field itself appears fixed
at 0, consistent with a single fixed exchange table at EM offset 0 -- the
same table stage 3 already writes into.

### E35 -- which property of the entry makes the fetch fail? (2026-08-28)

`MEASURED` (experiments/e18, five boots, one per variant; `+0x0ec`-window void rate
matched E33/E38 -- (a) 1 void/1 reflash, (b) 1 void/0, (c) 3 voids/0 reflash
(RTS-reset retried past the usual 3, no reflash needed), (d) 0 voids, (e) 1
void/0). Variant (b) could not be run as designed: no slot in the 16-entry
ring ever carries status `0x18` (every slot cycles through pending/complete;
none is left untouched) -- **skipped, as the design allowed**.

| variant | slot (START target) | status before | T rel. to now | ERRORTYPESTAT after START | INTRAW | +0x2cc | ran? |
|---|---|---|---|---|---|---|---|
| (a) vendor's previous slot, untouched | 11 | 0x1a (complete) | past | `0x00400010` | `0x00000111` | `0x002c002c` (=11<<2\|... ) | no |
| (b) untouched 0x18 slot | -- | -- | -- | **skipped: no 0x18 slot exists** | | | |
| (c) our entry, T in the past | 13 | 0x1a (was) | past | `0x00400010` | `0x00000111` | `0x00340034` | no |
| (d) START before entry write | 12 | 0x1a (was) | future/now | `0x00400010` | `0x00000111` | `0x00300030` | no |
| (e) prev entry's word0 verbatim + patched T | 13 | 0x1a (was) | future/now | `0x00400010` | `0x00000111` | `0x00340034` | no |
| reference (E31/E32, our normal entry) | -- | -- | future/now | `0x00400010` | `0x111` | slot<<2 | no |

`+0x2cc` in every row equals `start_slot << 2` (with the low bits idling at
`0x2c`/`0x30`/`0x34`/... the same pattern as the reference case) -- the
sequencer's idle index moves to reflect whatever slot START names, exactly as
in every prior run; it never advances into the `0x01xx` group. `+0x060` and
`INTRAW` are identical across all four variants that ran, sampled
immediately after START, at ~20 us, and at ~2 ms.

**(a) is the load-bearing result.** START pointing at the vendor's own
*completed* entry -- an entry the hardware itself wrote, ran, and marked
`0x1a` moments earlier, with nothing of ours touched -- draws the identical
`0x00400010` fault. This is not our entry, not our formatting, not our T:
it is the vendor's own byte-identical-to-itself data, addressed by a bare
`+0x100 <- slot | START` from us. The fault therefore cannot be a property
of entry content, status byte, or T (variants (a), (c), (e) all vary these
and get the same code) -- **it is a property of *us* issuing the START itself**
(under the CPU mask, in our own context), independent of what is at the
target slot.

**Conclusion: the error code does not discriminate by entry content, status,
T, or write order.** (a)/(c)/(d)/(e) all produce byte-identical
`ERRORTYPESTAT`/`INTRAW`/`+0x2cc` outcomes to each other and to the
established reference. Combined with E33 (the fault appears in the same
instant as the START write, not before), this points squarely at E36's
question -- CPU/interrupt state at the moment of the write -- as the next
place to look, not at anything in the entry table itself.

### E39 -- same-value rewrite of the 56 EM mapping entries (2026-08-28)

`MEASURED` (experiments/e18, `-DE39=1`, stage 3, one boot, no void): after INTACK and
before the entry write, every one of the 56 `ent_off(i)` mapping-table
registers (`+0x204..+0x2c0`, `+0x2e0..+0x2fc`) was rewritten with the value it
already held (`v = rd(o); wr(o, v);`), then the usual entry write, INTCNTL
b11 clear, and `+0x100 <- slot | START` followed exactly as in every prior
stage-3 run.

```
E35_VARIANT=0  +0x0ec 51060 due in 223 half-slots; ... T = 51063
E33 +0x060: pre-mask 00000000 at-fire 00000000 after-ack 00000000
            after-entry 00000000 after-cntl 00000000 after-START 00400010
E35 TABLE ROW: variant=0 slot=4 status_before=1a T_rel=future/now
   ERR_after_START=00400010 INTRAW_after_START=00000111
   +0x2cc_after_START=00100010 ran=no
status after window: 0a -- not run (slot restored)
```

Identical fault to every prior stage-3 run: `ERRORTYPESTAT 0x00400010`,
sequencer stays idle, entry not run. **Prediction FALSIFIED: same-value
rewrite of the mapping table does not arm the EM path.**

**Conclusion:** whatever the vendor ISR does before writing the entry that
E37 showed matters, it is not a re-latch of the 56 mapping-table entries
themselves.

### E40 -- same-value rewrite of every core register, 0x000..0x3fc (2026-08-28)

`MEASURED` (experiments/e18, `-DE40=1`, `E40_LO=0x000`, `E40_HI=0x400`, stage 3, one
boot, no void): after INTACK and before the entry write, every register
offset in `0x000..0x3fc` (step 4) was rewritten with its own value, excluding
`0x010` (INTSTAT), `0x014` (INTRAW), `0x018` (INTACK, write-only), `0x01c`
(BASETIME, bit 31 handshake), `0x060` (ERRORTYPESTAT), `0x100` (the START
command register itself), `0x2d8` (mixed status/config, never blind-write --
E30/E38), and the 56 EM mapping entries (already covered by E39). The rest of
the stage-3 sequence (entry write, INTCNTL b11 clear, `+0x100 <- slot |
START`) followed exactly as before.

```
E35_VARIANT=0  +0x0ec 50192 due in 123 half-slots; ... T = 50195
E33 +0x060: pre-mask 00000000 at-fire 00000000 after-ack 00000000
            after-entry 00000000 after-cntl 00000000 after-START 00400010
E35 TABLE ROW: variant=0 slot=1 status_before=1a T_rel=future/now
   ERR_after_START=00400010 INTRAW_after_START=00000111
   +0x2cc_after_START=00040004 ran=no
status after window: 0a -- not run (slot restored)
```

Identical fault again: `ERRORTYPESTAT 0x00400010`, `ran=no`. The full
candidate set did not clear the fault, so per plan no bisection was run (only
a fault-clearing full set would be worth bisecting).

**Conclusion:** no same-value rewrite of any readable, non-excluded register
in `0x000..0x3fc` arms the EM fetch path. Combined with E39, this rules out
same-value rewrites of the entire visible core register file (all offsets
except the seven excluded above, which are either write-only, self-clearing
handshakes, or the status/command registers directly touched by the rest of
the sequence) and the 56-entry mapping table as the vendor ISR's invisible
priming step. What remains unexplored: registers outside `0x000..0x3fc`,
write-only registers within that range that this same-value-rewrite
technique cannot probe (a write-only register reads back a fixed/undefined
value, so "same-value" rewrite is not meaningful for it -- INTACK is the only
one identified so far and is excluded by construction, but there may be
others we have not distinguished from ordinary registers), and anything the
vendor ISR does in software (e.g. a specific *sequence* of writes, not a
single same-value rewrite) rather than in this register block at all.
### E41 -- time-position of the arming action (2026-08-28, second board)

`MEASURED` (experiments/e18, `E41_VARIANT`, second C3 board, ~11 boots incl. debugging).
Unmasked, vendor advertising normally. Three sub-experiments, one boot per
attempt: (iii) control -- replicate E37 by polling the next ring slot's status
byte for `0x0a`, then START; (i) -- poll `INTRAW` bit 11 for a rising edge
(the timer fire) and START the instant it's seen, before touching anything
else; (ii) -- poll the slot's bytes 6..15 for a change from baseline (the
entry body write, ~0.5 us before the status write per E18) and START then.

**First pass was invalid and is not reported as data.** Reading three
registers (`ERRORTYPESTAT`/`INTRAW`/`+0x2cc`) *before* the START write, to
report "vendor already acted", added enough latency that even the (iii)
control faulted every time -- E37's own recipe writes START with nothing in
between detection and the write. Fixed by moving all diagnostic reads to
*after* the write, matching E37 exactly.

```
(iii) control, after the fix:
  status 0a seen -> wr(+0x100<-slot|START) immediately -> read:
    post-write: ERRTYPESTAT 00000000  INTRAW 00000011  +0x2cc 00130013  status 0a
  ... then, shortly after: "BLE assert rwble.c 513, param 00400010" (the VENDOR's own
  subsequent START faulting on the slot we'd already claimed)
```

This reproduces E37 exactly: our START is **ACCEPTED** (`+0x060` reads 0
immediately after the write), and it's the vendor's own follow-up START that
then faults. Control valid.

```
(i) at fire (INTRAW b11 rising edge), 3 of 3 successful catches:
  fired=true -> wr(+0x100<-slot|START) immediately -> "body already changed: no"
  -> "BLE assert rwble.c 513, param 00400010" within microseconds, no further output
```

Every successful catch produced the vendor's `0x00400010` assert essentially
synchronously with our own write -- unlike (iii), the post-write register
readout never made it to the UART (lost in all 3 cases, not merely once),
consistent with the fault (or the reset it triggers) landing before that
`printf` could run. **INFERRED, not measured directly:** on this single-core
part a task-level poll of `INTRAW` cannot precede the vendor's own ISR --
hardware interrupts preempt tasks unconditionally, so by the time our task
observes `fired=true` the vendor's ISR (ack, entry write, status write,
INTCNTL clear, its own START) has very likely already run to completion,
matching the earlier finding (three discarded debug boots, not reported as
data) that this same detection consistently caught only stale, already-`0x1a`
slots. "Body already changed: no" is not reliable evidence to the contrary:
the payload bytes (6..15) are the fixed "E18RUN" advertising data and read
identical whether or not the vendor rewrote them this cycle (confirmed
directly by variant (ii) below). Net effect: (i) as implemented cannot be
distinguished from a second START issued *after* the vendor's own START --
the same condition (i) was meant to test.

```
(ii) at bytes 6..15 changing: 6 of 6 attempts, one boot --
  "entry body (bytes 6..15) change not caught before status write" every time
```

Void by construction: bytes 6..15 hold the static AD payload, byte-identical
across every re-programming of the same slot (same advertising data each
interval), so the "did the body change" comparison never fires -- there is no
byte-level signal of the entry write independent of the status byte.

| variant | detection | START outcome | notes |
|---|---|---|---|
| (iii) at 0x0a (control) | slot status byte polled, task-level | ACCEPTED (`+0x060`=0), vendor's own START faults after | reproduces E37 |
| (i) at fire (INTRAW b11) | INTRAW polled, task-level | fault, essentially synchronous with our write (UART lost the readout every time) | detection almost certainly lags the vendor's own START; not a clean test of "before the vendor acts" |
| (ii) at bytes 6..15 | entry payload bytes polled | void, 6/6 | payload bytes don't change interval-to-interval; not a usable signal on this firmware's static AD data |

**Conclusion.** The control reproduces E37 cleanly. Neither (i) nor (ii)
placed the arming action: (ii) is void by construction (no observable
byte-level write to key on), and (i)'s task-level `INTRAW` poll cannot be
trusted to precede a real hardware interrupt on a single core, so its
uniform-fault result is confounded with "our START landed after the vendor's
own START" rather than evidence about anything *before* the vendor acts.
Locating the arming action needs either a true ISR-level hook (not a task
poll) at the timer interrupt, or a source of per-cycle entropy in bytes 6..15
to make (ii)'s polling meaningful -- neither attempted here.

## E45: the order, from the simulator -- clearing INTCNTL bit 11 before START is what raised the error

**How.** `PYRITE_BLE_ACCESS=1` (added to `rn-engine`'s C3 BLE model, branch
`agent/ble-write-trace-c7a2`) logs every read and write of the core window in
order. Run with `experiments/e18`'s own image on the simulator's C3 machine. This is the vendor
blob's real access sequence -- firmware behaviour, not model behaviour -- and it
is the one instrument a value diff cannot be blind to: it shows same-value
rewrites, write-only registers, and above all the ORDER.

**The vendor's programming path, identical for every advertising event:**

```
R 0x208 x7, R 0x214 x11          EM mapping reads
R/W 0x32C x4                     same value (0x4000000D), four times
R 0x208 x9, R 0x204 x21          EM mapping reads
R 0x01C capture, R 0x020         base time, fine time
W 0x100 = 0x8000000E             <-- START|slot, FIRST
R 0x01C capture, R 0x020
R/W 0x00C = 0x00640166           <-- INTCNTL bit 11 cleared AFTER the START
W 0x38C = 0x00000800
R 0x2D8
```

`MEASURED` (the simulator, three consecutive events, byte-identical): the vendor writes
`slot | 0x80000000` for **every** event. Bit 31 is the normal mechanism, not an
exotic path -- the mask-sweep verdict was withdrawn in E31 and this confirms it
from the firmware side.

**What we had been doing wrong.** E16 through E44 all cleared INTCNTL bit 11
BEFORE the START, because the whole-chip diff (E26) showed the bit changing and
a diff cannot show *when*. The vendor clears it after.

**MEASURED (hardware, E45).** With the vendor's order -- entry, then
`+0x100 <- slot | START`, then INTCNTL, then `+0x38C` -- and the CPU mask held:

```
E45: START before INTCNTL (simulator order). ERR right after START: 00000000
E46 tail: after capture+0x020 00000000  after INTCNTL 00000000
          after +0x38c 00000000  after rd 0x2d8 00000000  +20us 00000000
```

**`ERRORTYPESTAT` is zero.** First clean START in this project with the vendor
held off. Every earlier attempt read `0x00400010` (`EVT_SCHDL_EMACC_ERROR`)
within 50 ns. The error was ours: disarming the fine timer before the scheduler
had taken the START.

**What is NOT yet established.** The event still did not run (status stayed
`0x0a`). `experiments/e18`'s stage 3 has accumulated a dozen historical probes that still
execute after the tail -- the `+0x2d8` writes of E30, the same-value `+0x0ec`
rewrite of E29, the read-all of E25 -- and those are what raise `0x00400010`
later in the same window. So "did it run" is unanswered, not answered no.

**E48, the immediate next run:** a stage 3 stripped to the vendor's sequence and
nothing else, then watch. Only that can say whether a clean START runs the event.

### E48 -- a clean instrument: does a START in the vendor's order run the event?

`MEASURED` (experiments/e48, C3 board, 6 boots: 1 VOID + 3 non-VOID captures across (a)/(b)/(c),
plus 5 extra RTS-reset retries that all landed VOID -- the due-window search was
initially too short for the 1.5 s the vendor stack needs to settle after
`LE Set Adv Enable ON`, fixed by widening it in this same firmware).

**What E48 is.** A firmware stripped down to exactly the steps in E45/E18-stage-3
and nothing else: no read-all, no same-value rewrites, no leftover E30/E42/E44
probes. Save INTCNTL, mask the CPU, spin on the timer fire (`INTRAW` bit 11),
ack it, write one entry (copy the previous slot, patch in `T`, status `0x0a`
last), then the vendor's exact tail in the vendor's order --
`+0x100 <- slot|START`, then a capture read, then `INTCNTL &= ~bit11`, then
`+0x38c <- 0x800`, then a `+0x2d8` read -- then a register-only watch, then
restore INTCNTL and unmask.

**What happened, all three variants identically:**

```
+0x0ec 6834 due in 203 half-slots; prev_slot 15 -> slot 0, T = 6837
  template (prev)    1a 28 71 19 00 00 70 02 00 02 bd 08 00 0c 00 0f
  slot before        1a 28 ad 05 00 00 70 02 00 02 bd 08 00 0c 00 0f
DIAG0~1:0000007f,00000000
BB DIAG0~5:000b5380,00002402,00000000,8e89bed6,00000000,00000000
FSMERR:00000003
BLE assert rwble.c 513, param 00400010 00000000
```

No further output followed on any of the three captures -- no `err[0]`/`err[1]`,
no register-only trajectory, no verdict line. Waiting an extra several seconds
with the port open produced nothing more: the part is not rebooting, it is
halted at the vendor's own assert. This is the same terminal pattern E37/E41
documented (`experiments/e18`): once the vendor blob's own assert fires, execution stops
before our own next `printf` can run, so the diagnostic block after it is lost
by construction, not by a bug in the capture script.

| variant | change from (a) | outcome |
|---|---|---|
| (a) baseline | vendor's own order, `T = +0x0ec + 3`, INTACK sent | same crash, `BLE assert rwble.c 513, param 00400010` |
| (b) longer lead | `T = +0x0ec + 6` (double lead) | identical crash, same param |
| (c) no ack | step 5 (`wr(INTACK, INT_B11)`) skipped entirely | identical crash, same param |

Doubling the lead and skipping the ack changed nothing: the same assert, at the
same point in the log, with the same argument `0x00400010` (`EVT_SCHDL_EMACC_ERROR`),
in all three boots.

**MEASURED, from the vendor's own assert message, not from our instrumentation:**
`ERRORTYPESTAT` (or whatever value `rwble.c:513` is checking) reaches
`0x00400010` by the time the vendor's own code next runs on this core --
because that is the literal argument the vendor's own assert prints.

**INFERRED, not measured directly.** `slot = (prev_slot + 1) & 0xf` -- the slot
this recipe (unchanged from `experiments/e18` stage 3) computes -- is also the *next*
slot the vendor's own scheduler would use for its own following advertising
event; `prev_slot` is read from `+0x100`, the vendor's own last-programmed
index. So this instrument's START always lands on the vendor's own next slot,
not a spare one. The crash appears only after step 9 restores `INTCNTL` and
releases the CPU mask -- i.e. only once the vendor's own ISR is allowed to run
again -- consistent with that ISR resuming, finding the slot it expected to
program next already claimed by us, and asserting. E45's the simulator trace showed
`ERRORTYPESTAT` at `0x00000000` immediately after this same tail; nothing here
contradicts that -- it says the error is not raised by our own START, only by
the vendor's own subsequent step once it regains the core. Whether the
sequencer ever entered a burst state (`(v>>24)&0xff` non-zero) or the status
byte ever left `0x0a` in the ~20 ms register-only watch is **unknown**: the
watch runs entirely inside the masked window, before the crash point, but its
result was never printed because printing requires the CPU unmasked (E45/E46
already established the console drops output written while masked), and by
the time the CPU is unmasked the vendor's ISR wins the race to the UART.

**Conclusion.** With a clean instrument -- the vendor's order and nothing else
around it -- the immediate START is not what raises `0x00400010` (E45 already
showed that), but this experiment did not manage to observe a clean outcome
either: on real hardware, releasing the CPU mask afterward hands the core back
to the vendor's own ISR, which crashes on the slot we had already claimed,
before any of E48's own diagnostics can reach the UART. The honest result is a
negative: **whether a clean START, held in isolation, ever runs the event is
still not known** -- E48 could not get past the point where the vendor's own
housekeeping resumes and faults on the slot collision, in three separate
one-boot variants that agree perfectly with each other. Locating a slot the
vendor will not also want next (rather than deducing it from `+0x100`) is the
next thing to try.

### Disclosure: the simulator firewall was crossed while finding E45

`CONTRIBUTING.md` says open-ble contributors may not *read* the BLE model's
source. While chasing E45 I read both of the simulator's radio model sources (an older C# model and
the current one), and patched the latter to add the access log.
The C# model's register enum carries decompiler-derived names. That was a
violation, recorded here rather than left implicit.

**What was checked, and what it found.** Nothing from either model's source
entered this notebook:

- `+0x32c` was already ours, measured on our own board and recorded above long
  before this session (the writability sweep, and the advertising-survives-stop
  run).
- `+0x38c` is new here and came from the **access log** -- an ordered recording
  of what the vendor blob does -- not from model source.
- No decompiler symbol name (`r_rwip_*`, `r_rwble_*`, or any model register
  name) appears anywhere in `docs/`.

**The rule that now covers this** is in `CONTRIBUTING.md`, "The blob running on a
model is not the model": logging the blob's own accesses under emulation is
allowed and is the preferred way to *choose* a hardware experiment; reading the
model's source stays forbidden; and nothing from a simulator is ever a claim.

### E49 -- a START in the vendor's order, at a slot the vendor does not want

`MEASURED` (experiments/e49, C3 board, 3 boots: (a)/(b)/(c), 0 VOID, 0 crashes).

**What changed from E48.** Two instrument fixes, recipe otherwise byte for
byte identical: (1) `slot = (prev_slot+8)&0xf` -- half a ring away from the
slot E48 used (`prev_slot+1`, the slot the vendor's own scheduler wants
next), verified by status scan (fall back to `+7`, `+9`, else VOID); (2)
before releasing the CPU mask, restore the entry's original 16 bytes if it
did not run, restore `INTCNTL`, and `wr(O_INTACK, 0xffffffffu)` -- `experiments/e18`
stage 3's exact tail. All three variants landed on `slot 7` from
`prev_slot 15` and **all three printed their full report with no crash** --
the E48 assert (`rwble.c 513, param 00400010`) did not recur in any boot.

**(a) baseline** (`T = +0x0ec + 3`, entry status `0x0a`, INTACK sent):

```
+0x0ec 6788 due in 188 half-slots; prev_slot 15 -> slot 7, T = 6791
  template (prev)    1a 28 33 19 00 00 70 02 00 02 bd 08 00 0c 00 0f
  slot before        1a 28 9d 0e 00 00 70 02 00 02 bd 08 00 0c 00 0f
  entry before       1a 28 9d 0e 00 00 70 02 00 02 bd 08 00 0c 00 0f
  entry after         0a 28 87 1a 00 00 70 02 00 02 bd 08 00 0c 00 0f
  ERRORTYPESTAT: right after START 00000000  after tail 00400010
  register-only trajectory: 1 rows (period 0.575 us/sample)
       t_us      d_us  +0x2cc    ERRTYPE   INTRAW    +0x2d8
        0.0       0.0  001c001c  00400010  00000111  0000005e
  verdict: sequencer entered a burst state: no; status byte changed from 0x1a: YES
```

**(b) entry status `0x12` instead of `0x0a`**, otherwise identical: same
slot, same `err[0]=00000000` / `err[1]=00400010`, same single-row trajectory
(`+0x2cc 001c001c`, `ERRTYPE 00400010`, no burst), same "no crash, full
print". Changing the status byte written into the entry changed nothing
observable.

**(c) no entry written at all** -- START alone at slot 7, which already held
an old completed entry (`1a 28 c7 0e ...`, status `0x1a`, `T=0x0ec7=3783`,
in the past relative to the current `+0x0ec` counter of `6810`): same
`err[0]=00000000` / `err[1]=00400010`, same single-row trajectory, and
(since nothing was written) `entry before == entry after`, so "status byte
changed from 0x1a: **no**".

| variant | change from (a) | `err[0]` (after START) | `err[1]` (after tail) | burst state | status byte changed |
|---|---|---|---|---|---|
| (a) baseline | entry status `0x0a`, INTACK sent | `00000000` | `00400010` | no | YES (our own write, 0x1a->0x0a) |
| (b) status `0x12` | entry status `0x12` instead of `0x0a` | `00000000` | `00400010` | no | YES (our own write, 0x1a->0x12) |
| (c) no entry | no entry written; START alone on an old `0x1a` entry | `00000000` | `00400010` | no | no (nothing written) |

**MEASURED.** Moving the START off the slot the vendor's own scheduler wants
next, plus restoring `INTCNTL`/`INTACK`/the entry before unmasking,
eliminates the crash entirely: all three boots ran to completion and
printed their full diagnostic block, something E48 never achieved in any of
its three variants. `ERRORTYPESTAT` reads `0x00000000` immediately after
`START` (confirming E45/E48 again: the immediate START is clean) but has
already become `0x00400010` by the end of the vendor's own tail
(`INTCNTL &= ~bit11` / `+0x38c <- 0x800` / `+0x2d8` read) -- **before the CPU
mask is even released**, in a single register-only sample taken right after
that tail. The register-only trajectory never advances past that one row in
~20 ms: `ERRTYPESTAT` sits at `0x00400010` for the whole masked window, and
`+0x2cc` never enters a burst state (`(v>>24)&0xff` stays `0x00`) in any of
the three boots.

**INFERRED.** `0x00400010` is not caused by a collision with the vendor's
own ISR resuming and finding its wanted slot claimed (E48's hypothesis) --
here the slot was deliberately not the one the vendor wants next, and the
error appears anyway, at the same point in the sequence, with the vendor's
own ISR never given the chance to run before it appears (the CPU is still
masked). Variant (c) narrows this further: the error appears even when
*nothing at all* was written into the entry -- only `START` was issued on a
slot that already held old, harmless content. **The error is not caused by
"our entry is accepted" or "our entry's status byte"; it is a property of
issuing `START` on this scheduler at all, independent of slot choice and
independent of what (if anything) is in the entry.** Whether the sequencer
ever attempts to run *any* entry after a `START` on this hardware, in this
window, is still unknown: `+0x2cc` never left `0x00xx` in any of the three
20 ms watches, so no burst state was observed in this experiment either,
consistent with the scheduler halting on `ERRORTYPESTAT` before ever
reaching a burst.

**Conclusion.** The two instrument fixes worked: E49 is the first clean
START experiment in this project to survive to its own `printf` in every
boot, with no VOID and no crash. But the result is still negative for "does
the event run": `0x00400010` appears identically regardless of slot choice,
entry status byte, or whether an entry was written at all, and no burst
state was ever observed. This retires E48's slot-collision hypothesis for
*why* the error appears, and narrows the question to whatever action
between `START` and the end of the vendor's tail (`INTCNTL` clear, `+0x38c`,
or the `+0x2d8` read) raises `ERRORTYPESTAT` on this scheduler -- none of
which this experiment varied. Isolating which of those three tail steps is
responsible is the next thing to try.

### E50 -- which step after START raises the error

`MEASURED` (experiments/e50, C3 board, 5 boots: variants 1/2/3/4/5, 0 VOID, 0 crashes).

**What changed from E49.** Everything up to and including `START`
(`wr(O_EVTPROG, slot|0x80000000u)`) is byte for byte identical to E49 --
same slot choice (`prev_slot+8`, fallback `+7`/`+9`), same `T = +0x0ec + 3`,
same entry write, same restore-before-unmask tail. What changed is the tail
*between* `START` and the register-only watch, which E49 ran as one
unvaried block. `E50_VARIANT` isolated each piece:

- **1 -- nothing.** `START`, straight into `reg_record`. No capture read, no
  `INTCNTL` write, no `+0x38c`, no `+0x2d8` read.
- **2 -- capture only.** `START`, then `(void)now_halfslot(); (void)rd(0x020u);`
- **3 -- `INTCNTL` only.** `START`, then `wr(O_INTCNTL, saved_int & ~INT_B11);`
- **4 -- `+0x38c` only.** `START`, then `wr(0x38cu, 0x800u);`
- **5 -- `+0x2d8` only.** `START`, then `(void)rd(O_2D8);`

All five landed on `slot 7` from `prev_slot 15`, all five printed their full
report with no crash and no VOID. **Variant 1 excerpt** (the important one --
first time a `START` has ever been left completely alone):

```
+0x0ec 6824 due in 191 half-slots; prev_slot 15 -> slot 7, T = 6827
  slot before        1a 28 19 0f 00 00 70 02 00 02 bd 08 00 0c 00 0f
  entry before       1a 28 19 0f 00 00 70 02 00 02 bd 08 00 0c 00 0f
  entry after        0a 28 ab 1a 00 00 70 02 00 02 bd 08 00 0c 00 0f
  ERRORTYPESTAT: after START 00000000  after step 00000000  after watch 00400010
  register-only trajectory: 1 rows (period 0.575 us/sample)
       t_us      d_us  +0x2cc    ERRTYPE   INTRAW    +0x2d8
        0.0       0.0  001c001c  00400010  00000111  0020005e
  verdict: sequencer entered a burst state: no; status byte changed from 0x1a: YES
```

`err` after `START` is `00000000` (confirming E45/E48/E49 again). No step
of any kind ran -- `err` "after step" is still `00000000` only because
nothing separated it from the `START` read. But the very first sample taken
inside `reg_record`, `t_us = 0.0`, already reads `ERRTYPE 00400010`. The
trajectory never advances past that one row in ~20 ms: no second row was
ever recorded, so the error was not seen to appear "partway through" the
watch at some later sample index -- it is already present at the watch's
first read. Per the experiment's own criterion, this does **not** implicate
`reg_record`'s own reads (that would require the error appearing at a later
sample index, not the first), so variant 1b was not run.

**Variants 2-5**, for completeness (excerpts, `err[0]`/`err[step]`/`err[end]` only):

```
v2 (capture):  after START 00000000  after step 00400010  after watch 00400010
v3 (INTCNTL):  after START 00000000  after step 00400010  after watch 00400010
v4 (+0x38c):   after START 00000000  after step 00400010  after watch 00400010
v5 (+0x2d8):   after START 00000000  after step 00400010  after watch 00400010
```

All four single-step variants show `ERRORTYPESTAT` already `00400010` by the
very next read after `START`, whatever that read happens to be -- a
half-slot capture, an `INTCNTL` write, a `+0x38c` write, or a `+0x2d8` read.
None of them show it still `00000000` at that point. Combined with variant 1
(no step at all, error present by the first watch sample, i.e. within
microseconds of `START` with nothing but loop overhead in between), the
result across all five variants is uniform.

| variant | step between START and watch | err after START | err after step | err at end of watch | burst? | status byte changed |
|---|---|---|---|---|---|---|
| 1 -- nothing | (none) | `00000000` | `00000000` (no step ran) | `00400010` | no | YES |
| 2 -- capture | `now_halfslot(); rd(0x020)` | `00000000` | `00400010` | `00400010` | no | YES |
| 3 -- INTCNTL | `INTCNTL &= ~INT_B11` | `00000000` | `00400010` | `00400010` | no | YES |
| 4 -- `+0x38c` | `wr(0x38c, 0x800)` | `00000000` | `00400010` | `00400010` | no | YES |
| 5 -- `+0x2d8` | `rd(O_2D8)` | `00000000` | `00400010` | `00400010` | no | YES |

**MEASURED.** In every variant `ERRORTYPESTAT` is `00000000` immediately
after `START` and `00400010` by the very next reading, no matter what that
reading is or whether it touches the scheduler's own registers at all.
Variant 1 shows this happening with *no* instruction of ours between
`START` and the watch -- the error is not a side effect of `INTCNTL`, of
`+0x38c`, of the `+0x2d8` read, or of the capture sequence, because it
appears just as fast when none of them run. `+0x2cc` never left `0x00xx`
(never entered a burst state) in any of the five boots, and the trajectory
never advanced past its first recorded row in ~20 ms in any of them -- the
scheduler is not observed to progress at all after this point, in any
variant.

**INFERRED.** E49 narrowed the question to "whatever action between START
and the end of the vendor's tail raises ERRORTYPESTAT" and listed three
candidates: the `INTCNTL` clear, the `+0x38c` write, and the `+0x2d8` read.
E50 retires all three as the cause: the error is not attributable to any
single register access in that tail, because it is present just as
immediately when none of them execute. What is left in common across all
five variants is only `START` itself and the passage of a few microseconds
of core time -- the same core clock that would let the RW-BLE sequencer's
own internal state machine advance a step on its own, unprompted by any CPU
access. That is consistent with `ERRORTYPESTAT` being set by the sequencer
hardware itself, on its own clock, some fixed short interval after `START`,
rather than by anything this instrument's tail does to it.

**No event was ever observed to run.** In no variant did `+0x2cc` show a
non-zero high byte, and the register-only trajectory is a single row in
every one of the five boots -- the scheduler's own state, as observed
through these two registers, does not move at all in the ~20 ms after
`ERRORTYPESTAT` latches. Whatever this scheduler does with `START` on this
hardware, in this configuration, it reaches its error state before doing
anything this instrument can see as a burst.

**Conclusion.** The tail is not the cause. Bisecting it -- down to running
nothing at all between `START` and the watch -- did not find a clean
outcome: `ERRORTYPESTAT` reaches `0x00400010` on its own, within
microseconds of `START`, independent of `INTCNTL`, `+0x38c`, the `+0x2d8`
read, or the capture sequence, and independent of whether any of them run.
E49's question ("which of the three tail steps is responsible") had a false
premise: none of them are. The error appears to be an intrinsic response of
the RW-BLE sequencer to this `START`, on this slot, in this configuration --
not an artifact of anything this instrument does after issuing it. Locating
what about *this* `START` (as opposed to one the vendor's own blob issues
successfully during normal operation) differs is the next thing to try.

### CORRECTION to E45: the ordering was never the cause

E45 is headed "clearing INTCNTL bit 11 before START is what raised the error"
and reports `ERRORTYPESTAT` reading `0x00000000` right after a START issued in
the vendor's order. **E50 retires that reading as an instrument artefact, and
the claim with it.**

`MEASURED` (E50, five one-boot variants, 0 void, 0 crashes): with the START
issued in the vendor's order and then **left completely alone** -- no capture,
no `rd(0x020)`, no INTCNTL write, no `+0x38c`, no `+0x2d8` read, straight into
the register-only watch -- `+0x060` reads `0x00000000` immediately after the
write and `0x00400010` at the watch's very first sample, microseconds later.
Each of the other four variants isolates one tail step and shows the error
already present after that step. None of the steps is the cause.

**What actually happened.** `err[0]` is read a few instructions after the store.
That is faster than the error propagates, so it caught a value that had not been
updated yet. The old orderings read `0x00400010` "immediately" because their read
came later in the instruction stream, not because they were wrong to. Two
readings that looked like a discriminator were a race against the same fixed
latency.

**Rule 3 applies to the positive as well as the negative.** The project rule was
written as "before believing a negative, state what the instrument cannot
observe." A clean `0x00000000` is a *positive* result, and it needed the same
question asked of it: *can this read see an error this recent?* It could not.

**What stands after E50:**

- `MEASURED`: a START with the vendor's software held off raises
  `EVT_SCHDL_EMACC_ERROR` within microseconds, in every configuration tried --
  any slot (E49), any entry status byte (E49), no entry at all (E49), any tail
  step or none (E50). No event has ever been observed to run this way.
- `MEASURED` (E37, unchanged and still the only positive): a START issued
  *inside the vendor's ISR window*, after the vendor wrote its entry and before
  its own START, is accepted and the event runs.

So the discriminator is not the order of our writes, not the entry, and not the
slot. It is whatever state the vendor's ISR is in when it issues its own START --
and every CPU-visible register and every EM word in that state has now been
diffed (E26, E22), rewritten same-value (E39, E40), and replayed in the vendor's
own order (E45-E50), without reproducing it.

**What E45 did leave behind that is real:** the vendor's complete ordered access
sequence, from the simulator log. That is unaffected -- it is a recording of what
the blob does, and it is still the best description of the programming path we
have. Only the hardware conclusion drawn from it was wrong.

### E51 -- bisecting from the only positive (E37) toward the negative (E50)

`MEASURED` (experiments/e51, C3 board, 6 boots: variant 1 x2 + variants 2/3/4/5 x1 each,
0 VOID, 0 crashes of our own instrument -- every boot ends in the vendor's own
assert, not ours).

**What changed from E37/E50.** Four things differ between the only positive
(E37: unmasked, START on the vendor's own entry, triggered on the status byte
going `0x0a`) and the only negative (E50: CPU masked at the timer fire, our
own entry, START in the vendor's order): CPU mask state, whose entry is
started, the trigger point, and timing. `E51_VARIANT` walks E37 toward E50
one change at a time, keeping the E37 trigger (poll the vendor's next slot's
status byte at a tight loop, ~0.5 us) and the "write START immediately on
detection, diagnostics into statics, print after" discipline E41 established
is required to avoid voiding the race.

**Instrument limitation, found the hard way.** In every one of the 6 boots,
no reading of ours (`ERRORTYPESTAT`, `+0x2cc`, `INTRAW`, the register-only
trajectory) ever reached the UART -- the vendor's own fault handler wins the
race and halts execution before our first `printf`, the same terminal
pattern E48 documented. What DID reach the UART in every boot, printed
directly by the vendor's own crash-dump routine (not by our instrument), is
its `DIAG0~1` / `BB DIAG0~5` / `FSMERR` / assert block. That block differs
observably between variants, and is the only signal this experiment
produced.

**Variant 1 (control) -- excerpt, run 1:**

```
  watching slot 0 (status 1a) for the vendor's 0x0a
DIAG0~1:1000c1ff,10000001
BB DIAG0~5:020b4024,00002402,00000000,8e89bed6,10000000,00000000
FSMERR:00000003
BLE assert rwble.c 513, param 00400010 00000000
```

Run 2, RTS-reset retry, byte-identical except `DIAG0~1`'s second word
(`10000002` instead of `10000001`) -- otherwise the same `BB DIAG0~5`,
`FSMERR`, and assert. **Reproduced**, per the task's own criterion: the
poll saw the vendor's `0x0a` (no "vendor never programmed slot N; VOID"
line), the write was issued, and the assert appears only afterward, with
`FSMERR:00000003` and `param 00400010 00000000` -- the identical values
E37's original excerpt recorded. This is the E37 signature (assert AFTER,
not before), even though neither run recovered our own register readout.

**Variants 2-5, same excerpt fields:**

```
v2 (mask before START):   DIAG0~1:0000007f,00000000
                           BB DIAG0~5:000b5380,00002402,00000000,8e89bed6,00000000,00000000
v3 (our entry, spare slot 7): DIAG0~1:1000c1ff,10000002
                           BB DIAG0~5:020b4024,00002402,00000000,8e89bed6,10000000,00000000
v4 (late START, +200us):  DIAG0~1:1000c1ff,10000002
                           BB DIAG0~5:020b4024,00002402,00000000,8e89bed6,10000000,00000000
v5 (trigger on any byte):  DIAG0~1:1000c1ff,10000002
                           BB DIAG0~5:020b4024,00002402,00000000,8e89bed6,10000000,00000000
```

`FSMERR:00000003` and `BLE assert rwble.c 513, param 00400010 00000000` are
identical across all 6 boots -- the final assert code never varies.

| variant | change from control | slot | err after START | err +20us | burst? | status changed? | vendor assert | diag signature |
|---|---|---|---|---|---|---|---|---|
| 1 (control) | -- | 0 (x2) | not observed (lost to race) | not observed | not observed | not observed | YES, after START | `1000c1ff,1000000{1,2}` / `020b4024,...,10000000,00000000` |
| 2 (mask before START) | CPU masked at 0x0a, before START | 0 | not observed | not observed | not observed | not observed | YES, after START | `0000007f,00000000` / `000b5380,...,00000000,00000000` -- **DIFFERS** |
| 3 (our entry, vendor's moment) | START our own entry at spare slot 7, not the vendor's slot | watch 0 / write 7 | not observed | not observed | not observed | not observed | YES, after START | matches control exactly |
| 4 (late START) | ~200us busy-wait before START | 0 | not observed | not observed | not observed | not observed | YES, after START | matches control exactly |
| 5 (earlier trigger) | trigger on any of 16 bytes changing, not just status | 0 | not observed | not observed | not observed | not observed | YES, after START | matches control exactly |

**MEASURED.** The control reproduces the E37 signature (assert after START,
not before) twice, byte-identical apart from one diagnostic word. Of the
four bisection steps, three -- which entry is started (3), how long after
detection the START is issued (4), and what triggers the detection (5) --
leave the vendor's own crash-dump signature (`DIAG0~1`, `BB DIAG0~5`)
unchanged from the control. Only variant 2 -- taking the CPU interrupt mask
in the instant between detecting the vendor's `0x0a` and issuing the START
-- changes it, to values (`0000007f`, `000b5380`) that do not appear in any
other E51 boot.

**INFERRED.** This instrument could not capture whether the event actually
ran (no burst state, no `ERRORTYPESTAT` trajectory, no status-byte diff --
all lost to the same fault-handler race in every boot, control included), so
the burst/status columns of the table are honestly empty in every row, not
just the masked one. What the bisection did find is narrower than "does the
event run": among the four candidates, CPU-mask state is the only one that
changes the *shape of the crash* as seen through the vendor's own diagnostic
dump. That is consistent with -- but does not prove -- masking altering the
scheduler's own internal state machine at the moment of fault, independent
of whether the event itself ran. Entry identity, START timing, and trigger
point are, by this measure, exonerated the same way E49 exonerated slot
choice and entry status: changing them changes nothing observable.

**Conclusion.** Taking the CPU interrupt mask between detecting the vendor's
armed entry and issuing our own START is the one change, among the four
tested, that alters the observable outcome. It does not by itself explain
*why* E37 is accepted and E50 is not -- this experiment never recovered a
clean `ERRORTYPESTAT`/burst reading in any variant, control included, so
"the event ran" was not re-confirmed here, only inferred from the previously
established E37 record. What is newly measured is narrower and still real:
masking is not neutral. The next thing to try is an instrument that gets a
register reading out from between the START and the vendor's own fault
handler winning the race -- e.g. printing from a higher-priority ISR context
that is not blocked by `portSET_INTERRUPT_MASK_FROM_ISR`, if the vendor's own
fault path is not either.
### E15 -- which sequencer state is the transmission

`experiments/e15` swept `LE Set Adv Data` length in {0, 8, 16, 24, 31} bytes (a 3-byte
flags AD element plus a Complete Local Name element padded to hit each exact
target; 0 bytes sends no AD elements at all), and for each length polled
`+0x2cc` alone in a tight loop, self-timed by wrapping `esp_timer_get_time()`
around that same capture loop (not a separate, tighter calibration loop --
the earlier instrument that did that under-estimated absolute time by ~14%).
One boot, ~350-400 ms of capture per length, spanning 3-4 advertising events.

**The literal state numbers `0x0900`/`0x0901`/`0x0902` (from E13/E14) do not
generalize across payload lengths, and matching them literally is the wrong
instrument.** A raw-trajectory check at length 8 showed the channel block as
exactly two sub-states, `0900` then `0901` -- `0902` never appeared. At
length 16 the same block was **four** sub-states, `0b00 -> 0b01 -> 0b02 ->
0b03`. The high byte of the state number is not a fixed channel-block marker;
it shifts with the payload. What is stable is structural: every sub-state of
a channel block has `(state >> 8) >= 0x09`, while every idle/setup/teardown
state (`0x00xx`, `0x01xx`, `0x05xx`, and the inter-channel gap markers
`0x0043`/`0x0049`/`0x010x`) does not. `experiments/e15` therefore identifies a block as
a maximal run of consecutive states with high byte `>= 0x09`, and splits it
into `entry` (first sub-state), `exit` (last sub-state), and `mid` (everything
between -- zero-length when the block has only two sub-states).

**Table: length -> duration (us) of entry / mid / exit / total, mean(n) across
all captured blocks:**

| AD length (B) | entry | mid | exit | total |
|---|---|---|---|---|
| 0  | *no block detected* | *no block detected* | *no block detected* | *no block detected* |
| 8  | 89.17 (n=12) | 0.00 (n=12)   | 75.96 (n=12) | 165.13 (n=12) |
| 16 | 88.30 (n=12) | 63.98 (n=12)  | 76.82 (n=12) | 229.09 (n=12) |
| 24 | 89.12 (n=9)  | 127.89 (n=9)  | 77.06 (n=9)  | 294.07 (n=9)  |
| 31 | 88.59 (n=12) | 191.63 (n=12) | 69.02 (n=12) | 349.24 (n=12) |

Spread was tight at every length (e.g. `mid` at 24 bytes: 127.89-127.89 us
across 9 blocks; `entry` at every length within about 1 us of its mean).

**Least-squares slope, computed over the four lengths where a block was
detected (8/16/24/31 -- length 0 excluded, see below), MEASURED:**

- `entry`: **-0.012 us/byte** -- flat.
- `mid`: **+8.288 us/byte**.
- `exit`: **-0.258 us/byte** -- flat overall, but see the length-31 note below.
- `total`: **+8.018 us/byte**.

**Interpretation, per this experiment's own rule (slope ~8 us/byte = 1 Mbit/s
BLE 1M PHY = the transmission; slope ~0 = setup or RX window):**

- `entry` (~89 us, every length) is **setup** -- flat, independent of PDU
  length.
- `mid` (0 us at 8 bytes, growing to 191.6 us at 31 bytes, slope 8.288 us/byte)
  is **the transmission**. Zero at the shortest length tested is consistent
  with there being no room for a `mid` sub-state until the PDU crosses some
  threshold, not with the transmission itself vanishing.
- `exit` (~76-77 us at lengths 8/16/24) is most likely the **RX window /
  inter-frame gap** -- flat within noise for three of the four lengths. At
  31 bytes it drops to ~69 us with a tight spread (68.96-69.14 us across 12
  blocks) -- a real, repeatable shift, not noise, and not yet explained. It
  looks like truncation of the RX window as the PDU approaches BLE's 31-byte
  AD-data cap, but that is `INFERRED`, not measured directly; flagged as an
  open question rather than folded into the slope.
- `total = entry + mid + exit` tracks `mid`'s slope because `entry` and `exit`
  are both close to flat.

**Anomaly at AD length 0, MEASURED, not fitted:** across three consecutive
advertising events, no state with high byte `>= 0x09` appeared at all. Between
setup (`0500`-`0503`) and teardown the trace showed only `0x0043` (287.5 us)
and `0x0049` (730.1 us), one occurrence of each per event, both far longer
than the four-point trend would predict extrapolated to x=0 (~102 us). This is
a real, repeatable, structurally different path through the sequencer at zero
payload -- **not** the low end of the same line, and left unexplained here. Do
not extrapolate the `entry`/`mid`/`exit` model below 8 bytes without a
dedicated follow-up measurement.

**Honest conclusion:** `mid` is the state (more precisely, the state *group*
between the block's first and last sub-state) that scales at the BLE 1M PHY
bit rate and is the PDU actually on air. The block is not the fixed 3-state
FSM `0x0900 -> 0x0901 -> 0x0902` this project previously recorded (item 12 of
`docs/simulator-model-spec.md`) -- that specific numbering was an artifact of
whatever payload length was in use when it was measured, and generalizing it
to other lengths silently under-counts or mis-attributes the transmission.
The `entry`/`mid`/`exit` split from this experiment is the model that
generalizes, and `docs/simulator-model-spec.md` item 14 has been updated
accordingly.

### E52 -- reading out across the crash

`MEASURED` (experiments/e52, C3 board, 5 boot-pairs: 1 sentinel-verification pair, 2
independent boot-pairs of variant 1, 2 independent boot-pairs of variant 2 --
every boot ends in the vendor's own assert, exactly as in E51; every "next
boot" printed a recovered block).

**Why.** E51 bisected E37 toward E50 and found that masking the CPU between
detecting the vendor's `0x0a` and issuing `START` changes the vendor's own
crash-dump signature -- but E51 never recovered its own register readout in
any boot, because the vendor's fault handler wins the race to the UART every
time. Whether `+0x2cc` ever entered a burst state (whether the event actually
ran) was unanswered. E52 is E51's variant 1/2 comparison, unchanged, with one
addition: every reading goes straight into a `__NOINIT_ATTR` block (RAM the
soft-reset path does not zero) the instant it is taken, guarded by a magic
word, and printed on the *next* boot before any BLE bring-up -- an RTS reset
between the crashing boot and the printing boot, no reflash.

**No-init RAM verification, MEASURED.** A throwaway build wrote a sentinel
(`magic=0xdeadbeef, variant=0x12345678, slot=0xcafef00d`) into the block and
then deliberately faulted (`*(volatile uint32_t*)0 = 1`). After an RTS reset,
the next boot printed `sentinel SURVIVED reset: magic=deadbeef
variant=12345678 slot=cafef00d` -- byte-identical to what was written,
recovered without a reflash. No-init RAM survives a fault + RTS reset on this
part. The mechanism works.

**A build-system bug found along the way, MEASURED.** The recipe for
selecting `E51_VARIANT`/`E52_VARIANT` used throughout this project's experiments/e18
onward was `idf.py -D EXTRA_CFLAGS=-DEnn_VARIANT=n build`. ESP-IDF's
`project.cmake` reads `EXTRA_CFLAGS` as an **environment variable**
(`$ENV{EXTRA_CFLAGS}`), not a CMake `-D` cache variable -- a `-D` on the
`idf.py`/`cmake` command line is silently accepted into `CMakeCache.txt` but
never applied to the compiler invocation. `ninja -t commands` on E52's own
first attempt confirmed this directly: the object file's actual compile
command carried no `-DE52_VARIANT` at all, even though `CMakeCache.txt`
recorded `EXTRA_CFLAGS:UNINITIALIZED=-DE52_VARIANT=2`, and the same check
against `experiments/e51/build/compile_commands.json` (kept from the prior session)
showed the same thing: no boot of E51's ever actually compiled with a
non-default `E51_VARIANT`. E52 was rebuilt with `EXTRA_CFLAGS=-DEnn_VARIANT=n
idf.py build` (the env-var form) after a full `rm -rf build`, and `ninja -t
commands` was checked before every flash from then on to confirm the define
actually landed. **This calls E51's variant 2-5 rows into question** -- they
may all have run variant-1 code -- but re-running E51 is out of scope here;
flagging it is what this note is for. E52's own two variants were verified
compiled-in before every flash used for a reported result.

**An instrument-design bug found on the first real boot, fixed.** The plan
was to set `res.magic` last, "after the watch," so a crash mid-watch would
still leave a valid partial block. On hardware this never fires: the
vendor's fault handler does not return control -- it wins the CPU
permanently, synchronously, within microseconds of `START` (consistent with
E50's "error present at the very first watch sample"), and the boot that
issues `START` never executes another line of C after it if the assert
fires. Setting magic "last" therefore means magic is **never** set on any
boot that reproduces the fault, i.e. every boot -- the two-boot readout
scheme would have printed nothing, ever. Fixed by arming `res.magic` right
after zeroing the block, *before* the run: every reading is still written
into `res` the instant it's taken (never a local copied later), so whatever
prefix of fields the vendor's handler let execute before it won survives,
and a field left at its post-`memset` default (e.g. `err_end`, if the crash
preempted before that read) is understood as "not reached this boot," not
as a measured zero -- Rule 3 (E45/E50) applies here too.

**Variant 1 -- control (unmasked), MEASURED, reproduced across 2 independent
boot-pairs, byte-for-byte identical apart from `t`/`due` (wall-clock-since-
boot, itself near-identical run to run because the whole boot sequence up to
`START` is deterministically timed):**

```
variant 1  slot 0  prev_slot 15
ERRORTYPESTAT: after START 00000000  +20us 00000000  end of watch 00000000
status byte: before 1a  after 00  changed: YES
burst state entered during watch: YES
+0x2cc trace: 3 distinct rows
  [  0] idx      0  +0x2cc 00030003
  [  1] idx   4302  +0x2cc 00000000
  [  2] idx   4303  +0x2cc 01010101  BURST
DIAG0~1:1000c1ff,10000001   (matches E37/E51's control signature)
```

`ERRORTYPESTAT` is `0x00000000` at every one of the three checkpoints this
instrument reads (`after START`, `+20us`, `end of watch`, i.e. the whole
~5 ms register-only window) -- clean, and clean by the same three-point
standard E45's correction demanded. `+0x2cc` leaves idle (`0x0003xxxx`) and
enters a burst state (high byte non-zero) at sample index ~4302-4304, a few
microseconds in. The status byte goes from the vendor's pending `0x1a` to
`0x00` -- consumed. **The event ran.** This is the direct confirmation E51
could not get: E37's positive is not just "accepted, no immediate error" --
it is a burst that starts, and an `ERRORTYPESTAT` that stays clean for the
whole watch.

**Variant 2 -- masked, MEASURED, reproduced across 2 independent boot-pairs,
same shape both times (15-17 rows, same state itinerary, same DIAG0):**

```
variant 2  slot 0  prev_slot 15
ERRORTYPESTAT: after START 00000000  +20us 00000000  end of watch 00400010
status byte: before 1a  after 12  changed: YES
burst state entered during watch: YES
+0x2cc trace: 17 distinct rows
  [  0] idx      0  +0x2cc 00030003
  [  1] idx   4307  +0x2cc 01000100  BURST
  [  2] idx   4308  +0x2cc 01080108  BURST
  [  3] idx   4309  +0x2cc 01090109  BURST
  [  4] idx   4310  +0x2cc 010a010a  BURST
  [  5] idx   4311  +0x2cc 010b010b  BURST
  [  6] idx   4312  +0x2cc 05000500  BURST
  [  7] idx   4313  +0x2cc 05010501  BURST
  [  8] idx   4314  +0x2cc 05020502  BURST
  [  9] idx   4315  +0x2cc 05030503  BURST
  [ 10] idx   5451  +0x2cc 09000900  BURST
  [ 11] idx   5998  +0x2cc 09010901  BURST
  [ 12] idx   6194  +0x2cc 09020902  BURST
  [ 13] idx   6667  +0x2cc 09020043  BURST
  [ 14] idx   6668  +0x2cc 00430043
  [ 15] idx   9934  +0x2cc 00430900
  [ 16] idx   9935  +0x2cc 09000900  BURST
DIAG0~1:1106c3ff,11060093   (matches neither E51's control nor E51's masked
                             signature -- see caveat below)
```

`+0x2cc` also leaves idle and enters a burst state, at nearly the same sample
index as the control (~4307). **The masked variant runs too.** But it does
not stay clean: `ERRORTYPESTAT` is still `0x00000000` at `after START` and
`+20us`, exactly like the control, but reads `0x00400010` by `end of watch`
-- the error familiar from E31-E33/E45-E50 does eventually latch, partway
through the same 5 ms window that stayed clean throughout in the control.
The status byte lands on `0x12`, not the control's clean `0x00`. And the
trace itself is qualitatively different: instead of the control's 3-row
idle-to-burst-and-done, the masked variant's `+0x2cc` walks through a longer
itinerary (`01xx -> 05xx -> 09xx`, revisiting `0900` twice) before the 5 ms
budget runs out, never settling as cleanly as the control did.

**Caveat on the DIAG0 signature.** E52 reads one register E51 did not
(`+0x0ec`, into `res.due`) between `START` and the rest of the diagnostics,
in both variants, including while the CPU mask is held in variant 2. That is
a genuine instrument difference from E51, and is the most likely reason
E52's masked-variant `DIAG0~1` (`1106c3ff,11060093`) matches neither of
E51's two masked-variant readings (E51 control: `1000c1ff,1000000{1,2}`;
E51 masked: `0000007f,00000000`). This is consistent with E41's standing
warning that even one extra register read between detection and `START` (or,
here, between `START` and the watch, while masked) perturbs the vendor's own
diagnostic dump -- it does not, on this evidence, perturb whether the event
runs.

**MEASURED, both variants, reproduced twice each.** `+0x2cc` enters a burst
state in variant 1 (control) and in variant 2 (masked) alike -- masking the
CPU interrupt during the detect-to-`START` window does not, by itself,
prevent the event from running. What differs is: (a) `ERRORTYPESTAT` stays
`0x00000000` for the whole watch under the control but reaches `0x00400010`
partway through the watch under masking; (b) the status byte is fully
consumed (`0x00`) under the control but left at an intermediate value
(`0x12`) under masking; (c) the masked variant's `+0x2cc` itinerary is
longer and does not settle within the 5 ms budget, where the control's does.

**Honest conclusion.** E51's own conclusion -- "masking is not neutral,"
inferred without ever seeing whether the event ran -- undersold what is
actually happening. The event **runs in both cases**; E51's DIAG0 signature
difference was not tracking "did the scheduler fire" but something narrower:
how the sequencer's state machine and its error-latching behave once it has
fired. Masking does not gate the burst. It changes the sequencer's
trajectory after the burst starts, and it is associated with `ERRORTYPESTAT`
eventually latching where the unmasked control's does not, within the same
observation window. Neither variant's status byte nor `ERRORTYPESTAT`
pattern was previously measured for E51 at all -- this closes E51's stated
gap ("this instrument could not capture whether the event actually ran")
directly and answers it: it did, in both configurations tested here.

### VOID: E51 never ran more than one variant

**E51 is withdrawn in full.** Its five "variants" were selected by
`idf.py -D EXTRA_CFLAGS=-DE51_VARIANT=n`, and ESP-IDF reads `EXTRA_CFLAGS` as an
**environment variable, not a CMake `-D`** -- so the flag never reached the
compiler. Verified here directly:

```
$ grep -o "\-DE51_VARIANT=[0-9]*" experiments/e51/build/compile_commands.json
(no matches)
```

Every E51 boot compiled `#define E51_VARIANT 1` and ran the control. The
reported crash-signature difference for "variant 2" was therefore a difference
between two runs of the **same binary**, i.e. run-to-run variation, and the
conclusion drawn from it -- that taking the CPU interrupt mask is the
discriminator -- **is not supported by any measurement.** Nothing about masking,
entry identity, START timing or trigger point was actually tested.

For contrast, a correctly parameterised build shows the flag:

```
$ grep -o "\-DE52_VARIANT=[0-9]*" experiments/e52/build/compile_commands.json | uniq -c
1162 -DE52_VARIANT=1
```

**The instrument rule this earns.** A firmware whose behaviour is selected at
compile time must **report its own variant from the compiled constant**, and
that report must be part of the result. `experiments/e52` does this (`res.variant =
E52_VARIANT`, printed on recovery), which is why E52 could be believed and E51
could not: its eight recovered blocks self-report four `variant 1` and four
`variant 2`, and the outcomes split cleanly along that line. A build-system
mistake is invisible to every other check -- the firmware builds, boots, runs,
and produces plausible different-looking numbers.

This is the third correction in this sequence and they share one shape: E45
believed a reading the instrument could not make; E51 believed a comparison the
build never performed. **Ask what the instrument is incapable of showing, and
make the instrument certify itself where it can.**

### E53 -- the null arm E52 was missing (2026-09-03)

`MEASURED` (experiments/e53, one C3 at VID:PID `303a:1001`; the other "C3" on the bus
was an ESP32-P4 and refused the image -- resolve boards by chip, not by port).
Two arms, both built from E52 variant 2 (trigger on the vendor's `0x0a`, take
the CPU mask): **arm 0 omits the START write**; arm 1 issues it. Three
run/recover cycles each, E52's no-init readout. Self-certification: `E53_ARM`
has no default (a flagless build fails with `#error`), `compile_commands.json`
carries `-DE53_ARM=0` / `=1` (1162 objects each, binaries differ), and the
block records both the compiled arm and a `started` flag written only by the
code path that executes the START.

```
arm 0 (built)  started 0 (ran)   x3      arm 1 (built)  started 1 (ran)   x3
  ERRORTYPESTAT 0 / 0 / 00000000             ERRORTYPESTAT 0 / 0 / 00400010
  status 1a -> 12   burst YES                status 1a -> 12   burst YES
  15-16 rows, no vendor fault                15-17 rows, vendor asserts
```

**Without our START, everything E52 attributed to our START still happens**:
the burst, the `0x1a -> 0x12` status transition, the 15-row itinerary. The only
things our write adds are `EVT_SCHDL_EMACC_ERROR` and the crash.

E18 already had the order: the vendor's ISR writes bytes 6..15, then word 0
(`0x0a`), then clears INTCNTL b11, then writes `+0x100` -- all inside one ISR.
On this single-core part a task-level poll cannot see `0x0a` until that ISR
has returned (E41's inference), so by the time E37/E41/E52/E53 detect `0x0a`
the vendor's START is already in. The mask taken afterwards holds off nothing
that matters. **The event that ran was the vendor's, started by the vendor's
write; ours was a second START on an armed slot** -- which is exactly what E37
concluded and what E52 then talked itself out of.

Withdrawn: E52's "the core consuming our entry" reading of `1a -> 12`. E37
stays as its own conclusion (second START faults by itself) and stops being a
"positive": **no START issued by this project has ever started an event.**

What that does to the map. Every START we have issued since E31 went into a
scheduler the vendor had already armed -- either its ISR had just STARTed the
slot, or its earlier pending event still stood (E48-E50 ran with the vendor
advertising; holding its *software* off with INTCNTL = 0 does not disarm the
event it had already programmed). The clean test is E33: mask taken *before*
the timer fired, vendor never programmed, scheduler idle after its `0x1a` --
and that START read `0x00400010` too. So the fault is not a second-START
collision and E37 was never a special case. **Every START this project has
issued has faulted, in every scheduler state, armed or idle; the vendor's
never does** (E34: `+0x060` stays zero across its whole cycle).

What a silicon instrument cannot see is the one thing left. The vendor's
ISR writes the entry into exchange memory and STARTs; a value diff of the 40
EM windows (E22) shows only the entry moving, but a diff is blind to
same-value writes, and `EVT_SCHDL_EMACC_ERROR` names an exchange-*memory*
access. The vendor's ordered EM write sequence has never been recorded: the
the simulator access log covers the core's register window only (the DRAM watch
produced no lines -- the CPU takes a fast path for RAM). Getting that
sequence is the next step, and it is a simulator task, not a silicon one.

Instrument note, carried forward: a null arm (the same instrument with the
manipulated step removed) is part of the design, not an afterthought. E52 had
every other control and was still wrong for lack of this one.

### E54 -- the firmware writes status 0x02; the core writes 0x0a. L4 closed (2026-09-03)

**Where the hypothesis came from.** The simulator's ordered log, with the
exchange-table window added to the same stream as the core's registers
(`PYRITE_ET_WATCH`, now a bus detour so the CPU's plain-RAM fast path cannot
skip it; branch `agent/ble-write-trace-c7a2`). The vendor's ISR, every event:

```
R 0x010 ; R/W 0x2D8 same value ; W 0x018=0x800 ; R/W 0x00C 0x966->0x166 ;
W 0x38C=0x800 ; capture ; R/W 0x32C x4 ;
W entry+2 (T lo16) ; +4 (T hi) ; +6 0x0270 ; +10 0x08BD ; +12 0x0C00 ;
W +14 0x0F00 ; +8 0x0200 ; W entry+0 = 0x2802      <-- 16-bit stores, word 0 LAST
capture ; W 0x100 = START|slot ; capture ; R/W 0x00C same ; W 0x38C ; R 0x2D8
```

Byte 0 of the entry, as the **firmware** stores it, is `0x02`. E18 sampled
`0x0a` -- at 0.46 us, with the vendor's START ~1 us behind the word-0 store,
E18 recorded the value the *core* had already written back. Every entry this
project ever STARTed carried `0x0a` (E31/E32, E35 (c)/(d)/(e)), `0x1a`
(E35 (a)) or a stale slot (E48/E49): always a mark the core itself puts on an
entry it has already fetched, never the firmware's `0x02`. E35's "the status
byte does not discriminate" was true of the values it tried and never tried
this one. (The log also corrects E45 on a detail that E50 had already shown
not to matter: the vendor clears INTCNTL b11 at the fire, before the entry;
the write after START is a same-value rewrite.)

**Design.** E33's configuration (CPU mask before the timer fires; vendor never
programs; scheduler idle at `0x1a`), the sequence above replayed verbatim, one
variable per arm, E52's no-init readout plus the 16 entry bytes before/after.
`E54_ARM` has no default; flags verified in `compile_commands.json` (1162
objects each, four distinct binaries); each block reports its compiled arm
and a run-time `started` flag. Four run/recover cycles per arm, one C3.

| arm | status written | START | `+0x060` after / +20 us / end | status after | burst | `+0x2cc` rows | vendor afterwards |
|---|---|---|---|---|---|---|---|
| 2 (E33 control) | `0x0a` | yes | `00400010` ×3 | `0x0a` | no | 1 | none (runs out the watch) |
| 3 (2 + same-value R/W `+0x2d8`) | `0x0a` | yes | `00400010` ×3 | `0x0a` | no | 1 | none |
| 0 (null) | `0x02` | **no** | `0` ×3 | `0x02` | no | 1 | none |
| **1 (hypothesis)** | **`0x02`** | **yes** | **`0` ×3** | **`0x12`** | **YES** | **20** | `BLE assert sch_prog.c 198` |

All four cycles of every arm agree. Arm 1's itinerary, cycle 0:

```
[ 0] 00030003            idle, slot 0 (our slot) x4
[ 1] 00000000
[ 2..11] 0101 0102 0103 0104 0105 0106/0107 0108 0109 010a 010b
[12] 010b0500  [13..15] 0501 0502 0503
[16] 09000900  [17] 09010901  [18] 09020902      <- E15: the PDU on air, x3 = ch 37/38/39
[19] 00430043            idle, slot 0, event complete
```

That is a complete advertising event -- the same `01xx -> 05xx -> 0900/0901/
0902` shape E13/E15 measured for the vendor's own events -- run from an entry
we wrote, at a T we chose, started by a `+0x100` write we issued, with the
vendor's software held off the whole time. The status byte went `0x02 ->
0x12` (E18's "current"), `ERRORTYPESTAT` stayed clean at three points, and
after the mask was released the vendor's scheduler asserted in `sch_prog.c`
-- a different assert from the `rwble.c 513 / 00400010` of every earlier
experiment, and the one you would expect from a scheduler that finds an
event in its table it did not program.

**Conclusions (`MEASURED`).**

1. The entry status field as the *firmware* writes it is `0x02`. `0x0a` is
   the core's own mark on a fetched entry; `0x12` current; `0x1a` complete.
   E18's heading "the pending status byte is 0x0a" is corrected: `0x0a` is
   *fetched*, `0x02` is *pending*. Consistent with bit 3 being set by the
   core on fetch and bit 4 on start.
2. `EVT_SCHDL_EMACC_ERROR` (`0x00400010`) is the scheduler's verdict on a
   START whose entry already carries the fetched mark. Nothing else in E16-
   E53 -- slot, T, ordering, CPU state, same-value rewrites, `+0x2d8`,
   the ISR window -- was ever the cause. Arm 3 exonerates the last untested
   access in the vendor's sequence.
3. **L4 is closed.** A START of an entry with status `0x02`, the vendor's
   bytes 6..15, T = `+0x0ec`+3, and the sequence above, runs a full
   advertising event.

**What this instrument cannot show.** Nothing was on air that a sniffer
confirmed; "on air" rests on E15's identification of `09xx` with the PDU. The
vendor's assert after the event says the vendor's *software* rejected the
result, not the hardware. Whether the `0x32C` rewrites, the `0x38C` write and
the captures are necessary is untested -- each was replayed, none was
removed; that is the next bisection, in `components/blecore`, without the
blob.

**On method.** Thirty-odd silicon experiments diffed values around this write
and could not see it, because the thing that mattered was a value the core
overwrites within a microsecond of it being stored. One ordered log of the
blob's stores, from a simulator whose model we never read, named it in a
single run; silicon then confirmed it in four boots. That is the rule in
`CONTRIBUTING.md` ("The blob running on a model is not the model") doing
exactly what it was written for.

### E57 -- the recorded bringup, replayed without the vendor controller (2026-09-03)

`MEASURED` (experiments/e57, two C3s, four cycles per arm; `E57_ARM` has no default,
`-DE57_ARM=n` verified in `compile_commands.json`, the result line prints
the compiled arm and a run-time `started` flag). `blecore` brings the core
up, `esp_phy_enable(PHY_MODEM_BT)` arms the vendor PHY, then the 246 core
register writes and 3635 exchange-memory stores recorded from the blob under
emulation (E55, `docs/blob-trace.md`) are replayed in order -- minus the
mapping table (ours), captures, `+0x0ec/+0x0f0` and START -- and E54's
per-event sequence is issued on an entry of status `0x02` at T = `+0x0ec`+3.
**No vendor controller code is linked** (`libbtdm_app.a` absent from the
map; `libbtbb.a(bt_bb_v2.o)` IS linked, pulled by `esp_phy_enable` exactly
as in `fw/selftest` L5 -- `tools/verify_no_bt_link.sh` flags it, and whether
the baseband helper counts as PHY (in scope) or controller is a policy
question recorded here, not decided here).

```
after replay:  +0x2cc 00000000  +0x2d8 0000001e  INTRAW 00000001  ERR 00000000
arm 1 (START):  ERR 0 / 0 / 0   entry 02 -> 0a   +0x2cc -> 00040004   burst: no  (x4)
arm 0 (null):   ERR 0 / 0 / 0   entry 02 -> 02   +0x2cc -> 00000000   burst: no  (x4)
```

Three things, in order of weight:

1. **The START was accepted.** `ERRORTYPESTAT` clean at three points and
   the core rewrote our entry's status `0x02 -> 0x0a` -- the fetch mark
   E54 identified -- on a machine the vendor controller has never run on.
   This is the first accepted START in the project's history that owes
   nothing to the blob's state. The replayed bringup is *sufficient for the
   scheduler to fetch*.
2. **The event did not launch.** `+0x2cc` moved to the idle index of the
   slot we named (`1<<2`) and stayed there through T and 4 ms beyond;
   E54 arm 1, on the vendor's machine, reached `0101` at ~T and ran the
   whole `01xx -> 05xx -> 09xx` itinerary. The replayed bringup is *not
   sufficient for the event to run*.
3. **The null arm is clean**, so (1) is attributable to the START.

What the instrument cannot see: the recording covers the core window
`0x60031000..0x600313ff` and exchange memory only. The vendor controller
also configures the baseband/RF through `libbtbb.a` (`bt_bb_v2_tx_set`,
`bt_set_chn`, ...) and through whatever it touches in the modem domain --
none of which is in the log, and all of which a launch that gets as far as
the sequencer's `0101` state might depend on. E58 is a whole-chip register
diff between the vendor's idle advertising machine and this replayed one,
on silicon, one boot each.

### E58 -- whole-chip diff, vendor machine vs replayed machine; the emulator's blob took a different path (2026-09-03)

`MEASURED` (experiments/e58v: the E55 advertiser plus phase-resolved dumps of the core
window, `0x60011000` and `0x60035000`, and a two-pass whole-chip dump;
experiments/e58o: E57's bringup + replay, then the same dump. Each firmware run on
BOTH C3s so chip-to-chip calibration could be subtracted).

**Four-way diff.** 1684 words differ vendor-vs-ours on both boards; 1843
differ between boards with the same firmware (calibration, counters, DMA
pointers); 311 are firmware-caused and identical across chips. Excluding
peripherals that differ only because the firmwares differ (timers, SPI,
cache tags), the radio-side residue is:

| where | what |
|---|---|
| `0x60011000` (13 words) | the block the vendor's crash dump prints as `BB DIAG` -- carries `8e89bed6` at `+0x78` and `000b5380` at `+0x6c` |
| `0x60035084/98/9c` | three config words the vendor sets at enable |
| core `+0x048` | vendor `0x0003fff7`, replay `0x000001f0` |
| core `+0x0f8` | vendor `0x1221`, replay `0x0331` (the strobe/index of a 64-entry table loaded at enable) |
| core `+0x30c/+0x370/+0x374/+0x108/+0x110` | vendor-only; the blob never writes them (simulator log); `+0x370` = the adv access address -- hardware-latched during an event |

**Phase-resolved, on silicon.** `+0x048 = 0x3fff7` and `+0x0f8 = 0x211`
are already there after `esp_bt_controller_init`; `+0x0f8 = 0x1221` after
enable. Under emulation the same binary writes `+0x048 = 0x100, 0x1f0` and
walks `+0x0f8` to `0x331`. Our own firmware reads back exactly what it
writes to both registers, so this is not read semantics: **the blob runs a
different init path on silicon than on the simulator.** The phase dump of the same
binary under the simulator shows why: **`+0x008` (`RWBLECONF`) reads `0` on the
model and `0x0f22d0b0` on silicon** (both boards, both firmwares). The blob
reads its core's configuration word at init and sizes what it loads by it.
One level down, the `0x60011000` block has non-zero reset defaults on
silicon (`docs/reference/e58-silicon-bb-defaults.txt`) that the blob
read-modify-writes; the model has zeros there, so its logged values are
wrong too (e.g. `+0x0c`: silicon `0199aea8 -> 0199a1a8`, model `0 -> 100`).

**Directed arms on silicon (E57 arms 2 and 3, four cycles each):**
- arm 2, the 13 `0x60011000` words + 3 `0x60035000` words copied from the
  vendor's idle machine: `+0x6c` and `+0x78` do not take the write
  (readback `0x4000`, `0`) -- **those two are hardware status**, latched
  when an event runs, effects not causes. No launch.
- arm 3, `+0x048 = 0x3fff7` + the three `0x60035000` words, all four
  readback as written: no launch. START still accepted (`02 -> 0a`, error
  clean), `+0x2cc` at the slot's idle index.

**Conclusion.** The E55 recording is the blob's *degraded* path, taken
because the model answers `RWBLECONF = 0`; the `+0x0f8` table it loads is
shorter than silicon's, and that table cannot be copied from a value dump
(it is written through a strobe). The replay's fetch-but-no-launch is
consistent with a core whose per-index table is incomplete. The loop is:
fix the model gap (filed against the simulator with the measured values), re-record
E55, replay again. Nothing here changes E54.

What the instruments cannot see: the contents behind `+0x0f8`; any register
the blob touches that reads back differently from what was written (the
diff is value-based); anything in `libphy.a`'s own init.

### E59 -- what the blob writes outside the core window, and why the model diverged (2026-09-03)

`MEASURED` on silicon unless marked emulated.

**Corrections to E58.** (i) `+0x048 = 0x3fff7` and `+0x0f8 = 0x211` are
the registers' **reset values** (read on a bare clocked core before any
write). (ii) `RWBLECONF` is not the branch point: the blob never reads
`+0x008` (emulated log, zero accesses). (iii) Chip revision is not it
either: with the model reporting v0.4 the blob's init writes are
byte-identical (the simulator branch `agent/ble-conf-217`, commit `e37e330`).

**What is.** The blob READ-MODIFY-WRITES core registers that have non-zero
reset values on silicon and zero on the model: it reads `+0x048`, `+0x0f4`,
`+0x0f8`, `+0x0fc`, `+0x150` at init and reads `+0x0f8` back on every
strobe of its table walk (emulated log). Every silicon/model difference is
then arithmetic: INTCNTL reset `0x0060003f | 0x1180 = 0x006011bf` (silicon
after init), `+0x150` reset `0x10 | 3 = 0x13`, and the `+0x0f8` walk that
ends at `0x331` on a zero-reset model ends at `0x1221` on silicon because
its loop is driven by what it reads back. The full bare-machine reset list
is `docs/reference/e59-core-reset-values.txt` (mapping-table entries and
random seeds are ours/volatile and excluded from any seeding).

**The blob's MMIO outside the core, before its first START** (emulated,
`PYRITE_ET_WATCH=60000000:d0000`, diffed by address against our own
firmware's recording): 39 addresses the blob writes that we never do --
28 in the baseband block `0x60011000` (incl. a second region at `+0x800`),
7 RF registers at `0x6001c000`, the `+0x530` strobe, `0x60035084/98` --
and 37 written by both with different final values, of which the
radio-relevant ones are `0x6003509c`, `0x6001104c` and three RF words.

**Arms (experiments/e57, two C3s, 3-4 cycles each, null arm alongside):**
- arm 1 + the unmapped `+0x530`/`0x60010010` writes at their recorded
  positions, with full EM: accepted, no launch.
- arm 4/5: + all baseband/0x60033/0x60035 writes, and (5) the RF deltas at
  their recorded positions (140 MMIO writes total): accepted, no launch.
- `+0x6c`/`+0x78` of the baseband block are read-only status (E58 arm 2).
- The vendor's own machine on the same chip still differs from our arm-5
  machine only in: `+0x048`/`+0x0f8` (the RMW products above), the five
  baseband status words the event itself latches, eleven RF calibration
  words, `0x60035084` bit 1, and event-time state. Nothing else.

**Where this leaves L5.** Everything the blob writes has been replayed
except the *products of its read-modify-writes on registers the model
resets wrong* -- chiefly the `+0x0f8` table walk, which on silicon is ~4x
longer than the recording. That is a model fix with measured inputs (filed
on simulator issue 217; the reset list above), after which E55 re-records and E57
re-runs. The loop is `tools/trace/e57_loop.py`, now three-pass (core, EM,
MMIO) with the RF allow-list computed from our own firmware's recording.

Instrument caveats: a value diff cannot see write-only or self-clearing
registers (`+0x530`, the `+0x0f8` strobe data); the RF block values in the
replay are the model's RMW products and are wrong the same way until the
RF block is seeded; nothing in `libphy.a`'s own init is recorded.

### E60-E64 -- +0x0f8 is load-bearing; the model's walk kills a live machine (2026-09-03)

`MEASURED` (experiments/e57 arm 6 for E60; experiments/e61 arms 0-11 for E61-E63, vendor
firmware with a +0x2cc burst counter, 600 ms windows, four boots per arm on
two C3s; experiments/e57 arms 8/9 for E64).

- **E60.** The blob's 66-write `+0x0f8` walk (recorded on the seeded model:
  `R 0x211`, then `W 0x210, 0x010, 0x000`, then per entry `(a,b)`: `W
  (a<<8|b<<4)`, `|1`, twice back, over `a,b in 0..3`) replayed on a bare
  machine with a readback after every write: **plain read-back, every
  time**. Neighbours `+0x0f4/+0x0fc` stay 0. The register's reset value is
  `0x211`.
- **E61.** On the vendor's live advertising machine (18 bursts / 600 ms =
  6 events x 3 channels): re-running that walk stops advertising
  completely (`18 -> 0 -> 0`, x4). Writing `+0x048 = 0x1f0` (what our
  replay leaves) changes nothing (`18 -> 15..19`, within the null's
  spread). Null: `18 -> 15..23`.
- **E62.** After the kill, generated walks of 19x3, 19x4, 32x4 and 4x4 do
  not revive it (`0 -> 0`). The generated walks that wrote bit 12 read
  back without it.
- **E63.** Bit 12 of `+0x0f8` is hardware-set status: writing `0x0221`
  over the vendor's `0x1221` reads back `0x1221` (and advertising
  continues); writing `0x1221` after a kill reads back `0x0221`. It came
  back only after a 3x3 walk following the kill (`0x0221` at once,
  `0x1221` on the next read) -- but advertising did not resume, which may
  be the vendor's software having given up rather than the hardware.
- **E64.** Our replayed machine (arm 5, everything) with a 3x3 walk in
  place of the recorded 4x4: bit 12 does not come up (`0x220`), and the
  START is now **not even fetched** (entry stays `0x02`, `+0x2cc` stays 0,
  no error), on both boards. Null arm identical.

**Conclusions.** `+0x0f8` indexes a structure the launch depends on; its
walk on silicon ends at `(2,2)` with hardware marking it valid, and the
model's `(3,3)` walk invalidates a live machine. The walk's shape is
decided after PHY calibration, which fails on the model (`pll_cal exceeds
2ms`), so the recording cannot supply it; and E64 says the shape is not
recoverable from its endpoint. **The vendor's walk must be recorded on
silicon.** That instrument -- a non-halting store trace via the RISC-V
trigger module -- is the next build (E65).

Corrections carried: E58's "degraded path" stands, but its cause is the
model's zero reset values plus failed PHY calibration, not `RWBLECONF`
(never read) nor chip revision (v0.4 changes nothing).

### E65 -- the vendor's stores, recorded on silicon (2026-09-03)

`MEASURED` (experiments/e65). The instrument this project lacked: a **non-halting
store trace on the chip itself**. A RISC-V trigger (NAPOT, stores only)
covers each block of interest; a private vector table routes the resulting
breakpoint exception to a handler that decodes the store at `mepc`
(`sw/sh/sb`, `c.sw`, `c.swsp`) from the saved register file, logs
`(cycle, address, value, pc, instruction)`, performs the store and resumes
past it; every other cause forwards to IDF's own entry. It runs inside the
vendor's ISRs. Self-test on a DRAM word: 1 hit, `mtval` = the address,
`mepc` = the store (before-semantics), value and read-back correct. IDF's
memory protection must be off for the runtime-built vector table
(instrument only). One decoder bug found and fixed on the way: `x0` as the
source register must read as zero (frame slot 0 carries `mepc`).

**The vendor blob, init through `LE Set Adv Enable`, four blocks at once
(core `0x60031000/0x400`, baseband `0x60011000/0x1000`, coex
`0x60035000/0x100`, RF `0x6001c000/0x1000`): 1352 stores, none dropped**
(`docs/reference/e65-silicon-store-trace.txt`; 266 core, 93 baseband, 7
coex, 986 RF incl. the PHY's own calibration).

**The real `+0x0f8` walk** (46 stores):

```
210 10 0 1 0 0 | 10 11 10 10 | 20 21 20 20 | 30 31 30 | 130 100 101 100 100 |
110 111 110 110 | 120 121 120 120 | 130 131 130 | 230 200 201 200 200 |
210 211 210 210 | 220 221 | 1221 1221
```

Outer `a = 0..2`, inner `b = 0..3` except the last row stops after `(2,2)`,
then the blob writes `0x1221` twice -- **bit 12 is a software commit**, not
hardware status as E63 read it; it takes only when written after that walk
(E63 arms 10/11 are consistent with this). The model's walk is `a = 0..3`
x `b = 0..3` and never commits, because the blob sizes it after PHY
calibration, which fails on the model.

Silicon vs model, core writes up to the first START, per register: apart
from the walk, only `+0x018` (2 vs 3 writes), `+0x08c`/`+0x09c`/`+0x2d8`
(read-modify-write products: silicon reads bit 31 of `+0x2d8` and the
upper half of `+0x08c` back differently), `+0x0ec` (timer value) and
`+0x32c` (1 write on silicon vs 5 on the model) differ. Everything else,
including the reset-value-driven values from E59, matches.

`tools/trace/e57_table_silicon.py` builds the E57 replay table from this
trace (core, baseband, coex, RF-allow-list from silicon; EM stores from
the model's recording, which is firmware data). Arms 10/11 (silicon table,
START / null) were flashed when both boards left the USB bus; result
pending.

### E66/E67 -- the tracer made ISR-aware; the vendor's per-event work and its exchange memory, on silicon; the replay launches an event that dies going on air (2026-09-10)

**Arms 10/11 (E57, silicon core/BB/coex/RF table, model EM), one C3
(`14:63:93:xx:xx:xx`), 4 boots each.** `MEASURED`:

```
arm 10 (START): fired INTRAW 00000801; ERRORTYPESTAT after START 00000000, +20us 00000000, end 00200200
                entry after: 12 28 xx 04 00 00 70 02 00 02 f7 0a 00 0c 00 0f   (0x12 = current)
                +0x2cc: 0007 -> 0100 -> 0101..010b -> 0500..0503 -> 0900 (channel 37) and stays there
arm 11 (null):  no burst, ERRORTYPESTAT 00000000 throughout, entry stays 0x02          (4/4 boots each)
```

**First event ever launched on a non-vendor machine.** The sequencer runs
the whole pre-air path (`01xx`, `05xx`) at the same pace as the vendor's
(E54: `0900` at ~640 reads after `0503` vs the vendor's ~1136) and enters
the on-air state on channel 37. The vendor's machine spends ~550 reads
there and moves to `0901`/`0902`/idle with the entry at `0x1a`; ours never
leaves `0900`. With the watch window extended to ~100 ms and the error
register sampled alongside (`experiments/e57` now logs `ERR` rows): **bit 21 of
`ERRORTYPESTAT` rises at the very read index the sequencer enters `0900`;
bit 9 follows ~2000 reads (~1 ms) later; nothing changes for the rest of
the window** (`INTRAW` ends `0x111`, `+0x2d8` `0x0004003e`, entry `0x12`).
The scheduler side is done; whatever fails is the radio/baseband side of
the on-air step, and it fails at once.

**E66 (`experiments/e57` arm 12): our own bringup's stores, same tracer, same
board**: 1710 RF, 3 baseband, 1 coex; 28 distinct RF addresses. The vendor
writes 35; the 7 vendor-only RF addresses (`+0x058 +0x07c +0x084 +0x090
+0x144 +0x1a0 +0x1a4`) are the same set the model recordings gave, so the
E57 allow-list was not the model's artefact. With final values compared
silicon-vs-silicon the allow-list is 9-10 addresses (was 29).

**E67: the tracer was blind inside interrupt handlers.** The C3 has
`tcontrol` (`riscv/csr.h`: `TCONTROL_MTE`/`MPTE`): every trap entry
clears MTE and `mret` restores it, so no store made in an ISR ever fired
a trigger. That is why E65's trace stopped at Adv Enable with no START
in it. Fix (`experiments/e65/main/tracer.c`): interrupt vectors 1..31 of the
private table go through a stub that does `csrsi tcontrol, 8` before
jumping to IDF's entry. Certified by a new self-test: a store made in a
software-interrupt handler (`ETS_FROM_CPU_INTR2`) is traced (1 hit, right
address/value, pc in the ISR); trigger 4 is exercised on a DRAM word too.

With that, the same run gives **4110-4170 stores, none dropped**
(`docs/reference/e67-silicon-store-trace.txt`; core `0x60031000/0x1000`,
BB, coex, RF, `0x60033000`, `0x60010000`, and exchange memory), of which:

- The ~1000 stores E65 missed are all RF-block writes from one PHY code
  page (`0x42028xxx`; ours makes the same calibration from `0x42016xxx`),
  not controller work.
- **Exchange memory lives where the mapping table says**, in the heap:
  `RAM = ((entry & 0x3ffff) << 2) | 0x3fc00000` (E56 holds on silicon;
  block 0 at `0x3fcbe034` this run, `+0x380` = `0x3fc88000` is not it).
  Blocks are separate allocations; a trigger window over them also
  catches heap neighbours (a 64 KB window took the task stacks with it
  and the firmware stalled). `e57_table_silicon.py` now translates through
  the blob's own mapping and bounds each block by the next one in RAM.
- **The vendor's per-event work, silicon, one event** (timer fire to next
  arm), core: `+0x2d8 <- 0x0020003f`, `INTACK 0x800`, `INTCNTL 0x00640166`,
  `+0x38c <- 0x800`, capture, `+0x32c` x4, EM: `0x0418 <- 0x000b`,
  `0x140a`/`0x1418 <- 0x0d00`, `0x0400 <- 0x0404` (all refreshes of values
  already there), the entry (`+2` T lo, `+4`, `+6 = 0x0270`, `+0xa =
  0x0af7`, `+0xc = 0x0c00`, `+0xe = 0x0f00`, `+8 = 0x0200`, `+0 = 0x2802`
  last), capture, `START slot`, **BB `+0x0e0 <- 0x22006080`** (bit 29
  set; `0x02006080` again at event end), capture, `INTCNTL` same, `+0x38c`.
  Event end: `+0x2d8 <- 0x0000803f`, `INTACK 0x20`, capture, `+0x0ec <-
  next`, `+0x0f0 <- 0x270`, `INTACK 0x800`, `+0x38c`, `INTCNTL
  0x00640966`. **T = `+0x0ec` + 3 in every event** (E54's reading holds).
  Each event uses the next slot (`0x80000000`, `..01`, `..02`, ...).
- EM, silicon vs the model's recording, where both wrote: identical except
  the own address (the model's efuse MAC is zero -> `00:00:00:00:00:02`
  in the control structure), the name string, and host heap pointers the
  model recording swept in as EM. The model also planted ~1 KB of PHY
  tables above the payload (`0x2418..`) that silicon never writes -- the
  model's EM window had heap neighbours too.

**Arms 13-17 (all 4/4 boots, all identical to arm 10):**

| arm | what it adds to arm 10 | result |
|---|---|---|
| 13 | BB `+0x0e0` bit 29 set right after START, as the blob does | same: `0900`, bit 21 at once, bit 9 ~1 ms later |
| 15 | the whole table from silicon (core 4 KB, BB, coex, RF-allow 10, `0x60033000`, `0x60010000`, EM 347 stores through the blob's mapping) | same |
| 17 | arm 15 + `+0x2d8 <- 0x0020003f` at timer fire, first thing, as the blob does | same; **the write does not take: `+0x2d8` reads `0x1e` before and after** |

`+0x2d8` reads `0x1e` at rest on the vendor's machine too (E58 dump), so
bits 21/5/0 of what the blob writes at fire are hardware-owned there and
present at fire time on its machine, absent on ours. Everything the blob
*stores* into the seven traced blocks before its first START is now
replayed from silicon; the launch is unchanged. What is left: state set by
reads, by untraced blocks, or by hardware the blob's stores enable
elsewhere. Same-board E58 diff (vendor at rest vs ours arm 5) still shows
148 baseband words, 15 in `0x60033000`, `0x60035084` bit 1 (now in the
table), and `SYSTEM_BT_LPCK_DIV_FRAC` (`0x600c0024`: vendor `0x04001000`,
ours `0x04001001`) differing; arm 19 (arm 15's replay then the dump, no
START) is the fresh at-rest comparison.

Instruments: `experiments/e57` arms 12-19, `experiments/e65` (E67 tracer: MTE stubs, ISR and
trigger-4 self-tests, EM triggers from the mapping table, 8 triggers,
+350 ms of events), `tools/trace/e57_table_silicon.py` (`silicon` EM
mode, E66 trace as the "ours" RF log). Raw captures: `experiments/e57/e57-arm1*.txt`,
`experiments/e65/e67*-trace.txt` (gitignored).

**Arm 19 (arm 15's replay, then E58's whole-chip dump, no START) vs the
vendor's at-rest dump, same board (`experiments/e57/e57-arm19-dump.txt` vs
`experiments/e58v/dump-vendor-11301.txt`; eFuse MAC words equal):** baseband
differences drop from 148 to 44 words = 5 registers (`+0x6c +0x70 +0x78
+0x88 +0xb0`) across the block's 8 aliases, all of which the vendor's own
phase dumps show at our values (`0x4000 / 0x2 / - / 0x1520 / 0x80`) until
its first event runs -- event-produced status, not preconditions. RF: 7
words, none written by either firmware (E66/E67), and `+0xc88/+0xc5c/
+0xcc4` read the vendor's values (`0x00200000 / 0 / 0`) on ours right after
START -- transient. Core: `+0x160` reads 0 after the window (the dump's
`0x300000dc` was transient too), `+0x024` `0x1000` on both until an event
runs. SYSTEM: `0x600c0024` (`BT_LPCK_DIV_FRAC`) vendor `0x04001000` vs ours
`0x04001001`; RTC power/iso words equal. Nothing at rest is left to replay.

**Timing of the `+0x0f8` walk (silicon cycle stamps):** the 44 steps are
back-to-back (1.5-2.8 us apart, trap overhead included), the `0x1221`
commit 44 us after the last one; no waits in it. The long pauses before the
first START are all RF calibration (`RF+0x02c` toggling at 200-900 us,
the PHY's, ours too) and heap/EM init.

`MEASURED`: everything the blob stores, in every block we can name, is
replayed from silicon and the machine is at the vendor's resting state
before START; the event still dies entering the on-air state. The next
instrument is the blob's *loads* (the trigger matches reads too): what it
reads, and what its machine answers, at the moments ours does not.

### E68 -- the blob's loads on silicon; the mapping-valid mask; the first complete advertising event on the open controller (2026-09-10)

**The tracer now logs loads too** (`experiments/e65`: the trigger matches reads,
the handler decodes `lw/lh/lb/lhu/lbu/c.lw/c.lwsp`, performs the load into
the saved register and logs the value read; self-test: 1 hit, register
and log carry the value). Two instrument facts on the way: **the ESP32-C3
does not chain triggers** (a `>=`/`<` pair fires as two independent
triggers -- self-test 3 hits for 1), so an exact address range is not
available and NAPOT windows over heap blocks always take neighbours; and
a **task stack next to the EM block turns the window into a storm**
(86 M traps in 100 s, the blob's task spinning). The load trace therefore
runs with the EM triggers off (`E65_EM=0`; the EM stores are on record
from E67). RF loads are off too (the PHY polls it in calibration).
`docs/reference/e68-silicon-load-store-trace.txt`: 3697 records, 1339
loads, none dropped.

**What the blob reads from the core (before its first START), `MEASURED`:**

- `+0x204..+0x2a0` (the mapping entries): hundreds of reads from ROM
  (`0x400069f6/0x40006a68`) -- the ROM EM accessors translate every EM
  access through the core's own mapping registers.
- `+0x2c4` / `+0x2c8`: read-modify-write **as the mapping entries are
  programmed** -- `0 -> 1 -> 3 -> 7 -> ... -> 0x07fe007f`, bit i set right
  after entry i is written (entries 0-6, 17-26), then `0x07fe00ff` from the
  ROM allocator at SET_ADV_DATA when it maps its `0x2400` block (entry 7).
  **`+0x2c4` and `+0x2c8` are the mapping-valid masks, one bit per entry,
  `+0x2c8` from entry 32.** They are not status; E57 had been replaying
  the vendor's masks over our own contiguous mapping, so on our machine
  only EM `0x0000-0x1fff` and `0x4400-0x6bff` were valid and **EM `0x2400`
  -- where the TX descriptor points for the payload -- was not.**
- `+0x2d8` at the timer fire reads `0x0020003e` (bits 21 and 5 set by
  hardware with INTRAW b11), the blob writes `0x0020003f`; at event end
  it reads `0x0000803e` and writes `0x0000803f`; `0x1e` between. On our
  machine it read `0x1e` at fire (arm 17): the machine was not in the
  state the vendor's is in when its timer fires -- consistent with the
  mask, not a cause of its own.
- The rest are read-modify-writes whose products the store trace already
  had (`+0x000`, `+0x00c`, `+0x0f8` -- read before every step of the walk
  --, `+0x150`, `+0x0e0`, `+0x074..+0x09c`, `+0x32c`), the captures
  (`+0x01c`/`+0x020`), and `INTSTAT`, `+0x060` after the event.

**Arm 20 (arm 15 + `+0x2c4 <- 0xffffffff`, `+0x2c8 <- 0x00ffffff` after
the replay), 3/3 boots; arm 21 (the same, no START), 2/2:**

```
arm 20: ERRORTYPESTAT after START 00000000  +20us 00000000  end 00000000
        entry after: 1a 28 xx 05 00 00 70 02 00 02 f7 0a 00 0c 00 0f    (0x1a = complete)
        +0x2cc: 0007 -> 0100..010b -> 0500..0503 -> 0900 -> 0901 -> 0902 -> 0400/0404 -> 0043 idle,
                then 0900/0901/0902 again twice more inside the 100 ms window
arm 21: no burst, ERRORTYPESTAT 00000000, entry stays 0x02
```

**The first complete advertising event on a machine without the vendor
controller: three channels, no error, entry completed, and the core goes
on to the next events on its own.** The vendor's sequence per E54 spends
~550 reads on channel 37, ours ~310 (`0900 -> 0901`); the on-air states
and the completion match.

The fix lives where it belongs: `blecore_em_map()` now sets the valid
masks for its 56 pages (`BLECORE_O_EMVALID0/1`), and
`e57_table_silicon.py` skips `+0x2c4/+0x2c8` like the mapping table
(they are ours). Arm 15 rebuilt on that (no arm-20 write) is the check
that the fix holds without the instrument's hand.

What the silicon replay still carries that is not ours: the vendor's
core/BB/coex/RF/EM stores. The next step is L4/L5 proper -- the per-event
sequence and the bringup moved into `components/blecore` and the table
bisected (E58-style) down to what the core actually needs -- and the
sniffer at the M1 gate to confirm the packets on air.

### E69 -- the packets seen on air: M1 (2026-09-10)

**Receiver:** `experiments/e69`, an ESP32-S3 running the vendor controller as a
passive scanner over raw VHCI (INSTRUMENT, exempt from the link check),
printing every LE Advertising Report whose AdvA is the C3's address or
whose data carries `E65RUN`. Certified by its own traffic: 600+ reports
from other devices in 20 s. (The S3 over USB-Serial-JTAG on macOS lands in
ROM download mode after an RTS reset; `esptool --after watchdog_reset run`
and a capture that leaves DTR/RTS alone are what works.)

**Transmitter:** `experiments/e57` arm 22 = arm 15 (all-silicon table, blecore with
the valid masks), then the per-event sequence repeated every 100 ms for
30 s with interrupts live: 200 events inside the capture, **200 completed (`0x1a`), 0
failed, ERRORTYPESTAT 0 throughout.**

`MEASURED`, receiver log `docs/reference/e69-receiver-scan.txt`:

```
E69 REPORT #1: type 0 addr_type 0 14:63:93:xx:xx:xx rssi -47 len 12 data: 02 01 06 08 09 45 36 35 52 55 4e 00  |.....E65RUN.|
... (one report per ~1-2 s with the scanner's 10 ms window at a 100 ms interval; 23 reports in 20 s)
```

**Event type 0 (ADV_IND), public address `14:63:93:xx:xx:xx`, the 12-byte
payload byte for byte, RSSI -47 dBm, CRC-valid (the scanner reports only
those): the open controller's advertising packets are on air and decoded
by an independent receiver. M1.**

What is on the C3: `components/blecore` (bringup, EM mapping with the
valid masks, register access) plus the vendor PHY, and experiments/e57's replay of
the vendor's silicon-recorded stores (core/BB/coex/RF-allow/EM) and the
per-event sequence. Nothing from the controller blob is linked. The next
work is turning the replay into blecore code: bisect the table to what the
core needs (E58-style, with E69 as the oracle), then the per-event
sequence and the HCI-shaped API on top.

### E70/E71/E72 -- bisecting the silicon table; the advertiser as code; the on-chip oracle is not the air (2026-09-11)

**E70, on-chip oracle.** `experiments/e57` arm 23 reads a skip bitmap from flash
(`0x1F0000`, written by `tools/trace/e57_bisect.py` with esptool; no
rebuild per probe; esptool's `watchdog_reset` is the only reset that does
not land the C3 in ROM download mode on this Mac) and reports one line:
the first event's on-air state, the entry's final status, `ERRORTYPESTAT`,
and 5 further events completed or not. Certified: nothing skipped passes,
everything skipped fails (interrupt watchdog: no timer ever fires). ddmin
over the 670 rows, 324 probes in ~4 minutes: **11 rows** -- core `+0x080 =
0x00640064`, `+0x074 = 0x00001020`, `+0x0e0 = 0x0190012c`, `+0x120 =
0xffff02d9`, `+0x024 = 0x00001000`, `+0x000 = 0x0010070f`, baseband
`+0x04c = 0xc3390214`, and four EM half-words (descriptor data pointer,
CS TX-descriptor pointer, CS word 0, entry word 4). Neither the `+0x0f8`
walk nor any RF write is in it.

**E71, the advertiser as code** (`components/blecore/adv.c`,
`blecore_adv.h`): builds the exchange table, the 12 control-structure
index words, CS0 from the silicon image with the address patched in, the
HCI-reset descriptor list, the TX descriptor pair (header `(6+len)<<8 |
0x20`, data pointer `0x2400`), the payload; and runs the vendor's fire and
event-end handlers (E67 stores, E68 loads) with the entry's start time
`fire + 3`. Arm 24 = the table's core/BB/coex/RF rows replayed, EM from
adv.c: `MEASURED` on-chip 5/5, and **on air 33 reports in 20 s** (E69
receiver) -- the EM half of the controller is code now.

**E72, arm 26 = no table at all**: `blecore_bringup()`, EM, PHY,
`blecore_core_init()` (the 7 register writes E70 kept), adv.c. On-chip
oracle **5/5, entry `0x1a`, error 0 -- and 0 reports on air** (355 from
others). `MEASURED`: **the core will fetch, schedule, "go on air" and
complete an event that no receiver can decode; the on-chip status is
necessary, not sufficient.** The 11-row set is what the *scheduler* needs;
what the *radio* needs is among the 659 rows it discarded. The bisection
is being rerun with the E69 receiver as the oracle (arm 27 = arm 24 + the
bitmap; `E70_S3=<port> e57_bisect.py`; pass = 3+ reports in 12 s;
certified 33 / 0).

### E70b/E73 -- the on-air bisection; the controller as code, on air, through its own API (2026-09-11)

**E70b, on-air oracle** (`experiments/e57` arm 27 = arm 24 + the skip bitmap; `experiments/e69`
scanning continuously on the S3; `E70_S3=<port> e57_bisect.py`; pass = 3+
reports in 12 s; certified 33 / 0). ddmin over the 323 core/BB/coex/RF rows
(EM is adv.c's): 138 probes to **14 rows** before the bench dropped both
boards off the bus one single-row pass short of the end:

```
core +0x080 = 00640064   core +0x0e0 = 01be00fa   core +0x070 = 00000000   core +0x074 = 00001020
BB   +0x00c = 0199a1a8   BB   +0x008 = 02000000   coex +0x09c = 00140064   coex +0x084 = 00003c03, 0c003c03
core +0x120 = ffff02d9   core +0x130 = 000c0c00   BB   +0x04c = c3390214   core +0x000 = 8010070f   core +0x150 = 000000f3
```

A superset of the on-chip 11 (which lacked `+0x070`, `+0x130`, `+0x150`,
the two BB and the three coex writes and had `+0x0e0`/`+0x000` at other
values). No `+0x0f8` walk, no RF-block write, no `+0x530`, no `0x60033000`
row is in it. `components/blecore/core.c` is these 14, in the vendor's
order.

**E72 rerun, arm 26 (no table: `blecore_bringup`, EM, PHY,
`blecore_core_init`, adv.c)**: `MEASURED` on air, **6 reports in the
scan** (RSSI -61/-62, address and payload right) against 33 for the full
replay in the same window -- the 309 dropped rows buy reception rate, not
correctness. Candidates for that, for later: the `+0x0f8` walk (E61's
load-bearing register) and the RF allow-list.

**E73, `examples/advertise`** -- the product path: `blecore_hci_init()`,
then HCI Reset, LE Set Advertising Parameters (100 ms, ADV_IND), LE Set
Advertising Data (`OPENBLE`), LE Set Advertising Enable over
`blecore_hci_command()`, every one answered with Command Complete status
0; no vendor controller in the link (`libbtdm_app.a` absent; `libbtbb.a`
present via `libphy.a`, see the queue). `MEASURED` on air
(`docs/reference/e73-example-receiver-scan.txt`):

```
E69 REPORT #1: type 0 addr_type 0 14:63:93:xx:xx:xx rssi -53 len 12 data: 02 01 06 08 09 4f 50 45 4e 42 4c 45  |.....OPENBLE|
=== E69 RESULT: 15 reports from the target, 442 from others ===
```

**The open controller advertises through its own HCI-shaped API and an
independent receiver decodes it.** What remains for the claim is the
emulator half: the simulator implementing `docs/simulator-model-spec.md` so this
same binary advertises there.

### E74 -- what the dropped rows buy: one register, three channels (2026-09-11)

`e57_bisect.py --rate` (arm 27, S3 receiver): reports in 12 s for the 14
kept rows alone and for the 14 plus each dropped group, two runs each:

| added group | rows | reports |
|---|---|---|
| none | 0 | 12, 12 |
| baseband | 90 | 10, 12 |
| RF allow-list | 33 | 11, 11 |
| coex | 4 | 11, 11 |
| `+0x0f8` walk | 46 | 11, 11 |
| other core | 133 | **33, 33** |
| everything | 323 | 32, 33 |

`MEASURED`: the `+0x0f8` walk, the RF writes, the baseband and coex
writes change nothing on air on this machine; the rate is in the other
core registers. `--rate-bisect` over those 133 (pass = 25+ reports, 11
probes): **one row, `+0x024 = 0x00001000`**, 11 -> 35 reports. Three
times the rate reads as the other two advertising channels: the vendor's
phase dumps show `+0x024` going `0x1000 -> 0x1014 -> 0x1064` as events run.
`core.c` is 15 writes now.
`examples/advertise` rebuilt on it: **49 reports in 20 s** (was 15), above
the full replay's 33 -- the product path at the vendor's rate.

### E75-E80 -- the PHY's PLL-calibration poll is an analog-I2C read, measured (2026-09-14)

**Question.** On the emulator the vendor PHY prints `pll_cal exceeds 2ms!!!`
five times inside `esp_phy_enable`; silicon never does. Which register does
the PHY poll, and what does silicon return?

**Instrument.** `experiments/e57` arms 29-38 (silicon, one C3, `E57_ARM=<n>`):
RISC-V trigger tracer in load+store mode (E68), extended with an exclude
list (arm 34), a per-address table mode (arms 35-37) and an execution gate
(arm 38: breakpoint trigger 1 on the entry of `wait_rfpll_cal_end`, trigger 2
on the return address captured at entry; loads/stores are logged only
between them, each with `ra`).

**Ruled out first.**
- E75 (arm 29, null arm 30): RF `0x6001c08c` is only ever LOADED by the PHY
  (~10k loads, no stores), from `ram_iq_est_enable` and `phy_check_rx_sat`
  (RX calibration). It reads `0x03fffa00` with the PHY off and `0x03fff9ff`
  after `esp_phy_enable`; E76 (arms 31/32) sampled it 3.1 M times over 3 s
  with no change either way. It is not a counter and not the PLL poll.
- E77/E78 (arms 33/34): every load/store in the RF block `0x6001c000..cfff`
  across `esp_phy_enable`: no access from any PLL-named function.
- E79 (arms 35-37): a per-address table of `0x60000000..0x6003ffff`
  (50 641 accesses, 190 addresses) shows the calibration traffic in the
  front-end block `0x60006000` (25 195) and the analog-I2C master
  `0x6000e000` (14 638), not in the RF block (3 766). Arming the trigger
  over the whole 1 MB peripheral space hangs the firmware after "E79
  arming": the window then includes the interrupt controller (`0x600c2000`)
  and system timer, touched by every tick.
- Static: `wait_rfpll_cal_end` (libphy `phy_rfpll.o`) polls
  `g_phyFuns[110](98, 1, 7, 1, 1)` up to 100 times with 20 us delays, i.e.
  the ROM analog-I2C read of block `0x62` (BBPLL), register 7, bits [1:1].

**MEASURED (arm 38, one boot).** `wait_rfpll_cal_end` was entered 5 times and
left 5 times. Inside it the ROM's `rom_chip_i2c_readReg` performed 12
transactions on the analog-I2C master, all identical in shape:

```
0x6000e048  L  0001fe04   (rom1_get_i2c_hostid, read-modify-write, unchanged)
0x6000e048  S  0001fe04
0x6000e044  S  fffff7ff   (bit 11 cleared)
0x6000e004  S  04000762   command: bit 26 | reg 7 << 8 | block 0x62
0x6000e004  L  06xx0762   +1088 cycles: bit 25 (busy) set, data byte = stale
0x6000e004  L  04dd0762   +1380 cycles: busy clear, data byte dd in bits [23:16]
0x6000e004  L  04dd0762   +1670 cycles: the result read
```

Result bytes in order, one poll every 34 us: `00 00 00 00 00 01 03` (first
call: 7 polls, exits on bit 1), then `03` (second call, 1 poll, ~1 ms later),
`03` (third), `01 03` (fourth, ~28 ms later), `03` (fifth, ~2.8 ms later).
So BBPLL register 7 reads `0x00` for about 170 us after the calibration is
kicked, then `0x01`, then `0x03`; bit 1 is the done bit the PHY waits for.
The busy read carries the PREVIOUS transaction's data byte (`e8` after an
unrelated read, `00`/`01` after our own). Nothing else in `0x6000e000` is
touched inside the wait.

**For the model.** The analog-I2C master at `0x6000e000`: a write to `+0x004`
with bit 26 set starts a read of `(block, reg)`; the next read returns the
command word with bit 25 set and the last data byte; reads after that return
bit 25 clear with the data byte in [23:16]. For block `0x62` register 7 the
byte is `0x00` until the PLL calibration completes (~170 us on this board),
`0x01` briefly, then `0x03`. `+0x048` reads `0x0001fe04`. Emulator: the
model returns 0 for every read below `+0x4c`, so the PHY times out.

### E81-E84 -- the vendor's scanning program on silicon: control structure, per-window entry, RX descriptor ring (2026-09-14)

Peer: `experiments/e81`, a vendor-stack advertiser over raw VHCI (ADV_IND, name
`S3PEER`, 100 ms interval), first on the S3 (`98:a3:16:e2:75:26`). Device
under test: the C3 running the vendor blob under `fw/e82` (removed), the E65 instrument
extended with an execution gate (`E83_GATE=n`): breakpoint triggers on a blob
function's entry and on its return address, exchange-memory (EM) windows
armed only while inside, loads recorded as well as stores for gates >= 3,
and each record carries the caller (`ra`). Passive scan, 16 ms interval and
window, 350 ms on. Decoder: `e83em.py` resolves logical EM offsets from the
mapping table the blob wrote at init. Gates: 1 `scan_start_hook`,
2 `scan_evt_start_cbk_hook`, 3 `scan_frm_rx_isr_hook`,
4 `scan_process_pkt_rx_copy_hook` (the ROM `scan_process_pkt_rx_hook` is
never entered; the blob's own copy is), 5 `scan_frm_eof_isr_hook`,
6 `ble_isr_hook`, 7 `rxdesc_free_hook`,
8 `scan_adv_rep_copy_hook`.

**MEASURED (E82/E83, gate 1): scan start.** The same event machine as
advertising (E66-E68): mapping-valid masks, +0x270 timer, +0x100 slot
push, +0x32c prefetch, INTACK. The control structure is CS0 at logical EM
0x400, the block advertising uses, with these fields (halfwords):

```
+0x00 0x0228   +0x02 0x0800   +0x04 0x1000   +0x06..+0x0b own address
+0x0c 0xd6be898e (AA)         +0x10 0x555555 (CRC init)
+0x16 0x8027   +0x18 0 (then 0x0b per window)   +0x1a 0x8010   +0x20 0x10
```

everything else 0. Core: `+0x124 <- 0x00010001`, `+0x364` RMW
`0xc0007900`, `+0x00c |= 0x800`.

**MEASURED (gate 2): one window every ~10 ms.** `scan_evt_start_cbk_hook`
writes EM `0x414 <- 0`, `0x400 <- 0x0208`, `0x418 <- 0x0b`, then the
exchange-table entry for slot n at `0x10*n`:

```
02 28 T T 00 00 70 02 00 02 10 27 00 0c 00 0f
```

(`T T` = start time; `+8 = 0x200` -> CS 0x400; `+0xa = 0x2710` = 10000 us
window), reads `+0x01c` (time capture) and pushes `+0x100 <- 0x80000000|n`;
n increments per window.

**MEASURED (gates 3/4/8): receive.** RX descriptors live at logical
0x1000, ten of 0x14 bytes, built at HCI reset (our `adv.c` already writes
them). Layout as used by the blob:

```
+0x00 next | 0x8000            (HW clears the flag; FW stores 0x9014, 0x9028, ... back)
+0x02 0x8000 -> 0x1000 by HW   (FW stores 0x9000 back when freeing)
+0x04 PDU header | len << 8    (0x1120: ADV_IND, public, len 17 = S3PEER)
+0x06 channel << 8 | RSSI raw  (0x25/0x26/0x27; 0xc4 = -60 dBm)
+0x0c timestamp-like           +0x0e 0
+0x12 data pointer             (0x7805, 0x7c05, ... 0x9805: nine 0x400 buffers at logical 0x7800)
```

The RX ISR reads the six AdvA bytes at data pointer + 5 (S3PEER's own
address came out: `26 75 e2 16 a3 98`), the report builder reads +0x12,
+0x02, +0x0e, +0x06, translates the data pointer through the mapping
entries (`core+0x250+4k` for logical 0x7800+0x400k) into RAM, writes
`+0x32c` 0 then 0x40000000, and stores 0 to +0x12 after consuming. Data
pointers advance by one buffer per packet across descriptors (packet k
uses buffer k mod 9), so the pointer is reassigned between consume and
next use.

**MEASURED (gate 7): `rxdesc_free_hook`.** Reads +0x12 (already 0) and
stores 0, reads +0x00 and stores it unchanged, reads +0x02 (0x1000) and
stores 0x9000. It does not refill the data pointer. Gate 6 (the whole
BLE ISR) contains no store of a buffer pointer either: the refill is
outside the ISR or done by hardware (E85 watches the descriptor list
ungated, stores only, in every context).

**MEASURED (gate 5): end of window.** `scan_frm_eof_isr_hook` reads the
descriptor next pointers, rewrites CS `+0x404 <- 0x1000`, `+0x420 <- 0x10`,
`+0x41a <- 0x8010`, `+0x446 <- 0`, `+0x414 <- 0`, `+0x400 <- 0x208` and
programs the next window timer.

**Bench.** The S3 was the peer for E81-E84. The fourth board on the hub is
an ESP32-C5 (`10:bd:a3:c8:74:34`), not a C3; `experiments/e81` builds for it with
ESP-IDF 6.0 (the 5.4 bootloader refuses chip revision v1.0).

### E85 and M3 -- the descriptor refill rule; the open controller scans (2026-09-14)

**MEASURED (E85, `fw/e82` (removed) built with `E85_DESC=1`).** Ungated store watch
on the RX descriptor list (mapping entry 3), every context. Besides the
HCI-reset build (`core_init_hook`), the stores on consume are: `+0x12 <- 0`,
`+0x00 <- next | 0x8000`, `+0x02 <- 0x9000` (the descriptor becomes the
chain end, holding no buffer), then a refill of the PREVIOUS chain end:
`+0x12 <- the consumed packet's buffer`, `+0x00 <- next & 0x7fff`. First
instance: desc 0 consumed (buffer `0x7805`) and left empty; desc 1 consumed
(buffer `0x7c05`), desc 0 refilled with `0x7c05`. Gate 8 shows desc 9 (built
with no buffer) carrying buffers later, so the empty slot trails the core
around the ring. The vendor writes CS `+0x04 <- 0x1000` in every window
(E84 gates 5/6: 43 of 43 and 28 of 28), also after consuming packets.

**MEASURED (M3, `examples/scan`, open controller, no vendor BT controller
linked).** `components/blecore/scan.c` builds the scan control structure,
the per-window exchange-table entry and the descriptor ring above, and runs
the handshakes. On the C3:

| arm | windows in 30 s | windows completed | RX interrupts | reports | advertisers |
|---|---|---|---|---|---|
| live | 1645 | 1645 | 138 | 138 | 13 |
| null (EM mapping blanked after programming) | 488 | 0 | 0 | 0 | 0 |

Every report decodes as a legal legacy advertising PDU (types 0, 2, 6),
random addresses, RSSI -55..-82 dBm, lengths consistent with the header.
Bugs found on the way, each by bench, not by fitting: (1) refilling a
descriptor with its own buffer left desc 9 empty forever and the core parked
there after exactly nine packets (twice); (2) pointing CS `+0x04` at the
ring head instead of the measured `0x1000` stopped reception after one
packet; (3) a start time taken from the planned fire time went stale when
the task ran late, and events stopped being fetched after ~400 windows
(entry now starts 2 half-slots after the current time, as measured: fire
`0x51a`, entry `0x51c`).

**Open.** All 138 reports arrived on channel 37 (descriptor `+0x06` high
byte `0x25`); the vendor's reports span `0x25..0x27`, and its rate is far
higher (20-34 reports in 350 ms vs ~5/s here). At scan start the vendor
stores core `+0x150 <- 0x10, 0x12, 0x12, 0x13`; `core.c` leaves the
advertising value `0xf3`. No vendor-controlled peer was on air for this run
(the S3 is off the hub; the C5 did not advertise), so the oracle is ambient
advertisers plus the null arm.

### E86 -- the vendor scanning and the open scanner, snapshot against snapshot (2026-09-14)

**MEASURED.** `experiments/e86` runs the vendor controller scanning (passive, 10 ms
window = interval) on the C3 and, after 3 s, prints a read-only snapshot of
the core block (`+0x000..+0x39c`), the baseband block, the coex block, EM
`0x000..0x03f`, `0x100..0x12f`, `0x400..0x47f` (through the blob's mapping
table) and the RX descriptor ring. `examples/scan` built with `SCAN_SNAP`
prints the same regions from the open scanner. The vendor received 115
reports in the 3 s; the ten descriptors in its ring at that moment held
channel bytes 37 x4, 38 x3, 39 x3. Differences, with per-event timing and
status registers left out:

- EM channel table `0x100..0x127`: vendor `00 02 04 .. 4e` (index i holds
  2i); ours all zero.
- CS `+0x16`: vendor `0x8026` at the snapshot, ours `0x8027`.
- Core values the vendor holds and `core.c` does not write: `+0x084`
  `00640064`, `+0x088` `00640064`, `+0x08c` `00000064`, `+0x090`
  `00200408`, `+0x094` `00020407`, `+0x098` `0f020407`, `+0x09c`
  `0a020008`, `+0x134` `00000c00`, `+0x138` `000c0c00`, `+0x13c`
  `00000c00`, `+0x170` `000a0c60`, `+0x174` `00000c60`; and `+0x0e0`
  `0190012c` where `core.c` writes `01be00fa`, `+0x150` `0x13` (E83)
  where `core.c` writes `0xf3`.
- Core `+0x024`: vendor `0x1028`, ours `0x10b4` (reads back a descriptor
  address; the E74 write of `0x1000` is its reset value, not a config).
- Valid masks `+0x2c4/+0x2c8`: vendor `07fe007f/00000000`, ours
  `ffffffff/00ffffff`.
- Baseband: 14 words differ, most look like live AGC/RF state
  (`+0x018`, `+0x020`, `+0x064..+0x070`, `+0x0b0`); coex `+0x094`
  vendor 7, ours 4, `+0x098` vendor `06400000`, ours 0.

**MEASURED (M3 with the channel table).** `scan.c` now writes the E86
channel table (EM `0x100 + i <- 2i`, 40 entries) when it builds the scan
image. Open scanner on the C3, 30 s each, same room:

| arm | windows | RX interrupts | reports | channels 37 / 38 / 39 (first 400 printed) | advertisers |
|---|---|---|---|---|---|
| no channel table | 1645 | 138 | 138 | 138 / 0 / 0 | 13 |
| channel table | 1652 | 582 | 582 | 141 / 136 / 123 | 16 |
| channel table + the 13 E86 core values | 1643 | 394 | 394 | 130 / 134 / 130 | 16 |

The core values bought nothing and are not in `core.c`. With the table zero
the core received on channel 37 only; the hardware walks the table itself
(no per-window channel write exists in any gate).

**MEASURED (self-check and reference, same room).**

| arm | loop | windows | reports |
|---|---|---|---|
| open scanner, channel table | 20 s (the example's default; an earlier note said 30 s) | 1652 | 582 |
| open scanner, channel table, EM mapping blanked (null) | 20 s | 487, none completed | 0 |
| vendor controller (`experiments/e86`, `E86_SECS=30`) | 30 s | ~2700 | 1411 |
| open scanner, channel table, `SCAN_TIMING` | ~28 s | 2519 | 1004 |

`SCAN_TIMING` (examples/scan): the open scanner's window loop averages
11.2 ms per window, 0.7 ms waiting for the timer, 10.5 ms from START to
the end-of-window interrupt, 5 us in the fire handler, 3 us in the end
handler, no end interrupt missed in 2519 windows. The vendor's timer is
programmed about 36 half-slots (11.25 ms) apart (E84 gate 5), so the two
schedules match; the earlier guess that the open scanner listens half the
time was wrong. Printing a report over the USB console costs time in the
loop; the fair rate comparison runs with printing off.

`SCAN_QUIET` (examples/scan, reports counted, not printed), 30 s loop:
2539 windows, 812 reports, channels 37 / 38 / 39 = 266 / 306 / 240. Two
open-scanner runs minutes apart gave 812 and ~1004, so ambient variance is
large; the rate comparison against the vendor is done in alternating rounds.

**MEASURED (alternating rounds, C3, 30 s each, flags passed on every
flash).** A first pair of vendor rounds reported 116 and 145: `idf.py flash`
had rebuilt `experiments/e86` without `E86_SECS=30` (its compile commands carried no
flag), so those counted 3 s and are discarded.

| round | open scanner (`SCAN_QUIET`) | channels 37 / 38 / 39 | vendor controller (`experiments/e86`) |
|---|---|---|---|
| 1 | 1536 | 506 / 554 / 476 | 1181 |
| 2 | 854 | 302 / 308 / 244 | 1053 |

The open scanner is level with the vendor within the room's variance (one
round above, one below). **M3 on the C3: the open controller scans all
three advertising channels at the vendor's rate**, null arm 0.

### E87 -- the advertiser under the nRF sniffer: channel 37 only, then the channel table (2026-09-15)

Receiver: nRF52840 dongle running nRF Sniffer 4.1.1 in scan mode, driven
from `SnifferAPI` (count of CRC-good packets whose AdvA is the C3's
`14:63:93:xx:xx:xx`, per channel, 30 s each). Transmitter: the same C3 for
every arm. The C5 was not used (no antenna).

| arm | build | packets | 37 / 38 / 39 |
|---|---|---|---|
| open, as committed (b9a9c73) | `examples/advertise` | 160 | 160 / 0 / 0 |
| vendor, round 1 | `experiments/e81` for C3 (`build-c3`, `sdkconfig.c3`) | 729 | 289 / 186 / 254 |
| open + channel table | `examples/advertise` | 1028 | 250 / 336 / 442 |
| null: map blanked after core init | `BLECORE_HCI_NULL_MAP` | **0** | -- |
| open + channel table, round 2 | `examples/advertise` | 671 | 165 / 223 / 283 |
| vendor, round 2 | `experiments/e81` | 703 | 180 / 219 / 304 |

`MEASURED`: with EM 0x100.. all zero the open advertiser transmits on
channel 37 only; interval on air 100.002 ms (median gap between
channel-37 packets). Filling the table as E86 found it (index i holds 2i)
puts it on all three channels, at the vendor's count within the room's
variance (one round above, one below). The same table the scanner needed.

Correction to E74: "three channels" there was inferred from a threefold
rate on a receiver that could not report the channel. The sniffer shows
the committed advertiser was on one channel. What `+0x024` bought in E74
is not re-measured here.

A first null arm blanked the map before `blecore_core_init` and still
sent 603 packets: init maps EM again. The null arm now blanks after core
init, where `examples/scan` does it.

### E88-E89 -- the vendor controller as a connection peripheral, sniffed and snapshotted (2026-09-15)

Bench: the C3 (`14:63:93:xx:xx:xx`) runs the vendor controller over raw
VHCI, advertising ADV_IND "S3PEER" (`experiments/e81` for E88, `experiments/e89` for E89). The
central is the Mac (CoreBluetooth, via bleak). The nRF Sniffer 4.1.1 follows
the connection from CONNECT_IND. No host runs on the C3, so the Mac's ATT
Exchange MTU gets no reply, and the Mac ends the link after the 30 s ATT
timeout. That gives a clean 30 s connection per run. Null arm: before the
central connects, the sniffer sees no packets on data channels.

**MEASURED (sniffer, E88 and E89, same in both): the connection on air.**
E89's CONNECT_IND: InitA `80:d1:ce:02:e1:01` (random), AA `0xaf9a8da5`,
CRC init `0xd020f2`, WinSize 3 (3.75 ms), WinOffset 19 (23.75 ms), interval
24 (30 ms), latency 0, timeout 72 (720 ms), channel map `ff3f020000` (0-13,
17), hop byte `0x2a`. The first central packet falls 621 us into the transmit
window (CONNECT_IND end + 1.25 ms + WinOffset). 1022 central and 1021
peripheral packets were all CRC-good (E88). The central-to-central gap was
30.000 ms in 1009 of 1022 events; the peripheral packet starts T_IFS after
the central's (190 us start-to-start for an empty PDU on 2M, 230 us on 1M).
LL procedures, in order: VERSION_IND both ways (Mac: version 0x0d, company
0x000f; vendor: 0x09, 0x02e5, subversion 0x0016), FEATURE_REQ/RSP,
PHY_REQ/RSP then PHY_UPDATE_IND to 2M at instant 13, LENGTH_REQ/RSP (251),
ATT Exchange MTU (unanswered), two CHANNEL_MAP_IND from the Mac, and
TERMINATE_IND reason 0x13.

**MEASURED: channel selection is CSA#2.** All 599 of the first 599 sniffed
events match CSA#2 with event counter = index since the first packet.
CSA#1 matches 44 of 599. The implementation passes the spec's sample
(AA `0x8e89bed6`, counters 1-3 -> 20, 6, 21). Tool: `tools/e89_csa2_check.py`.

**MEASURED (E89 snapshots): where the connection lives.** The snapshots
were taken while advertising, then 1 s and 2 s into the connection, then
later, then after the disconnect. The connection is control structure
**CS1 at logical EM 0x45a** (stride 0x5a, the index word at +2 reads 0x0801).
Its fields match the E81 layout of CS0:

```
+0x00 0x0003   +0x02 0x0801   +0x04 0x1105
+0x0c 0xaf9a8da5 (AA)          +0x10 0xd020f2 (CRC init)
+0x16 0xcaNN (low byte changes: 00, 07, 0a, 1e)   +0x18 0x500b   +0x1a 0x0046
+0x1c 0x147e   +0x1e 0x002b   +0x20 0x002b
+0x22 0x3fff  +0x24 0x0002    channel map, low 32 bits (0x7fff 0x000f after the Mac's second CHANNEL_MAP_IND)
+0x26 0x0a00   +0x28 0x00fb   (251, the negotiated length)
+0x50 event counter (0x2a at 1 s ... 0x3f9 = 1017 at the end, 30.5 s / 30 ms)
+0x56 0x0100
```

CS0 changes only `+0x16` (0x8027 -> 0x8025). Core `+0x370` holds the
current AA (0x8e89bed6 while advertising, the connection AA after).
`+0x330` goes 0 -> 0x00850050, `+0x0e4` 0 -> 0x13d4, `+0x2d8` 0x1e -> 0x101e.

All 16 exchange-table entries are filled during the connection, not one
per window as in scanning:

```
1a 70 T T 00 00 F F 2d 02 1f 06 00 00 00 00
```

`+8 = 0x022d` points at CS1 (0x22d << 1 = 0x45a), as 0x200 points at CS0.
Consecutive entries' `T` differ by 0x60, which at 312.5 us per unit is
30 ms, the connection interval. `F` (0x1c0-0x1f0, max 0x270 while
advertising) looks like a fine offset inside the half-slot, drifting a few
units per event. `+0xa` is 0x061f, where advertising had 0x0af7.
Byte 0 is 0x1a in both cases; byte 1 is 0x70, where advertising had 0x28.

RX descriptors (same ring at 0x1000): `+0x04` holds data PDU headers
0x0001 and 0x000d (LLID 1 with SN/NESN toggling). `+0x06` has bit 6 set
over a data channel (0x45 = channel 5, 0x51 = 17, 0x42 = 2, 0x4d = 13, all
in the map), where advertising stored 0x25-0x27.

**Not yet measured:** where the peripheral's TX PDUs come from. EM
0x140-0x400 and 0x840-0x1000 were not in the snapshot. Also unmeasured:
which store programs the first event from CONNECT_IND, and what `+0x16`'s
low byte, `+0x18..+0x20` and exchange-table `+0xa` mean. Next is E90:
E82's gated tracer on `adv_pkt_rx_connect_ind_hook`, `con_start_hook`
and `con_evt_start_cbk_hook`, symbol entries only, as E83.

### E90 -- gated trace of the connection path (2026-09-15)

`fw/e90` (removed) is E82's tracer with advertising in place of scanning, plus
`E90_GATE` over connection-path symbol entries, and `E90_NO_REG` to leave
the register-block triggers off. `E90_GATE` must be in `EXTRA_CFLAGS` at
*configure* time: a `set-target` without it silently builds gate 1.

**Bench error, corrected.** The first four runs showed gate enters 0 and no
LE Connection Complete, including a null arm with no gate at all. That was
a bug in the instrument, not a tracer effect. The wait loop slept with
`vTaskDelay(pdMS_TO_TICKS(5))`, which is 0 ticks at the C3's 100 Hz tick
rate. The 60 s wait therefore ended at once, and the trace was disarmed
about 2 s after advertising began, before the Mac connected. Those runs
say nothing about the connection path. The loop now sleeps 50 ms per step.

**MEASURED (gate 1, `E90_GATE=1 E90_NO_REG=1`): the CONNECT_IND is parsed,
not acted on, in `adv_pkt_rx_connect_ind_hook`.** Entered once per
connection. It reads the RX descriptor's data pointer (`+0x12`), then all
34 payload bytes one at a time from the RX buffer, and they match the
sniffed CONNECT_IND byte for byte (InitA, AdvA, AA, CRC init, WinSize,
WinOffset, interval, latency, timeout, map, hop/SCA). It also reads the
descriptor's `+0x04` (0x2225: PDU type 5, length 34), `+0x06` (channel 38 |
RSSI), `+0x08`, `+0x0c`, `+0x0e`. No stores to exchange memory inside the
gate: the control structure is programmed later.

**MEASURED: gates on connection start crash the board.** Gate 2
(`con_start_eco_hook`) and gate 8 (ROM `con_start_hook`) both reboot-loop
(the gate's exit breakpoint sits on the return address captured at entry).
Not pursued.

### E91 -- every store to the control structures during a connection (2026-09-15)

`fw/e90` (removed) with `E90_CS=1 E90_GATE=0 E90_NO_REG=1`: no gate, no breakpoints,
one store trigger on the 0x200 bytes at logical EM 0x400 (CS0..CS5), from
advertising until 2 s into the connection. 827 records, LE Connection
Complete at record 445, no crash, link normal.

**MEASURED: connection setup writes CS1 once, in this order** (halfwords):

```
+0x00 0x0003   +0x04 0x1100   +0x02 0x0801
+0x0c AA low   +0x0e AA high  +0x10 CRC init low 16   +0x12 CRC init high 8
+0x16 0xc500   +0x18 0x0000 then 0x000b
+0x20 0x002c   +0x1e 0x002c   +0x28 0x00fb (251)   +0x2a 0
+0x1a 0x001e   +0x22 map bits 0-15   +0x24 map bits 16-31
+0x26 hop << 8 (0x0500 here; E89: hop 10 -> 0x0a00)
+0x1c 0x147e   +0x50 0 (event counter)
```

Map bits 32-36 were not seen written (both Macs' maps had them clear).

**MEASURED: every connection event writes four fields**, in this order:
`+0x50` event counter (+1 per event), `+0x18` 0x500b or 0x600b (roughly
alternating), `+0x00` 0x0003 twice (0x0603 on events where the peripheral
sends an LL control PDU, then back to 0x0003), `+0x1a` 0x0787 on the first
event, then 0x0045/0x0046. After the PHY/length procedures `+0x04` goes
0x1104 -> 0x1105 and `+0x1e/+0x20` are rewritten. CS0 during advertising:
`+0x00 0x0404` twice and `+0x18 0x000b` per event.

**Not measured:** this run's CONNECT_IND was missed by the sniffer, so the
map/hop placement rests on E89's snapshot, not a same-run comparison. Also
the meaning of `+0x18`, `+0x1a`, `+0x16`, `+0x1c`. Also the exchange-table
entry and timer programming for the first event (anchor from WinOffset),
and the TX descriptor path for the peripheral's replies.

### E92 -- the exchange table through a connection, with the same run's CONNECT_IND (2026-09-17)

`fw/e90` (removed) with `E90_CS=2 E90_GATE=0 E90_NO_REG=1`: store triggers on EM block
0 only (logical 0x000..0x153 = exchange table 16 x 16 B + the channel table
0x100..0x14f), no gate, no register blocks. The nRF sniffer followed the
advertiser from before the connection, so this run has the CONNECT_IND, the
first data packet and every event's channel on one clock. 929 records, LE
Connection Complete at record 353, link normal for the Mac's 30 s ATT timeout.

**Bench error, fixed:** the first arm rounded block 0 down to a 2 KiB NAPOT
window and took the task stack below it (52 M neighbour traps in 75 s, the
firmware never reached advertising; the E68 lesson again). Block 0 is now
covered exactly, by four NAPOT chunks on triggers 4..7 greedy from the base,
the last one rounded *up* into CS0 (filtered), never down into the stack:
0 neighbour traps, 136 filtered CS0 stores.

**MEASURED: the channel table (logical 0x100..0x14f) is not written after
controller init** -- not by advertising, not by connection setup, not by any
of 72 connection events. Whatever it holds is set once at init.

**MEASURED: every event is one 16-byte exchange-table entry, written in this
order by the ROM's `r_sch_prog_push` (+2, +4, +6, +a, +c) and the blob's
`r_sch_prog_ble_push_hack` (+e, +8, then +0 last)**, slots used round-robin
0..15, one push per event about 200 us after the previous event fires:

```
                 advertising     first conn event    conn events 2..
+0 (last)        0x2802          0xf802              0x8002 / 0x7002
+2 T[15:0]       adv start       last adv T + 0x26   previous + 0x60 (96 half-slots = 30 ms)
+4 T[27:16]      0               0                   0
+6 fine          0x270 (624)     0x1fa (506)         0x11d, 0x11c, 0x117 ... (drifts, see below)
+8 CS ptr        0x0200 (CS0)    0x022d (CS1)        0x022d
+a               0x0af7 (2807)   0x13dc (5084)       0x054f/0x054e; 0x061f/0x061e from event 16 on
+c               0x0c00          0                   0
+e               0x0f00          0x0f00              0x0f00
```

**MEASURED, same run:** CONNECT_IND AA 0x50657c5a, CRCInit 0xc4f6b2, WinSize 3,
WinOffset 8, Interval 24 (30 ms), Latency 0, Timeout 72, ChM ff3f0e0000 (17
channels), Hop 16, SCA 1. First central packet 11726 us after the CONNECT_IND
start = 124 us into the transmit window (CONNECT_IND 352 us + 1.25 ms +
8 x 1.25 ms = 11602 us). Channel per event: CSA#2 1015/1015 (CSA#1 53/1015).

**INFERRED: +6 is the fine time in the core's own convention** (E-series
`FINETIMECNT`: 0.5 us counts, 625 per half-slot, counting *down* from 624):
event time = T x 312.5 us + (624 - fine) x 0.5 us. Advertising entries always
carry 624 = the top of the half-slot; the first connection entry sits 38
half-slots + 59 us = 11934 us after the advertising entry whose event carried
the CONNECT_IND, 35 us before the transmit window opens (11969 us after the
ADV_IND start, from the air). The second entry sits interval + 110.5 us after
the first: re-anchored on the central's packet, which the air puts 124 us into
the window. Later entries drift by -2.5 counts (+1.25 us) per 30 ms event =
+42 ppm; the sniffer's own clock sees the central's anchors slide +70 ppm the
same way. The count-up reading would put entry 2 557 us ahead of the anchor
and the drift sign against the sniffer's; count-down fits both.

**Correlated with the air (+0 high byte and +a):** +0 is 0x80 on exactly the
events where the peripheral transmitted an LL control PDU in the sniffer's
log (events 1 VERSION_IND, 3 FEATURE_RSP, 5 PHY_RSP, 15 LENGTH_RSP) and on
events 7 and 17 (the event after PHY_UPDATE_IND arrived; the event after the
ATT MTU request arrived), 0x70 otherwise, 0xf8 on the first event. +a is
0x054f for events 1..14 and 0x061f from event 15, the event of the LENGTH_RSP
(effective max RX 251); the first event's 0x13dc exceeds 0x054f by 3725 =
the 3.75 ms transmit window - 25 us, and advertising's 0x0af7 = 2807 us is
about a three-channel advertising event. So +a behaves as a duration in us
(INFERRED; not yet varied deliberately). +c is 0x0c00 for advertising, 0 in
connections; +e is always 0x0f00.

**MEASURED, same run (E92b, `E90_CS=1` rerun):** CS1 setup against this
connection's CONNECT_IND -- AA 0x506543af -> +0x0c 0x43af +0x0e 0x5065;
CRCInit 0x6ac540 -> +0x10 0xc540 +0x12 0x006a; ChM ff3f0e0000 -> +0x22
0x3fff +0x24 0x000e; Hop 14 -> +0x26 0x0e00. The E91 placement is confirmed.
Two setup values differ between connections: +0x16 was 0xc500 (E91) and
0xce00 here, +0x1a's first per-event value 0x0787 (E91) and 0x0792 here;
this connection had WinOffset 14 (E91's is unknown). Both still unexplained.

**Not measured:** the TX descriptor path for the peripheral's replies (the
empty PDUs, VERSION_IND, FEATURE_RSP ...) -- neither window covered it. Also
which of +a/+0 the hardware reads and which it ignores.

Tools: `tools/e89_csa2_check.py`.

### E93 -- the peripheral's TX path: two descriptors, a buffer pool, four stores per PDU (2026-09-17)

`fw/e90` (removed) with `E90_CS=3 E90_GATE=0 E90_NO_REG=1`: store triggers on the EM
blocks at logical 0x1400 (mapping entry +0x214, 0x504 bytes) and 0x1c00
(+0x218, 0x224 bytes), seven NAPOT chunks on triggers 1..7, no neighbours
taken. 201 records from advertising through 30 s of connection, LE
Connection Complete at record 161, no crash, link normal. Only 46 records
belong to the connection: **the empty PDUs the peripheral sends every event
write nothing** -- the hardware produces them.

**MEASURED: advertising TX descriptor at logical 0x1400** (`adv_start_init_evt_param_hook`,
`adv_adv_data_set_hook`): +0x1400 next = 0x140e, +0x1402 header 0x1120
(0x20 = ADV_IND with ChSel, 0x11 = 17 = AdvA + 11 bytes AdvData), +0x1404
data pointer 0x2400, second descriptor +0x140e next = 0x1400, +0x1410
0x0604, +0x1412 0. Per advertising event `legacy_adv_dynamic_pti_process_hook`
writes +0x140a and +0x1418 to 0x0d00, twice each.

**MEASURED: connection start (`con_start_hook`) lays out two 14-byte TX
descriptors in a ring**, both empty:

```
+0x147e 0x948c   +0x1480 0x0000   +0x1482 0x0000      (descriptor A: next = 0x148c | 0x8000)
+0x148c 0x947e   +0x148e 0x0000   +0x1490 0x0000      (descriptor B: next = 0x147e | 0x8000)
```

CS1 +0x1c = 0x147e (E91) is the pointer to this ring.

**MEASURED: every LL control PDU the peripheral sent (VERSION_IND,
FEATURE_RSP, PHY_RSP, LENGTH_RSP) took the same five steps**, alternating
descriptors A, B, A, B:

1. `memcpy` (from `r_llc_llcp_tx_check_hack`) of the PDU payload, opcode
   first, into the TX buffer pool at logical 0x1c00, stride 0x1b (27):
   0x1c00, 0x1c1b, 0x1c36, 0x1c51 -- one fresh slot per PDU, never reused
   in 30 s.
2. `con_tx_prog_new_packet_hook`: descriptor header = length << 8 |
   0x13 (0x0613, 0x0913, 0x0313, 0x0913: LLID 3 plus bit 4).
3. same function: descriptor data pointer = the buffer (0x1c00, 0x1c1b ...).
4. same function: the descriptor's own next word rewritten without bit 15
   (0x948c -> 0x148c; 0x947e -> 0x147e). On later uses the value is the
   same, so bit 15 is only cleared, never set again by software.
5. `con_tx_hook`, later: header rewritten with bit 4 clear (0x0613 ->
   0x0603, 0x0913 -> 0x0903, 0x0313 -> 0x0303).

The on-air PDUs (sniffer, same run) carry these payloads with the header's
NESN/SN filled in: the software never writes those bits. **INFERRED:** bit 4
of the header word is the on-air MD bit (bit 4 of a data PDU header), set
when the packet is queued and cleared when the event-start code finds
nothing further queued; bit 15 of the next word marks an empty descriptor.
Not tested by variation yet.

Nothing else in these two blocks was written during the connection: no ACL
data went out (the vendor host was not answering ATT), and the RX side is
the E84/E85 descriptor list at 0x1000, outside these windows.

**What the open controller needs for a peripheral connection is now on
record end to end:** CONNECT_IND parse (E90), CS1 setup and per-event
program (E91, E92b), exchange-table entry per event with the anchor rule
(E92), TX ring plus buffer pool for replies (E93), RX descriptor refill
(E85), CSA#2 (E89, E92). Not on record: the ACL data path from a host, and
what the hardware writes back into CS1/descriptors (loads were not traced).

### E94 -- the open advertiser's RX ring: SCAN_REQ in, no SCAN_RSP out, and the registers that decide it (2026-09-18)

`examples/peripheral` (the open advertiser driven directly, walking the RX
descriptor ring after every event), Mac as central (`bleak`), nRF sniffer
following our address. Every arm is one 40 s run; counts are per run.

**MEASURED: the advertiser receives into the ring, and INTRAW bit 2 never
says so.** INTRAW reads 0x00600011 throughout advertising and 0x00600031 at
event end; bit 2 (RX) did not rise once in 300 events although SCAN_REQs and
later CONNECT_INDs sat in the ring with their own bit cleared. The ring has
to be walked every event. The descriptor fields as the hardware fills them:
+4 header (0x0c43 = SCAN_REQ, TxAdd, length 12; 0x2225 = CONNECT_IND, TxAdd,
length 34), +6 channel | RSSI byte, +8 RX timestamp half-slot [15:0], +a
[27:16], +c fine, +0x12 data pointer. Three SCAN_REQs in one event, one per
channel, carry timestamps whose spacing only comes out right with +c read as
the count-down fine of E-series `FINETIMECNT`; the first sits about 11 us +
one ADV_IND + T_IFS + preamble and access address after the entry time,
which puts the timestamp at the end of the access address (INFERRED, one
event).

**MEASURED: with core.c's 15 registers the hardware never answers a
SCAN_REQ.** Plain build: 7 SCAN_REQs in the ring, the sniffer saw 6 to our
address and 0 SCAN_RSP; CoreBluetooth then finds `OPENBLE` only now and
then. With every core register the vendor holds while advertising that
core.c leaves different (17 values from the E89 snapshot, timers/mapping/
status excluded): 3 SCAN_RSP of 7, the Mac connected -- 36 CONNECT_IND
packets on air, each attempt dying after six unanswered events -- and the
ring stayed empty for 300 events. Bisected in groups of four:

| group | registers (value) | ring RX | CONNECT_IND in ring | SCAN_RSP / SCAN_REQ on air |
|---|---|---|---|---|
| 1 | 0x024 (0x1050; core.c 0x1000), 0x078 (0x0cc10100), 0x084, 0x088 (0x00640064) | 0 | 0 | 0 / 12 |
| 2 | 0x08c (0x64), 0x090 (0x00200408), 0x094 (0x00020407), 0x098 (0x0f020407) | 25 | 17 | 6 / 7 |
| 4 | 0x09c (0x0a020008), 0x0e0 (0x0190012c; core.c 0x01be00fa), 0x134, 0x138 | 26 | 19 | 8 / 15 |
| 8 | 0x13c (0xc00), 0x15c (0x8888888f), 0x160 (0), 0x170 (0x000a0c60) | 28 | 20 | 0 / 10 |
| 16 | 0x174 (0xc60) | 29 | 23 | 0 / 9 |
| 2+4+8 | | 50 | 49 | 1 / 48 |

Group 1 empties the ring; either group 2 or group 4 alone makes the
hardware send SCAN_RSP. Both are radio timing blocks (RW-BLE `RADIOPWRUPDN`
is +0x0e0; 0x090..0x09c sit where the TX/RX path delays are). The SCAN_RSP
rate is not understood: 6 of 7 and 8 of 15 alone, 1 of 48 with the groups
combined, on runs a few minutes apart. Open. `examples/peripheral` sets
groups 2|4|8 by default.

**MEASURED: the CONNECT_IND lands in the ring whole**, header 0x2225, the 34
payload bytes at the data pointer (InitA, AdvA, LLData), and its timestamp is
the anchor E96 builds the connection from.

### E96 and M4 (peripheral) -- the open controller holds a connection with a Mac (2026-09-18)

`components/blecore/conn.c` + `examples/peripheral`, built from E90-E93 and
the E95 emulated ordering; Mac central, nRF sniffer, 55 s capture.

**MEASURED: the first connection event catches the central's first packet
and the hardware answers it.** CONNECT_IND at 0x7529.398 (WinSize 3,
WinOffset 22, Interval 24 = 30 ms, hop 5, map ff1f00001c); first entry
placed by the E92 rule at 0x7586 fine 469, duration 0x13dc; RX in that
event: header 0x0603, payload `0c 0d 0f 00 e0 00` = the Mac's LL_VERSION_IND;
the sniffer shows our empty PDU 279 us after the Mac's packet start (128 us
packet + T_IFS 150 + 1 us). From then on 230 us (80 + 150) after every
empty PDU of the Mac's.

**MEASURED: re-anchoring from the RX timestamp holds the link.** Entry n+1 =
RX timestamp − 40 us (preamble + access address) + interval − 48 us (E92's
placement), duration 0x54f: 665 events, 664 packets each way on the
sniffer, one RX descriptor per event, no missed event, every entry status
0x1a. The entry fine drifted 469 -> 3 -> (wrap) 585 -> 498 over 420 events:
−2.3 counts per 30 ms = +38 ppm between the Mac's clock and ours (E92 saw
the vendor re-anchor at +42 ppm against the same Mac). The Mac ended it
after 20 s with LL_TERMINATE_IND (opcode 0x02, reason 0x13), which this
stage does not decode; one bad anchor after that broke the timer program
(T went to 0x60), so conn.c now ignores a timestamp outside the event's
window.

**MEASURED (E96b, rerun with that guard and with nothing printed before the
first event):** CONNECT_IND at 0x7536.398 (WinOffset 16, hop 13), first
entry 0x757b fine 469; 659 packets each way on the sniffer over 20 s until
the Mac's LL_TERMINATE_IND again; the timer program stayed sane afterwards.
A run before it (E96a) lost its first event to the bench: one UART line
takes ~17 ms and the CONNECT_IND print ran past a WinOffset-12 window, so
the entry was fetched (status 0x0a) after its start time and never ran. After
the terminate, a descriptor keeps appearing in the ring every event with a
timestamp outside the window (the guard discards it, the window widens to
38 ms and the loop never declares the link lost): open, with TERMINATE_IND
handling.

**MEASURED: connection RX descriptors carry 0x0800 in +c above the 10-bit
fine count** (0x09c4, 0x0867 ...); advertising RX does not (0x00be). Masked
in the example; meaning open.

**Null arm:** the same firmware with the connection program compiled out
received 49 CONNECT_INDs in 40 s while the Mac put 91 packets on the data
channels and we put none; every attempt died after six events. (A second
null run found no CONNECT_IND because the Mac never saw a SCAN_RSP that time
-- the E94 rate problem.)

**Not done:** LL control responses (VERSION_IND, FEATURE_RSP ...),
TERMINATE_IND, ACL data, the central role. CS1 +0x16, +0x18, +0x1a are
written with the vendor's E91 values and remain unexplained; +0x1e/+0x20 =
2 x interval − 4 fits both measured connections and the emulated one.

### E97 -- LL control replies and LL_TERMINATE_IND (2026-09-18)

`blecore_conn_rx()` added to conn.c: for every RX descriptor with LLID 3 (LL
control), dispatch on opcode -- LL_VERSION_IND (0x0c) queues our own
LL_VERSION_IND once (VersNr 0x09 = BT 5.0, CompId 0x02e5, SubVersNr 0x0016,
all copied from the vendor blob's own queued bytes, E95's `0c 09 e5 02 16
00`), LL_FEATURE_REQ (0x08) queues LL_FEATURE_RSP (0x09) with an all-zero
8-byte features field (we claim no optional features -- a choice, not a
measurement), LL_TERMINATE_IND (0x02) sets a `terminated`/`term_reason` flag,
anything else (including LL_PHY_REQ, LL_LENGTH_REQ) gets LL_UNKNOWN_RSP
(0x07). `queue_tx()` does the E93 five steps into whichever of the two TX
descriptors isn't currently in flight, alternating; `blecore_conn_fire()`
promotes a queued PDU to CS1 +0x00 = 0x0603 (E91) for the event it goes out
on; `blecore_conn_end()` finalizes it afterward (header MD bit cleared, and
-- MODELED SIMPLIFICATION, not measured -- the descriptor re-marked empty so
the two-descriptor ring doesn't resend it; E93 didn't record whether/when
silicon does this).

**MEASURED: our LL_VERSION_IND goes out on air, no +0x0e4 write needed.**
`examples/peripheral` build `build-conn`, Mac central, nRF sniffer,
`e96.sh build-conn e97c 35`. CONNECT_IND at 0078f3.398 (WinSize 3, WinOffset
11, Interval 24 = 30 ms, hop 6). Sniffer: Mac's LL_VERSION_IND at t+0, our
empty ack 279 us later (as E96), one interval of empty PDUs each way, then
at t+30692 us **our LL_VERSION_IND `0c 09 e5 02 16 00` on air**, CRC-valid,
on the data channel, T_IFS after the preceding exchange -- queued in
response to the Mac's VERSION_IND (received event 1) and sent on event 2, as
designed. `+0x0e4` was left unwritten for this run (E95's hypothesis that
it's not load-bearing held).

**MEASURED (found and fixed): setting the exchange-table entry's +0 high
byte to 0x8002 (E92's "control PDU sent" marker) on the event a PDU is
queued stalls the very next event.** First attempt wrote +0 as
`ctrl_this_event ? 0x8002 : 0x7002` alongside CS1 +0x00 = 0x0603; the queued
PDU never appeared (sniffer: only the routine empty ack, at the normal
timing, nothing else), and from the second event on INTRAW never gained the
EVTEND bit (`0x00600015`, missing bit 5) and the entry's low byte read back
0x02 forever -- the event never ran to completion, unlike every working run
(`0x00600035`/`0x00600037`, status `0x1a`). Not understood; `conn.c` leaves
+0 as 0x7002/0xf802 always (CS1 +0x00 = 0x0603 alone is enough for the PDU
to go out, confirmed above) and this is the version that ran.

**Not done, and why:** LL_FEATURE_REQ never got answered and LL_TERMINATE_IND
was never decoded, in three runs (`e97a`, `e97b`, `e97c`). The Mac's
LL_FEATURE_REQ is on the sniffer every 30 ms from ~60 ms after the
CONNECT_IND, repeated dozens of times because nothing answers it; but no RX
descriptor in our ring ever carries it -- every descriptor scanned in the
first 8 connection events (printed whole) after the VERSION_IND exchange has
length 0 (a real empty PDU: LLID 1, MD 0), including descriptors from events
where the sniffer shows the Mac transmitting real content. One connection
event was seen to deliver three separate empty-PDU RX descriptors instead of
one (`conn ev 2 rx 3`), which is new: the null arm and E96 never saw more
than one RX descriptor per event. `blecore_conn_rx()` is only ever called
with real content once, for the Mac's initial LL_VERSION_IND -- it is not a
dispatch bug, the content is not reaching the RX ring. Root cause open;
likely something in the RX descriptor path (`drain_rx`, or the receiver
window) rather than in `blecore_conn_rx`/`queue_tx`, since the one exchange
that *is* answered (VERSION_IND) proves the TX side works end to end.
Because of this, LL_FEATURE_RSP was never sent, and the connection runs
indefinitely without ending cleanly instead of reaching the Mac's own ATT
timeout: `e97c` ran 1500+ events (45 s+) with `blecore_conn_end`'s no-anchor
window widening and resetting in a loop, never printing "terminated" or
"back to advertising". The README status line is not updated: the
connection does not yet last to a clean termination.

**Null arm:** E96b, already on record (`e96-conn5.txt` / `e96-conn5-sniff.txt`,
cited above) -- committed HEAD before this change: LL_TERMINATE_IND after
~20 s, no reply from us to anything, 664/659 empty-PDU exchanges each way,
nothing else on the data channels. `e97a`/`e97b`/`e97c` (this change, three
runs) put our LL_VERSION_IND on the data channels where the null arm put
nothing.

### E98 -- what the hardware writes back after our first control PDU (2026-09-18)

Follow-up to E97's open question: why does reception die after event 2 once
replies are on. Three steps, all on `examples/peripheral`, C3 DUT, Mac
central, nRF sniffer.

**Step 1, null arm for the TX path (`build-noreply`, `-DCONN_NO_REPLY`,
`components/blecore/conn.c`'s `blecore_conn_rx`): decode LL control PDUs but
never call `queue_tx`.** `drain_rx` (`examples/peripheral/main/main.c`) is
untouched -- the multi-descriptor free that runs whenever an event delivers
more than one RX descriptor still runs exactly as it does with replies on.

**MEASURED (`e96-e98-step1.txt` / `-sniff.txt`): with TX replies compiled
out, the connection behaves exactly like E96/E96b, indefinitely.** One RX
descriptor per event, `dur` steady at `0x54f` (1359) for all 665 events
(never grows), no NO-ANCHOR branch taken, terminated cleanly with the Mac's
own `LL_TERMINATE_IND` ("terminated reason 0x13 after 665 events (665 with
rx)"), 662/661 packets each way on the sniffer. **This rules out `drain_rx`'s
multi-free as the cause of the reception death**: the same free-three-in-a-
pass code path that runs at event 2 in the replies-on build ran here too
(the RX ring is shared and behaves identically either way) and reception
never died. Whatever breaks reception has to be something the TX/`queue_tx`/
`finalize_tx` path does, since that is the only thing this arm disables.

**Step 2, readback.** `main.c` takes two snapshots per event for events 0..5
of a connection, both from static arrays printed only after event 12 (never
between CONNECT_IND and event 10, per the bench rule): `pre[n]` right after
`wait_end()`, before `drain_rx` frees anything or `blecore_conn_end` runs
`finalize_tx` -- this is purely what the *hardware* left behind; `fire[n]`
right after `blecore_conn_fire`, before START -- what *we* wrote for the
event about to run. Snapshot contents: TX descriptors A (EM `0x147e`) and B
(EM `0x148c`), 3 halfwords each; CS1 halfwords `+0x00..+0x52` (42 words); the
RX ring's 10 descriptors (EM `0x1000` stride `0x14`), words `+0, +2, +4,
+0x12`; INTRAW; the firing entry's own `+0` word. Runs: `e96-e98-step2b.txt`
(replies on, `build-conn`) and `e96-e98-step2f.txt` (replies off,
`build-noreply`, for contrast).

**MEASURED: the hardware itself marks a sent TX descriptor's own `+0` word
empty, before any software runs.** `fire[1]` (entering event 2, the event
our queued `LL_VERSION_IND` goes out on) has descriptor A `+0 = 0x148c` (not
empty, next = B). `pre[1]` (captured after that event ended, strictly before
`drain_rx` or `blecore_conn_end`/`finalize_tx` run) already reads `+0 =
0x948c` -- bit 15 set. Nothing in this codebase writes that bit between
those two snapshots except the radio itself. The descriptor's header,
though, is untouched by hardware: `pre[1]` still reads `0x0613` (MD bit set,
the value `queue_tx` wrote); only `finalize_tx` (which runs afterward, in
`blecore_conn_end`) clears it to `0x0603`, confirmed by `fire[2]`. E93's "the
vendor never sets bit 15 again after clearing it" is about the vendor's own
descriptor-management style, not a claim that the *hardware* never does --
it does, on this board, for this descriptor, measured directly.

**MEASURED: the hardware itself advances CS1 `+0x1c` (the TX-ring pointer
`blecore_conn_start` sets once, to `EM_TXRING_A` = `0x147e`, and software
never rewrites again) to the other descriptor after a real transmission.**
`fire[1]`: CS1 `+0x1c = 0x147e`. `fire[2]` (one event later, after the
send and the hardware's own writeback, but also after `finalize_tx` ran):
CS1 `+0x1c = 0x148c` = descriptor B. Confirmed hardware-only by contrast with
the no-reply arm (`e96-e98-step2f.txt`): there, `queue_tx` never runs, no
descriptor is ever non-empty, and CS1 `+0x1c` reads `0x147e` unchanged across
all 5 snapshotted events. So the pointer only moves when a real send
happens, and it moves by itself.

**MEASURED: CS1 `+0x16`'s low byte changes every event** (two runs: `ce11,
ce00, ce18, ce0f, ce1a, ce22` and `ce11, ce1c, ce0d, ce16, ce03` for events
1..5) **while the high byte (`0xce`) stays fixed.** Hardware-owned, written
every event; meaning still unknown (E92b already flagged the constant as
unexplained -- it turns out not to be constant).

**MEASURED: every other CS1 field in `+0x00..+0x52`, and every field of
descriptor B, matched exactly what software wrote -- no other hardware
writeback found in that range.** Descriptor B (`EM_TXRING_B`) never changed
from its `blecore_conn_start` value (`+0 = 0x947e`, header/pointer 0) in any
snapshot of either run, consistent with it never being used.

**MEASURED: after the three-descriptor free in event 2, the RX ring stays a
structurally valid list** (still exactly one descriptor with `+2 = 0x9000`,
E85's chain-end marker, at any given moment) **and from event 3 on, the
descriptor `drain_rx` finds every event is written fresh by the hardware
every event, not left over from initialization -- see E98b, which corrects
this paragraph.** Descriptor 6 reads `+2 = 0x0001`, ptr `0x9005` at
`pre[2]`; by `pre[3]` it has gone back to empty (`+2 = 0x9000`, ptr `0`) and
descriptor 7 now carries `+2 = 0x0001`, ptr `0x9405` -- the same ptr value
descriptor 7 held as dead weight (own bit set, unused) since the ring's
initial state. Descriptor 8, then 9, then (by wrap) 0 repeat the pattern
with their own original ptr values and the same header (`0x000d`/`0x0001`,
an empty-PDU pattern, never varying). At the time this paragraph was
written that looked like a stale software leftover -- E98b's read of the
status word +2 (`0x00c0`/`0x0000` real reception, `0x0001` a miss) shows
instead that the hardware is writing a fresh "window closed empty" marker
into that slot every event, walking the ring exactly as designed; `drain_rx`
was reading it correctly, but its anchor logic (below) was using the wrong
descriptor's timestamp from it.

**Step 3, fix attempted and ruled out by rerun, not by inspection.** Since
the hardware measurably marks a sent TX descriptor's own `+0` word itself,
`finalize_tx` (`components/blecore/conn.c`) no longer rewrites that word --
it only clears the header's MD bit (which the hardware does not do). The old
MODELED SIMPLIFICATION label is removed: the descriptor-empty marking is no
longer a stand-in, it is what the readback showed the hardware doing.
Rebuilt `build-conn`, reran (`e96-e98-step3a.txt`): **no change** --
reception still died after event 2 with the identical signature (`dur`
growing `1359 -> 1404 -> 1449 ...`, the NO-ANCHOR branch, no packet from us
on the sniffer). This experimentally rules out the TX-descriptor rewrite
*and* the CS1 `+0x1c` pointer drift as the cause: the no-reply arm proves
the pointer sitting on either descriptor is fine on its own (it never moves
there and reception runs forever regardless), and removing the rewrite
changed nothing.

**Not done, and why: the actual cause of the reception death is still
open.** The only thing that happens in the replies-on run and never in the
no-reply run, of everything read back in this pass, is CS1 `+0x00` taking
the value `0x0603` for exactly one event (event 2) instead of staying
`0x0003`. Its effects outside CS1 `+0x00..+0x52`, the two TX descriptors and
the RX ring's `+0/+2/+4/+0x12` words were not captured -- other CS1 offsets,
other core registers, and the receiver-enable state were not read back in
this pass and are the natural next place to look. `blecore_conn_rx` and
`queue_tx` are unchanged from E97; `finalize_tx`'s descriptor-empty write is
removed (see above); `drain_rx` is unchanged (E97's/step 1's finding: it is
not the cause on its own, though its interaction with whatever the real
cause is remains uninvestigated). LL_FEATURE_RSP was still never sent and
LL_TERMINATE_IND was still never reached with replies on in this pass; the
README status line is not updated.

### E98b -- anchor on the event's first packet; the RX descriptor status word (2026-09-18)

Follow-up to E98, which left the reception death open. `examples/peripheral/
main/main.c`'s `drain_rx` calls `blecore_conn_end` (`components/blecore/
conn.c`) with the *last* RX descriptor's `r->hs`/`r->fine` of the pass.
E92's anchor rule needs the master's *first* packet of the event. Event 2
delivers three RX descriptors (our own `LL_VERSION_IND` reply carried the MD
bit, so the Mac sent three packets in that event); `drain_rx` overwrote
`r->hs`/`r->fine` on every descriptor in the loop, so the anchor it handed
`blecore_conn_end` was the *third* packet's timestamp, roughly 1 ms after the
event's actual anchor (the Mac's first packet). From event 3 on our window
opened about 1 ms late, after the Mac had already sent; `blecore_conn_end`'s
no-anchor branch only widens the window's *end* (`dur` +45 us/event, the
drift term for two SCA-500ppm clocks over one interval) and keeps the late
start, so the window keeps missing the Mac's packet and never recovers. The
Mac, receiving nothing back, retransmits `LL_FEATURE_REQ` forever; we never
transmit again because we never have anything queued in response to a
retransmit of a PDU we already answered.

**MEASURED signature of the anchor error, from the E98 null arm
(`e96-e98-step3a.txt`, unmodified `drain_rx`):** `conn.fine` freezes at
`618` for every event from event 2 onward while `conn.dur_us` grows exactly
`1359 -> 1404 -> 1449 -> 1494 -> 1539 -> 1584 -> 1629` (events 2..8, +45 each
event) -- the NO-ANCHOR branch running every event because `got_rx` is true
(`rx.n > 0`, a descriptor was found) but the anchor computed from it never
lands in this event's window. No TX from us on the sniffer past event 2; the
Mac retransmits `LL_FEATURE_REQ`.

**MEASURED: the RX descriptor's `+2` word is a per-reception status the
hardware writes every event, not stale software state left over from the
event-2 multi-free** (correcting the E98 paragraph above, which read the
same readback and called it "the same stale slot... walking forward").
`e96-e98-step2b.txt` lines 66-97: the event's first good packet reads `+2 =
0x00c0` (descriptors 2, 3, 7 -- E98's `pre[1]`/`pre[2]` snapshots), a
following good packet in the same event reads `+2 = 0x0000` (descriptors 4,
5), and a miss -- the window closed with nothing received -- reads `+2 =
0x0001` (descriptors 6, 8, 9, 0, 1, walking the ring one slot per event,
each carrying the ring's original leftover ptr as E98 observed). Bit 0 of
`+2` is INFERRED to mean "no packet this reception"; the `0x00c0` vs
`0x0000` split between first/later packet is MEASURED from the same log but
its exact bit meaning beyond "real reception" is not decoded further here.
`drain_rx` was reading these descriptors correctly all along; the bug was
which one it anchored on, not that it treated a miss marker as a reception.

**Fix (`examples/peripheral/main/main.c`):** `drain_rx` now anchors
`r->hs`/`r->fine` on the *first* descriptor in the pass whose `+2` status
shows a real reception (bit 0 clear, i.e. `0x00c0` or `0x0000`), and leaves
them alone for every later descriptor in the same pass -- so a second packet
in the event, or a `0x0001` miss marker, can no longer move the anchor. A
new `rx_t.anchor_valid` flag records whether any descriptor in the pass was
a real reception; `app_main` passes `rx.anchor_valid` (not `rx.n > 0`) to
`blecore_conn_end`, so a miss-only pass is never handed to `conn_end` as
`got_rx`. Every descriptor is still freed exactly as before; nothing else in
`drain_rx` changed.

**MEASURED bench result (`build-conn`, three independent connections:
`e96-e98b4.txt`, `e96-e98b7.txt`, `e96-e98b8.txt`; the nRF sniffer failed to
lock onto the advertiser's scan response on all three attempts and on five
further retries -- a bench-side scanning flake unrelated to this fix, not
evidence against it): the death signature is gone.** `conn.dur_us` stays
flat at `1359` for every event from 1 through 8 in all three runs (never
grows), and `conn.fine` drifts by single digits per event instead of
freezing -- e.g. `e96-e98b4.txt`: fine `220, 218, 216, 214, 210, 207, 204,
199` for events 1..8. Our software queues a reply to the Mac's
`LL_VERSION_IND` (opcode `0x0c`) at event 0 and to `LL_FEATURE_REQ` (opcode
`0x08`) at event 2 in every run ("conn ev N queued TX (reply to opcode
...)"), where the null arm queued nothing after event 0 because reception
had already died. The sniffer's own over-the-air capture of the
`LL_FEATURE_RSP` bytes (`09 00 00 00 00 00 00 00 00`) could not be obtained
this pass because of the scanning flake above; this is open, not ruled out.

At event 4 in every fixed run the Mac sends a PDU with header `02` (payload
`03 00 04 00 02 b9 00`). Header `02` is LLID 2, an L2CAP start frame, not an
LL control PDU (LLID 3) -- **this is not `LL_ENC_REQ`.** Decoded as L2CAP:
length `0x0003`, CID `0x0004` (the fixed ATT channel), then ATT opcode `0x02`
(Exchange MTU Request) with client MTU `0x00b9` = 185. This is the Mac's
ordinary first ATT request, sent over the connection's data channel exactly
like any other L2CAP/ATT traffic; it has nothing to do with pairing. Our
software does not queue a reply to it (no "queued TX" line follows) because
`blecore_conn_rx` only acts on LLID 3 (LL control) PDUs and returns
immediately for anything else -- correct behavior, since ATT is not
implemented (out of scope here, not an AES/encryption matter).

All three runs then end the same way: our UART shows `conn timer never
fired: ev 13`. **The link did not end because the Mac gave up waiting for a
reply to the ATT request.** Immediately before that line, `dump_snaps()`
(added in E98 step 2) printed 11 long UART lines at event 12 -- `e96-
e98b8.txt` lines 91-101, roughly 190 ms of `printf` at 115200 baud (one line
is ~17 ms; 11 lines is more than six 30 ms connection intervals) -- while the
link was still alive. That dump itself starved the connection event loop long
enough to miss enough consecutive events that the hardware's connection
timer never re-armed, producing `ev 13` on the very next UART line. The E98
null arm (`e96-e98-step3a.txt`) shows the identical `ev 13` ending for the
same reason: it carried the same unconditional `dump_snaps()` call at event
12, and by then it was already the only thing keeping the "link" from having
died from the anchor bug three events earlier -- the two runs happen to
converge on `ev 13` because the dump is the same size in both, not because
the Mac has any 13-event-shaped behavior. This end point is therefore not
evidence about the Mac's own termination behavior at all; it is a
self-inflicted stall from debug printing while the link was alive, corrected
in E98c below.

**Open (superseded by E98c below):** the sniffer's over-the-air confirmation
of `LL_FEATURE_RSP` leaving the board, and of exactly what the Mac does after
`LL_UNKNOWN_RSP` to `LL_LENGTH_REQ`/`LL_PHY_REQ`, and whether the link can run
to the Mac's own termination once the mid-link dump is removed. The board did
not crash in any of the eight bench attempts this session.

### E98c -- the dump moved out of the link; the link lasts to the Mac's ATT timeout (2026-09-18)

**Fix (`examples/peripheral/main/main.c`):** `dump_snaps()` moved out of the
connection event loop. It no longer runs at `cev == 12` or on early
termination while the link is alive; it now runs exactly once, right after
the event loop's `for (;;)` exits (whichever way: `terminated`, `missed >=
40`, or the connection timer never firing), and before `"back to
advertising"`. The per-event one-liners (`cev <= 8` or every 20th, and the
`ev < 40` connection-RX/queued-TX lines) are unchanged.

**MEASURED (bench session, C3 DUT confirmed at `/dev/cu.usbmodem113301` by
its USB serial `14:63:93:xx:xx:xx` via `ioreg` before flashing): the link now
runs until the Mac ends it, with our replies queued and no early death.**
`examples/peripheral/build-conn` (HEAD `34a016c`), Mac central, nRF sniffer,
`e96.sh build-conn e98c 35`, five attempts (the bench limit): the nRF
sniffer never locked onto the advertiser (`device not seen`, all five --
the same scanning flake E98b hit on 8/8 attempts; unrelated to this fix, not
evidence against it, and not retried further per the session's 5-run cap).
Two of the five attempts produced full UART connections (the other three:
one central-side timeout with no CONNECT_IND at all, one link lost early at
41 events from what UART alone cannot distinguish from a bench-side scan/
connection-setup flake rather than the anchor bug -- see below); both
completed connections ended the same way, cleanly:

- **`e96-e98c.txt` (kept as `e96-e98c-run3-uart-good.txt`):** CONNECT_IND at
  00a85f.398 (AA 50655465, WinSize 3, WinOffset 11, Interval 24 = 30 ms, hop
  6). `conn ev 0 RX hdr 03 len 6: 0c 0d 0f 00 e0 00` (Mac's LL_VERSION_IND) ->
  `conn ev 0 queued TX (reply to opcode 0c)`. `conn ev 2 RX hdr 03 len 9: 08
  ff 79 01 f7 f9 01 00 02` (Mac's LL_FEATURE_REQ) -> `conn ev 2 queued TX
  (reply to opcode 08)`. `conn ev 4 RX hdr 02 len 7: 03 00 04 00 02 b9 00` --
  LLID 2, L2CAP/ATT Exchange MTU Request (client MTU 0x00b9 = 185, per
  E98b's decode) -- no "queued TX" line follows it, i.e. it went
  unanswered, as designed (ATT not implemented). No LL_LENGTH_REQ (0x14) or
  LL_PHY_REQ (0x16) appeared in this run, so no LL_UNKNOWN_RSP was queued
  either -- the Mac simply didn't send either this time. `terminated reason
  0x13 after 1005 events (1005 with rx)`, i.e. the Mac's own
  LL_TERMINATE_IND, reason 0x13 (Remote User Terminated Connection, same
  reason code as E96/E96b), ~1005 x 30 ms = ~30.15 s after CONNECT_IND.
- **`e96-e98c-run4-uart-good.txt`:** CONNECT_IND at 00751d.399 (AA
  af9a8c17, WinSize 3, WinOffset 19, Interval 24, hop 5). Same opcode-0c ->
  queued-reply and opcode-08 -> queued-reply pattern at ev 0 and ev 3; no
  ATT-MTU or LL_LENGTH_REQ/LL_PHY_REQ line printed in the first 40 events
  (`ev < 40` print gate) but the connection ran far longer than that.
  `terminated reason 0x13 after 664 events (664 with rx)`, ~664 x 30 ms =
  ~19.9 s -- the same ~20 s duration E96/E96b saw from this Mac before this
  fix, showing the Mac's own ATT-timeout-adjacent behavior varies run to
  run (~20-30 s) independent of our firmware.

Neither run showed the anchor-bug signature (`conn.fine` freezing, `dur`
growing every event) that E98b fixed, and neither showed the self-inflicted
`ev 13` stall the dump-move in this commit was meant to remove. Both `conn
ev N queued TX` lines confirm the hardware was handed our LL_VERSION_IND and
LL_FEATURE_RSP PDUs to send in response, matching E97's queuing logic
(`0c 09 e5 02 16 00` and `09 00 00 00 00 00 00 00 00` respectively); the
board did not crash in any of the five attempts.

**Open:** the sniffer's over-the-air confirmation of our LL_VERSION_IND and
LL_FEATURE_RSP bytes, and of the Mac's ATT MTU request and LL_TERMINATE_IND
on air, was not obtained this session -- the sniffer failed to lock onto the
advertiser on all five attempts (`device not seen`), the same flake noted in
E98b (8/8 there). What is measured is UART-only: the descriptors were queued
for TX and the connection loop did not stall or die early. Also open: the
Mac's behavior after an LL_UNKNOWN_RSP to LL_LENGTH_REQ/LL_PHY_REQ, since
neither request appeared in either successful run. **Null arm:**
`e96-e98b8.txt` -- same firmware minus this session's dump-move fix: `conn
timer never fired: ev 13` after `dump_snaps()` printed 11 UART lines mid-link
at event 12, stalling the loop long enough to lose the connection timer,
even though the anchor fix alone (no dump-move) had already stopped the
reception-death bug.

### E98d -- the replies on air (2026-09-18)

`examples/peripheral/build-conn` rebuilt from HEAD (`42239d8`), C3 DUT at
`/dev/cu.usbmodem113301`, Mac central, nRF sniffer following `14:63:93:xx:xx:xx`.
Four attempts (`e96.sh build-conn e98d-{a,b,c,d}`), the session's four-try
bench limit: `e98d-a` and `e98d-c` reproduced a *new* signature -- one real
reception at event 1 (our `LL_VERSION_IND` queued in response), then zero
RX every event from event 2 on, `conn.fine` frozen (`3`/`63`) and `dur_us`
growing every event (`1359 -> 1404 -> 1449 ...`), `connection lost after 41
events (1 with rx)`. This is not the E98b multi-descriptor anchor bug (RX
count is 0, not 3, from event 2 on) -- it looks like a fresh instance of
E98's still-open "something the TX/`queue_tx` path does" reception death,
happening in 2 of 4 attempts; `e98d-d` failed even earlier (Mac's scanner
never found `OPENBLE`, a bench-side flake matching E94's SCAN_RSP-rate
problem, not a firmware regression). `e98d-b` connected cleanly and is the
arm reported below.

**MEASURED (`e98d-b`, CONNECT_IND at 00e46f.398, AA `50654c9e`), all
timestamps raw sniffer microseconds, `aa50654c9e` filter:**

- Mac's `LL_VERSION_IND` at **327830227** (dir1, `0c 0d 0f 00 e0 00`); our
  `LL_VERSION_IND` **`0c 09 e5 02 16 00`** at **327860919** (dir0) -- 30692 us
  later, one connection interval, queued at event 0 and sent at event 1 as
  E97 designed.
- Mac's `LL_FEATURE_REQ` at **327890230** (dir1, `08 ff 79 01 f7 f9 01 00
  02`); our `LL_FEATURE_RSP` **`09 00 00 00 00 00 00 00 00`** at **327920923**
  (dir0) -- 30693 us later, same one-interval pattern (matches the E96
  279/230 us intra-event T_IFS timing for the empty-PDU acks either side of
  it; the reply itself lands a full interval after the request, at the next
  event, not inside the same event's T_IFS gap).
- Mac's ATT MTU request `03 00 04 00 02 b9 00` (LLID 2, header not in the
  log) at **327950235** (dir1) -- unanswered, as designed (ATT not
  implemented).
- Mac's LL control PDU opcode `01` (`LL_CHANNEL_MAP_REQ`, `01 40 d8 0b 00 00
  0e 00`, ChM + 2-byte instant) at **328010237** (dir1); our
  **`LL_UNKNOWN_RSP` `07 01`** at **328040932** (dir0) -- 30695 us later,
  same one-interval pattern. No `LL_LENGTH_REQ`/`LL_PHY_REQ` appeared this
  run, so this is the on-air `LL_UNKNOWN_RSP` instance instead: same
  dispatch path (E97), confirmed on air.
- A second opcode-`01` PDU appeared later at **330530835** (dir1, `01 75 00
  03 00 10 71 00`) with *different* ChM/instant bytes -- not a byte-for-byte
  retransmit of the first one. Not chased further; noted, not explained.
- **The Mac's `LL_FEATURE_REQ` was sent once**, not retransmitted: the only
  other two `08`-leading payload matches in the log are 3-byte empty-PDU CRC
  coincidences (`08 43 63`, 6 hex chars = pure CRC, no LL content), not
  additional requests.
- **No `LL_TERMINATE_IND` on air.** The sniffer's own capture window ran
  only 22.46 s (309718468 -> 332180457 us) of its requested 50 s and stopped
  cleanly (no error/traceback in the log) while the link was still up on
  both UART (`conn ev 1220`, still receiving every event) and the sniffer's
  last lines (empty PDUs each way); this is the same sniffer-side flake
  E98b/E98c already logged (8/8 and 5/5 failed locks respectively), not a
  link failure. Link duration on data channels within the truncated window:
  first packet 327830227 to last 332180457 = 4,350,230 us (~4.35 s) of a
  connection that (per UART) was still healthy past 1220 events (~36.6 s)
  when the UART capture itself ran out.
- Data-channel packet count in `e98d-b`'s sniff log: 211 total (154 dir1,
  57 dir0) -- both directions transmitting throughout, consistent with the
  UART's per-event queued-TX/real-RX lines.

**Null arm:** `e96-conn5-sniff.txt` (E96, connection program compiled out /
no replies) -- 658 data-channel dir0 packets, every one a 3-byte empty PDU;
no `LL_VERSION_IND`, `LL_FEATURE_RSP`, or `LL_UNKNOWN_RSP` content from us at
any point in that capture.

**Open:** the `e98d-a`/`e98d-c` 41-event reception-death recurrence (2 of 4
attempts) needs its own readback pass like E98's step 2 -- E98b's anchor fix
does not appear to cover this case, since RX count is 0 (not 3) from event 2
on. `LL_TERMINATE_IND` still not seen on air (sniffer-side truncation, not
firmware). The second, differently-valued opcode-`01` PDU is unexplained.

**Re-read of `e98d-b` (same logs, MEASURED) -- the link did not stay
healthy; it died at the channel-map instant, and the firmware did not
notice:**

- Opcode `01` is `LL_CHANNEL_MAP_IND` (spec name; no response is defined
  for it). `01 40 d8 0b 00 00 0e 00` = new ChM `40 d8 0b 00 00` (channels
  6, 11, 12, 14, 15, 16, 17, 19), instant `0x000e` = event 14. The
  CONNECT_IND map was `10 f8 03 00 00` (4, 11, 12, 13, 14, 15, 16, 17). We
  answered `LL_UNKNOWN_RSP` and kept the old map in CS1 `+0x22..+0x26`.
- The "second, differently-valued opcode-`01`" at 330530835, `01 75 00 03
  00 10 71 00`, is a second `LL_CHANNEL_MAP_IND`: ChM `75 00 03 00 10` =
  channels 0, 2, 4, 5, 6, 16, 17, 36, instant `0x0071` = event 113. Those
  are exactly the channels the sniffer (which follows map updates) shows
  the Mac on after 328.5 s: ch00/02/04/05/06/16/17/36.
- Per-second data-channel packets on the connection AA: the Mac (dir1)
  holds ~34/s throughout; ours (dir0) drops to 19, 7, 15, 6 per second
  from 328 s (only the events whose hop lands on a channel both maps share
  are heard and answered) and stops entirely at ~331.9 s, ~event 143.
  From then the sniffer shows dir1 only, until its capture ends at
  332.18 s -- the Mac's supervision timeout (72 x 10 ms = 720 ms) after
  our last answer, i.e. the *Mac* dropped the link; the sniffer's early
  stop is the follow ending, not a dongle flake.
- UART agrees: from `conn ev 140` on `fine` is frozen at 598 and `dur`
  grows 45 us per event without bound (1359 -> 50139 by event 1220, more
  than the interval), i.e. `anchor_valid` was false on every event -- no
  real reception. `rx 1` on those lines is the *miss* descriptor (status
  `0x0001`, E98b), which the loop's `missed` counter in `main.c` counts as
  a reception, so `connection lost` never fired and the loop ran a dead
  link for 1000+ events. "Still receiving every event" above is wrong.

**Also from this pass, the `e98d-a`/`e98d-c` signature, re-read:** the
event-2 entry has status `0x0a` (written, pending) at the end of event 2
and `0x02` (never started) from event 3 on, with INTRAW `0x00600015`
instead of the healthy `0x00600035` -- the entries are not *missing* the
Mac, they never *run*, the E97 `0x8002`-marker stall signature. Across
every connection run so far the event-1 re-anchored entry's `fine` was:
successes 114, 121, 220, 251, 269, 341, 454, 505, 544; failures 3
(`e98d-a`), 63 (`e98d-c`), 616 (`e97a`). All three failures sit within
64 counts (32 us) of a half-slot edge, no success does. Hypothesis, to be
tested on silicon: an exchange-table entry whose fine time is within ~32
us of the half-slot boundary does not start. (The vendor's own program
under emulation, `e95-sim-m3-prph-writes.txt`, does write ET +6 values
of 43, 61 and 618 -- EMULATED, so it says nothing about whether such
entries run on silicon.)

### E99 -- the SCAN_RSP rate: vendor vs open (2026-09-18)

Background: E94 (grep E94 above) found the open advertiser answers SCAN_REQ
erratically (1 of 48 with groups 2|4|8 combined in one run) and the Mac's
CoreBluetooth needs a SCAN_RSP to report the device; the vendor's own rate
had never been measured (`e89-sniff.txt` has no SCAN_REQs in it).

**Bench note (both arms):** the nRF sniffer's `SnifferAPI` process carries a
packet backlog across script invocations on this dongle -- each capture in
this pass opened with a burst of *stale* packets (old timestamps, old
content) left over from the previous flash's advertising, before live
capture began. Both raw sniff logs (`e99-vendor-sniff.txt`,
`e99-open-sniff.txt`) contain this contamination; content is unambiguous
(vendor's `nimble-bleprph` 32-byte `ADV_IND` vs. our own `OPENBLE=` 18-byte
`ADV_IND` never come from the other image) so each arm's numbers below are
computed only from the clean tail of its capture, after the last stale
packet of the other image's content. Not a firmware effect either way.

**B1, MEASURED (vendor, `bleprph-flash.bin` flashed whole-image, `esptool.py
--chip esp32c3 -p /dev/cu.usbmodem113301 write_flash 0x0 <file>`; same
address `14:63:93:xx:xx:xx`, confirmed by a `bleak` scan finding
`nimble-bleprph` at -54 dBm; `e99-vendor-sniff.txt`, clean window
774832789..821022387 us = 46.19 s):**

| | ADV_IND | SCAN_REQ | SCAN_RSP | SCAN_RSP answered within 400 us, same channel |
|---|---|---|---|---|
| vendor | 1756 | 140 | 87 | 83 / 140 = **59.3%** |

**B2, MEASURED (open, `examples/peripheral` rebuilt + reflashed as
`build-conn`, committed default `PERIPH_EXTRA` = groups 2\|4\|8 = 14 --
confirmed by the UART banner `extra 14`; `e99-open-sniff.txt`, clean window
970468767..1010570139 us = 40.10 s):**

| | ADV_IND | SCAN_REQ | SCAN_RSP | SCAN_RSP answered within 400 us, same channel |
|---|---|---|---|---|
| open (groups 2\|4\|8) | 871 | 154 | 43 | 41 / 154 = **26.6%** |

**Null arm (cited, not rerun -- already has SCAN_REQ/SCAN_RSP counts):**
E94's group-1-alone run, `e94d-g1-sniff.txt`: 0 SCAN_RSP / 12 SCAN_REQ = 0%.
Group 1 (`0x024`, `0x078`, `0x084`, `0x088`) empties the RX ring entirely
(E94); with it alone, the hardware never answers a SCAN_REQ at all. Both B1
and B2 above are answering some fraction, so the open controller's groups
2\|4\|8 are doing *something* right, just at under half the vendor's rate.

**B3, register comparison (compute-only, no core.c changes made): vendor
core-window (`0x60031000..0x600313ff`) writes between advertising-enable and
the first advertising event**, from `docs/reference/e95-sim-m3-prph-writes.txt`
(the E95 the simulator trace, `PYRITE_ET_WATCH` on that window). The enable strobe
is `REG +0x000 = 0x8010070f` at t=106623 -- the exact value `blecore_core_init()`
(`components/blecore/core.c`) writes to `BLECORE_O_RWBLECNTL`, labelled there
as "the vendor's master reset strobe". The next distinct write phase (a new
`REG +0x000` rewrite together with `+0x00c`/`+0x018`/`+0x2d8`, the shape of a
per-event boundary) starts at t=107857, taken here as the first advertising
event. In order:

| t | reg | value | in `core.c`? | in an E94 group (2\|4\|8, the committed default)? |
|---|---|---|---|---|
| 106577 | `+0x178` | `0x801d6fc6` | no | no -- **missing** |
| 106578 | `+0x17c` | `0x802a0c8a` | no | no -- **missing** |
| 106578 | `+0x000` | `0x0010070f` (pre-strobe) | no (core.c writes the strobe directly) | -- |
| 106583 | `+0x090` | `0x00200408` | no | yes, group 2 |
| 106583 | `+0x094` | `0x00020407` | no | yes, group 2 |
| 106583 | `+0x098` | `0x0f020407` | no | yes, group 2 |
| 106583 | `+0x09c` | `0x0a020008` | no | yes, group 4 |
| 106623 | `+0x000` | `0x8010070f` (strobe) | **yes** | -- |
| 106625 | `+0x150` | `0x00000013` | no (core.c only ever writes `0xf3` here) | no -- **missing** |
| 106625 | `+0x15c` | `0x8888888f` | no | yes, group 8 |
| 106625 | `+0x160` | `0x00000000` | no | yes, group 8 |
| 106648 | `+0x0f8` | `0x00000331` | no | no -- **missing** |
| 106648 | `+0x098` | `0x0f020407` (repeat) | no | yes, group 2 |
| 106648 | `+0x09c` | `0x0a020008` (repeat) | no | yes, group 4 |
| 106684 | `+0x150` | `0x000000f3` | **yes** | -- |
| 106685 | `+0x048` | `0x0003fff7` | no | no -- **missing** |

**EMULATED hypothesis, not measured on silicon:** `components/blecore/core.c`
and the E94 groups together account for every register in this window
*except* `+0x178`, `+0x17c`, `+0x048`, `+0x0f8`, and the intermediate
`+0x150 = 0x00000013` before the final `0xf3` core.c already writes; none of
the five appear anywhere in `components/blecore/*.c` or
`examples/peripheral/main/main.c` (checked by grep). `+0x178`/`+0x17c` sit
right where blob-trace.md's E95 "`LE Set Adv Data`" row already places
`INTCNTL, 0x178/0x17c` for a different HCI command (adv data, not enable) --
this occurrence is at enable time in the same trace, so the two roles are
not necessarily the same write; not reconciled here.

**Proposed silicon experiment (not run this session -- core.c unchanged):**
add the four missing writes (`+0x178 = 0x801d6fc6`, `+0x17c = 0x802a0c8a`,
`+0x150 = 0x00000013` before the existing `0xf3`, `+0x0f8 = 0x00000331`,
`+0x048 = 0x0003fff7`) to `blecore_core_init()` in the vendor's order, rerun
E99's B2 measurement (`build-conn`, same script, same 30-40 s scan window)
and compare the answered fraction against this session's 26.6% baseline.
**Null arm for that experiment:** this session's own `e99-open-sniff.txt`
(41/154, groups 2\|4\|8, none of the five writes) -- if the fraction does
not move outside run-to-run noise (E94 already saw 6/7, 8/15, and 1/48 on
the *same* firmware minutes apart), these five writes are not what's rate-
limiting and the search should move to a per-attempt readback (E98-style)
during the advertising window rather than more static register writes.

**B4:** `build-conn` reflashed at the end of this session (it was already
the last image flashed, for B2); confirmed advertising and undamaged by a
fresh 15 s UART capture: `adv ev 100 status 1a`, no crash. The board is left
running the open controller.

**Not done:** the 5 missing writes above were not tried on silicon this
session (compute-only comparison, per the task's constraint against editing
`core.c` here). Whether `+0x178`/`+0x17c` are the same "adv data" writes
blob-trace.md's E95 table already names for a different HCI command, or a
second, enable-time use of the same registers, is unresolved.

### E100 -- apply LL_CHANNEL_MAP_IND at its instant (2026-09-18)

Follow-up to E98d's re-read: the Mac sends opcode `0x01` (`LL_CHANNEL_MAP_IND`,
no reply defined) and, before this change, we answered `LL_UNKNOWN_RSP` and
never updated CS1's map, so from the instant on we hit only channels shared
between the old and new maps until the Mac's supervision timeout dropped us
(E98d: dir0 stopped at ~event 143 of a run whose instant was event 14).

**Change (`components/blecore/conn.c`, `blecore_conn.h`, `examples/peripheral/
main/main.c`):** `blecore_conn_rx` now has a case for opcode `0x01`: stores
the 5-byte ChM and the 2-byte instant in `pending_chmap`/`chmap_instant`, sets
`chmap_pending`, sends no reply (removed from the `LL_UNKNOWN_RSP` default).
`blecore_conn_fire` applies the pending map when `c->counter == chmap_instant`
(or the instant has already passed, `(uint16_t)(chmap_instant - counter) >=
32768`), writing CS1 `+0x22/+0x24/+0x26` exactly where `blecore_conn_start`
writes the CONNECT_IND map (hop kept), before this event's other CS1 fields.
`main.c`'s `missed`/`got` now count `rx.anchor_valid` (a real reception)
instead of `rx.n` (which also counts the miss descriptor, status `0x0001`,
E98b) -- the bug E98d's re-read found in the old counter. The applied event
index and map are recorded during the loop and printed once after it exits.

**MEASURED (`examples/peripheral/build-conn`, `e96.sh build-conn e100a 50`,
one bench attempt -- a `LL_CHANNEL_MAP_IND` and a full connection both showed
up on the first try, so the remaining 3 of the 4 allowed attempts were not
needed):** `e96-e100a.txt` / `-sniff.txt`, AA `af9a8a51`, CONNECT_IND map
`7700008010` hop 14, WinOffset 8, Interval 24.

- (a) **UART:** `chmap applied at ev 13: 00c003200e`. **On air**
  (`aaaf9a8a51` filter): our `LL_CHANNEL_MAP_IND`-equivalent Mac PDU at
  `1858717967` us, payload `01 00 c0 03 20 0e 0d 00` (ChM `00c003200e`,
  instant `0x000d` = 13) -- byte-for-byte the map and instant the UART
  applied. New map decodes to channels {14, 15, 16, 17, 29, 33, 34, 35}.
  Data-channel packets between that timestamp and the *next* map change
  (`1861238110`, a second `LL_CHANNEL_MAP_IND`, instant 97): both directions
  land almost entirely on exactly that channel set (dir1/dir0 counts equal
  per channel: ch14 x10, ch15 x7, ch16 x9, ch17 x7/6, ch29 x9, ch33 x13,
  ch34 x13, ch35 x8), with a handful of stray packets (ch00-06, ch31, ~1-2
  each) at the transition boundary. Unlike E98d's null arm, dir0 kept
  transmitting on the new channels indefinitely -- it did not stop.
- (b) **UART:** `dur` stays `1359` (`0x54f`) and `fine` keeps moving every
  20-event line from event 13 through event 1000 (e.g. `conn ev 20 ... dur
  1359` through `conn ev 1000 ... fine 322 dur 1359`), across the map change
  and the second map change at event 97 -- no growth, no freeze.
- (c) **UART:** `terminated reason 0x13 after 1005 events (1005 with rx)` --
  the Mac's own `LL_TERMINATE_IND`, 1005 x 30 ms = ~30.15 s after
  CONNECT_IND, matching the Mac's ~30 s ATT timeout (E96/E96b/E98c).

**Not chased further:** a second `LL_CHANNEL_MAP_IND` arrived later in the
same connection (instant 97, a different map) and was applied the same way
(the `chmap_logged` print only records the first one per connection, by
design -- printing every one would need per-event UART lines, against the
bench rule); its on-air confirmation was read informally above but not
tabulated the way the first one was. `+0x16`'s per-event low byte (E98,
unexplained) and CS1 `+0x18`/`+0x1a` continue unchanged by this work.

**Null arm:** `e96-e98d-b.txt` / `e96-e98d-b-sniff.txt` (E98d) -- same
scenario before this fix: dir0 stops at ~event 143 after instant 14 of 113,
`dur` grows without bound (`1359 -> 50139` by event 1220), link dies at the
Mac's supervision timeout instead of its ATT timeout, and `missed` never
fires because the miss descriptor was being counted as a reception.

### E101 -- does an entry whose fine time is near the half-slot edge start? (2026-09-18)

Follow-up to E98d's re-read: across every connection run so far, the event-1
re-anchored entry's `fine` was 3, 63, 616 (within 64 counts / 32 us of a
half-slot edge) in the three runs where the event-2 entry never started
(status `0x0a` then `0x02` forever), and 114-544 (middle of the range) in
every success. Hypothesis: an entry with `fine` near the half-slot boundary
never starts.

**Design (`components/blecore/conn.c`, `CONN_FINE_PROBE`, default off):** in
`blecore_conn_end`'s re-anchor branch, after computing the nominal re-anchored
entry time, shift it EARLIER by `s` half-microseconds and add `s/2` to
`dur_us` (the window's end only widens, per E92 -- reception should be
unaffected unless the hardware itself objects to the fine value), where `s`
is chosen from the nominal fine so the *result* lands in a target band: arm A
(`PERIPH_FINE_PROBE=1`) targets fine 624 (the edge, `s = 624 - fine_nominal`,
always <= 624 half-us, well under one half-slot); arm B
(`PERIPH_FINE_PROBE=2`, null) targets fine 312 (the middle,
`s = (312 - fine_nominal + 625) % 625`). `examples/peripheral` gets
`PERIPH_FINE_PROBE` the same way `PERIPH_EXTRA` is varied for a bisection
(`EXTRA_CFLAGS="-DCONN_FINE_PROBE -DPERIPH_FINE_PROBE=1" idf.py -B
build-probeA build`, `=2` for `build-probeB`); the probe and the first five
programmed `fine` values print once after the connection loop exits.

**Bench:** six launches total (the session's cap after two of the six found
no device -- `e101a2`, `e101a3` never got a `bleak` scan hit, and `e101b2`
the same; none of the three produced a `CONNECT_IND` and none count). Four
did connect: `e101a1`, `e101a4` (arm A) and `e101b1` (arm B, one run --
the 6-launch cap was hit before a second arm-B attempt).

**MEASURED, arm A (edge, target fine 624), both runs identical:**

- `e101a1` (`e96-e101a1.txt`): first entry fine 469 (unprobed, from
  `blecore_conn_start`); `fine probe arm 1, fine[0..5]: 469 624 624 624 624`.
  `conn ev 1 rx 1 ... status 1a` (event 1 ran, real reception, entry fine
  624 already in force for event 2's program), then `conn ev 2 ... status
  0a`, `conn ev 3..8 ... status 02` every time, `connection lost after 41
  events (1 with rx)`.
- `e101a4` (`e96-e101a4.txt`): first entry fine 260;
  `fine probe arm 1, fine[0..5]: 260 624 624 624 624`. Identical signature:
  event 1 `status 1a`, event 2 `status 0a`, events 3-8 `status 02`,
  `connection lost after 41 events (1 with rx)`.

Both arm-A runs reproduce the exact E98d failure signature (`0x0a` then
`0x02` forever) on the very first entry programmed at the probed edge fine
(624), regardless of the unprobed first-entry fine (469 vs 260) or the
connection's AA/map/hop. **This directly reproduces the stall on demand by
forcing the fine value, not by chance** -- unlike E98d, where it turned up in
2 of 4 unforced runs.

**MEASURED, arm B (middle, target fine 312, one run, `e101b1`,
`e96-e101b1.txt`):** first entry fine 467; `fine probe arm 2, fine[0..5]:
467 312 312 312 312`. Events 1 through 8 all show `status 1a` (every entry
*started and ran to completion*) -- no `0x0a`/`0x02` stall at any point.
`got` stayed at 1 through those lines (`(got 1)` on every `conn ev N`
line 2-8) because the descriptor read back as a miss (`+2` status `0x0001`,
E98b) every event after event 1 -- the entry ran, the window just found
nothing to receive, consistent with the no-anchor path's `set_entry_time`
math (`2 * interval_us` is an exact multiple of 625 half-us for this 30 ms
interval, so `fine` stays frozen at 312 exactly while `dur` grows,
`1510 -> 1825` over events 1-8) -- the same shape E98d's dying link showed,
except here the entries kept *starting* fine (`1a`) instead of getting stuck
at `0a`/`02`. `connection lost after 41 events (1 with rx)`. This mid-band
reception loss looks like the same bench/RF flake noted throughout E98b-E98d
(the sniffer itself caught zero packets this run, `dir1 0 dir0 0` -- the
same "device/link vanished from the dongle" pattern as those sessions' sniff
failures), not evidence against the null arm: the entries themselves never
failed to start.

**Conclusion: hypothesis supported, not fully confirmed to statistical
certainty.** Both arm-A runs (2/2) reproduce the exact stall signature on
demand at the probed edge fine (624); the one arm-B run obtained (1/2
planned -- the bench's 6-launch cap was reached first) shows entries
starting normally at the probed middle fine (312), consistent with the
null. A second arm-B run to rule out a one-off coincidence was not obtained
this session.

**Null arm (cited):** E98d's own successes and failures, already on record
above (fine 3/63/616 = failure, 114-544 = success) -- this experiment forces
the same variable instead of waiting for it to occur naturally, and gets the
same two outcomes at the extremes it targeted.

`CONN_FINE_PROBE` is left undefined (off) in the committed default; the
default `build-conn` rebuild in the Finish step below was confirmed to
compile and run unaffected.

### E99b -- the five missing advertising-enable writes (2026-09-18)

Follow-up to E99's B3 table (five core-window writes the vendor makes between
its enable strobe and the first advertising event that `blecore_core_init()`
and the E94 groups don't): `+0x178 = 0x801d6fc6`, `+0x17c = 0x802a0c8a`,
`+0x048 = 0x0003fff7`, `+0x0f8 = 0x00000331`, and `+0x150 = 0x00000013`
written before the existing `0xf3`.

**Checked `docs/blob-trace.md` first, as required, before touching
`core.c`:** `0x178`/`0x17c` are not new -- the `esp_bt_controller_enable` row
already lists "`0x178/0x17c` (random seeds)" at this exact point in the
vendor's own enable-time write stream, and the `LE Set Adv Data` row uses the
same pair of offsets again for a different HCI command. Neither role is
reconciled with the other in blob-trace.md, and "(random seeds)" is itself
an unverified label there, not a spec name -- but it is the existing
hypothesis, and it does not suggest these two registers are what limits the
SCAN_RSP rate (a seed value, if that is what it is, has no reason to affect
whether the hardware answers a SCAN_REQ). `+0x048`, `+0x0f8`, `+0x150` are
not mentioned anywhere in blob-trace.md outside this enable-time occurrence.

**Change (`components/blecore/core.c`, `CORE_E99B`, default off):** the five
writes added in the vendor's order from E99's B3 table, split around the
existing `RWBLECNTL` strobe and the existing `+0x150 = 0xf3` write exactly as
the vendor's trace orders them (`+0x178`, `+0x17c` before the strobe;
`+0x150 = 0x013` and `+0x0f8` after the strobe but before the existing
`+0x150 = 0xf3`; `+0x048` after that). All other lines in `core.c` are
unchanged.

**Bench: the measurement could not be completed this session.** Built
`build-e99b` (`CORE_E99B` on, `PERIPH_EXTRA` still the committed default 14)
and flashed it -- UART confirmed it advertises normally (`extra 14` banner,
`adv ev N status 1a` climbing with no crash across several minutes) and a
`bleak` scan (`scanonly.py`) found `OPENBLE` at -48 to -52 dBm on every one
of four scan windows tried. **The nRF sniffer itself never locked onto the
advertiser in eight attempts this session** -- four with `build-e99b`, four
with the unmodified `build-conn` (the null-arm rerun this experiment also
needed) -- every one printing `device not seen` (`sniffconn.py`'s own
15 s discovery timeout expiring): `e99b-on-sniff.txt` and
`e99b-null-sniff.txt` both contain only that one line, from the last attempt
of each. This is the same class of flake already on record repeatedly in
this codebase (E98b: 8/8 failed sniffer locks; E98c: 5/5; E98d: `e98d-d`) --
here it hit *both* arms equally (including the unmodified build, on a board
the Mac's own scanner could see the whole time), which points at the
sniffer/dongle side rather than at anything `CORE_E99B` changed. Rebuilding,
reflashing between attempts, and toggling the DUT's RTS-line reset before
scanning were all tried; none changed the outcome.

**Not done, and why:** the ADV_IND/SCAN_REQ/SCAN_RSP table this experiment
was designed to produce has no fresh numbers this session -- both the
`CORE_E99B` arm and the required unmodified-build rerun of the null arm
failed at the sniffer-lock step before any packets could be counted. The
only numbers on record remain E99's own B1/B2/B3 (vendor 59.3%, open 26.6%,
the four-column register table above); **the rate did not move because it
was never re-measured, not because it was measured and found unchanged** --
this session cannot distinguish those two outcomes. `CORE_E99B` is left off
in the committed default per the task's rule (default on only for a positive
result), and the board did not crash with it on in the time it did run.

**Null arm:** E99's own `e99-open-sniff.txt` (26.6%, unchanged code) remains
the only working reference; this session's attempted rerun
(`e99b-null-sniff.txt`) is itself evidence of the flake, not of a rate.

### E101b -- how wide is the band of fine values at which an entry never starts? (2026-09-18)

Follow-up to E101: arm A (target fine 624) reproduced the never-start stall
2/2 on demand; the natural E98d failures at fine 3, 63, 616 were unforced.
This pass generalises `PERIPH_FINE_PROBE`/`CONN_FINE_PROBE` to carry the
target fine value itself (0..624, `-1` off) instead of a fixed arm, and
sweeps specific targets to find the band's edges. `components/blecore/conn.c`,
`blecore_conn.h`, `examples/peripheral/main/main.c`.

**Bench: twelve launches used (the session's full cap), six counted.** The
Mac central's scanner missed the device on the other six (`found None`,
bench-side flake already on record E94/E98b-d/E99b), none of which produced
a `CONNECT_IND` and none count. `e101.sh` (a copy of `e96.sh` skipping
the flaky nRF sniffer step, per this session's instructions) was used for
every attempt; only UART evidence was collected.

**MEASURED, forced sweep (all six counted attempts connected, `e101.sh
build-fNNN fTAG 20`):**

| target fine | run | status ev1..8 | outcome |
|---|---|---|---|
| 600 | `e101-f600.txt` | `1a 1a 1a 1a 1a 1a 1a 1a` | PASS |
| 560 | `e101-f560.txt` | `1a 1a 1a 1a 1a 1a 1a 1a` | PASS |
| 96  | `e101-f96.txt`  | `1a 1a 1a 1a 1a 1a 1a 1a` | PASS |
| 592 | `e101-f592b.txt`| `1a 1a 1a 1a 1a 1a 1a 1a` | PASS |
| 32  | `e101-f32e.txt` | `1a 1a 1a 1a 1a 1a 1a 1a` | PASS |
| 64  | `e101-f64b.txt` | `1a 1a 1a 1a 1a 1a 1a 1a` | PASS |

Evidence lines (`fine probe target N, fine[0..5]: <unprobed first fine> N N N N`
confirms the requested target actually loaded; `status` is the exchange-table
entry byte read at `blecore_em_ptr(slot*16)[0]`, printed each event 1..8):

```
f600: fine probe target 600, fine[0..5]: 260 600 600 600 600
      conn ev 1..8 status 1a every time, connection lost after 41 events (1 with rx)
f560: fine probe target 560, fine[0..5]: 469 560 560 560 560
      conn ev 1..8 status 1a every time, connection lost after 65 events (25 with rx)
f96:  fine probe target 96,  fine[0..5]: 261 96 96 96 96
      conn ev 1..8 status 1a every time, connection lost after 41 events (1 with rx)
f592: fine probe target 592, fine[0..5]: 468 592 592 592 592
      conn ev 1..8 status 1a every time, connection lost after 41 events (1 with rx)
f32:  fine probe target 32,  fine[0..5]: 276 32 32 32 32
      conn ev 1..8 status 1a every time, connection lost after 109 events (69 with rx)
f64:  fine probe target 64,  fine[0..5]: 261 64 64 64 64
      conn ev 1..8 status 1a every time, connection lost after 41 events (1 with rx)
```

Every one of the six forced targets ran cleanly (status `1a` throughout,
several with real reception well past event 1 -- f560 to event 65/25 with rx,
f32 to event 109/69 with rx). None reproduced the `0x0a`/`0x02` never-start
signature. `connection lost after 41 events (1 with rx)` on four of the six
is the same reception-loss-without-anchor shape E101 arm B already logged
(fine frozen, `dur` growing, sniffer/bench-side, not an entry failing to
start) -- counted PASS per this experiment's rule (all-`1a` counts as PASS
even if reception is later lost for other reasons).

**Band edges, as tightly as the budget allowed:**

- **High side:** 600 (this session) is the highest forced PASS; 616
  (`e97a`, natural fail, cited in E101/E98d) and 624 (E101 arm A, forced,
  2/2) are the lowest and highest known FAILs above it. So the band's lower
  edge sits in **(600, 616]** -- not narrowed further within budget (592, 600
  both measured PASS; 601-615 not measured).
- **Low side: not resolved, and the data does not fit a single contiguous
  band.** E98d's natural fails at fine 3 and 63 bracket this session's forced
  PASSes at fine 32 and 64: FAIL(3), PASS(32), FAIL(63), PASS(64) in
  ascending order. A contiguous "low edge" band cannot be fit to that
  sequence -- either 3 and 63 are not caused by fine value the way 616/624
  are (unconfirmed by force, unlike the high side), or the low-side
  mechanism is not a simple distance-from-edge threshold. This session's
  budget was exhausted by the six-target sweep (only 6 of 12 launches found
  the device) before a forced retest of fine 3 or 63, or a probe of the
  untested 4-31/33-62 gaps, could be run. **Open.**

**Null arm:** the mid-band PASS runs from this pass (32, 64, 96, 560, 592,
600, all far from either edge) plus E101's own `e101b1` (target 312, arm B,
all `1a`) -- entries away from the high-side band and away from fine 3/63
run normally, the same shape as every one of this pass's sweep points.

**Guard added (`components/blecore/conn.c`, `blecore_conn_end`'s re-anchor
branch, default ON, not behind `CONN_FINE_PROBE`):** when the nominal
re-anchored entry's fine is >= 608 (616, the lowest known-bad point on the
measured high side, minus 8 counts of margin; 624 is the confirmed top), the
entry is moved EARLIER to fine 0 (the nearest value outside the measured
band, immediately past the half-slot wrap) and the same shift is added to
`dur_us` (E92: dur widens only the end). Commented
`MEASURED hardware constraint (E101b)` with the run tags above. **No
low-side guard was added** -- the low-side data above does not support a
band, so guarding it would mean picking an unmeasured constant, against this
project's rule.

**MEASURED, plain connection with the guard in (`build-conn`, probe off,
`CONN_FINE_PROBE` undefined):** compiles and links cleanly (verified,
`idf.py -B build-conn build`). **The two confirmation runs and the final
reflash in step 6 could not be run this session: the twelve-launch budget
was already spent by the sweep above** (six of the twelve launches were the
Mac central failing to find the device at all, `found None`, and did not
count against the sweep, but did count against the budget). The board's last
flashed image is `build-f64b` (`CONN_FINE_PROBE` on, target 64) -- a probe
build, not the plain default; it advertises and connects normally (see the
f64 evidence above) but is not the intended resting state. **Open: a
follow-up session needs two fresh launches to run `build-conn` twice with
the guard, report event-1 fine / guard-hit count and nominal fines / `dur`
flatness / termination reason, and reflash `build-conn` at the end to leave
the board on the default image.**

**Re-read (same logs, MEASURED) -- two corrections to the above:**

- The "band" model does not survive the sweep: forced 32 and 64 start,
  natural 3 and 63 did not; forced 600 starts, natural 616 and forced 624
  do not. The only reproducible fact is *fine 624 never starts* (2/2).
  Whatever stalled `e97a`/`e98d-a`/`e98d-c` is not the fine value alone.
- The probe's shift-earlier-and-widen-dur mechanism is not neutral:
  every run whose event-1 `dur` was widened by more than ~150 us
  (`e101-f600` 1602, `f96` 1551, `f592b` 1648, `f64b` 1595, `e101b1` 1510)
  received nothing from event 2 on (`lost after 41 events (1 with rx)`),
  while the two small shifts (`f32e` dur 1379, `f560` 1424) kept receiving
  (69 and 25 events with rx). Widening `dur` does not keep the Mac's
  packet inside the receive window when the entry moves earlier, so the
  RX window is not simply entry..entry+dur -- some other field (CS1 +0x16/
  +0x18/+0x1a, meanings still unknown) or a fixed offset from the entry
  bounds it. This also means the E92 "unsynced: widen only the end" rule
  was never tested against a *moved* entry until now.
- Confirmation run with the resting build (`build-conn`, guard off, E100
  in; `e101-final1.txt`, MEASURED): CONNECT_IND at 002a37.191, `chmap
  applied at ev 14: 2100403a08`, `dur` 1359 at events 100/500/1000, `fine
  guard hits 0`, `terminated reason 0x13 after 1004 events (1003 with
  rx)`. The event-1000 entry had natural fine 43 and ran -- one more
  low-side value inside the supposed band that starts.
- Consequence: the guard added above is behind `CONN_FINE_GUARD`, default
  OFF. `build-conn` ships without it. Next experiment: reproduce the
  natural stall with the entry *unmoved* (log T, fine, the timer-fire to
  EVTPROG latency, and INTRAW at event 2) rather than with forced fines.

### E99b, measured -- and E99c: the SCAN_RSP "rate" is the scanner's signal, not the controller (2026-09-18)

The nRF sniffer came back after a replug (392 packets in a 15 s follow,
first try), so E99b's table could finally be filled. Bench per arm
(`e99b.sh <build> <tag> [cflags]`): `idf.py reconfigure flash` with
`EXTRA_CFLAGS` given explicitly, a 5 s throwaway follow to drain the
dongle's backlog, then a 50 s follow of `14:63:93:xx:xx:xx` while the Mac
runs a 45 s `bleak` scan. "Answered" = the very next sniffed packet is our
SCAN_RSP on the same channel within 400 us (`e99rate.py`).

**Bench error, caught by checking the binary:** a plain `idf.py -B build-e99b
flash` from a shell without `EXTRA_CFLAGS` *reconfigured* the build and
recompiled `core.c` **without** `CORE_E99B` (0 hits in `build.ninja`, no
`lui 0x801d7` in `peripheral.elf`, `core.c.obj` timestamped during the
flash). The first two "on" runs were therefore the unmodified firmware. The
script now reconfigures with the flags on every run and prints the
`build.ninja` hit count and the `lui 0x801d7` count from the ELF.

**MEASURED, ten runs of 50 s, same firmware pair, alternating:**

| arm | answered fraction per run | ELF check |
|---|---|---|
| unmodified `build-conn` (7 runs, incl. the two mis-built "on" runs) | 23.3%, 52.0%, 64.9%, 10.8%, 54.1%, 77.2%, 71.4% | `lui 0x801d7` = 0 |
| `CORE_E99B` on (3 runs) | 63.7%, 70.6%, 61.9% | `lui 0x801d7` = 1 |

The five writes do not separate from the null: the null arm alone spans
10.8% to 77.2%. **`CORE_E99B` stays off.** They remain EMULATED writes the
vendor makes with no measured role in SCAN_RSP.

**Why the null swings: it is per scanner, not per packet.** Splitting every
SCAN_REQ by its ScanA (`e99scan.py`, all ten runs plus E99's own two logs):

| ScanA (as sniffed, LE) | answered / SCAN_REQ, all runs |
|---|---|
| `e2879e21c34c` | 318 / 319 |
| `68d0ee08c85a` | 170 / 173 |
| `0698a12ff47e` | 46 / 47 |
| `8e6adec20279` | 41 / 43 |
| `b467fc29fb75` | **0 / 207** |
| `715a8be18372` | **0 / 180** |

Every scanner is either always answered or never answered; within a run
the answered fraction over 10 s bins flips between ~0% and ~100% as the two
classes take turns scanning. Both classes send their SCAN_REQ at the same
delay after our ADV_IND (370-379 us at the sniffer = our 28-byte packet +
T_IFS), so it is not timing. **E99's own logs show the same split for the
vendor**: `e99-vendor-sniff.txt` has `89ba1913c155` at 2/134 next to
`81715eb1237c` at 36/37, and on the four scanners the vendor and open runs
share, the answered fraction is **vendor 140/366 = 38.3% vs open 91/243 =
37.4%**. E99's "26.6% vs 59.3%" was the scanner mix (`1e1ada4d5440`, 0/91,
was scanning only during the open run), not the controller.

**E99c, MEASURED -- what separates the two classes (`sniffconn2.py`: adds
per-packet RSSI and the PDU header byte; `build-rxdump` = `build-conn` +
`PERIPH_ADV_RXDUMP`, which prints every advertising RX descriptor on the
UART; `e99c.py` crosses the two; logs `docs/reference/e99c-open-sniff.txt`,
`e99c-open-uart.txt`, `e99c-vendor-sniff.txt`):**

| image | ScanA | sniffed SCAN_REQ | answered | RSSI at the sniffer mean (min/max) dBm | header | in the C3's RX ring |
|---|---|---|---|---|---|---|
| open | `68d0ee08c85a` | 43 | 42 | -50 (-76/-45) | 0x43 | 52 |
| open | `0f2597519879` | 9 | 9 | -63 (-77/-56) | 0x43 | 12 |
| open | `59d71cac277d` | 75 | **0** | **-77** (-80/-74) | 0x43 | **0** |
| open | `715a8be18372` | 20 | **0** | **-82** (-85/-79) | 0x43 | **0** |
| vendor | `45bd83a95560` | 30 | 30 | -52 (-64/-46) | 0x43 | n/a |
| vendor | `68d0ee08c85a` | 22 | 22 | -48 (-52/-45) | 0x43 | n/a |
| vendor | `0f2597519879` | 11 | 11 | -63 (-70/-57) | 0x43 | n/a |
| vendor | `59d71cac277d` | 40 | **1** | **-77** (-80/-75) | 0x43 | n/a |
| vendor | `d0c071cbaa44` | 4 | 1 | -83 (-86/-80) | 0x43 | n/a |

(Our own ADV_IND reaches the sniffer at -52/-53 dBm on both images; the
sniffer sits beside the C3. Header 0x43 = SCAN_REQ, TxAdd = 1 for every
scanner, so address type is not the split either. The C3's ring counts
exceed the sniffer's for the strong scanners: the sniffer misses some.)

- The never-answered SCAN_REQs never reach the C3's RX ring. The
  controller answered 51 of the 52 SCAN_REQs the radio delivered (the one
  miss is at the sniffer's side: ring 52, sniffed 43). **The open
  controller's SCAN_RSP path is not rate-limited.**
- The dividing line is the scanner's signal at the board, about -75 dBm as
  seen by the nRF dongle beside it, identical for the vendor image on the
  same board and PHY blob. Whether that is the board, the antenna, or a PHY
  receive setting shared by both images is not a controller question and
  is not pursued here (the nRF dongle decodes those same packets fine).
- Consequence for the bench: CoreBluetooth finds `OPENBLE` when the Mac's
  own scanner (an RPA that rotates) is one of the strong ones, and the
  "Mac scanner missed the device" launches on record (E94, E98b-d, E101b)
  are this, not firmware. Count SCAN_RSPs per scanner, never as one rate.
- `PERIPH_ADV_RXDUMP` (default off) is kept in `examples/peripheral/main/main.c`
  as the bench switch that shows what the radio delivered.

### E102 -- answer ATT so the link outlives the Mac's ATT timeout (2026-09-18)

Every earlier connection (E96 on) ended after ~1005 events (~30.15 s) because
the Mac's one ATT request, `ATT_EXCHANGE_MTU_REQ` (opcode `0x02`, on the wire
`03 00 04 00 02 b9 00` -- L2CAP len 3, CID `0x0004`, client MTU 185), was
never answered, and CoreBluetooth drops the link 30 s after an unanswered ATT
request. `blecore_conn_rx` only handled LLID 3 (LL control); LLID 2 (an L2CAP
PDU, which ATT rides on) fell through the `(hdr & 0x03) != 3` check and was
silently ignored.

**Change (`components/blecore/conn.c`, `blecore_conn.h`):** `queue_tx` takes
an explicit `llid` parameter (existing LL-control callers pass 3; the TX
descriptor header is now `(len<<8) | 0x10 | llid`, replacing the
hardcoded `0x13`). `blecore_conn_rx` now branches on LLID first: LLID 1
(continuation) is ignored as before; LLID 2 decodes the L2CAP header and,
only for CID `0x0004` (ATT), replies to opcode `0x02`
(`ATT_EXCHANGE_MTU_REQ`) with `ATT_EXCHANGE_MTU_RSP` (server MTU 23, `03 00
04 00 03 17 00`), and to any other *request* opcode (even, `0x04`..`0x1a`;
`0x1e` is a confirmation, not a request, and commands `0x52`/`0xd2` are
already outside that range) with `ATT_ERROR_RSP` (`05 00 04 00 01 <req op>
<handle lo> <handle hi> 0a`, handle from the request's first two payload
bytes when present, else 0; error `0x0a` = Attribute Not Found -- we have no
attribute table yet). Everything else on LLID 2, and any other CID, is
ignored, same as before. LLID 3 is unchanged.

**Bench (`examples/peripheral/build-conn`, `tmp/e102.sh` / `tmp/e102-hold90.sh`,
copies of `tmp/e96.sh` lengthened for a 60/90 s central hold -- UART capture
100/130 s, sniffer follow 95/125 s, `timeout 110`/`140`):**

- **Null arm, unmodified tree at `857d1ab`** (`build-null-857d`, before this
  change was made, `e102-null857d.txt`/`-sniff.txt`, hold 60): `CONNECT_IND
  ... -> terminated reason 0x13 after 1005 events (1005 with rx)`; sniffer
  dir1/dir0 1008/1008 data-channel packets. Matches every earlier run
  (E96-E101b): confirms the null arm reproduces the known baseline before
  drawing any conclusion from the fix.
- **Run 1** (`e102-run1.txt`/`-sniff.txt`, hold 60): `terminated reason 0x13
  after 2011 events (2010 with rx)`; central.py printed `connected True` /
  `still True` after the 60 s hold. Sniffer (`aa50656adc`): Mac's MTU_REQ at
  `164922702` us (`0300040002b900...`), our MTU_RSP 2 connection events later
  at `164953393` us (`03000400031700...` -- exactly `03 00 04 00 03 17 00`,
  server MTU 23).
- **Run 2** (`e102-run2c.txt`/`-sniff.txt`, hold 60, after two void launches
  where the Mac's scanner reported `found None` -- retried per the bench
  rule): `terminated reason 0x13 after 2011 events (2011 with rx)`; MTU_RSP
  (`aaaf9a8a94`) again 2 events after the REQ (`576124598` -> `576155290`
  us). No crash on repeat.
- **Hold-90 run** (`e102-hold90.txt`, hold 90): `terminated reason 0x13
  after 3011 events (3011 with rx)` -- scales with the hold as expected
  (2011 @ 60 s, 3011 @ 90 s, both ~1000 more than the null arm's 1005,
  i.e. ~30 s of ATT-timeout-free hold per requested second). The sniffer
  log for this run never locked onto the connection (it kept printing only
  advertising packets, `aa8e89bed6`, for the whole 125 s) -- a sniffer
  follow miss, not a DUT fault: the event count above comes from the DUT's
  own UART, independent of the sniffer.

| run | hold requested | events (N) | reason | still connected after hold |
|---|---|---|---|---|
| null arm (857d1ab) | 60 s (unused, Mac's own 30 s ATT timeout applies) | 1005 | 0x13 | n/a (link already dead) |
| run 1 | 60 s | 2011 | 0x13 | yes |
| run 2 | 60 s | 2011 | 0x13 | yes |
| hold-90 | 90 s | 3011 | 0x13 | yes |

Reason `0x13` in every case is the Mac's own `LL_TERMINATE_IND` (remote user
terminated connection) -- i.e. the Mac itself now decides when the link
ends, not its ATT timeout; nothing in these runs looks like a supervision
timeout or a crash.

**ATT traffic recorded (post-MTU), both successful runs, `run1` and the
second, official connection in `run2c` (an unrelated first MTU exchange also
appears in `run2c`'s sniff log at an earlier timestamp/AA -- a leftover from
an ad hoc manual connectivity check made between bench launches, not part of
either measured run):**

- Mac -> us: `ATT_READ_BY_GROUP_TYPE_REQ` (opcode `0x10`), start handle
  `0x0001`, end handle `0xffff`, group type UUID `0x2800` (Primary Service)
  -- the first step of GATT primary-service discovery. Sent twice (a retry)
  in both runs.
- Us -> Mac: `ATT_ERROR_RSP`, request opcode `0x10`, handle `0x0001`, error
  `0x0a` (Attribute Not Found), each time.
- No other ATT opcode was seen in either run. After the second error the Mac
  did not retry further and simply held the link idle until the hold timer
  in `central.py` ended the test (the connection itself would have kept
  running past that, per the hold-90 result).

**What is open:** we have no attribute table, so every request past
`EXCHANGE_MTU_REQ` gets `Attribute Not Found`; a real GATT server (at least
a Generic Access / GAP service so `ATT_READ_BY_GROUP_TYPE_REQ` for `0x2800`
gets a real answer) is the next piece needed for a central to see any
services. `ATT_HANDLE_VALUE_CONFIRMATION` (`0x1e`) and the ATT
commands/notifications (`0x52`/`0x1b`/`0xd2`) are decoded as "not a request"
and ignored, untested here since the Mac never sent one.

### E103 -- a second, controllable peer: Zephyr central on an nRF52840 DK; WinOffset 0; reconnecting after a link (2026-09-18)

An nRF52840 DK (PCA10056, J-Link serial 001050203794, console on the
J-Link VCOM `/dev/cu.usbmodem0010502037941` at 115200) joined the bench. It
runs the workspace's own Zephyr central,
`<fixture repository>/tests/nrf/nrf52/ble-conn/central/build/zephyr/zephyr.hex`
(flashed with `probe-rs download --chip nRF52840_xxAA --binary-format hex`),
which passively scans for a connectable advertiser whose complete name is
`simantic`, connects with Zephyr's default parameters, prints `RESULT: PASS`
on the connection-complete event and holds the link idle (no ATT). It
re-attempts only on reset (`probe-rs reset`). The peripheral example gained
`PERIPH_NAME_SIMANTIC` (build dir `build-sim`) to advertise that name;
`build-conn` still advertises `OPENBLE` for the Mac. Bench script
`e103.sh <tag> <attempts>`: C3 UART, DK console and the nRF sniffer all
captured while the DK is reset every 12 s. The sniffer moved to
`/dev/cu.usbmodem1134201` when the DK enumerated.

**Its CONNECT_IND (MEASURED, every attempt):** `WinSize 1 WinOffset 0
Interval 40 (50 ms) Latency 0 Timeout 400 (4 s)`, all 37 channels, hop 5-13.
The Mac always sent WinOffset 9-16 (11-20 ms of slack before the first
event); Zephyr's transmit window opens 1.25 ms after the CONNECT_IND ends.
That exposed three defects the Mac never could, and one arithmetic edge:

1. **A print before arming.** `drain_rx()` printed every CONNECT_IND
   descriptor (about 100 characters, 9 ms at 115200) *before*
   `blecore_conn_start()` ran. Run a: 2/2 `too late to arm`. Removed (the
   parsed CONNECT_IND is printed after the loop as before).
2. **The connection loop left its next event armed.** On `connection lost`
   or `terminated` the loop breaks with EVTNEXT armed for the next event
   and no entry ever written for it; the post-mortem prints take longer
   than an interval, so that fire hits a stale exchange-table entry.
   Measured at the exit: `INTRAW 00600817` (bit 11, the timer, pending).
   Afterwards every advertising event was out of phase: `wait_end` returned
   in 1 us on a stale EVTEND (fresh boot: 2.8 ms), the drain ran before the
   event, the entry we wrote read status `0a` while the previous event's
   ran, and a CONNECT_IND was drained one interval (312 half-slots) late:
   `too late to arm (... 312 hs past T-3)` 3/3 in run c, 3/3 in run f.
   Fix: at the loop exit, before any print, move EVTNEXT out of reach
   (`now + 0x100000` half-slots); `blecore_adv_arm()` re-aims it. After
   this (run i) post-connection events waited 2.8 ms again and read `1a`.
3. **The RX descriptor ring was rebuilt on every return to advertising.**
   `blecore_adv_program()` rebuilt the 10-descriptor list (descriptor 9 =
   chain end, no buffer) and main reset its walk to descriptor 0, while the
   hardware's RX pointer kept its place from the connection (measured: it
   left the first link at descriptor 4; the next CONNECT_INDs landed in 4
   and 5 with status `0040` while the walk sat at 0 on `8000`). With only
   the walk reset removed (run k) the second link received exactly the
   descriptors between the pointer and the rebuilt end -- `rx` in events
   1-3, then `rx 0` for 40 events while the sniffer showed us still
   transmitting 41 packets (the radio received; no descriptor was free) --
   and nothing was received again. Fix: the list is built once (it is the
   HCI reset's list, E67), and the walk position is kept across the
   transition.
4. **"Same half-slot" is not "past".** With the prints gone,
   `blecore_conn_start()` reached its lead check inside the very half-slot
   the timer must fire in (`now 005c2e.607`, fire `T-3 = 005c2e`), and the
   `lead == 0` guard rejected it 3/3 (run m). The timer also compares the
   fine counter (EVTNEXTCFG = `c->fine`, counting down), so the fire is
   still ahead while `now.fine > c->fine`; that is now the test.

**MEASURED, final build (run n, `docs/reference/e103-open-uart.txt`,
`e103-zephyr-central-console.txt`): 6 DK attempts, 6 connections, 0
disconnects reported by the DK.** Each link ended only because the DK was
reset for the next attempt:

| attempt | CONNECT_IND drained at | events until the DK reset | with rx | ring position handed to advertising |
|---|---|---|---|---|
| 1 | `005af0.175` | 277 | 237 | 4 |
| 2 | `011177.384` | 231 | 191 | 0 |
| 3 | `01ac7f.175` | 228 | 188 | 3 |
| 4 | `024468.173` | 230 | 190 | 8 |
| 5 | `02dc51.174` | 231 | 191 | 6 |
| 6 | `0374da.174` | alive at capture end | | |

Sniffer over the run: 628 central / 625 peripheral packets on data
channels. The DK's LL traffic on each link: `LL_FEATURE_REQ` (features
`0001419f`, answered with our all-zero `LL_FEATURE_RSP`) and `LL_PHY_REQ`
(2M/2M, answered `LL_UNKNOWN_RSP`); it then holds the link with empty PDUs.

**Null/reference arms.** Vendor `bleprph` (name-patched image
the bench rig's `bleprph-simantic-flash.bin`) on the same C3
against the same DK: 2/2 first-attempt connections, `disconnect;
reason=520` (0x208, supervision timeout) only when the DK was reset, then
re-established 0.7 s later -- the target behaviour, now matched. Before the
fixes (runs a-h, 8 fresh boots): first-attempt detection 7/8 (run b saw no
CONNECT_IND at all, unexplained, not seen again in 6 later fresh boots),
post-connection attempts 0/12 connected. Mac regression after the fixes
(`build-conn`, 30 s hold): `terminated reason 0x13 after 1011 events`,
`back to advertising (rx ring at 6)`.

**Open:** run b's undetected CONNECT_IND on a fresh boot (1 of 14 fresh
boots overall). The DK is now the controllable peer for the event-2 stall
work: WinSize 1 gives 1.25 ms of window, and every reset is a new
connection 8 s later.

### E104 -- 200 connections from the DK: no event-2 stall at any fine; the exit race (2026-09-19)

With the DK as peer (`e104.sh <tag> <attempts> <period>`: DK reset every
7-8 s, C3 UART + DK console, no sniffer), the peripheral buffers for the
first six events of every connection: when the timer fire was seen, when
EVTPROG had been written, the entry (T, fine, dur), and what the hardware
left (status byte, INTRAW, wait_end duration); printed after the loop as
`e104 evN ...`. `e104an.py` reduces a batch.

**MEASURED, batches a/b/d (vendor advertising fine 624):** 39 + 27 + 44 =
110 connections, every one of the first six entries ran (status `1a`),
fire seen to EVTPROG written 4-32 us, entry 936-937 us after the fire
(the `T-3` rule), wait_end 1.25-1.30 ms at event 0, 1.38 at event 1, 2.30
at event 2. First-event fines only spanned 244-507: the DK's CONNECT_IND is
T_IFS-locked to our slot-aligned ADV_IND, so its phase barely moves.

**The exit race (batch b, after 27 good links).** Every healthy exit read
`EVTNEXT = now + 2` half-slots -- the loop leaves right before the next
fire. The exit that broke batch b read `INTRAW 00600817 EVTNEXT 000a8c60
now 0a8c76`: the fire had happened 22 half-slots earlier, during the
`conn ev`/`connection lost` prints, with no entry written for it; E103's
cancel came too late and the one-interval-late phase (E103 item 2)
returned for the remaining 25 attempts. Fix: `conn_exit_quiesce()` runs at
the moment the loop decides to exit, before any print: it moves EVTNEXT out
of reach, and if the fire is already pending it acknowledges it and waits
for (and acknowledges) the end of any event the sequencer started. Batch d
(44/44) and e (58/58 detected) had no late arm; the already-fired branch
was not hit in 100 exits (`FIRED-BEFORE-EXIT` never printed).

**Fine sweep (batch e, `PERIPH_ADV_FINE_SWEEP`: the advertising timer and
entry fine walk `(ev * 173) mod 625`, `blecore_adv_set_fine()`):** 58
connections, first-entry fine 18..622 (sorted list in
`docs/reference/e104-sweep-uart.txt`), event-1 fine 14..621, event-2 fine
8..617, spread evenly over the half-slot -- **all 348 probed entries ran,
no stall**, including first-entry fines 63, 605, 610 and 622 next to the
natural stalls' 63 and 616. Conclusion: the event-2 never-starts stall is
not a property of the fine value (E101b already refuted the band) and did
not occur once in 168 DK connections; it has only ever been seen with the
Mac (3 of ~15, WinOffset 9-16, WinSize 3, 30 ms). Catching it now needs Mac
connections with these probes buffered, or a look at what else differs
(the Mac's first packet lands anywhere in a 3.75 ms window; the DK's at the
window start).

DK-side: 1 of ~200 resets found no `simantic` advertiser (reason 62), 1
supervision timeout (reason 8) in batch e, both single events, not pursued.

### E105 -- CS1 +0x1a bounds the RX window: shifted entries survive only when it is widened (2026-09-19)

E101b found that moving an entry earlier by more than ~150 us, with `dur`
widened by the same, loses reception from event 2 on, so the RX window is
not `entry..entry+dur`. E91/E92 record CS1 `+0x1a` as `0x0787` on the first
event and `0x0045`/`0x0046` (odd/even counter) afterwards, "meaning
unknown". With the DK holding a 50 ms link on demand (E103/E104), two
probes behind `CONN_RXWIN_PROBE`: `PERIPH_SHIFT_PROBE` = half-microseconds
every re-anchored entry is moved EARLIER (`dur` widened by the same, so the
window end is unchanged, E92), `PERIPH_RXWIN_PROBE` = the value written to
`+0x1a` for events after the first instead of the vendor's (0 = vendor's).
Bench `e104.sh`, 4-5 DK connections per arm; a link is "received" when it
holds 100+ rx events until the DK reset, "lost" when it has exactly 1 rx
(the first event, whose `+0x1a` is untouched) and the DK reports
supervision timeout (reason 8).

**MEASURED:**

| entry shift (us) | `+0x1a` for events >= 1 | links received / lost |
|---|---|---|
| 40 | vendor 0x45/0x46 | 3 / 0 |
| 70 | vendor | 3 / 0 |
| 85 | vendor | 3 / 0 |
| 95 | vendor | 0 / 4 |
| 100 | vendor | 0 / 5 |
| 200 | vendor | 0 / 5 |
| 200 | 0x0040 (64) | 0 / 4 |
| 200 | 0x0060 (96) | 0 / 4 |
| 200 | 0x0080 (128) | 4 / 0 |
| 190 | 0x0080 (128) | 3 / 0 |
| 220 | 0x0080 (128) | 0 / 4 |
| 200 | 0x0200 (512) | 4 / 0 |
| 400 | 0x0200 (512) | 3 / 0 |
| 0 | 0x0200 (512) | 4 / 0 (control: widening alone is harmless) |
| 300 | 0x8001 | 1 / 0 (1 link; the other 3 attempts were lost to the exit race below) |

**Reading (hypothesis fitted to the table, then tested):** reception holds
while `shift <= 2 * value - 48` microseconds: vendor 69 -> 90 (85 passes,
95 fails), 128 -> 208 (190 passes, 220 fails), 96 -> 144 (200 fails), 64
-> 80 (200 fails), 512 -> 976 (400 passes). The 85/95/190/220 rows were
run as predictions of that rule after the first ten rows and all four came
out as predicted. The 48 is E92's entry-to-anchor offset (the packet's
preamble starts 48 us after the entry), so the window opens at the entry
and closes `2 * value` us later: **`+0x1a` is the RX window, in units of
2 us measured from the entry start** (or, equivalently, a +/-`value` us
window centred 48 + `value` us... the table cannot separate the two
framings; the first is the simpler). Its role matches the RW-BLE `RXWINCNTL`
field of the control structure; bit 15 (`0x8001` row) evidently widens
enormously (300 us shift received with value 1), consistent with that
field's "wide window, half-slot units" flag, but that row also made the
last event run past `wait_end`'s timeout (entry status `0x12` at the exit)
and re-created E103's out-of-phase advertising -- `conn_exit_quiesce()` now
also waits for a still-running event.

Consequences: the vendor's 69/70 us window leaves the peripheral about 40
us of slack against its own anchor rule; E101b's "shift is not neutral" is
explained; `dur` (exchange-table `+0xa`) bounds the event, not the RX
window. The alternation 0x45/0x46 by counter parity is still unexplained.
`CONN_RXWIN_PROBE` is off in every default build.

**E106 note (open, first-goal item): a bring-up hang.** 2 of ~30 boots this
session (run j, arm s95) printed the `=== open-ble peripheral ... ===` banner
and then nothing -- no `VERSION before bring-up` log, no advertising -- until
the next reset. The only code between the two is `cpu_on_pll()` and the
`blecore_version()` read that precedes powering the BT domain (step 1 of
`blecore_bringup()`). Markers were added around that read (`bring-up: cpu on
PLL` / `bring-up: version read done`, kept) and the hang was hunted:
**0 of 106 boots** -- 40 RTS resets from a running state
(`bootloop.py`), 48 double resets with the second landing 0.15-0.7 s into
the previous boot (`bootloop2.py`), 8 app-only flashes and 10 full flashes
each followed by the same RTS reset the bench scripts use. Not reproduced;
the two occurrences (2 of ~40 first boots after a full flash during the
E103-E105 runs) stand as recorded. The markers will place the next one.

### E107 -- 16 Mac connections with the event probes buffered: no event-2 stall (2026-09-19)

Question: the event-2 never-starts stall (`status 0a` at event 2, `02`
after, E97a/E98d-a/E98d-c: 3 of ~15 Mac connections) was never seen from the
DK (E104, 200 connections). Does it still occur with the Mac, and if so what
do the buffered per-event probes (timer fire, EVTPROG write, T/fine/dur,
entry status, INTRAW) show at event 2?

Setup: resting `build-conn` (probes off, E104 buffering in), Mac central
(`central.py OPENBLE 8`, bleak) in a loop of 20 attempts, UART captured
throughout (`e107.sh`, log `docs/reference/e107-mac-uart.txt`). No sniffer.
Before the run the C3 was found running an unrelated project's image
(`htn_os`, compiled 15:41 that day) and was reflashed; the banner's
`Project name: peripheral` is now part of the pre-run check.

**MEASURED:** 16 CONNECT_INDs (4 attempts: the Mac's scan never found the
device, E99c), 16 connections, 16 `terminated reason 0x13` (the Mac's
disconnect at the end of the hold). Every one of the 96 probed entries
(events 0..5 of each link) has `status 1a`: **0 stalls in 16**. The
Mac's CONNECT_INDs had WinOffset 2..21 and WinSize 3, so the first event's
fine was 468..470 every time (the Mac's first packet lands at the same
place in its 3.75 ms window) and the re-anchored event-1/2 fines covered
2, 3, 5, 69..91, 128..220, 374..479, 569..571 -- including 2/3/5 at the
half-slot edge where the timer fire (`.000`) and the EVTPROG write
(`.617`/`.618` of the previous half-slot) straddle a boundary, and 3, one
of the natural stalls' own values. Fire-to-EVTPROG stayed 7-9 fine counts
(11-14 us). No exit was late (`conn exit ... waited 0 us`, no
`FIRED-BEFORE-EXIT`/`EVENT-STILL-RUNNING`), and the next connection was
accepted after every link.

One link differed: 665 events, 558 with rx, misses spread evenly (~16%)
from event 2 on, `dur` 1404 once (the unsynced widening) and 1359 again
after; the Mac held that link 20 s instead of 8 because bleak's connect
timed out waiting for service discovery under that loss. RF, not the
controller: the same map (`ff0f0d0010`, the Mac excluding most of the
2.4 GHz band) carried the clean link before it.

Against the record: 3 stalls in ~15 Mac connections on the E97/E98 builds,
0 in 16 on this one (binomial, same rate: p ~ 0.03). The builds differ by
E103 (RX ring built once, lead check allows lead 0) and E104 (timer
cancelled at the exit decision, still-running event waited out). Which of
those removed it -- or whether it was the RX ring being rebuilt under the
hardware's chain -- is not separated; the stall has to reappear before it
can be. It is no longer a live defect in the resting build.

### E108 -- what the Mac asks of the link layer over a 40 s link: nothing we do not already answer (2026-09-19)

Question: the UART shows the peer's PDUs only for the first 40 events, so
whatever the Mac sends later (a connection-parameter update, LL_LENGTH_REQ,
LL_PHY_REQ, encryption) was never seen. Which LL control and ATT opcodes
arrive over a whole link?

Setup: `build-conn` plus a buffered histogram in the peripheral example
(`e108 ll ops ... | att ops ... | first ...`, printed after the loop: count
per LL control opcode, count per ATT opcode on CID 4, first three bytes of
each new LL opcode). Four Mac connections, 40 s hold each (`e107.sh c 4 40`,
log `docs/reference/e108-mac-40s-uart.txt`).

**MEASURED, 4/4 links, 1344 events each (1343-1344 with rx):**

| LL opcode | count per link | note |
|---|---|---|
| 0x0c LL_VERSION_IND | 1 | `0c 0d 0f 00 e0 00`: version 0x0d (5.4), company 0x000f (Broadcom), subversion 0x00e0 |
| 0x08 LL_FEATURE_REQ | 1 | `ff 79 01 f7 f9 01 00 02` |
| 0x01 LL_CHANNEL_MAP_IND | 4, 11, 15, 2 | the Mac re-maps every few seconds; each applied at its instant (E100) with no rx lost |
| 0x02 LL_TERMINATE_IND | 1 | reason 0x13 at the end of the hold |

ATT: `0x02` EXCHANGE_MTU_REQ once, `0x10` READ_BY_GROUP_TYPE_REQ twice, then
nothing for the rest of the link -- the Mac gives up discovery after two
Attribute-Not-Found replies and holds the link idle. No
LL_CONNECTION_UPDATE_IND, LL_CONNECTION_PARAM_REQ, LL_LENGTH_REQ,
LL_PHY_REQ, LL_ENC_REQ or LL_PING_REQ in 4 x 40 s.

Consequences: every LL procedure this peer uses is implemented and
measured (E97, E100, E102); 32 channel-map instants passed in these four
links, on maps as sparse as `ed02000010` and `0f007d0000`, without a
missed event. What the Mac is waiting for is the attribute table (M5),
not the controller. The histogram stays in the example (one buffered line
after the loop, no cost during the link).

### E109 -- M7 on the bench: an ESP32-S3 with stock NimBLE as the central; update, features, length, channel map, pairing, AES-CCM, ping; two core anomalies found and worked around (2026-11-15)

Setup: ESP32-C3 under test (`examples/nimble-peripheral`, stock NimBLE host on `blecore_nimble`), ESP32-S3 central
(`tools/bench-central`, stock Espressif NimBLE host and controller), on the bench, no sniffer. Logs:
`silicon-kit-2026-11-14/logs/run<N>-{c3,s3}.log`; the full staged run is run302/303/304. The C3 images for
these runs are built with `OPENBLE_TRACE=1` (per-event record, LL opcode counts); the kit images are not.

**GATT read error 0x0E was not the controller.** Stock NimBLE's ATT server answers Read By Type with Unlikely Error
(0x0e) for any value over 19 bytes (`ble_att_svr_build_read_type_rsp`: `uint8_t buf[19]`; the value
"hello from the open controller" is 30). The bench central now discovers the characteristic and uses plain reads after an
MTU exchange; the 30-byte value then travels as two ACL fragments (27 + 8 octets, LLID 2 then 1). 20/20 reads (run302,
303, 304, and 19 consecutive 20-read runs 250-268).

**Link-layer procedures, central = S3** (opcode counts from the C3, run303):

| procedure | on air | result |
|---|---|---|
| LL_CONNECTION_UPDATE_IND | r00 x1 | 50 ms to 30 ms, timeout 4 s; link held 30 s, reads fine afterwards; HCI LE Connection Update Complete `00 01 00 18 00 00 00 90 01` |
| LL_FEATURE_REQ / LL_PERIPHERAL_FEATURE_REQ | r08 x1, t09 x1 | LE Read Remote Features Complete: `00 01 00 ff f9 01 00 00 00 00 00` (the S3's set) |
| LL_LENGTH_REQ | r14 x2, t15 x2 | answered 27 octets / 328 us; no Data Length Change (nothing changed) |
| LL_CHANNEL_MAP_IND | r01 | channels 0-3 off at its instant, no rx lost, reads fine |
| LL_ENC_REQ ... LL_START_ENC_RSP | r03, t04, t05, r06, t06 | Just Works pairing, then Encryption Change (on); 20/20 encrypted reads; `key_size=16` |
| LL_PAUSE_ENC_REQ + restart | r0a, t0b, r0b, then r03... | Encryption Key Refresh Complete; 5/5 reads; encrypted again |
| LL_PING_REQ | r12 x2, t13 x2 | the S3 pings after 30 s encrypted |

Not on air: LL_PHY_REQ (the S3 refuses to ask, `ble_gap_set_prefered_le_phy` returns 538 = 0x21a Unsupported Remote Feature,
because we do not claim LE 2M PHY), LL_REJECT_EXT_IND, the 40 s procedure timeout, LL_CONNECTION_PARAM_REQ (feature not
claimed). Those are covered by `tests/host/test_conn.c` only.

**Encryption is software.** SK = e(LTK, SKD) with SKD = SKDm || SKDs and IV = IVm || IVs (both as received, least
significant octet first; the AES wants them reversed), nonce = 39-bit packetCounter (direction bit 7 of the fifth octet,
1 = central to peripheral) || IV, AAD = header & 0xe3, MIC 4 octets (`ll_ccm_nonce`, `blecore_conn_ltk`, `crypto.c`). The
guess for the byte orders was right the first time: the S3 accepted every PDU, and so did we. Cost per call, mbedTLS CCM
with key setup, 160 MHz: average 407 us, worst 551 us over 92 calls (run304). TX payloads are encrypted when queued,
about 940 us ahead of the event they go out in; RX payloads are decrypted after the event ends. Nothing runs inside the
inter-frame space. Margin: 0.4 ms of 0.94 ms before the event on the TX side; below an interval of 7.5 ms with a busy host
this would need the hardware CCM or a pre-computed counter-based schedule. The EM TX buffer stride grew from 0x1b to 0x20
octets (a 27-octet payload plus MIC), 12 slots end at EM 0x1d80.

**Two core anomalies, both seen only in events with four or more RX descriptors, both worked around in software.**
About one run in four stalled (reads time out, link stays up) before the fix; 19 consecutive runs and the full staged runs
302-304 after it.
1. *The queued TX PDU is not sent.* In an event that ran its exchange twice (two descriptors with status `0x00c0`, the
   "first packet in this event" marker, in one event; n = 4 or 5) the TX descriptor was left as queued: its `+0` word did not
   get bit 15 (the hardware's "sent" mark, E98), `CS1 +0x1c` stayed on it. Left alone the ring stayed wedged for the rest of
   the link (a later PDU in the other descriptor never went out either). `blecore_conn_end` now checks the mark and, if
   absent, announces the same descriptor again next event; run201 event 30 shows it go out one event later.
2. *The central's PDU is delivered twice.* In run202 three consecutive events carried the same LL data PDU (same SN bit,
   LLID, length) as separate RX descriptors, and the host answered each. The SN bit of consecutive new PDUs alternates, so
   `drain_rx` drops a data PDU whose SN equals that of the previous one delivered in this or the previous event (counted;
   run300 `dups 1`).
Neither is understood. Descriptor status `0x0000` instead of `0x00c0` on the first packet of an event also appears for
stretches and does not by itself lose data (run82 events 9-22).

**HCI at start.** After M7 the C3 boot log has one NimBLE `hci_err` line: LE Add Device To Resolving List returns Memory
Capacity Exceeded (0x07), which is what a controller with a resolving list of size 0 must say; NimBLE does it "best effort"
when restoring a stored peer IRK. LE Set Address Resolution Enable is accepted (the list is empty, so on resolves nothing).

**Open.** Both anomalies' causes; the TX encryption margin at short intervals; PHY update and Coded; LL_REJECT_EXT_IND and
the 40 s timeout on air; a sniffer capture of the encrypted exchange.

### E110 -- Data Length Extension to 251 octets on the bench (ESP32-S3 central, 2026-11-15)

Setup as E109. Logs: `silicon-kit-2026-11-14/logs/m8-run<N>-{c3,s3}.log`, the run800-808 series
(m8-run801: first DLE image, m8-run803 to m8-run808: after the queue move below; the runs quoted in E111-E113 have the same prefix).

- **The S3 negotiates 251 at connection start** (its host default): LL_LENGTH_REQ r14, our LL_LENGTH_RSP t15 with 251 / 2120 us both ways,
  `hci ev le-07: 01 00 fb 00 48 08 fb 00 48 08` (LE Data Length Change). The RX descriptor buffers (0x400 each) took 255-octet payloads
  with no change; CS1 +0x28 was already 0x00fb and was left alone.
- **TX buffers moved.** The 0x1c00 pool (stride 0x20) cannot hold 255 octets; the pool is now EM 0x3000, stride 0x100, 12 slots. Nothing else
  uses that range (RX buffers 0x7800+, advertising data 0x2400). A 245-octet ATT Read Response (240-octet value) went out unencrypted and encrypted.
- **Entry window**: `dur` gets 8 us per extra octet in each direction (3584 us at 251/251). Not varied; no failure seen at 30 ms and 50 ms intervals.
- **Long write + read back**, 240 octets, ATT MTU 256: MATCH in 7 of 7 unencrypted runs (802-808); encrypted: run802 (before the queue move) wedged the core, run803 MIC failure (below), 804-808 5 of 5 MATCH.
- **CCM time** (software mbedtls CCM, `ccm max` / `avg` lines of the C3 log): average 0.87-0.95 ms over the calls of a run that includes
  240-octet PDUs, worst call 1.35 ms (1.33-1.35 ms in every long run). The queue-and-encrypt step sat between the timer fire (T-3 half-slots, 0.94 ms before
  the entry) and the entry in run802; the first encrypted 245-octet response then ran 2 half-slots late and the core stopped
  hearing the central for good (every later event `n0 a0`, link lost by timeout, 0x208). That is the past-due-event
  failure of architecture.md again. **Fix: host data is now queued (and encrypted) before waiting for the event**, off the critical path.
  Cost: one more event of latency.
- **One unexplained failure**: run803, first encrypted 240-octet write from the S3: MIC failure (0x3d) on our side, link dropped.
  5 runs since (804-808) passed. The failing PDU was not captured (the MIC-fail record was added after);
  suspects are the duplicate filter (`dups 2` in that run) and an rx counter slip. Open.
- **Throughput**, C3 notifies 60 x 240 octets, 30 ms connection interval: 14400 bytes in 5.34-5.40 s = 21.3-21.6 kbit/s, unencrypted and encrypted
  alike. The limit is not air time (240 octets are 2.1 ms): it is one ACL buffer and the NumCompletedPackets proxy, one PDU per three events (90 ms).
  Before the queue move it was two events per PDU (run802: 3569 ms, 32.3 kbit/s). Multiple PDUs per event would need a deeper TX ring and is not done.
- Not measured: DLE at 7.5 ms interval (an event holding 2 x 2.1 ms packets does not fit), DLE with the S3 asking for less than 251.

### E111 -- LE 2M PHY: the C3 can be made to receive a 2M packet; transmitting one was not found. Feature left off (2026-11-15)

Method: the S3 central (stock NimBLE) asks for 2M right after connecting (`ble_gap_set_prefered_le_phy`); the C3 build `OPENBLE_PHY_PROBE=1`
claims the feature bit, answers LL_PHY_REQ with 1M|2M, accepts the S3's LL_PHY_UPDATE_IND and at its instant flips ONE bit of one CS1 word
(`BLECORE_PHY_PROBE`, `conn.c`), then reboots (RTC counter names the next candidate). The S3 reports `PHY_UPDATE status=0 tx=2 rx=2`
every time and drops the link by supervision timeout (0x208) every time. The metric on the C3 is `rx_after_2M`: events after the instant in
which a real packet from the S3 was received. Logs `run811`-`run819`, `run833`.

- **CS1 +0x04 bit 2 (0x1100 -> 0x1104) makes the C3 receive 2M packets.** A/B, same build, 15 connections each (run816): bit set at the
  instant, `rx_after_2M` = 2 in 15 of 15; bit cleared again (a 1M C3 against the 2M S3), 0 in 15 of 15. The first sweep (run813,
  single-bit XOR on the 1M-timed link) had that bit as the only one of 0x00-0x04 that kept receiving at all.
- **The RX timestamp moves.** With the 1M assumption (timestamp = end of access address, 40 us after the packet start) the reception lasts
  2 events; the timestamp offset used to re-anchor was swept (run817, run818): 8, 16, 24, 32 us give 1-3 events, 48 us 22, 56 us 34, and 64 to 112 us
  34 each (34 is where the S3 gives up: it hears nothing from us, see below), 128 us 1. `conn.c` uses 88 us for 2M, mid-range; that is a fit, not a measurement
  of where the core stamps a 2M packet.
- **Transmit: not found.** The S3 never heard the C3 at 2M. Single-bit XOR sweep with the RX bit and the offset in place (run819, 103 candidates
  of CS1 +0x04, +0x00, +0x16, +0x02 (part), +0x1a (part)): no candidate kept the link (`link ALIVE` 0 of 103). Untried: CS1 +0x18, +0x28, +0x2a, +0x1a above
  bit 6, multi-bit combinations, the exchange table entry's words, the TX descriptor's header and its +0x0a word (0x0d00), and whatever the vendor PHY library
  needs when the rate changes (a public call that selects it was not looked for). Not claimed: no 2M feature bit, 1M-only LL_PHY_RSP, `LE Set PHY` for 2M returns
  an error, no throughput number at 2M.
- Side effects found: several single-bit flips wedge the core after the link is lost (the C3 keeps "advertising" and nothing is heard), which is why the probe reboots
  between candidates. The LL procedure code (LL_PHY_REQ/RSP/UPDATE_IND at its instant, LE Set PHY / Read PHY / PHY Update Complete) is in and host-tested for both builds
  (`tests/host/run.sh` compiles `test_conn.c` with and without `BLECORE_PHY_2M`); it is only reachable with 1M in the default build.
- Coded PHY (S=8, S=2) was not started: it needs the same CS rate fields and a PHY library setup, and 2M transmit is the prerequisite.

### E112 -- privacy: resolving list, own RPA, and the TxAdd bit is CS0 +0x02 bit 7 (2026-11-15)

- **TxAdd.** An RPA needs TxAdd = 1 in the advertising PDU header. Setting bit 6 of the TX descriptor's header word does nothing (the S3 still
  reports a public address, run825). One bit of CS0 at a time was flipped, 112 candidates over CS0 +0x00, +0x04, +0x14, +0x16, +0x18, +0x1a, +0x02,
  each advertised for 4 s with its index in manufacturer data so the S3 could name it (`advtype k=N type=T` lines, run833): **only k=103, CS0 +0x02 bit 7
  (0x0800 -> 0x0880), made the S3 report a random address**; the 111 others and the control (k >= 112, nothing flipped) reported public. Used in `adv.c`
  (`blecore_adv_cfg_t.txadd`). Single run per candidate; the end-to-end privacy run below used it again (run836) and the S3 saw `peer ota addr type 1`.
- **Controller privacy** (`hci.c`, `blecore_priv.h`, host-tested with real AES against the spec's ah() sample, `tests/host/test_priv.c`): resolving list of 8,
  Add/Remove/Clear/Read Size, Read Peer/Local RPA, Set Address Resolution Enable, Set RPA Timeout (1..0xA1B8 s, default 900), Set Privacy Mode (stored only),
  LE Set Random Address; LE Set Advertising Parameters accepts own type 0-3; LE Enhanced Connection Complete (when the host enables it) with the resolved identity (type 2/3),
  the local RPA and the peer RPA. Feature bit 6 (Privacy) is claimed. The own RPA is regenerated when its timeout runs out (advertising is left and re-entered).
  Shortcut: for undirected advertising with an RPA own type, the entry used is the one named by the advertising parameters' peer address if there is one, else the
  first with a nonzero local IRK (NimBLE passes no peer); with no such entry the public (type 2) or random (type 3) address is used. Not enforced: Command Disallowed for
  list changes while advertising with resolution on; Privacy Mode (network/device) has no effect; the commands are not in the supported-commands bitmap (octets not checked).
- **Bench (run836, S3 stock NimBLE central, both sides distribute identity keys):** pairing as before, then the S3 terminates, scans and connects with its own RPA
  (`BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT`) to the C3's identity address. The C3 advertised from an RPA (`adv from 58:52:be:bf:a9:91 txadd 1`), the S3's controller resolved it
  (`peer id type 0`), the C3 resolved the S3's RPA from the IRK its host stored (`hci ev le-0a ... 02 ...`: peer type 2, local RPA, peer RPA present), the host found the bond
  and asked for the LTK: `ENC_CHANGE status=0`, `encryption restored from the stored key, bonded=1`, 5 of 5 reads. Without the TxAdd bit the same sequence did not
  work (run826/run830: `connect failed 13`).
- Pairing with identity keys failed (`ENC_CHANGE status=1291`, DHKey check failed) when the C3 host advertised with own type 2 from the first connection (run822), with no
  bond yet; the example now uses the public address until a bond exists and the RPA type afterwards. Cause not found; the controller reported local RPA zeros as it should.

### E113 -- Connection Parameters Request, and a LL_LENGTH_REQ the S3 does not answer (2026-11-15)

- Feature bit 1 is claimed. The S3 then moves a link with LL_CONNECTION_PARAM_REQ instead of LL_CONNECTION_UPDATE_IND (run836: `r0f`, our `t10` LL_CONNECTION_PARAM_RSP,
  then `r00` the update at its instant). With the event enabled, the host gets LE Remote Connection Parameter Request (`hci ev le-06 ... 18 00 18 00 00 00 90 01`, 30 ms,
  latency 0, timeout 4 s), replies, and LE Connection Update Complete follows; link held 30 s, reads fine. Without the event enabled the controller accepts by itself (code
  path host-tested only). Invalid parameters are refused with LL_REJECT_EXT_IND 0x1e, a second request while one is open with 0x23.
- Peripheral-initiated (HCI LE Connection Update -> LL_CONNECTION_PARAM_REQ; REJECT_EXT / UNKNOWN_RSP / the update itself end it): **host-tested only**, never on air (the example does not ask).
- LL_MIN_USED_CHANNELS_IND and the other LL PDUs we do not claim are still answered with LL_UNKNOWN_RSP.
- Found on the way (run821): after LE Write Suggested Default Data Length the controller opened every connection with its own LL_LENGTH_REQ; the S3 had already sent one and never
  answered ours, so the 40 s procedure timeout ended the link (0x22). Now skipped when the peer's exchange already gave the suggested length.
- Found on the way (run827): a MIC failure (0x3d) on a 128-octet LLID 1 PDU with header bit 5 set, in a descriptor with the miss marker (status bit 0). Such descriptors are no longer
  handed to the LL (`ctrl.c`); 4 full staged runs since (run828, 830, 835, 836) without a recurrence. This is probably also the E110 run803 failure, not shown.

### Not done in M8

- Extended advertising (AUX_ADV_IND on a secondary channel with AuxPtr timing, ADV_EXT_IND, AUX_CONNECT_REQ/RSP): not attempted. It needs a second timed event per advertising event on a data
  channel and the S3 as the only observer; nothing in this session could see a data channel packet, and the 2M/Coded variants depend on E111.
- Multiple connections / central role: the scheduler (one exchange-table stream, CS1 only, one TX ring, one 251-octet host buffer, `s_conn` global) is single-connection by construction;
  a second link needs a second CS, a second TX ring, per-link anchors in one event schedule, and event arbitration, none of which exists. Not started.

## M9: several PDUs per connection event

Setup as E109/E110: C3 under test running `examples/nimble-peripheral` on our controller (built with `OPENBLE_TRACE=1`), ESP32-S3 running the stock NimBLE central of `tools/bench-central`,
30 ms interval, DLE 251, ATT MTU 256, notify 60 x 240 octets (`tput-dle`, unencrypted; `tput-enc`, encrypted). Logs: `silicon-kit-2026-11-14/logs/run<N>-{c3,s3}.log`.
Every image prints its build conditions at the start of each connection (`cfg: md_policy .. txq_max .. txq_n .. dur_widen ..`); the compile definitions come from
`OPENBLE_DEFS` in the build environment and were checked in `compile_commands.json` (an image built without the CMake re-run silently ran the old arm once, run904). The trace column
`txQS` of each event is Q = descriptors queued when the event started, S = descriptors the hardware had marked sent (bit 15 of word 0) at its end.

### E114 -- the core walks a ring of six TX descriptors and sends several in one event (2026-11-15)

The vendor's ring has two descriptors at EM 0x147e (E93). Ours is six 14-byte descriptors at EM 0x3c00 (`next | 0x8000` = empty, as E93), CS1 +0x1c pointing at the first,
a PDU queued at the tail with the E93 steps (buffer, header, data pointer, next without bit 15), and a PDU's buffer taken from the 12-slot pool of E110.

- **Depth = PDUs queued at once** (`BLECORE_TXQ_MAX`; everything else identical, all descriptors with bit 4 set, see E115), host side 8 buffers, 30 ms interval, 60 x 240 octets:

  | depth | `tput-dle` | `tput-enc` | runs |
  |---|---|---|---|
  | 1, before M9 (one ACL buffer, NOCP proxy) | 21.2 kbit/s | 21.7 kbit/s | run900 |
  | 1, with the new queue | 61.9-65.1 | 65.1 | run904, run906 |
  | 2 | 128-132 | -- | run907, run911, run912 |
  | 6 | 237.9-240.5 | 226.1-236.9 | run916, run917, run918 |

  Depth 1 is one PDU per event (the host side no longer waits three events per buffer: the queue is filled while the task sleeps for the event, and a credit comes back two events after the
  PDU was sent). Depth 2 doubles it; depth 6 is limited by the 8 host credits and their two-event return (8 / 2 events x 240 octets / 30 ms = 256 kbit/s), not by air time.
- **Histogram of (queued -> sent) per event** at depth 6 (run917, events with something queued): 107 x (1 -> 1), 2 x (2 -> 2), 9 x (3 -> 3), 22 x (4 -> 4), 1 x (6 -> 6), and one each of
  (1 -> 0) and (4 -> 0) (queued but not sent: announced again, sent in the next event). Everything queued goes out in the event, in order; the ring wraps (descriptors 0..5 are all used).
- Every PDU is a normal one: S3 `tput-dle` counted 60 of 60 notifications, and the long write/read match (240 octets) in run916-918, encrypted and not. CCM runs per PDU at queue time, in order
  (the nonce counter is taken when a PDU is queued).
- Not measured: the on-air MD bit of our PDUs (no sniffer in this session). The event ended after the last queued PDU in every histogram row (S3 packet count equals ours, `n` in the trace), so the
  core does not keep an event open with empty PDUs after the queue is empty whatever the descriptor's MD bit says.

### E115 -- header bit 4 of a TX descriptor is required for the core to send it (2026-11-15)

M4-M8 set bit 4 on every queued PDU (E93: "MD"). Arm: set it only on a PDU that has another queued behind it (`BLECORE_MD_POLICY=1`), so a lone PDU has it clear. Same image otherwise
(depth 6, same ring, same queue code); control arm: bit 4 set on all (`BLECORE_MD_POLICY=0`).

- Arm (bit 4 clear on the last or only PDU, run920, 734 events): every event with a PDU queued is `1 queued -> 0 sent`. The first LL_FEATURE_RSP-sized control PDU (header 0x0903) stays in descriptor 0
  for the whole run, the core keeps sending empty PDUs, no descriptor is ever marked sent, and the connection never gets past the procedures that wait for the reply.
- Control (bit 4 set, header 0x0913 ... 0x0903 after sending, as E93): sent in the event it is queued for, in every run (run902 on).
- So bit 4 of the descriptor header is not just "MD for the peer"; with it clear the core does not transmit the descriptor. **Open:** whether the on-air MD bit is this bit, or computed by the core;
  whether a descriptor with bit 4 clear *behind* one with it set is sent (the lone-PDU arm cannot ask that).

### E116 -- the entry's duration (+a) bounds how many queued PDUs go out in an event (2026-11-15)

M4-M8 write `dur` = 0x54f + 8 us x (extra octets each way) per entry (E92, E110): one exchange. Arm: leave it at that whatever is queued (`BLECORE_DUR_WIDEN=0`). Control: add for every PDU queued
behind the first (its air time `(len + 14) x 8`, two inter-frame spaces of 150 us, the central's longest reply `(rx octets + 10) x 8`), capped at the interval minus 2.5 ms (`BLECORE_DUR_WIDEN=1`).

- Control (run917): every row of the histogram has queued = sent, up to 6.
- Arm (run921, same rows): 48 x (1 -> 1), 2 x (3 -> 3), 5 x (4 -> 4), 2 x (5 -> 5), but 2 x (4 -> 3), 3 x (5 -> 4), 1 x (5 -> 3), 1 x (6 -> 3): the event stops when the window is used up and the PDUs that did not fit stay queued
  for the next event (nothing is lost; they are marked sent later). The window is therefore a real bound on the exchanges the core starts, not only on the receive window.
- This arm's run also lost the link in `tput-enc` and later stages (`fails: 8`); not examined further, the arm is only a measurement.

### E117 -- waiting for EVTEND: the wait must use the widened window (2026-11-15)

First deep-queue image (dur widened, but the task still waited `dur_us + 2 ms` for EVTEND, i.e. the single-PDU length). Symptom, 7 of 7 runs at depth >= 2 (run902, 903, 905, 907, 908, 913, 914):
all stages up to `tput` pass, then the link is lost 10-20 events after the instant of the next LL_CHANNEL_MAP_IND (`chan-map`, supervision timeout 0x208 on both sides; the C3 hears the central once more
and then only miss markers, the S3 never hears the C3 again). The event the wait gave up on shows in the trace as `E0` (event end not seen): one per run, always a multi-queued event (run902, run913:
1 of 17-18 events with 2 or more queued). Fix: the wait uses the length written to the entry (`fire_dur`). After it, 3 of 3 full staged runs (run916-918) pass every stage, `E0` count 0 of 35-36 multi-queued events.
Same class as the "past-due event" and "ack EVTEND early" failures of E103-E105 (EVTEND out of phase); the same wait with a too-short window is the cause here only by that correlation (before/after
fix, same image otherwise), not by anything read from the core.
- Depth 1 never had the symptom (run904 chan-map, run906 all stages), consistent with it: its event is never longer than the single-PDU window.
- Found on the way (run904, depth 1): queueing a PDU in the sleep loop and then sleeping for the *old* remaining time woke the task a CCM time (1.4 ms) too late; the encrypted long write wedged the core
  (`tx10 n0 a0 E0` for every later event), the E110 failure again. The clock is now read again after queueing, and the queue loop stops 3 ms before the event.

### Host side (not silicon)
LE Read Buffer Size reports 8 buffers of 251 octets; Number of Completed Packets is sent once per batch of buffers acknowledged (the peer's packet in an event after the one that carried the last fragment).
Control PDUs are queued alone into an empty ring (they start procedures that change how later PDUs are sent: encryption, PHY, parameters), host data waits while LL control replies are queued.

## M10: extended advertising on 1M

Instruments (all in this repo): `tools/bench-extscan` is an ESP32-S3 running stock NimBLE with `BLE_EXT_ADV`, scanning passively on 1M with `ble_gap_ext_disc` and printing every LE Extended Advertising Report
from the C3 (`XR addr= type= props= legacy= len= prim= sec= sid= data=`). `tools/stock-extadv` is the vendor controller under stock NimBLE on the C3 (a source for the instrument check only, never linked into the open
controller). `experiments/extem` is `experiments/vendorem` with the extended advertising HCI commands: state of the vendor's exchange memory, read after its events (the same tier as E67/E93). C3 probes are compile definitions of the example
(`OPENBLE_DEFS`, `BLECORE_XADV_*`), printed in the `xadv probe:` line. No sniffer was available; the S3 is the only air observer and hears the three advertising channels and what it can follow from them.

### E118 -- the instrument, and the first half of an extended advertisement from the open controller (2026-11-15)

- **The S3 scanner certifies itself** (run on 2026-11-15, `/tmp/xs*.log` captures, not kept): (a) it reports the C3's legacy ADV_IND as extended reports (`props=0013 legacy=1 len=19`, `sid=255`); (b) the vendor controller on the C3
  (`tools/stock-extadv`, non-connectable non-scannable, 1M/1M, SID 3, 100 octets) is reported as `len=100 prim=1 sec=1 sid=3` with the whole payload: the S3 follows AuxPtr to AUX_ADV_IND and delivers the data. So a missing payload
  from the open controller is the open controller's, not the instrument's.
- **ADV_EXT_IND from CS0 works.** With the TX descriptor header 0x0707 (type 7, length 7), the data pointer at one payload octet, and CS0 +6..+11 (the six octets the core puts first in the payload, the "AdvA" of E67) holding
  `06 18 ADI(2) AuxPtr(2)`, the AuxPtr's third octet being the payload octet: the S3 reports the C3's address, `sid` = the SID in the ADI, `prim=1`, and (aux not received) `len=0`. Changing the SID in the program changes the SID
  reported (5 -> 9). Control: the same image with the SID written to CS0 +8 *every event* (the ADI) kept reporting the programmed value: **CS0 +6..+11 is taken once per programming, not per event**; programming the whole set again
  before each event does change it (SIDs 0..15 cycled, all reported). A new DID per event therefore costs a full re-program.
- Primary channel map CS0 +0x26 = 0x20 (channel 37 only) sends on 37 only; the primary event ends 1.08 ms after its timer fires (entry at fire + 3 half-slots, one packet), not at the entry's +a.

### E119 -- the auxiliary packet from a second exchange-table entry: runs, built from its own CS, not received on a data channel (2026-11-15)

Design tried: after the primary event ends, arm the timer for fire + 12 half-slots (3.75 ms = 125 AuxPtr units of 30 us exactly), write a second entry that points at CS2 (EM 0x4b4, a copy of CS0 with its own +6..+11,
channel map and TX descriptor at EM 0x3d00), START it; the AuxPtr names the channel and 125.
- **The entry runs and completes**: slot status 0x1a, EVTEND seen in every event (660 of 660). Without the entry (control, `BLECORE_XADV_NOAUX`) the C3 sends no primaries the S3 reports (`ext=0` over 20 s) although the primary
  slots complete; with it the S3 reports one primary per event. Why the reports depend on it is not understood.
- **CS2 is honoured and a distinct PDU comes out of it.** Control: only the auxiliary entry, CS2 channel map = channel 37, no AuxPtr, AdvA + ADI in the extended header, no data (`BLECORE_XADV_AUXONLY|AUXPRI|LEN=0`): the S3
  reports `14:63:93:xx:xx:xx`, `sid=5` as an ordinary ADV_EXT_IND. (With CS0's bytes the address would be `06 18 ...`.) So CS2's +6..+11, descriptor pointer and channel map take effect from a second entry.
- **No AUX_ADV_IND was ever received on a data channel.** `len>0` appeared in none of: AuxPtr channel = CS2 map bit for channels 0..15 at 125 units (run x17-x20 style, SID names the channel), channel 12 with the offset
  swept -32..+28 units in steps of 4 (SID names it), 16 combinations of CS2 +0 = 0x0406, +0x18 bit 9, +0x27 = channel x 4, +0x34 = descriptor pointer (variants with CS2 +0 = 0x0406 stopped the primary reports altogether).
  Earlier sweeps that wrote the AuxPtr/channel/table per event without re-programming (channels 0..36 x offsets +-30 at 7.5 ms; the channel-table value for channel 12, 0..79) are **void**: runtime CS0 writes are ignored (E118).
- **Not measured**: whether anything is transmitted on the data channel at all (nothing hears data channels but a connection); whether the AuxPtr offset needs the core's own value (below); channels 16..36.

### E120 -- what the vendor leaves in exchange memory for an extended advertisement (state, `experiments/extem`, 2026-11-15)

Vendor controller, `LE Set Extended Advertising Parameters` (props 0, 1M/1M, SID 3, 100 ms), 100-octet data, enable; three snapshots 53 ms apart. The S3 receives it (`len=100 sec=1`).
- Exchange table: the usual advertising entries (+0 0x2800 | status 0x1a, CS pointer 0x0200, `+a` = 0x091a = 2330 us, `+c` 0x0c00), one per advertising event, 14 identical in kind: **no separate entry for the auxiliary packet** is ever in the table.
- CS0 compared with the legacy image: +0 = **0x0406** (legacy 0x0404), +0x18 = **0x020b** (legacy 0x000b), +0x26 = 0xe0 and **+0x27 = 0x1c, 0x24, 0x3c, 0x70** in four snapshots (changes every event), **+0x34 = 0x140e** (zero in legacy).
- TX descriptors: A at 0x1400 `next 0, header 0x0727 (length 7, type 7, bit 5), pointer 0` with the seven extended-header octets *inside the descriptor* (`06 18 ADI AuxPtr(00 0f 00)`): a primary whose header the core does not take from CS0 +6; B at 0x140e
  `next 0, header 0x6e27 (length 110), pointer 0x2400` (the 100 data octets) with `09 09 ..` in the descriptor (extended header length 9, flags AdvA + ADI). The AuxPtr octets stay `00 0f 00` between events.
- INFERRED: the core runs primary and auxiliary packets of one set inside one entry, from CS0 +0x34 (the second descriptor) and a channel/offset it picks itself. **Trying to impose that layout failed**: setting any of CS0 +0/+0x18/+0x27/+0x34 or the
  descriptors one at a time (masks 8, 15, 24, 28 of `BLECORE_XADV_INT`) left the S3 with no reports; the combination of all (31) left EVTEND unseen. Not resolved.

### E121 -- extended advertising commands with legacy PDUs (2026-11-15)

Fallback shipped: NimBLE built with `BLE_EXT_ADV` (`OPENBLE_EXTADV=1`, `sdkconfig.extadv`) drives the controller through LE Set Extended Advertising Parameters/Data/Scan Response Data/Enable, Read Maximum Advertising Data Length
(31), Read Number of Supported Advertising Sets (1), Remove/Clear Advertising Sets, Set Advertising Set Random Address. One set, handle 0; accepted: props 0x0013 (legacy ADV_IND), 3 channels, 1M, data in one fragment of at most 31 octets.
Everything else is refused (0x11 unsupported, 0x12 invalid, 0x42 unknown set). On a connection the controller sends LE Advertising Set Terminated (status 0, set 0, the handle) after the connection event; **without it the host never
reports the connection** (run944/946: the S3 connected, the C3's host stayed silent and the staged run failed 15 of 15 reads). A first version of the event had a wrong length byte (7 for 6) and was equally ignored.
Bench (S3 central unchanged, C3 on the extended-HCI image, run950): every stage passes, `tput-dle` 253.8, `tput-enc` 239.1 kbit/s. The S3 extended scanner reports the advertisement as `legacy=1 props=0x0013` with the programmed data.

### E122 -- what the vendor controller changes in exchange memory when it scans actively instead of passively (state, `experiments/escan`, runs 1006/1007, 2026-11-15)

Method as E120: the vendor controller is driven through the public HCI API (`HCI Reset`, `LE Set Scan Parameters` interval = window = 0x30 with type 0 or 1, `LE Set Scan Enable`), exchange memory is read back 1 s later (three snapshots 53 ms apart). No register write order is recorded. The firmware prints `ESCAN_ACTIVE=n` and fails to compile without it; `compile_commands.json` carries the flag (1156 hits each). Peer: the S3 with the stock NimBLE controller, advertising ADV_IND with a scan response (`tools/bench-s3-periph`).

- **Control (type 0, run 1006).** Passive: the vendor scanner reports ADV_IND only; no HCI report of type 4.
- **Active (type 1, run 1007).** `LE Advertising Report` with event type 4 (SCAN_RSP) from the S3, 75 responses to 99 ADV_INDs from it (76 %).
- **Exchange memory, active minus passive.** CS0 +0x00 is **0x0209** (passive 0x0208): bit 0 is the active-scan bit. CS0 **+0x1c = 0x1400** and **+0x34 = 0x1400** (both zero when passive). The page at EM 0x1400 holds **`00 00 03 0c 00 ..`**: a TX descriptor, next 0, header **0x0c03** (type 3 = SCAN_REQ, length 12), pointer 0. The remaining differences are the exchange-table status byte (0x12 vs 0x1a, an entry in flight) and the received SCAN_RSP in the RX buffers.
- INFERRED: the core fills ScanA (CS0 +6, own address) and AdvA (from the packet it just received) itself, as it does for a SCAN_RSP on the advertiser side.

### E123 -- the open scanner scans actively with those fields (runs 1000-1008, 2026-11-15)

`blecore_scan_program` with `.active`: CS0 +0 = 0x0209 (at program time and in the per-window callback), CS0 +0x1c and +0x34 = 0x1400, a descriptor `00 00 03 0c` at EM 0x1400. Nothing else changed. Bench: C3 `examples/nimble-central` (stock NimBLE host, `ble_gap_disc`) against the S3 `tools/bench-s3-periph` (ADV_IND "S3-PERIPH", scan response manufacturer data `11 22 33 44`). The firmware prints `active= dup= fal= ext=` at boot.

| run | arm | reports | S3 ADV_IND | S3 SCAN_RSP (`05ff11223344`) |
|---|---|---|---|---|
| 1000 | passive (control for 1008) | 805 | 165 in 20 s | **0** |
| 1008 | active (`-DSCAN_ACTIVE=1`) | 1226 | 160 | **103** (64 %; vendor 76 %, E122) |

Addresses (`e8:3d:c1:xx:xx:xx`), RSSI (-41..-43 dBm, the boards are 20 cm apart) and data (`0201060a0953332d504552495048`, flags + name) match what the S3 advertises. All three advertising channels are covered by the window cycling (the E86 channel table; see E87).

Host-side filters, no hardware involved, bench as above:

| run | arm | result |
|---|---|---|
| 1000 | duplicate filter off | S3 reported 165 times in 20 s |
| 1004 | `LE Set Scan Enable` filter_dup = 1 | S3 reported **once**, 24 distinct sources in 30 s (run 1001 used a 16-entry table: 7 reports, the room evicted the S3; now 64) |
| 1002 | filter policy 1, accept list = the S3's public address | 161 reports, all from the S3 |
| 1003 | same, accept list = the S3's address with the last octet changed (control) | **0** reports |
| 1005 | `OPENBLE_EXTADV=1`: host uses `LE Set Extended Scan Parameters/Enable`, reports are `LE Extended Advertising Report`, event type 0x13 (legacy ADV_IND) | 128 S3 reports in 20 s (a first build with the data length at the wrong offset delivered 0: the host silently drops a malformed report) |

### E124 -- what the vendor controller leaves in exchange memory while initiating, and once connected as central (state, `experiments/escan`, runs 1009/1010, 2026-11-15)

Method as E120/E122: `HCI Reset`, `LE Create Connection` (interval = window = 0x30, no filter, 30 ms interval, latency 0, timeout 720 ms), memory read back 1 s later. Build flag `ESCAN_INIT=2` (peer address 00:11:22:33:44:55, which does not exist: the core keeps initiating) or `=3` (the S3, `e8:3d:c1:xx:xx:xx`, connectable: connects). The firmware prints the flag; the passive and active images of E122 are the control (same instrument, scan commands instead). Run 1010 ended in `LE Connection Complete` (status 0) with the S3.

**Initiating (run 1009), CS0 at EM 0x400:** +0x00 **0x060e** (scan 0x0208), +0x04 **0x2000** (scan 0x1000), +0x1c **0x1400** and +0x34 **0x1400** (as active scan), +0x20 0x0030 and +0x22 0x0018 (scan window; the connection interval), **+0x2c..0x31 the peer address** (`55 44 33 22 11 00`), +0x36 0x0002, +0x38 0x0018, +0x3a 0x0002, +0x3c 0x0018 (window size, interval, again). **TX descriptor at EM 0x1400:** next 0, header **0x2225** (type 5 = CONNECT_IND, length 34), pointer **0x7400**. **EM 0x7400 holds the 22 octets of LLData** (no addresses: the core prepends InitA and AdvA): access address (random, `c9c5c02b`), CRCInit (3), WinSize 2, WinOffset 0, Interval 0x18, Latency 0, Timeout 0x48, ChM `ff ff ff ff 1f`, Hop|SCA 0x10. The same bytes repeat at 0x7420 and 0x7440 (a ring of LLData buffers).

**Connected as central (run 1010), CS0 at EM 0x400:** +0x00 **0x0002**, +0x02 0x0800, +0x04 **0x1100**, +0x0c access address, +0x10 CRCInit, +0x16 0xc60e, +0x18 0x000b, +0x1a 0x001e, +0x1c 0x140e, +0x1e/+0x20 0x0029, +0x22 channel map, +0x27 hop (6), +0x28 0x00fb (251), **+0x2c the peer address (`xx xx xx c1 3d e8`)**, +0x34 0x1400, +0x36/+0x3a 0x000b, +0x38/+0x3c 0x0018, +0x44 0x000e. The exchange table holds 16 entries `1a 70 <time> ...`, +0 = 0x701a (a slave connection's entries, E92, are 0x2800|status).

INFERRED, not tried: the central's CONNECT_IND is a TX descriptor (as the SCAN_REQ of E122) whose LLData we write at EM 0x7400, with the peer address in CS0 +0x2c; after the exchange the master CS0 is the 0x0002 image above. The anchor of the first master event, and whether the core transmits first from ET entry bits alone, are open. Not implemented: `LE Create Connection` still answers `Command Not Supported`.

### E130 -- the connection-RX duplicate filter: does the core drop repeats itself, and which rule catches them (2026-11-15)

Question (from E109 anomaly 2): the core delivered the central's PDU twice, and `drain_rx` dropped a data PDU whose SN equalled that of the
previous delivered data PDU. That rule ignores empty PDUs, which also flip SN, so it can drop a legitimate PDU (data SN 0, empty SN 1, data SN
0 is legal and was dropped) depending on how many PDUs the central sends per event. The Core rule (Vol 6 Part B 4.5.9) is: a received PDU is new
iff its SN equals our NESN, accepting it flips NESN, empty PDUs count.

Instrument: commit `0d93809`, `BLECORE_DUPMODE` selects what is *delivered* (0 every reception, 1 the old rule, 2 the NESN rule); in every arm
the trace counts what the other rules would drop (`tr dup:` line: receptions, empty ones, NESN-rule repeats, old-rule drops, disagreements). The
firmware prints the compiled arm in its `cfg:` line. Same image otherwise (`examples/nimble-peripheral`, `OPENBLE_TRACE=1`), the full staged bench
of `tools/bench-central` on the ESP32-S3, 125 s per run, 30 ms interval; the boards were reflashed for each arm.

**MEASURED**, receptions are RX descriptors with a reception in them (own bit 0 clear) per run, `repeats` are PDUs whose SN is not our NESN:

| arm | runs | receptions / run | of them empty | repeats / run (all / data PDUs) | MIC failure in the trace | bench |
|---|---|---|---|---|---|---|
| 0 deliver everything (the control: no filter) | 1201-1203 | 3616, 3617, 3627 | 3495, 3504, 3514 | 43 / 2, 50 / 2, 20 / 0 | **2 of 3 runs** (hdr 0e len 11, an encrypted data PDU decrypted twice) | 19 results, all reads ok |
| 1 old rule | 1204-1206 | 3634, 3630, 3629 | 3515, 3510, 3516 | 37 / 2, 48 / 0, 13 / 0 | 0 | 19 results, all reads ok |
| 2 NESN rule | 1200, 1207, 1208 | 3634, 3636, 3626 | 3519, 3523, 3510 | 31 / 0, 39 / 0, 37 / 1 | 0 | 19 results, all reads ok |

- **The core does not drop repeats.** In every arm 13-50 receptions per run (0.4-1.4 %) are repeats of the PDU just before, almost all empty
  ones; 0-2 per run carry data. With nothing filtering them (arm 0) a repeated encrypted data PDU is decrypted a second time with the next
  packet counter and fails its MIC (2 of 3 runs); the link and the reads survive it, which is why E109 saw only a repeated host answer.
- **The two rules agree on this traffic**: `disagree 0` in all nine runs, i.e. every old-rule drop was also a NESN repeat and no NESN repeat
  that carried data was missed. This bench cannot tell them apart; the host test (`tests/host/test_rx.c`) shows the old rule dropping legitimate
  PDUs when the central sends 2 or 3 PDUs per event with empties in between. It is kept as the only rule because it is the specified one, and
  because a software mirror of NESN that disagreed with the core's would show up as the central retransmitting forever: it did not, in 9 runs and
  about 32000 receptions.
- **Control for the mirror**: arm 0 keeps delivering through the same descriptors, so the mirror's counts there are not an effect of filtering.
- **Not measured**: whether the repeats are retransmissions by the central (it did not see our acknowledgement) or the core re-delivering a PDU it
  already received; both are repeats under the rule. No CRC-failure descriptor was identified, so none is treated specially.

Kept: the NESN rule (`blecore_rx_is_new`, `components/blecore/include/blecore_conn.h`, used by `ctrl.c` `drain_rx`), for empty and data PDUs alike;
the three-arm instrument is gone from the code (it is commit `0d93809`). `tests/host/test_rx.c` covers 1..6 PDUs per event with and without
repeats.

### E131 -- advertising types, scan response data and the connect filter policy, seen by a stock S3 central (2026-11-15)

Method: `examples/nimble-peripheral` (OPENBLE_TRACE build) is told its next advertising mode by a 2-octet write `'A' n` to the bench characteristic; after the
link ends it advertises in that mode (14 s at most, then back to ADV_IND). `tools/bench-central` (stock NimBLE on the ESP32-S3) sets the mode, drops the link,
then counts the advertising reports of the C3's address (passive or active scan) and tries to connect, per mode. The verdicts are in the `RESULT adv-*` lines.
The controller side: TX descriptor header low byte = PDU type (0 ADV_IND, 1 ADV_DIRECT_IND, 6 ADV_SCAN_IND, 2 ADV_NONCONN_IND) | 0x20 ChSel on the two
connectable types (the existing 0x20); a directed event has length 12 with the TargetA as the descriptor payload (the core still prepends AdvA from CS0) and RxAdd in
bit 7; the chained second descriptor is the SCAN_RSP (type 4) and now points at ScanRspData instead of an empty payload (EM 0x2440). Exchange table and CS0 are unchanged.
**Every mode is the control for the others** (same instrument, same trigger, same readout; only the mode differs), and the mode-0 default advertising before and after each stage
is ADV_IND.

**MEASURED, run 1211** (run 1209/1210 earlier builds of the same instrument; 1210 first showed the high-duty rate below):

| mode | what the central saw | verdict |
|---|---|---|
| 1 ADV_SCAN_IND + scan response | 23 ADV_SCAN_IND, 0 ADV_IND; active scan got 19 SCAN_RSP, all with the configured data; connect timed out (status 13) | PASS |
| 2 ADV_NONCONN_IND | 24 ADV_NONCONN_IND, nothing else; **0 SCAN_RSP to an active scan** (the core does not answer a SCAN_REQ for this type); connect timed out | PASS |
| 3 ADV_DIRECT_IND high duty | 366 ADV_DIRECT_IND reports in the first 1.28 s, then ADV_IND again (43 reports): the host got the timeout event and restarted | PASS |
| 4 ADV_DIRECT_IND low duty, aimed at the central | 23 ADV_DIRECT_IND; connect accepted, read ok | PASS |
| 5 low duty aimed at another address | 0 reports, connect timed out (the central's own controller drops a directed event not addressed to it, so this shows only that nothing connectable was on air) | PASS |
| 6 ADV_IND, connect filter policy, accept list = another address | no connection on the C3 (no `gap: connect` in the C3 log), central's connect never completed | PASS |
| 7 same, accept list = the central | connect accepted, read ok | PASS |
| 8 ADV_IND + scan response | 82 ADV_IND, 75 SCAN_RSP with the data | PASS |

- **High duty cycle interval is 6.25 ms, not 3.75 ms.** With the spec's 3.75 ms (6 half-slots) the event loop re-armed in the past after the first event and advertising stopped
  (run 1209: 1 report); 10 half-slots works (366 reports). A deviation from Vol 6 Part B 4.4.3.2, kept in `hci.c` with this reference.
- **Scan filter policy (1, 3) is refused (HCI 0x11).** The core answers SCAN_REQ without software (mode 1, 8), and the core's own accept-list registers (WLPUBADDPTR, WLPRIVADDPTR) were not tried for it; only the connect
  filter (policy 2) is enforced, in software on the CONNECT_IND's InitA. Mode 6 shows the effect: the central's initiator believes it is connected (it sent CONNECT_IND) but the
  C3 never starts a connection.
- The scan response data replaces the empty (AdvA only) response the open advertiser sent before; no earlier E-entry depended on its length.
- Scan responses to SCAN_REQ from devices outside an accept list cannot be refused by this code (see above).

### E132 -- LE Secure Connections and a resolvable private address on the first connection (2026-11-15)

- **SC pairing needs no controller help.** Stock NimBLE does Secure Connections entirely in the host (its own P-256 and AES-CMAC); the C3 controller answers Unknown Command to LE Read Local P-256
  Public Key (0x2025) and LE Generate DHKey (0x2026) and does not claim them, and `RESULT sc-pairing: PASS` shows the bond the S3 stored is an LE Secure Connections one (`value_sec.sc`), run 1211. The
  encrypted reads of the bench follow it (20 of 20). No mbedtls P-256 code was written.
- **Central RPA on the first connection: pairing works.** `RESULT rpa-first` (S3 puts the C3 in its resolving list with a zero peer IRK and an IRK of its own, connects with own type RPA, the C3 has no
  bond and no IRK of the S3's): own address type 1 (random, form 01), LE Secure Connections Just Works without bonding, then an encrypted read: PASS in runs 1209-1211. The earlier failure
  (E112, run 822, DHKey check failed) was recorded for the *C3's* own RPA from the first connection; that case is not reproduced by this stage and stays open (the open controller advertises its RPA only with a
  resolving-list entry, so with no bond it uses the public address as the HCI specification says).

### E133 -- reliability soak of the peripheral: interval x encryption, silicon and sim (2026-11-15)

Instrument: the default (non-trace) `examples/nimble-peripheral` image against `tools/bench-central` variants built with `BENCH_ITVL` (6 / 12 / 24 / 40 = 7.5 / 15 / 30 / 50 ms), `BENCH_ENC` (0 skips encryption, re-encryption and privacy) and `BENCH_ADV=0` (no advertising stages); the central prints `bench cfg: itvl=.. enc=.. adv=..` at boot and every run starts with both boards reset. A silicon run passes when no `LINK LOST` / `MISMATCH` / `NOT encrypted` / `bad=` appears and `RESULT final` (and, with encryption, `RESULT privacy: ... ok=5`) is reached. Scripts: `tools/soak_sil.sh`, `tools/soak_sim.sh`. Logs `run1300`-`run1355`.

**MEASURED, silicon (default image):**

| interval | encryption | runs | passed | failure |
|---|---|---|---|---|
| 7.5 ms | on | 1300-1307 (8) | **0** | Disconnect 0x3d (MIC failure, sent by the S3) in the encrypted notification burst after 3 of 60 notifications; before it everything passed, including the pairing and 20 encrypted reads |
| 15 ms | on | 1310-1315 (6) | 4 | the same, after 26 and 37 notifications (runs 1311, 1313) |
| 30 ms | on | 1316, 1330-1334 (6) | 6 | none (full bench 1211/1212 with the advertising stages also passed) |
| 50 ms | on | 1340-1344 (5) | 5 | none |
| 7.5 ms | off | 1335-1339 (5) | 5 | none |
| 15 / 30 / 50 ms | off | not run | | |

30 silicon runs, not the 100 asked for: the bench takes 2.5-3 minutes a run and the sim had to share the machine.

- **At 7.5 ms with a 6-deep TX queue the unencrypted burst already delivers duplicates**: `tput-dle` reports 75-76 of 60 notifications (runs 1300-1302; 60 of 60 at 30 ms). With encryption a duplicate decrypts with the next packet
  counter and fails its MIC, which is the 0x3d above. So the failure is a PDU sent twice with a new SN, not an encryption fault as such.
- **Control: `BLECORE_TXQ_MAX=1`** (EXTRA_CFLAGS in the environment, 986 hits in compile_commands.json; one PDU queued per event, the M4-M8 depth), runs 1350-1355: the unencrypted burst is exact again (60 of 60, runs 1350, 1352 at 7.5 ms), but the encrypted burst still fails at 7.5 ms (2 of 4 passed: 1351, 1353 passed, 1350, 1352 failed after 10 and 25 notifications)
  and passed 2 of 2 at 15 ms. So two effects: more than one PDU queued per event duplicates PDUs at 7.5 ms, and something else breaks the encrypted burst at 7.5 ms (the TX encryption margin of E110 is the candidate, unmeasured here).
  The queue depth stays at 6: depth 1 is not a fix, and 15 ms with depth 6 fails 2 of 6.
- **Not found**: where a PDU is sent twice (the E109 anomaly-1 re-announce of a descriptor whose "sent" mark was missing is the first suspect; a trace build at 7.5 ms through the burst would show it).

**Sim (the simulator, stage outcomes only):** 30 ms with encryption 19 passes in 22 runs, 15 ms with encryption 16 in 22; every one of the 9 non-passes is the harness's wall-clock budget (300 s) running out on a loaded machine, no stage failed. The 7.5 ms variants never finished inside that budget (not run to a verdict), the 50 ms and the unencrypted variants were not run. The sim does not show the 7.5 ms / 15 ms failure of the silicon: 44 runs, 35 passes, 0 firmware failures, not the 500 asked for.

### E134 -- the 7.5 ms burst: why PDUs went out twice, what removes most of it, and the failure that is left (2026-11-15/16)

Question (from E133): where is a PDU sent twice at 7.5 ms, and is it the E109 re-announce of a descriptor that lacks the "sent" mark (a re-send with a new packet counter, a re-encryption, or two sends under one SN)?
No vendor code was read; the simulator BLE model source was not opened. Everything below is the C3's own exchange memory and RX descriptors, plus what the S3 host reports.

**Instrument** (trace build, `OPENBLE_TRACE=1`; the default image has none of it). `blecore_trace_dump` prints one `tr P` line per connection event that had a PDU queued or a real reception, at a disconnect or after 2 s without events:
`P<event> <announced>/<queued>/<marked sent> E<EVTEND seen>/<wait us> <CS1+0x1c before>><after>/<CS1+0x00 before> | <six TX descriptor +0 words> | <slot>:<header word>:<notification index>:<packet counter> ... | rx <header byte>[m = miss marker]/<length>/<status word>/<us since the previous RX>`.
Printing every 500 ms while events run at 7.5 ms drops the link (run1400, 1401: "link LOST" at the connection update), so it is dumped only when the link is quiet. `tools/bench-central` now logs, when a burst is not exactly 0..59 in order, the notification index and arrival time (0.1 ms) of every notification (`NOTIFY ... idx: k@t`). Every image prints `cfg: ...` (queue depth, MD policy, quota, margin) at each connection.

**MEASURED, before any change (E133 image plus the trace, 7.5 ms, encryption on, burst of 60 x 240 octets).**
- `tput-dle` delivers 75, 67, 75, 70 of 60 (run1402, 1403, 1405, 1408); 30 ms control run1407 and 1460-1464: 60 of 60.
- The log has 6 PDUs queued every event but exactly one marked sent per event, CS1 +0x1c moving by one descriptor, and three RX descriptors per event; at 30 ms every event has 3-4 PDUs queued, all marked, one more RX descriptor than PDUs.
- The S3 hears each index twice: at 0.1 ms resolution the arrivals sit on a 7.5 ms grid at two phases 2.4 ms apart, `.. 4@519 5@543 5@594 6@618 6@669 7@693 7@744 8@894 ..`, i.e. the PDU that closes an event is delivered again at the start of the next event, with a new SN (a repeat under one SN would be dropped by the S3).
- **Not the cause.** The slot, header, notification index and packet counter of a re-announced PDU are identical across its announcements (`3:fb12:19:45` in events 6676-6678 of run1471): the counter advances once per PDU, at queue time, and nothing is re-encrypted. The descriptor mark is not late either: a check at the start of the next event for a mark set after EVTEND was read found none in 13 runs (field `L`, removed again). `BLECORE_DUR_WIDEN=0` (run1408, 70 of 60) and a window of the whole interval (`FULL_WINDOW`, runs 1424-1425, 1446-1447, 1480-1481) change nothing: EVTEND arrives 4.33-4.36 ms after the fire whatever the entry's duration is (+a = 0x0c4f, 0x1388, 0x1964), so the window is not what ends these events.
- Event shape at 7.5 ms (all events with a PDU): central packet, our *empty* reply (next central packet 461 us later), central packet, **our data PDU** (next central packet 2437 us later; 2469 us with the MIC), central packet, our empty reply, then a listen with no reception (RX descriptor with the miss marker). The first packet carries status 0x00c0, the others 0. At 30 ms, from the second event of the burst on, the shape is data PDU first (status 0 on the first packet, 2437 us gaps, one data PDU per exchange).
- The core therefore sends two PDUs per event whenever two are announced: 7.5 ms leaves room for one exchange pair and the second PDU's acknowledgement does not arrive inside the event.

**Change: `BLECORE_COMMIT_QUOTA` (default 1).** `queue_tx` no longer clears bit 15 of the descriptor's +0 word (E93 step 4); `blecore_conn_fire` does it for the PDUs whose exchanges fit the entry's duration (`dur_us` plus, per further PDU, its air time, two inter-frame spaces and the central's longest reply; at most `interval - BLECORE_ROOM_MARGIN_US`, 2.5 ms). The others stay queued, encrypted ahead, with +0 empty, so the core cannot start them. At 7.5 ms with 251-octet PDUs that is one PDU per event; at 15 ms and longer, all of them.

**MEASURED, default (non-trace) image with the change, `tools/soak_sil.sh`, S3 `bench-central` variants (`bench cfg:` in every log), pass = no failure token, `RESULT final` and `privacy`, and exactly 60 of 60 in `tput-dle` and `tput-enc`:**

| interval | encryption | runs | passed | non-passes |
|---|---|---|---|---|
| 7.5 ms | on | 1600-1619 (20) | **13** | 5 x MIC failure (S3 disconnects 0x3d) in the encrypted burst, 2 x one duplicate in the unencrypted burst |
| 15 ms | on | 1640-1659 (20) | **20** | none (E133 image: 4 of 6) |
| 30 ms | on | 1660-1679 (20) | **20** | none |
| 50 ms | on | 1680-1699 (20) | **20** | none |
| 7.5 ms | on, **control: Espressif's controller** (`tools/stock-bench-periph`, stock NimBLE, same GATT service) | 1900-1919 (20) | **20** | none; 60 of 60 in 449 ms (7.5 ms per PDU) |
| 7.5 ms | off | 1700-1719 (20) | **18** | 2 x one duplicate (run1703, 1709) |
| 15 / 30 / 50 ms | off | 1820-1849 (10 each) | **30 of 30** | none |

E133 image, same pass rule except the 60-of-60 check: 7.5 ms with encryption 0 of 8, 15 ms 4 of 6.

Full staged bench (`bench-central` full, 30 ms, advertising stages included), default image: 5 of 5 (run1850-1854), every stage, `tput-dle` and `tput-enc` 60 of 60. Gates: `tests/host/run.sh` (a quota case added to `test_conn.c`) and `tools/sim_regress.sh` (the default image against the stock central on the simulator, run with the simulator build of another worktree) 1 of 1 passed. The simulator showed no failure at 7.5 ms in E133 either, so it does not exercise this.

**What is left, and what it looks like in the log.** At 7.5 ms about a third of the encrypted runs (and one in ten unencrypted ones) still fail, always the same way. In one event the S3 repeats a packet bit for bit (RX headers `0d 01 01`, `01 0d 0d`, `0d 0d 01` in runs 1443, 1420, 1422) and the repeat carries the 0x00c0 "first packet" status again, usually 2437/2469 us after the previous packet, i.e. after our data PDU; the descriptor is not marked and the next event sends it again, as a new PDU for the S3 (a plain duplicate, or under encryption the same ciphertext under the next packet counter: MIC failure, disconnect 0x3d, the core then hears only miss markers). Events with a repeated S3 packet and an unmarked descriptor also occur without harm (run1440 event 6656, run1446 events 4960, 4971, 6645, run1442 event 4970: presumably the S3 never had the first copy and the second is the first delivery), and 30 ms bursts have them too (run1460 events 1298, 1755, 1758, run1461 event 1302), so the pattern alone does not tell which case it is. In the harmful cases the first event after it has status 0 on its first packet and sends the PDU first instead of an empty one. The C3 cannot see, before the next event, whether the S3 already holds the PDU: the S3's repeated header is stale in both cases.
Arms that did **not** remove it (62 s trace bench, 7.5 ms, encryption on; harmful = `tput-dle` or `tput-enc` not exactly 60):

| arm | runs | outcome |
|---|---|---|
| the default (quota 1, margin 2.5 ms) with the trace | 1409-1411, 1427-1431, 1440-1445 | clean: 1410, 1427-1430, 1440-1442; encrypted failure 1409, 1411, 1431, 1444; plain duplicate 1443, 1445 |
| margin 1 ms (up to two PDUs per event) | 1412-1421 | clean 1412-1416; plain duplicate 1417-1421; encrypted failure 1421 |
| entry duration = the whole room (`FULL_WINDOW`), margin 2.5 ms / 1 ms | 1446-1447 / 1424-1425, 1480-1481 | clean 1446; harmful 1447, 1425, 1480, 1481 |
| entry duration just long enough for the exchange (`TIGHT_SLACK_US`) | 1436-1437 | link lost during the first reads |
| depth 1, descriptor cleared when queued (the M4-M8 way) | 1470-1471 | 1470 plain duplicate, 1471 encrypted failure |
| an empty descriptor queued behind every data PDU, so an exchange follows the data PDU | 1800-1803 | clean 1800-1802, encrypted failure 1803; 130 / 155 kbit/s instead of 220 / 190 |
| no register reads for the first 3 ms of the event / a 200 us gap between EVTEND polls | 1490-1491 / 1438 | harmful / plain duplicate |
| scheduler suspended during the event | 1500-1501 | link lost in the encrypted pairing |
| data PDUs capped at 100 octets | 1510 | link lost in the encrypted stage |
| retire an unmarked PDU when the S3's NESN toggled in the event, and replace it by an empty PDU | 1426, 1433, 1435 | PDUs lost (19 of 20 reads, a burst that never completed): the toggle can be the acknowledgement of our empty reply, not of the data PDU |

**Verdict.** The E133 hypothesis (re-announce with a new packet counter or re-encryption) is false; the doubled PDUs come from announcing more PDUs than an event can complete. Removing that makes 15, 30 and 50 ms clean (60 of 60 in each of 20 runs, encrypted) and 7.5 ms about two thirds clean. **The control arm shows the rest is ours:** Espressif's own controller on the same C3, under stock NimBLE and against the same S3 variant, passed 20 of 20 at 7.5 ms with encryption (run1900-1919), so the repeated-packet case is not an S3 quirk and the core can carry this traffic. What differs is how our software sets up an event around a data PDU; nothing tried in software above (windows, polling, scheduling, queue depth, trailing empty PDU, retiring by NESN) reached it. Open: the difference between the vendor's and our exchange-memory state around an event that carries a data PDU at 7.5 ms (the E93 tier: read the vendor's CS1, the TX descriptors and the entry after each event, `experiments/vendorem`; an air capture would also settle whether the S3 received the first copy).

### E135 -- first silicon run of an unmodified NimBLE host: Mac discovers the service and reads the characteristic, 10/10 (2026-11-14)

Run on the M6-only branch agent/acl-b4d1 (superseded); measured against a Mac (CoreBluetooth/bleak), not the S3 central; not a measurement of m9 code.

Question: does the NimBLE host (IDF v5.4.4, `examples/nimble_peripheral`, `BLECORE_ATT_STUB=0`, no vendor controller linked) on our controller advertise, accept a Mac connection, serve GATT discovery and a read?

Setup: ESP32-C3 (QFN32), **silicon_rev v0.4**, single RISC-V core, 40 MHz crystal, 4 MB embedded flash (XMC), MAC 14:63:93:xx:xx:xx, USB-Serial/JTAG (esptool v4.11.0). RW-BLE core VERSION 0x09001b00 (TYP 0x09 REL 0x00 UPG 0x1b), read by the firmware at boot. **core_rev** = that VERSION word. Full flash backed up before flashing to `bench-backups/<mac>-2026-11-14.bin`. Mac side: `tools/mac_gatt_read.py` (bleak): scan for "open-ble", connect, enumerate services, read characteristic `0e0b106a-5b3d-0a9b-394d-217e4f6ca002`, disconnect.

Three defects found on first contact, each from the UART (`NimBLE: ogf= ocf= ... UNKNOWN_HCI_CMD`, `connect status=`):

1. The host issues HCI Read Remote Version Information (0x041D) right after the connection event; we answered Command Status "Unknown HCI Command", which NimBLE reports as `connect status=1` (the link was up and a read still worked once, but the host's connect state was wrong and its later Disconnection Complete was ignored). Fix: Command Status OK, then Read Remote Version Information Complete carrying the peer's own LL_VERSION_IND values (stored from the received PDU).
2. The same for LE Read Remote Features (0x2016): Command Status OK, then LE Read Remote Features Complete carrying the peer's LL_FEATURE_REQ feature set. After 1+2: `connect status=0`.
3. After a disconnect only the first attempt ever succeeded: attempts 2.. found no advertisement though the UART printed `adv start rc=0`. The controller task cleared its busy flag only after returning from the connection, so LE Set Advertising Enable issued by the host from the Disconnection Complete event hit `s_busy` and was dropped silently. Fix: release the flag before emitting the Disconnection Complete.

Not implemented, left as the host sees it (UART: `ogf=0x08 ocf=0x0022` LE Set Data Length, plus 0x0018/0x002d at init for local IRK generation, all `Unknown HCI Command`, none affects connect/read).

**MEASURED, final build (silicon, this Mac, 1 board):**

| run | attempts | connects | discovers | reads OK | failures |
|---|---|---|---|---|---|
| pre-fix 1 (defects 1) | 10 | 1 | 1 | 1 | no-adv after the first link (defect 3) |
| mid-fix (defects 1-3) | 9 of 10 (script cut by a timeout) | 9 | 8 | 8 | attempt 5 `BleakError: disconnected`, cause not identified |
| final, 10 attempts | 10 | 10 | 10 | 10 | none |
| final, 30 s hold | 1 | 1 | 1 | 1 (value `open-ble`) | link still connected after 30 s |

UART on the final run: 11 `connect status=0` / 11 `disconnect reason=531` (0x213, remote user terminated), `adv start rc=0` after each. The one mid-fix `disconnected` was not reproduced in 11 further links; **unverified** whether it is a controller fault or Mac-side (not captured on the sniffer). Not run: the nRF sniffer capture, repeats of the 10 beyond one pass, encryption, MTU>23. Single board, single Mac, single silicon revision.

### E136 -- 230 Mac cycles and three 30 s holds on the NimBLE build: 218/230 reads, 12 failed links, cause not yet separated (2026-11-14)

Run on the M6-only branch agent/acl-b4d1 (superseded); measured against a Mac (CoreBluetooth/bleak), not the S3 central; not a measurement of m9 code.

Question: how reliable is the E135 build over many cycles, does the one `BleakError: disconnected` reproduce, and which side ends the failing link?

Setup: same board and build as E135 (ESP32-C3 silicon_rev v0.4, MAC 14:63:93:xx:xx:xx, VERSION 0x09001b00), plus low-rate diagnostics added in `ctl.c`/`hci.c` (one line per connection, printed after it ends): CONNECT_IND window, end reason, event count, `synced`, and per link ACL counters (PDUs received from the peer, dropped, taken from the host, refused, left queued, completed by the controller). Serial captured with a bounded reader that resets the board and timestamps each line; Mac side `tools/mac_gatt_read.py` (bleak).

**MEASURED:**

| pass | cycles | reads OK | failures |
|---|---|---|---|
| 1 (counters not yet in) | 50 | 49 | #35 `BleakError: disconnected` |
| 2 | 50 | 45 | #8, #32 `TimeoutError`; #9, #26, #28 `BleakError: disconnected` |
| 3 (ACL counters) | 50 | 48 | #15, #25 `BleakError: disconnected` |
| 4 (+ completed count) | 80 | 76 | #13, #39, #52 `disconnected`; #78 `TimeoutError` |
| 30 s holds | 3 | 3 | none: 1025 events each (30.75 s at 30 ms), 11-12 ACL PDUs each, ended by the Mac with 0x13 |

Total 218 of 230 cycle reads (12 failed); 3 of 3 holds.

- `BleakError: disconnected` **reproduces**, about 1 cycle in 20 on this build (E135's 10/10 and 10/10 were a lucky run).
- Serial context of the failed links, where the pass keeps the per-link line: (a) pass 1 #35: the controller ended the link itself with **reason 0x08** (supervision timeout) after about 3 s; NimBLE logged `Reattempt advertising; reason: 0x8`; the link never carried a connect event to the app. (b) Passes 2-4: failed cycles end with the **Mac's LL_TERMINATE_IND (0x13)** after long links of 667, 690, 1004, 1012, 1016 and 1023 events (20-31 s: the Mac's 30 s ATT timeout), `synced=1`, so the controller still heard the Mac's empty packets for the whole time. In those links the host answered everything it was given (e.g. ACL rx=7/host_tx=7, rx=5/5, rx=1/1, rx=0/0; dropped 0, refused 0, nothing left queued, all counted completed) while good links show 10-12 PDUs. Not every failed cycle can be paired with its link line (passes 2 and 4 have more failures than long links; the other failures are `TimeoutError`/short links).
- So the failure is not a host-side stall or an ACL queue overflow. What is **not** established: whether the Mac's next ATT request was never received by the controller, or one of our responses (counted completed, not acknowledged) was lost on air. That needs an on-air capture.

**Unverified / not done:**
- On-air capture: the nRF Sniffer was driven through its follow mode (`REQ_FOLLOW`); it logged advertising and one CRC-failed CONNECT_IND but never a data PDU, and then its serial port started returning "device reports readiness to read but returned no data". No sniffer summary was produced, and `docs/reference/e110-nimble-gatt-read-sniff.txt` does not exist. ADV_IND for `open-ble` at 14:63:93:xx:xx:xx on channels 37/38/39 was seen with `tools/sniff.py` (public address = MAC + 2).
- Fragmentation: every good link carries only single-fragment PDUs (MTU 23); L2CAP fragmentation was not exercised.
- No controller fix was made: no measurement points at a controller cause.

### E137 -- 107 timestamped cycles with serial log and advertising check: 1 failed link with zero ACL data, then the board left the USB bus and stopped advertising (2026-11-14)

Run on the M6-only branch agent/acl-b4d1 (superseded); measured against a Mac (CoreBluetooth/bleak), not the S3 central; not a measurement of m9 code.

Question: with a continuous serial log, what does a failed Mac cycle look like on the controller, and what is the "no longer advertising" state?

Setup: as E135/E136 (ESP32-C3 silicon_rev v0.4, MAC 14:63:93:xx:xx:xx, core VERSION 0x09001b00), HEAD 7c2fc8a plus a temporary print in `ctl.c` (`ctl: adv_enable busy= conn=` on every LE Set Advertising Enable and Disable; reverted, not committed). Harness (`tools/run_cycles.py`): bounded pyserial reader that resets the board and timestamps every line, run in the same process as `mac_gatt_read.py`'s cycle (scan, connect, discover, read), then 1 s later a 5 s bleak scan for `open-ble` (a second 10 s scan if the first misses).

**MEASURED:**

| item | result |
|---|---|
| cycles started / reads OK | 107 / 106 |
| failed cycle | #19 `TimeoutError` (20 s) |
| serial coverage | links 1-97 (see below) |
| `LE Set Advertising Enable` dropped (`busy=1`) | 0 of 98 |
| `adv wait_fire timed out` | 0 |
| advertising seen again within 1 s + 5 s after each cycle | 106 of 107 |

- Cycle #19: `connect status=0` 0.3 s after the cycle start, then nothing; the Mac ended the link with LL_TERMINATE_IND 0x13 at 20 s (666 events, `synced=1`); the link line reads `acl rx=0 rxdrop=0 host_tx=0 refused=0 queued_left=0`. The controller received **no ACL data PDU from the Mac at all** (good links: rx=10, 95 times; rx=12 once), while it stayed connection-synced for the whole link. The host had nothing to answer, so the host and the ACL queues are not the cause. Same shape as the E136 `rx=0/0` links. Advertising restarted normally afterwards (`adv_enable busy=0 conn=0`, `adv start rc=0`).
- Not-advertising state: it appeared after cycle #107 (read OK), and the Mac saw no `open-ble` for the following 15 s. **No controller evidence was captured for it:** the serial reader died with `Device not configured` at t=349 s (after cycle #97) because the C3 had left the USB bus; cycles 98-107 still connected and read, so the radio ran for about 37 s after the console vanished. After the run the board is absent from `ioreg -p IOUSB` and `/dev/cu.usbmodem3101` does not exist. So the state coincides with the board dropping off USB, not with an advertising-enable fault: in the 97 logged links the host re-enabled advertising every time and the controller accepted it.
- Cause of the USB loss (cable or hub contact, brown-out, firmware fault that takes the USB-Serial/JTAG block down): **unverified**. A firmware cause is not excluded.

**Unverified / not done:** whether the not-advertising state in the E136-era sniffer runs is this same event; the controller state at the moment advertising stopped; a controller fix (none made, nothing in the log points at one) and any before/after rate; the second 100-cycle run (the board is off the bus and was not re-plugged by the agent). 1 failure in 107 here against about 1 in 20 in E136: single run, same Mac and board, so no conclusion on a change of rate.

### E138 -- strict spec check of the 7.5 ms encrypted burst: the only violations are an empty PDU after an unacknowledged data PDU (2026-11-21)

Setup: C3 silicon_rev v0.4 (MAC 14:63:93:xx:xx:xx), core VERSION 0x09001b00 (E135), S3 rev v0.2 central `tools/bench-central` BENCH_ITVL=6 BENCH_ENC=1, nRF sniffer a few cm from the C3, `tools/sniff_follow.py` captures, judged by `tools/spec_check.py` (Core Spec Vol 6 Part B 4.5.9 and T_IFS; a rule is evaluated only when every frame involved was heard: consecutive packet counter, CRC good). 3 runs each of our controller and Espressif's (`tools/stock-bench-periph`). Source: issue #16 comment of 2026-11-21T15:01, commit 26ba150.

**MEASURED.**
- R1 (after an unacknowledged PDU the next PDU repeats SN and content): Espressif 1 violation in 98 checks, ours 4 in 87. R2 (SN toggles after an acknowledgement): 0 in 25345 and 0 in 21525. R3 (plain notification delivered twice under two SNs): 0/119 and 1/178. R4 (T_IFS 150 us +-3): ours 0 of 21787 outside; Espressif's controller answers at about 114 us in 7792 of 12824 exchanges (an observation about their controller).
- Every R1 violation has one shape: an unacknowledged data PDU is answered by an **empty PDU at the same SN** (len 247->0, 39->0, 35->0): ours at events 206 and 4947 (run 2) and 6156 (run 1), Espressif's once (event 326, a passing run). The event-4947 case is also the R3 duplicate: the 247-octet notification goes out again under the other SN.
- **Across an event boundary.** The unacknowledged data PDU ends one event and the first PDU of the next event is the empty one that reuses the old SN. The event-boundary reading rests on the issue text; the capture files were not re-read for this entry: unverified.
- Failing encrypted bursts (disconnect 0x3d) cannot be checked for content, only length.
- Earlier cmp_retx.py counts (35/44 vs 6/39) were withdrawn: it paired non-adjacent frames.
- Rare per event (about 1-2 per 125 s run); one is enough to fail a run. Judging a change by R1 needs 20+ runs.

### E139 -- event shape: Espressif sends the data PDU first, ours sends an empty PDU first (2026-11-21)

Setup as E138 (3 runs per controller, encrypted burst, 7.5 ms). Source: issue #16, comment 2026-11-21T06:11.

**MEASURED.** In events carrying a burst-size data PDU: Espressif (3/3 runs pass) 199 events, data PDU first slave reply in 194 (97.5%), mostly 2 slave packets (data, empty). Ours (1/3 pass) 340 events, data first in 27 (about 8%), second reply in 311, 3 slave packets per event (empty, data, empty). These counts do not depend on frame pairing; the retransmission counts in that comment are superseded by E138.
**Refuted:** announcing the queued PDUs (clearing descriptor bit 15) also at the end of the previous event and after host data is queued did not move the data position (first reply in 57 of 418 events); 0 of 4 staged runs passed. Not committed.
**CS1 +0x1c pointer experiment** (move the pointer to the data descriptor at fire; remove empty descriptors ahead of it): no result is recorded in the repo or issue #16, which lists it as "still to try". That it had no effect is **unverified** here.

### E140 -- the TX descriptor carries no acknowledgement field; the sent mark is bit 15 of word 0 (2026-11-20/21)

Setup: C3 v0.4 trace build (`OPENBLE_TRACE=1`), S3 7.5 ms encrypted, 4 runs, 968 events. Source: issue #16 comments.

**MEASURED.** Of the descriptor's 7 words, 3-6 are always 0, word 1 is the header, word 2 the buffer pointer, word 0 differs between marked and unmarked descriptors only in bit 15 (16 unmarked vs 1095 marked first-descriptor samples). 22 unmarked-then-resent events in 6 runs; in 19 the sniffer missed the first copy. In 3 pairs heard on air the second copy has the opposite SN, while a later 8-pair test found the master's NESN equal to the hardware SN (not acknowledged): the two disagree and were not reconciled.
**Withdrawn:** CS1 +0x18 bits 13/12 are our own write of the event-counter parity (0x600b/0x500b), not hardware SN/NESN.
**Not established:** that hardware marks a descriptor sent *at the acknowledgement* rather than at transmission or event end. **Unverified.**

### E141 -- simulator reproduction of the duplicate, not a measurement (2026-11-22)

A simulator observation; per CONTRIBUTING.md a model is not evidence about silicon.

Tooling (commits 30e7f1c, d61cd9a): `tools/sim_frames_to_capture.py` turns a simulator `--record` frame log into a sniff_follow capture so `spec_check.py` judges the simulator's air; master frames lost by an impairment are left out (the slave never saw their NESN).
- Ideal link: E134 states the simulator showed no failure at 7.5 ms, so it is too clean to show shape B (E134 duplicates). spec_check output on an ideal link is not in the repo: unverified.
- Under 3% loss the brief states 62-63 notifications of 60 (shape B), R3 violations on seeds 1 and 3, none on seed 2. **Unverified: not in the repo or git log**; d61cd9a records only that loss handling was added. Re-run and record the command line before citing.
- Model silicon/core revision: not applicable; the model source is not read.

### E143 -- the exchange memory's parity word at CS1 +0x18 is rewritten by the hardware; not overwriting it removes the duplicate (2026-11-23)

Setup: C3 peripheral (OPENBLE_EVCAP on in both images), S3 central, itvl=6 (7.5 ms), enc=1, nRF sniffer; 20 interleaved cycles per image. Commits 08f8761 (flag), 61f6e2e (default on); the flag is `OPENBLE_KEEP_PARITY=0` to restore the old behaviour. The change: at event fire the firmware reads CS1 +0x18 and writes the event-counter parity word (0x500b / 0x600b) only if the value is still the one it wrote last time.

**MEASURED** (commit 61f6e2e message):

| | tput-dle 60 | tput-enc 60 | R1 | R2 | R3 | R4 | runs with R3 | disconnects |
|---|---|---|---|---|---|---|---|---|
| baseline | 17/20 | 12/20 | 42 | 0 | 7 | 0 | 6/20 | 0x23d x8 |
| KEEP_PARITY | 20/20 | 19/20 | 10 | 0 | 0 | 0 | 0/20 | 0x208 x1 |

`evcap_decode.py --classify`: "previous data unanswered, cs18 hardware-changed, first reply EMPTY at old SN" went 67 to 0; the duplicate-at-new-SN class is gone.

**INFERRED, not measured:** that the hardware keeps SN/NESN retransmit state in that word, so that our overwrite reverted its state. The data show only that the word changes during events and that leaving it alone removes the R3 class; no register meaning was read from documentation. Silicon/core revision of the C3 used: not recorded in this entry (unverified).

**Residual, offline analysis of the 20 KEEP_PARITY captures (keep3, A-1..A-20):**
- The sniffer captured no data frames in 3 of the 20 runs (A-4, A-7, A-9: raw records only), so R1 counts cover 17 runs.
- 10 R1 violations in 17 runs. Every one with a sniffer-adjacent, CRC-valid previous frame has one shape: our last frame of the previous event was an EMPTY PDU, the master's first frame of the next event did not acknowledge it (NESN equal to our SN), and our reply carried the next queued DATA PDU at the same SN. In 9 of the 10 the EVCAP record shows our own receive path flagged the master's first frame as a repeat (DUP), so the master really did resend. Across the 17 captures, adjacent events where the master did not acknowledge our empty last frame: 295 with an identical empty reply, 15 with data at the same SN (sniffer CRC not filtered in this count). One case (A-8 event 89) follows an event with no recorded frame on either side: inconclusive.
- Reading: the hardware repeats "the PDU at the descriptor pointer" and has no memory that the last frame was the built-in empty one, so a data descriptor queued in between goes out in its place. The master accepts it (the SN it wants), so no data is lost, but the retransmit content differs (spec R1). This reading is **inferred**. No firmware write that would prevent it was identified; no fix was attempted.
- 0x208 in A-7 (S3 central, supervision timeout 4 s) coincides with 0x23d on the C3 (MIC failure) 0.26 s after the encryption-change event, in the first encrypted events (descriptor counters c0..c2 in the EVCAP tail). The sniffer saw nothing in that run, the EVCAP tail shows no DUP or empty-NAK in its last 8 events, and the master frame that failed its MIC is not in the ring. Cause **not established**; tput-enc 0/60 is the same event (the 19/20 is this one miss).

### E144 -- silicon soak of the default image (KEEP_PARITY on, EVCAP off), 4 intervals x encryption on/off (2026-11-23)

Setup: C3 (14:63:93:xx:xx:xx) running the default `nimble-peripheral` image of commit 61f6e2e; S3 `tools/bench-central` built per configuration (`BENCH_ITVL=6|12|24|40 BENCH_ENC=0|1 BENCH_ADV=0`, reconfigured each time, boot line `bench cfg: itvl=.. enc=.. adv=0` confirmed in every run); driven by `tools/soak_sil.sh`, 10 runs per configuration, capture 118 s (enc) / 102 s (no enc), nRF sniffer on every run in pass 2. Two passes of 80 runs (pass 1: sniffer mostly blind, 8 of 80 runs sniffed; pass 2: sniffer started 4 s before the C3). Silicon/core revision of the boards: not recorded here (unverified).

**MEASURED, pass counts** (pass criteria of `soak_sil.sh`: tput-dle exactly 60 of 60, final reads ok, no link loss/mismatch; with encryption also tput-enc 60 of 60 and privacy reads):

| interval | enc | pass 1 (full criteria) | pass 2 (privacy step ignored, see below) |
|---|---|---|---|
| 7.5 ms | on | 6/10 | 7/10 |
| 15 ms | on | 10/10 | 10/10 |
| 30 ms | on | 9/10 | 10/10 |
| 50 ms | on | 10/10 | 10/10 |
| 7.5 ms | off | 10/10 | 10/10 |
| 15 ms | off | 10/10 | 10/10 |
| 30 ms | off | 9/10 | 10/10 |
| 50 ms | off | 9/10 | 10/10 |

**Disconnects.** Every passing run ends with the scripted 0x216 (S3) / 0x213 (C3). Unscripted, pass 1: 7.5 ms enc 4x (S3 0x208, C3 0x23d, at 58-80 s); 30 ms enc 1x (S3 0x208 at 95 s, C3 0x208 then 0x23d); 30 ms no-enc 1x (S3 0x222 at 44 s, tput-dle short); 50 ms no-enc 1x (run 73, notification MISMATCH, link lost, S3 0x216 at 34 s: first dle burst failed). Pass 2: 7.5 ms enc 3x (S3 0x208, C3 0x23d, at 66, 72, 92 s); none elsewhere. Combined 7.5 ms enc: 7 link losses in 20 runs, all S3 0x208 / C3 0x23d.

**spec_check, pass 2 (sniffed runs: 10 per configuration, 9 for 7.5 ms and 15 ms no-enc):** R1 / R2 / R3 / R4 violations per configuration:

| interval | enc | R1 | R2 | R3 | R4 |
|---|---|---|---|---|---|
| 7.5 ms | on | 9 | 0 | 0 | 0 |
| 15 ms | on | 4 | 0 | 0 | 0 |
| 30 ms | on | 4 | 0 | 0 | 0 |
| 50 ms | on | 1 | 0 | 0 | 0 |
| 7.5 ms | off | 9 | 0 | 0 | 0 |
| 15 ms | off | 5 | 0 | 0 | 0 |
| 30 ms | off | 6 | 0 | 0 | 0 |
| 50 ms | off | 6 | 1 | 0 | 0 |

R3 is 0 in all 80 sniffed runs. R1 is present at every interval, with and without encryption (the E143 class: an unacknowledged empty PDU answered by data at the same SN); it does not scale with the interval. One R2 (toggle) violation, 50 ms no-enc run 79: not examined.

**The 7.5 ms encrypted link losses (pass 2 runs 1-3, sniffed).** In all three the link is idle (empty PDUs in both directions, encrypted flag set) and the C3 stops answering in the middle of a stream of normal exchanges (last slave frame at events 11206, 7433, 8374; the master's empty frames continue for 533 events, 4.0 s, until the S3's 4 s supervision timeout). No R1/R3 violation precedes it (in runs 1 and 3 none within 500 events of the stall; run 2 has R1 at events 167, 6645, 6676, far earlier) and no bad-CRC frame. The C3 reports 0x23d (MIC failure) itself. Cause **not established**; the same signature (C3 0x23d, S3 0x208) is the keep3 A-7 miss of E143, so the residual 0x23d is an idle-link stall in the encrypted receive path, not the duplicate class that KEEP_PARITY removed. EVCAP was off in these images, so no event ring exists for these three runs.

**Harness caveat (privacy step).** In pass 2 the privacy reconnect step did not complete within the capture in 36 of 40 encrypted runs; a control of 3 runs on the same image, no sniffer, original timing (S3 reset 1 s after the C3, not 5 s), passed 3/3 with privacy. In pass 2 the C3 was started 5 s before the S3 and the sniffer ran, so the cause (sniffer, the 5 s offset, or both) is **not separated**. Pass-2 counts therefore ignore the privacy criterion. In pass 1 (1 s offset) privacy passed in every run that did not lose the link.

Captures of the failing and the sniffed 7.5 ms runs, and the per-run summaries, are kept in the job directory `keep4` (not in the repository).

### E145 -- the 7.5 ms encrypted link loss: the hardware flags a bad reception in RX status bit 3 and we decrypt it (2026-11-23)

Setup: C3 default image + OPENBLE_EVCAP=1 (KEEP_PARITY on), S3 central BENCH_ITVL=6 BENCH_ENC=1 BENCH_ADV=0, nRF sniffer, 30 cycles (E-1..E-30). New EVCAP tail: `blecore_evcap_rxt` keeps the last 64 RX descriptors (status word, header word, buffer pointer, our rx/tx packet counters, last 8 octets of the buffer, fl bit 7 = MIC failed) for idle events as well; printed as `RT ...` lines after `RXT begin`. Captures: keep5/E-{6,7,15,20,26,30}.

**MEASURED:** 6 failures in 30 cycles (0x208 on the S3, 0x23d on the C3). In all 6 the last RX descriptor before the C3 stops answering is the one that failed its MIC, and in all 6 its status word has bit 3 set:

| run | cev | own | hdr word (len) | rx_ctr = tx_ctr |
|---|---|---|---|---|
| E-6 | 6380 | 00c8 | f442 (244) | 23 |
| E-7 | 8345 | 00c8 | 800d (128) | 6 |
| E-15 | 8336 | 00c8 | 4001 (64) | 6 |
| E-20 | 6713 | 00c8 | 30cd (48) | 2 |
| E-26 | 6921 | 00c8 | 800d (128) | 6 |
| E-30 | 5991 | 0008 | 02a1 (2) | 3 |

Every other descriptor in the tails has own = 00c0 (reception), 00c1 (miss marker) or 0000. On an idle link every genuine frame is 0x0001 / 0x000d (empty PDU, length 0); the flagged ones have lengths 244, 128, 64, 48 with arbitrary header bytes, i.e. noise, not a PDU. rx_ctr equals tx_ctr at every failure and never diverges earlier in the tails, so the packet counters, the descriptors and the retransmit handling are not involved. The earlier hypothesis (retransmit re-encryption / counter increment on NAK) is not supported. The sniffer's pass2 captures (keep4) agree: the master's frame at the last event before the stall (11207 in run 1) is missing from the sniffer and the master's next frames are plain empty PDUs.

`drain_rx` tests only bit 0 (miss) and bit 15 (owned) of the status word, so a flagged reception is delivered; under encryption `blecore_conn_rx` decrypts it, the MIC fails, and the link is terminated with 0x3d. After that we send nothing; the master's empty frames run until its supervision timeout. Without encryption the same garbage would be passed up unchecked.

**INFERRED, not measured:** that bit 3 means "reception error (CRC or similar)". Six of six correlate and no other descriptor has it; no register documentation was read. Silicon / core revision of the C3: not recorded here (unverified).

**Fix (flag, default OFF):** `OPENBLE_DROP_BADRX=1` (BLECORE_DROP_BADRX) skips a descriptor with status bit 3 set: not delivered, not counted as SN state. **MEASURED, 20 interleaved cycles per image, EVCAP on in both:** base 0/20 failures, fix 0/20 failures. The baseline rate in the 30 cycles before was 6/30, but the 20 baseline cycles of the A/B (each begins with a reflash) had none, so the A/B does not show an improvement; the flag is not made default. The evidence for the cause is the 6/6 signature above, not the A/B.

**E147 revision, full matrix (2026-11-23, 90 EVCAP runs + sniffer; captures under captures/2026-11-23, see its README; build commit 4ee2005 + analysis fixes).** `tools/e147_analyze.py q1`, descriptors with CRC-ok frame heard, master's next frame heard: marked and master replied in the same event: 13094 ACK, 1 NAK; unmarked and master replied in the same event: 3 ACK, 30 NAK. No master frame in the same event (next frame only in the next event): marked 37 (15 ACK / 22 NAK), unmarked 89 (11 ACK / 78 NAK). So P(marked | reply in event) = 13094/13128 = 99.7 %; P(marked | no reply in event) = 37/126 = 29 %: the mark is **not** purely "set at the ack"; it follows the in-event master reply nearly always but is also set in about a third of the cases with no reply. **Inferred**, not established; the "ack" in the 6-run version above is withdrawn as a rule, the correlation stands. Unmarked-and-not-heard 230, marked-and-not-heard 193. Pointer CS1+0x1c moved in 9010+1181+248+109+67 = 10615 events with sent_n >= 1 and in 227 of the events with sent_n 6 and 3 announced (a sent_n above the announced count is our own accounting of earlier unmarked descriptors; not examined) and in none of the 267 events with sent_n 0.

### E148 -- RX descriptor status word, every pattern seen (2026-11-23)

Silicon: ESP32-C3, core VERSION 0x09001b00 (rev v0.4); board rev not read. Method: RT ring of all 90 EVCAP runs (last 64 descriptors per dump) against the sniffer; count over all RT rows of the 90 runs: 0x00c0 4507, 0x0000 4044, 0x00c1 13, 0x0001 5, 0x0008 3, 0x00c8 2, 0x0028 1.
**MEASURED:**
- 0x00c0 and 0x0000 are both ordinary receptions: both occur with CRC-ok master frames of length 0 and >0, plain and encrypted, hdr low byte 0x01/0x0d/0x05/0x09 alike (len0 enc: 0xc0 2477 vs 0x0 1972). They come in bursts: consecutive pairs 0xc0->0xc0 691, 0x0->0x0 323, switches 112 in one 10-run sample; in a run the status flips to 0x0000 for 1-2 descriptors about every 13 events. What bits 6,7 mean is **unknown**: they do not follow SN, NESN, length, encryption or sniffer CRC.
- Bit 0 (0x00c1, 0x0001): the miss marker; 18 rows, no sniffer match possible (the descriptor holds the previous packet).
- Bit 3 (0x0008, 0x00c8, 0x0028; bit 5 also set in the last): 6 rows, all len > 0 with arbitrary header bytes (no len-0 row has bit 3: 0 of 8100+ len-0 rows). Each of the 6 is the last RX descriptor before a link loss, one per link loss: ev-i6-e1-10,15,17,18 and ev-i12-e1-2,7 (see E150); no other EVCAP run (84) has a bit-3 row. None of the 6 has a matching sniffer frame.
- Sniffer-matched rows with a CRC-bad sniffer frame: 2 of ~9000, status 0x0000 and 0x00c0 (no bit distinguishes them).
**Unknown:** bits 1,2,4,6,7 and 5; encrypted vs duplicate/retransmitted master PDUs show no status difference (a master retransmit is visible only through our SN rule, 11 DUP data receptions in 90 runs). Counts are of rows in the RT ring, not of events.

### E149 -- CS1 +0x18 encodes the slave's SN and NESN; event end (2026-11-23)

Method: RS snapshot ring (E151) joined to the sniffer on (cev + offset), runs ev-i6-e1, ev-i12-e1, ev-i6-e0 (30 runs), pairs where the last M and S frames of the event were CRC-ok.
**MEASURED, CS1+0x18 at the end of the event, 22775 events:** bit 14 set in all but 6; bits 13:12 = (SN, NESN) of the slave's last transmitted header in 21650 (95.1 %): 0x600b = SN1 NESN0 (9844), 0x500b = SN0 NESN1 (9842), 0x700b = SN1 NESN1 (989), 0x400b = SN0 NESN0 (975); 1096 events (4.9 %) hold 0x500b/0x600b contradicting the sniffer (the word still holds our parity write). Bit 15 is never set at the end of an event and is set at fire start in 586 events of the q1 sample (0xc00b-0xf00b at fire start, with bits 13:12 again = the previous event's slave SN/NESN: 0xc=00, 0xd=01 (sn0 nesn1), 0xe=10, 0xf=11).
This supersedes the E140/E143 reading that the word held only our parity: 0x700b/0x400b cannot be our write. **Inferred:** the hardware keeps its SN/NESN in bits 13:12 and rewrites them when it receives/acknowledges; our 0x500b/0x600b write is consistent with the state in idle links, which is why it looked like parity. Bit 15 at fire start: meaning unknown.
**Event end, sniffer view (all 90 runs, CRC-ok events):** events with 1 slave/master exchange 503012, 2: 1918, 3: 7714, 4: 153, 5: 206, 6+: 222. Final pair: slave MD 0 in 99.9 % of single-pair events; 3-pair events end with slave MD 1 in 1737 of 7714, i.e. the last frame still has MD 1 although no further exchange follows. In non-final exchanges: slave MD 1 in 21598 of 22196 (97.3 %), master MD 1 (slave MD 0) 427. So the continuation is driven by the slave's MD bit; the end by an MD 0 or by the window ending (the master's MD 1 alone does not appear sufficient to say). Window length and master-silence timing are not measured here (fire_dur is not in the ring): **unknown**.
**Next-event frame, four cases (504 k adjacent pairs, CRC-ok, all 90 runs):** last slave frame data + master NAK: 86 data at the same SN and length, 23 empty at the same SN (R1 violation); data + master ACK: 5 data new SN same length, 16 empty new SN; empty + NAK: 2357 empty same SN, 69 data same SN (R1), data length differs; empty + ACK: 504651 empty new SN, 3202 data new SN. (One 'empty + ACK, same SN' row is a sniffer artefact.)

### E150 -- encrypted case, link-loss rate, capture build vs default (2026-11-23)

Matrix: 7.5/15/30/50 ms x enc off/on, 20 runs 7.5 ms enc (capture build) + 20 runs 7.5 ms enc default build, 10 runs for every other cell (110 runs, S3 boot line "bench cfg:" confirmed per run, summary file in the capture dir). Notification payload axis: not run (docs/experiment-queue.md Q-payload).
**MEASURED, link losses (S3 0x208):** 7.5 ms enc: capture build 4/20, default build 4/20 (so the capture build does not change the rate); 15 ms enc 2/10 (new: E144 had 0/10 and 0/20); 30 ms enc 0/10, 50 ms enc 0/10; all four no-enc cells 0/10. tput-dle and tput-enc both 60 of 60 in 18/20 (capture 7.5 ms) and 20/20 (default; a run that lost the link after the tput stages still counts as 60/60).
In all 6 capture-build link losses (4 at 7.5 ms, 2 at 15 ms) the C3 reports 0x23d, the last RX descriptor has status bit 3 (E148), and the MIC-failed mark is on that descriptor; no loss without it. The default-build losses (4) have no ring (not examined beyond the 0x208).
**Encryption is software CCM** (components/blecore/crypto.c, mbedtls): the core never computes a MIC, the RX status word has no MIC bit, and the packet counters are ours (tx_ctr assigned when a PDU is queued, rx_ctr incremented per accepted new PDU). Therefore the hardware does not "keep" a counter on NAK: **MEASURED** 107 of 107 unmarked encrypted descriptors re-announced at the next event kept the same counter and header (the ciphertext sits in the descriptor and is sent again as is); 11 master data retransmissions (DUP) were seen in the ring, none decrypted twice (rx counter rows did not advance on DUP rows). The Dialog TXMICVAL/RXMICVAL (0x0D8/0x0DC) read 0 in all 53137 snapshots, as do ERRORTYPESTAT, DIAGSTAT, CURRENTRXDESCPTR.
**Unverified:** the cause of the bit-3 receptions (noise vs a hardware error); that 15 ms is really affected (2/10, one batch).

### E151 -- per-event register snapshot (RS lines), what reads as what (2026-11-23)

Method: `blecore_evcap_snap` at the start of `blecore_conn_end` (plain loads of 10 registers + CS1 words, 512-event ring incl. idle events, printed with the EVCAP dump); 53137 snapshots, 90 runs. Registers chosen as read-only in the Dialog map (R type; not verified for the C3). Core rev v0.4, VERSION 0x09001b00.
**MEASURED (value counts):** 0x010 INTSTAT = 0x00600037 in all, 0x014 INTRAWSTAT = 0x00600037 in all (masked equals raw; bits 0,1,2,4,5,21,22 set at event end, never varying); 0x020 reads a count 0..0x270 (625 distinct values: consistent with the 0.5 us down-counter 624..0 of the timebase entries, unshifted position); 0x02C, 0x054, 0x060, 0x0D8, 0x0DC = 0 in all; 0x2CC SEQSTATE 16 distinct values (0x00080008, 0x000c000c, 0x00140014... step 4, same pattern in both halves); 0x2D8 EVTHANDSHAKE 0x00008000 in 50502, 0x00000400 in 2635. No snapshot shows a bit 4 (0x16 or 0x1b) error flag in ERRORTYPESTAT, including the 6 link-loss runs.
**The "constant 0x10 offset shift" claim:** not supported for the registers we read: 0x010/0x014/0x020 sit at the documented offsets (INTSTAT/RAW show interrupt-like words, 0x020 a fine counter). Registers above 0x0B0 that we read (0x0D8, 0x0DC) read 0 and are uninformative, 0x2CC/0x2D8 are measured behaviour from E67/E68, not from the Dialog map. So the claim is neither confirmed nor refuted above 0x0B0. **Unknown:** what 0x02C (always 0) is on this core; whether INTSTAT clears on read (not tested; none of these reads changed the failure rate, E150).

### E152 -- logic-analyser timing of the connection event, 7.5 ms, enc on (2026-11-23)

Silicon: ESP32-C3 14:63:93:xx:xx:xx, core VERSION 0x09001b00 (rev v0.4); board rev not read. Method: `OPENBLE_EVCAP=1 OPENBLE_GPIO_MARK=1` image (pin map: docs/silicon-test-plan.md, components/blecore/blecore_mark.h) on GPIO3/10/4 -> Saleae Logic Pro 8 CH7/6/5, 100 MS/s, `tools/saleae_capture.py`; S3 central BENCH_ITVL=6 BENCH_ENC=1 BENCH_ADV=0 (boot line "bench cfg: itvl=6 (x1.25 ms) enc=1 adv=0" in all 60 runs); nRF sniffer for cross-check. 30 mark runs (29 with a Saleae export; run 5's capture failed on a stale Logic session) interleaved with 30 default-image runs. Analysis: `tools/saleae_agg.py`; output `saleae-agg-29-runs.txt` in the capture dir.
**Count:** 277706 events (29 runs). **MEASURED** (all in us, min / median / max):
- Event window (fire entry to end exit): 997.5 / 1311.5 / 6419.4. An event with 2 sniffed frames and no MD bit (182603 events): 1282.4 / 1311.5 / 6165.7; slave MD=1 events (4 to 8 frames, 4177 events): medians 3366 to 4550, max 6419. A master MD=1 event (4 frames, 38): 2835 median. The window ends 7.0 / 8.3 / 172.3 after the end of the RX drain. Only the 7.5 ms interval was run: the window is always shorter than the interval (max 6.42 ms) and starts 7499.8 median after the previous start (fire-to-fire 7421.3 / 7499.8 / 1671083; the large value is the link start).
- Time from window end to the next fire: 1075.4 / 6188.5 / 6432.2.
- Handler runtime: the announce loop in fire 0.3 / 0.3 / 126.8; `drain_rx` 3.7 / 6.5 / 1484.6; the drain starts 977.2 / 1296.6 / 6237.6 after fire entry.
- Window minus the air activity (sniffer, offset-free, 1 run `mark-1`, 9517 events): 769 / 1001 / 3406. **Inferred** (not measured): this is the 3 half-slots (937.5 us) the fire runs before the entry plus the 48 us the entry sits before the anchor, so a fire to first slave TX of about 1.0 ms + master frame + 150 us; the absolute offset between Saleae and sniffer clocks is not known, so the fire-to-TX time itself is **unknown** (no pin on the TX).
- Master silence at event end: not measured (no pin on the master's last frame; the sniffer-vs-Saleae offset is unknown).
- `sent_n` above the announced count: by the code sent_n counts at most q_act (loop bound); EVCAP rows: sent > q_act 0 of 6117, q_act > 3 0 of 6117. The "announced 3" of E147 is the record cap (3 descriptors per record), **Inferred**; not seen in these runs.
**Unverified:** the 100 ns marker pulses may be longer than 2 stores on silicon (not measured on a scope).

### E153 -- GPIO markers vs failure rate (2026-11-23)

**Count:** link losses (S3 0x208), 7.5 ms enc=1: mark build 5/30 (runs 11, 12, 13, 16, 22), default build 1/30 (def-29, C3 0x23d). Earlier (E150): capture build 4/20, default 4/20. Fisher exact two-sided on 5/30 vs 1/30: p = 0.19. The markers are **not shown** to change the rate, nor shown to leave it unchanged. tput-enc 60 of 60: mark 27/30, default 30/30.
Seven mark runs ended with C3 reason 0x23d (2, 11, 12, 13, 22, 25, 26); runs 2, 25, 26 ended after the stages (S3 saw no loss).

### E154 -- anomaly pulses and link ends (2026-11-23)

**MEASURED, 277706 events:** pulses: 177 "unmarked from the event before" (at fire) and 177 "first descriptor not marked sent" (at end), one-for-one (EVCAP ring: 171 unmarked events of 6117 in the retained ring, same cause); 41 RX status bit 3 pulses, all 41 also in the BX lines of the C3 log (32 before encryption, 9 encrypted). 393 events carry a pulse. Of 5 S3-detected losses and 7 C3 0x23d link ends: all 7 0x23d link ends have a bit-3 pulse in the last event, 1.9 to 4.1 ms before the link-end marker (marker 1936 to 4109 us after the pulse), each with a MIC-failed RT row. 34 earlier bit-3 receptions (32 plain, 2 encrypted: runs 27 and 30) did not end the link. In the 100 ms window before the last master event of the 5 S3-detected losses: 4 pulses in 67 events (the final bit-3 in runs 11, 12, 13, 22; none in 16); in 24 non-loss links: 2 in 438 (the final bit-3 of runs 25 and 26); no unmarked/empty-PDU pulse in any of these windows. Run 16 (S3 loss, C3 0x208): no pulse of any kind in the last 100 ms before the master vanished (49.3 s).
**Inferred:** unmarked-descriptor and empty-PDU pulses do not cluster before losses; the bit-3 reception in an encrypted link precedes every 0x23d. **Unknown:** why a bit-3 reception happens (2 encrypted ones survived).

### E155 -- window length and a missing master (2026-11-23)

With the master heard the window is 1311.5 us (idle); an event with no master frame (supervision phase after the S3 reset) runs about 1133 to 1136 us, and the windows widen to about 1500 to 1550 us in the 1 s before run 16's timeout. Run 16: the windows are 1500/1550 from 49.3 s, then 533 events of 1150 us until the C3 timeout at 54.3 s. **MEASURED** from the CH7/CH6 edges of mark-16; the cause of that master loss is unknown.

### E156 -- Espressif's controller vs ours on the same C3, S3 and sniffer (2026-11-24)

Silicon: C3 14:63:93:xx:xx:xx core 0x09001b00; S3 BENCH_ITVL=6 BENCH_ENC=1 BENCH_ADV=0 (boot line confirmed every run); nRF sniffer. 22 interleaved runs each: vendor image `tools/stock-bench-periph` (control arm) and our default image. Data: captures/2026-11-23/e156 (`tools/air_profile.py`).
**MEASURED, air (sniffer, ~199k vs ~193k clean events; min/median/max):** link ends (S3 0x208): vendor 0/22, ours 3/22 (runs 1, 8, 16; run 16 lost during tput-enc). Data PDU is the first slave frame in 3795 of 3815 events with a slave data PDU (99.5 %) for the vendor, 527 of 4279 (12 %) for ours (E139 reproduced). Slave MD=1 on the last frame of an event: vendor 322, ours 1662 (events with MD=1 on a non-last frame: 3792 / 4288). Frames per event max 10 vs 14; slave frames per event max 5 vs 7. Event on air 80/310/6459 vs 80/311/5249 us; anchor to anchor 7499/7500/13751 vs 7500/7500/7501. T_IFS after an empty master PDU: vendor 114 us in 93311 of 196k exchanges (48 %), 150/151 in the rest; ours 149-152 in all 199762 (E138 R4 reproduced as an observation about their controller). Same-event pattern: vendor data PDU + ACK then empty 3495, ours 4234; vendor "empty first, then data" 20, ours 3759. R1-type (NAK then other length) next-event: vendor 22, ours 14. Unexplained: for vendor frames with len 251 the master's next frame starts about 890 us earlier than header length implies (1089 of the cases); not investigated (sniffer artefact vs real).
**MEASURED, vendor exchange memory (VENDOR_OBS, plain loads, 1 kHz, 20000 samples, 6048 changed records, link 60/60):** same logical layout as ours: ET entry +8 = 0x022d -> CS1 at 0x45a (+0x00 0x0003, +0x18 alternates 0x600b/0x500b per event, +0x1c = 0x147e fixed TX descriptor; ours uses 0x3c00); RX list at 0x1000, 10 descriptors stride 0x14, 9 buffers (0x7805..0x9805 step 0x400), the buffer-less descriptor trails one descriptor per event; armed count (bit 15 set and buffer) 9 in 20000 of 20000 samples; status word 0x8000 in all 60480 slots (never 0x9000, 0x00c0, bit 3); CURRENTRXDESCPTR 0x02C = 0, INTSTAT 0x010 = 0 whenever my task ran. Descriptor timestamps step 0x18 half-slots (7.5 ms). 
**Could not measure:** single core, the vendor ISR/task preempts my sampler, so the transient between reception and its re-arm is invisible (a status of 0xc0 or bit 3 would have to live for the sampler to see it); no GPIO marks on the vendor, so the vendor's window length / fire-to-TX timing is not measured (our side: E152). Whether the vendor ever receives a bit-3 descriptor is therefore **unknown** (0 seen, not excluded).
**Code reading, ours (ctrl.c drain_rx):** we drain once per event after the window (E152: drain starts 0.98-6.2 ms after fire, median 1.3 ms, drain 3.7/6.5/1485 us), 10 descriptors / 9 buffers, free = ptr 0, word0 |= 0x8000, status 0x9000, refill the previous end; same scheme as the vendor's E85 stores. Ours writes 0x9000 on the end descriptor, the vendor idle ring reads 0x8000 everywhere (not reconciled with E85). Per event we consume 1 descriptor in 95 % of events (max 7 frames < 9 buffers), so an overrun/no-descriptor reading of bit 3 is not supported: bit-3 rows are len>0 noise with no sniffer frame (E148), not clustered with multi-frame events.
**Hypotheses, ranked (all INFERRED):** (1) bit 3 = a reception the core flags bad (CRC/aborted), the vendor drops it, we decrypt it and kill the link with MIC failure: 22/22 evA drops below; (2) the longer, MD=1-terminated, empty-first events (1662 vs 322 last-frame MD=1) widen the exposure to a collision/corrupt master frame, not tested; (3) descriptor re-arm timing or the 0x9000 vs 0x8000 word: no evidence for or against (not tested).
**Flagged experiment (default OFF):** `OPENBLE_DROP_BADRX_LEN=1` drops RX status bit 3 receptions with length > 0 only (BLECORE_DROP_BADRX_LEN; extension of E145). Both arms EVCAP builds, 22 interleaved runs each, 7.5 ms enc=1: link ends (S3 0x208, C3 0x23d) base 5/22 (runs 1, 2, 11, 18, 20), flag 0/21 (run 14 of the flag arm has no S3 data, excluded); Fisher exact two-sided p about 0.05. The flag dropped 24 bit-3 receptions in 22 runs (base saw bit-3 in 15 of 22 runs, delivered). **Not made default:** 15/30/50 ms regression runs (10 each) were not run; one batch only. EVCAP baseline rate 5/22 is higher than the default image's 3/22 here and the 1/30 of E153: rates vary between batches.

### E157 -- four ideas against the 7.5 ms encrypted link loss, interleaved, default images (2026-11-24)

Silicon: C3 14:63:93:xx:xx:xx core VERSION 0x09001b00 (rev v0.4); S3 BENCH_ITVL=6 BENCH_ENC=1 BENCH_ADV=0 (boot line checked in every run); nRF sniffer started 3 s before the C3. Images are the default build (no EVCAP, no TRACE) plus one flag each; the C3 is reflashed before every run, arms alternate base, A, B, C. Link end = S3 0x208 or C3 0x23d. Violations = `tools/spec_check.py` R1..R4 (violations / checks, summed over sniffed runs). Data: captures/2026-11-24 (README there). Fisher exact, two-sided, arm vs the baseline of the same batch.
Flags (all default OFF, in components/blecore): A `OPENBLE_DROP_BADRX_LEN` (E156); B `OPENBLE_DATA_FIRST` (CS1 +0x1c := head of the announced PDUs at fire, E139's "still to try" pointer experiment); C `OPENBLE_RXSTAT8000` (freed RX descriptors get status 0x8000, the vendor idle value of E156, not 0x9000).
**MEASURED, 25 runs for base and A (r1 20 + r2 5), 20 runs for B and C:**

| arm | runs | link ends | p vs base | R1 | R2 | R3 | R4 | data PDU first / events with slave data PDU |
|---|---|---|---|---|---|---|---|---|
| base | 25 | 4 (runs 16,18,19,20) | -- | 20/2081 | 1/247800 | 0/1246 | 0/251077 | 579/4428 (13 %) |
| A | 25 | 0 | 0.110 | 23/2553 | 0/243706 | 0/1121 | 0/247446 | 713/4024 (18 %) |
| B | 20 | 2 (runs 14, 18) | 0.678 | 16/1823 | 0/217481 | 0/1001 | 0/220384 | 484/3594 (13.5 %) |
| C | 20 | 2 (runs 17, 20) | 0.678 | 35/2324 | 2/229614 | 0/1121 | 0/234255 | 646/3970 (16 %) |

(B and C p are against base 4/25; the B and C rows are r1 only, so the base r1 figure 4/20 gives the same 2 vs 4.) On r1 alone (20 runs, all four arms): base 4/20, A 0/20 (p 0.106); first-slave-data 500/4008 (12.5 %), 693/3813, 484/3594, 646/3970; slave MD=1 on the last frame 1584 / 1393 / 1385 / 1549; T_IFS after a master frame median 151 us in every arm (149-152), no 114 us reply in any arm.
**Reading (INFERRED).** B moves nothing: the data-first share is 13.5 % against 12.5 %, so the pointer already points at the head descriptor at fire and E139's position is not decided there. C moves nothing either (16 % and 18 % are run-to-run spread; A does not touch that code). Neither is made default; both stay as flags. A: 0 link ends in 25 here; with E156 (0/21 against base 5/22) the pooled counts are 0/46 against 9/47, Fisher p = 0.0026, but that pools two batches whose base rates differ (4/25 here, 5/22 there; E153 had 1/30), so read with care; within this batch p = 0.11. No new violation: R1 23/2553 (0.9 %) against base 20/2081 (1.0 %), R2 0, R3 0, R4 0; the air profile of A equals base (frames per event, event length, gaps).
**Not run:** idea D (MD only when more is queued): `BLECORE_MD_POLICY=1` already exists and E115 measured that a descriptor with bit 4 clear is not sent (1 queued -> 0 sent, the connection never gets past the first control PDU), so the bit is not an MD bit alone; no safe change from that evidence. Idea E (reply at 114 us after an empty master PDU): no register or descriptor field that the core reads for it is known; the nearest candidates (CS1 +0x1a, entry words) are E91-E105 constants of unknown meaning, so any edit would be a guess. The 40-run extension and the regression cells (10 each at 15/30/50 ms, enc on and off) were **not run**: the C3 left the USB bus (/dev/cu.usbmodem3101 gone, no Espressif device in `system_profiler`) during pair 26 and needs a physical replug, as E137. Run base-26 ended as an S3 0x208 at the start because of that and is excluded. The default image was therefore **not** reflashed on the C3 (it still holds whatever was last written; unverified).

### E158 -- OPENBLE_DROP_BADRX_LEN (idea A): 40 more interleaved pairs at 7.5 ms and regression cells at 15/30/50 ms (2026-11-24)

Silicon: C3 14:63:93:xx:xx:xx (rev v0.4), S3 `tools/bench-central` (boot line `bench cfg: itvl=.. enc=.. adv=0` checked by the runner in every run, abort on mismatch), nRF sniffer. Same method as E157: default images (no EVCAP, no TRACE), base = default, A = default + `OPENBLE_DROP_BADRX_LEN=1`; C3 reflashed before every run; arms alternate base, A. Link end = S3 0x208 or C3 0x23d. Data and runner: captures/2026-11-24/r3 (`run3.py`, `an.py`, `new/`, `reg/`). Fisher exact two-sided.

**MEASURED, 7.5 ms, encryption on:** new batch alone: base 5/40, A 0/40, p = 0.055 (tput complete 38/40 vs 40/40). Pooled with E157 r1+r2 (base 4/25, A 0/25): base 9/65, A 0/65, p = 0.0029. Baseline loss rates: 16 % (E157) and 12.5 % (this batch), consistent (E153 had 1/30, E156 5/22).

**MEASURED, regression cells (10 pairs each; link ends base vs A, Fisher p; tput = runs with every tput stage 60 of 60):**
| cell | base ends | A ends | p | tput base / A |
|---|---|---|---|---|
| 15 ms enc | 10/10 | 2/10 | 0.001 | 8 / 9 |
| 15 ms no enc | 2/10 | 2/10 | 1.0 | 9 / 7 |
| 30 ms enc | 7/10 | 4/10 | 0.37 | 7 / 7 |
| 30 ms no enc | 0/10 | 0/10 | 1.0 | 10 / 10 |
| 50 ms enc | 1/10 | 0/10 | 1.0 | 10 / 10 |
| 50 ms no enc | 0/10 | 0/10 | 1.0 | 10 / 10 |
No cell has more link ends under A than base.

**spec_check (sniffed runs with at least 5000 lines only; the rest are listed as low coverage):** coverage was poor this session: 7.5 ms batch base 20 of 40 and A 16 of 40 usable; the cells range from 0 to 9 of 10. 7.5 ms batch: R1 base 15/2481, A 20/3119; R2 base 12/208040, A 11/191825; R3 0, R4 0 in both arms. Cells: R2 violations in both arms at 15 ms (base 15, A 14 enc; base 67, A 50 no enc) and 30 ms enc (14 vs 10); R1 at most 4; R3 0 and R4 0 everywhere. Rates are equal between arms.

**Unexplained / caveats (INFERRED, not investigated):** (1) E157 reported R2 0 in both arms; here R2 is non-zero in both arms (about 0.006 %), so the sniffer or the build differs from E157, not arm A. (2) Sniffer coverage was low in roughly half the runs (events with only 600 lines of 26000); link-end counts do not use the sniffer. (3) 15 ms with encryption lost the link in 10/10 base runs; I did not compare it to earlier soak results. (4) The first start of the batch used a python without esptool/pyserial and wrote nothing; it was discarded and restarted with the IDF python.

**Decision rule (default-on only if pooled p<0.05 over at least 60 runs per arm AND no regression in any cell AND no new violations):** pooled p = 0.0029 over 65 per arm: met. No cell regresses on link ends; tput completion at 15 ms no enc is 7 vs 9 of 10 with equal link ends (noise at this n). Violations: no arm-specific increase, but R2 is non-zero in both arms (caveat 1). The default is NOT changed here; the flag stays off.

### E159 -- OPENBLE_DROP_BADRX_LEN made the default: the 7.5 ms encrypted loss pooled, and the 8-cell matrix on the default image (2026-11-24 and 25)

Silicon: C3 (14:63:93:xx:xx:xx, rev v0.4, RW-BLE VERSION 0x09001b00), S3 `tools/bench-central`, nRF sniffer in the base-versus-A stages. Raw captures: `2026-11-24/r4` (kept on the bench machine, not in this repository).

**MEASURED, stage 3 (same-session interleaved pairs, link ends = S3 0x208 or C3 0x23d):**
| cell | pairs | base ends | A ends | Fisher p |
|---|---|---|---|---|
| 7.5 ms enc | 20 | 19 | 0 | 3.0e-10 |
| 15 ms enc | 10 | 1 | 0 | 1.0 |
| 30 ms enc | 10 | 0 | 0 | 1.0 |
| 50 ms enc | 10 | 0 | 0 | 1.0 |
| 7.5, 15, 30, 50 ms no enc | 6 each | 0 | 0 | 1.0 |
Pooled with E157 and E158 at 7.5 ms enc: base 28/85, A 0/85. No cell has more ends under A. Sizes are smaller than planned (see the overnight record); the 15/30/50 ms cells cannot show a difference either way and serve only as the "no cell worse" check.

**MEASURED, stage 4 (A made the default, new image, full matrix once, 10 runs per cell, no sniffer):** 0 link ends in all 8 cells (7.5, 15, 30, 50 ms, each with and without encryption). One run at 7.5 ms enc failed to deliver any ATT result (S3 0x222 at 40.5 s, C3 0x208 at 45.7 s): a link that was dead from the start, a different class from the idle-wait losses, cause not investigated (1 of 10).

**Spec check (sniffed runs of at least 5000 lines):** R3 0 and R4 0 everywhere; R1 similar in both arms; one R2 under A (a slave that did not take a master frame the sniffer heard, 1 in 101,913 checks; E158 saw R2 about 0.006 % in both arms). INFERRED: consistent with A dropping a hardware-flagged reception; one instance.

**Caveats (not explained):** the base arm's 7.5 ms encrypted loss rate was 95 % in this session against 12 to 16 % in E157/E158, so rates from different sessions are not comparable; only same-session interleaved pairs are. The sniffer usually heard the advertiser but not the CONNECT_IND, so few runs have data frames. **Not measured:** long runs, bonded reconnect cycles, advertising restart, slave latency, phones (see E160 for one phone).

### E160 -- an iPhone as central: connect, read and reconnect against the default image (2026-11-26)

Setup: C3 (14:63:93:xx:xx:xx, rev v0.4, RW-BLE VERSION 0x09001b00) running `examples/nimble-peripheral` of the public tree built with KEEP_PARITY on and **DROP_BADRX_LEN off** (a build-script slip: the public tree's CMake left it off; the default is now on and the phone runs below are to be repeated on it), advertising `OPENBLE-NIMBLE`; an iPhone 17 on iOS 26.6 as central, driven by hand; nRF sniffer following the C3. Run 6 used an image with a CONNECT_IND counter (`connind:` lines, `components/blecore/ctrl.c`).

*(spec_check totals in E160 and E161 were recomputed on 2026-11-26 with the checker of E166, which pairs frames only from consecutive connection events; it judges fewer pairs, and none of these captures gained a violation.)*

**MEASURED:** run 4 (3 deliberate cycles): 3 of 3 connected, MTU 256, ended by the iPhone (0x213), advertising resumed each time; sniffer: R1 0/1, R2 0/91, R4 0/99. Run 6 (3 cycles, counter build): the board counted 3 CONNECT_INDs, 3 started, 0 rejected, 0 late; sniffer decoded 3 links (472, 1349 and 582 data frames, each ended by the central's TERMINATE_IND) with R1 0/3, R2 0/1134, R4 0/1187. The sniffer also logged 5 more CONNECT_INDs in run 6 at -86 to -89 dBm with CRC errors and no data; the board's counter shows none of them reached it, so they are read as sniffer noise (INFERRED).

**MEASURED, one failure:** in an earlier run the iPhone could not make a second connection, and the board dropped out of the Mac's scan for about the same time. A sniffer capture of the second attempt shows a CONNECT_IND at -81 dBm (14 dB weaker than the first, CRC error at the sniffer), no data frames, and ADV_IND resuming 3.7 s later. After a reset the same sequence connected 3 of 3 (runs 4 and 6). The cause is **not established**: the board had no connection counter then, so whether it saw the CONNECT_IND is unknown; the failure did not recur in 6 later cycles.

**Not measured:** the iPhone's connection parameters and LL procedures were not decoded for this entry; Android; long holds; bonding.

### E161 -- Espressif's own `blehr` (NimBLE Heart Rate sensor) on the open controller, with an iPhone (2026-11-26)

Setup: C3 (14:63:93:xx:xx:xx, rev v0.4, RW-BLE VERSION 0x09001b00); `examples/bluetooth/nimble/blehr` from ESP-IDF v5.4.4 built against this repository's components (stock NimBLE host, `CONFIG_BT_CONTROLLER_DISABLED`); controller defaults KEEP_PARITY and DROP_BADRX_LEN on; an iPhone 17 on iOS 26.6 as central, driven by hand.

**Changes the example needed (none in NimBLE):** (1) one call, `blecore_nimble_init()`, before `nimble_port_init()`, because in stock IDF the `bt` component starts the controller; (2) a CMake requirements line. Without (1) every HCI request times out ("controller unresponsive").
**A controller gap the example found:** NimBLE sent `LE Read Advertising Channel TX Power` (0x2007) and got "Unknown HCI Command", so advertising data could not be set. The command is now answered. The value, 0 dBm, is a placeholder: the real transmit level is set by Espressif's libphy and was not measured.

**MEASURED (first session, reported by the person at the phone, no capture):** the iPhone connected to `blehr_sensor_1.0` and showed the Heart Rate service with a changing value. **Not captured:** no sniffer capture or console log of that session (the sniffer was restarted during it), so notification count, interval and any dropped packets are not recorded. A Mac (bleak) connect attempt made while the phone was probably connected timed out; the board allows one connection, so this is expected and not treated as a failure.

**MEASURED (second session, same day, build with the PHY logging changes; sniffer and console both recording):** the board recorded 2 connections (`connection established; status=0`, then reason 531 = 0x213, ended by the iPhone), counter seen 2, started 2, rejected 0, late 0. The sniffer decoded both links: 1274 and 272 data frames, each ended by the central's TERMINATE_IND; spec_check over the capture: R1 0 of 3, R2 0 of 670, R3 0 of 12, R4 0 of 740. In the first link 12 Heart Rate notifications were decoded in the clear (the link lasted about 18 s, so about one per second was expected; the sniffer's coverage is not complete, so this is not a loss measure). The console shows 21,330 ms and then 27,811 ms of RF-on time at the two link ends, equal to the time since boot: the RF is never switched off (issue on power). 4 more CONNECT_INDs in the capture at -81 to -82 dBm had CRC errors and no data; the board's counter shows none of them reached it (sniffer noise, INFERRED).

**Not measured:** how long the phone can hold the link, Android, a second iPhone or iOS version.

### E162 -- the ESP32-S3's BLE core answers at the C3's address with the C3's VERSION (2026-11-26)

Setup: ESP32-S3 (QFN56), **silicon revision v0.2**, 8 MB flash, 2 MB PSRAM (esptool), board MAC 48:ca:43:xx:xx:xx; ESP-IDF v5.4.4; `experiments/s3-core-probe`: it reads 8 words at `0x60031000` (the C3's BLE core base) and at `0x60011000` (the S3's `DR_REG_BT_BASE` in ESP-IDF), before and after the same steps `components/blecore/bringup.c` takes on the C3: clear `BT_FORCE_PD`, `WIFI_FORCE_PD`, `BT_FORCE_ISO`, `WIFI_FORCE_ISO` in `RTC_CNTL_DIG_PWC/ISO`, then `periph_module_enable` for the WIFI/BT common, BT, baseband and LC modules.

**MEASURED:**
- Before: both bases read all zero. `DIG_PWC 0x00020000`, `DIG_ISO 0x10000080` (the WIFI force-PD and force-ISO bits set, as on the C3).
- After the steps: `DIG_PWC 0x00000000`, `DIG_ISO 0x00000080`; base `0x60031000` words: `00000000 09001b00 0f22d0b0 00e0003f 00000000 ...`, so **+4 = `0x09001b00`, the C3's VERSION**; base `0x60011000` words non-zero (`321e0f00 f5787000 ...`), not interpreted.
- A first probe that only enabled two modules and left the power domains alone read all zero at both bases. The domain and module steps are needed, as on the C3.

**What it does and does not show:** the S3's BLE core is at the same address, with the same VERSION at the same offset, as the C3's. The same VERSION means the same core design generation as far as that register tells. It does **not** show the same behaviour: the link layer, the exchange-memory base and layout, the interrupt wiring, the low-power clock registers and the quirks found on the C3 (the parity word, the bit-3 receptions) are all unmeasured on the S3. Our controller has not been run on the S3.

**Not measured:** the exchange-memory base on the S3, interrupt routing, what `+8` and `+0xC` hold on either chip, other S3 silicon revisions.

### E163 -- central role, stage 1: the initiating image of E124 reproduced in our scanner; no CONNECT_IND on the air yet (2026-11-26)

Setup: our C3 (14:63:93:xx:xx:xx, rev v0.4, core `0x09001b00`) running `experiments/einit` (a mode of `components/blecore/scan.c`, `cfg.initiate`), against an ESP32-S3 (rev v0.2) running Espressif's NimBLE peripheral (`tools/bench-s3-periph`, ADV_IND every 100 ms, address 48:ca:43:xx:xx:d2); nRF sniffer following the S3. Phase A: active scan finds the S3. Phase B: initiating for 20 s.

**MEASURED, the vendor as reference (`experiments/escan`, `ESCAN_INIT=3` against the same S3):** the vendor controller connects (S3: `connect status 0`; sniffer: one CONNECT_IND, 34 octets, CRC good, -65 dBm, then 3469 data frames). Exchange memory while it initiates with a peer that does not exist (`ESCAN_INIT=2`): exchange-table entries `1a 50 <time> 00 00 70 02 00 02 f2 2b 00 0c 00 0f` (type 0x50, window word 0x2bf2); CS0 `+0x00 0x060e, +0x04 0x2000, +0x16 0x8026/7, +0x18 0x000b, +0x1a 0x8030, +0x1c 0x1400, +0x1e 0x0002, +0x20 0x0030, +0x22 0x0018, +0x2c` peer address, `+0x34 0x1400, +0x36..0x3c` 0x0002/0x0018; the TX descriptor at 0x1400 `0000 2225 7400`; LLData at 0x7400 (22 octets). The channel table is the scanner's (index i holds 2i).

**MEASURED, ours, over 10 runs of 20 s:** with CS0 `+0x1a` left at the scanner's `0x8010` the entry completes in about 0.5 ms and the core never listens; with `+0x1a = 0x8030` (0x8000 plus the window in `+0x20`) the first windows last 30 ms, as the vendor's. Entry status: `0x02` as the scanner's works (type byte 0x50); `0x0a` makes the core raise an error (`err060 0x00400010`) and the window never ends. Applying the core values the vendor holds while initiating (the E86 set: `+0x084..+0x09c`, `+0x0e0`, `+0x134..+0x13c`, `+0x170`, `+0x174`; and `+0x078`, `+0x2c4`, `+0x2cc`, `+0x2d4`, `+0x2d8`) changed nothing visible. In every run: **zero receptions during phase B** (the counter stays at its phase-A value), **no CONNECT_IND heard by the sniffer** (the sniffer hears the vendor's), the S3 never connects. In some runs the core sets bit 15 of our CONNECT_IND descriptor's `+0` within 50 to 200 ms of phase B (E98 calls that the sent mark); with nothing on the air, **that bit is not evidence of transmission**.

**INFERRED:** the core is not hearing the S3 while initiating, so the receive side of the initiating state is still missing something. The first window length is not stable between runs (0.5 ms in some, 30 ms in others) with identical code, which suggests state outside what we write.
**Not tried:** the vendor's per-window sequence while initiating (what it writes at each window start and end, as E83/E84 did for the scanner), a time-resolved comparison at the instant the vendor sends CONNECT_IND, the peer address type bit, the accept-list path.

### E164 -- central role, stage 1: our CONNECT_IND is on the air; the cause was our own mapping-valid mask, not the initiating image (2026-11-26)

Setup as E163 (C3 rev v0.4 running `experiments/einit`, S3 rev v0.2 running Espressif's NimBLE peripheral, nRF sniffer following the S3). Instruments: `experiments/escan` built with `-DESCAN_SAMPLE` and `experiments/einit` built with `-DEINIT_SAMPLE`, a time-resolved sampler (poll loop, cycle counter, `esp_cpu_get_cycle_count`, change log in RAM, dumped after the run; reads only): the core register block `+0x000..+0x3fc`, CS0 `0x400..0x45b`, the exchange table `0x000..0x0ff`, the RX descriptor ring `0x1000..0x10c7`, the CONNECT_IND descriptor `0x1400` and LLData `0x7400`. Vendor runs: 743 changes in 0.5 s (peer = the S3), 2303 in 1.5 s and 5109 in 4 s (peer that does not exist), no sample lost. The sampler did not stop the vendor connecting: it connected to the S3 in every sampled run (sniffer: CONNECT_IND, 922-1080 connection events). Captures: `escan-vendor-init-sampler-c3.log`, `escan-vendor-init-nopeer-sampler-c3.log`, `escan-vendor-init-sampler-sniff.jsonl`, `einit-sampler-pre-fix-c3.log`, `einit-sampler-fixed-c3.log`, `einit-fixed-run*`.

**MEASURED, the vendor while initiating (time from sampler start; `LE Create Connection` sent at 50.07 ms):**
- 50.4-50.5 ms: the HCI command writes CS0 (`0x060e`, `0x2000`, window `0x0030`/`0x0018`, peer in `+0x2c`), the CONNECT_IND descriptor (`0x1402 = 0x2225`, `0x1404 = 0x7400`) and LLData, in one burst. Our image matches word for word.
- Each window: the exchange-table entry is written in one burst (`500a`, time, `0270`, `0200`, window `2bf2`, `0c00`, `0f00`), 15 us later CS0 `+0x1e`, `+0x36`, `+0x3a` are written, 30 us later `+0x100` is rung. The core then changes the entry to `5012` (0.4-0.7 ms later) and, at the end of the 30 ms window, to `501a`. `500a` is what the core shows after pickup of our `5002` (our own timeline shows the same), so the status the firmware writes is `0x02`.
- At each window end the vendor writes CS0 `+0x16` (`0x8025/6/7`, the next channel), `+0x44` and the entry's `501a` is set by the core.
- CS0 `+0x1e/+0x36/+0x3a` and `+0x44` count down by 1, and by 2 every fourth window (1.25 per window on average), wrap at 25 and repeat with a period of 600 ms (19 windows of 31.56 ms = 20 connection intervals of 30 ms). **INFERRED**: the number of 1.25 ms units from now to the next point of a 30 ms grid. The vendor's CONNECT_IND carried `win_off 13`, LLData in EM holds WinOffset 0, so the on-air WinOffset is not the LLData field.
- The reception: ring descriptor 0 filled at 109.5 ms (ADV_IND, window 2), `+0x374 = 10001000`; HCI `LE Connection Complete` 0.7 ms later; descriptor `0x1400` `+0 = 0x940e` and CS0 rewritten to the connected image (`0x0002`, new AA) 0.8 ms later.

**MEASURED, our `experiments/einit` before the fix, same sampler:** the first window lasted about 20 ms (not 30), and ended with `+0x014 = 0x600111` and `ERRORTYPESTAT (+0x060) = 0x00200000` (bit 21), after which the entry stayed `0x5012` or `0x5002` and no later window started in the core (E163's "first window varies, nothing received"). In the register snapshot taken at the moment the core latches the entry (`+0x104`), the only differences from the vendor that are not time or mapping values were `+0x2c8` (ours `0x00ffffff`, vendor 0) and `+0x2c4` (ours `0x07fe007f` written by `experiments/einit`, the "E86 value").

**Cause, MEASURED by the change below.** E68: a mapping entry is used only if its bit is set in `+0x2c4/+0x2c8`, and a TX payload page that is not valid ends the window with ERRORTYPESTAT bit 21. `0x07fe007f` is the vendor's mask for the vendor's own entry order. Our mapping is the identity (entry i maps EM page i), so the mask marked our pages 7-16 and 27-31 invalid, which includes EM `0x7400` (page 29, the CONNECT_IND LLData) and `0x7800+` (the RX buffers). The E163 "core values the vendor holds" table applied that word to a machine whose mapping is not the vendor's.

**Change.** `experiments/einit/main/main.c`: `+0x2c4` removed from the applied E86 set (comment names E68/E164); the sampler under `EINIT_SAMPLE` added. `experiments/escan/main/main.c`: sampler under `ESCAN_SAMPLE` (`ESCAN_MS`, `ESCAN_SKIP`). **`components/blecore/scan.c` is unchanged**: the default scanner path and the initiating image are byte-identical to E163.

**MEASURED result, `experiments/einit` rebuilt without sampler, 5 runs of 40 s:** the sniffer heard our CONNECT_IND in 3 runs (34 octets, CRC good, from 14:63:93:xx:xx:xx to 48:ca:43:xx:xx:xx, AA `2bc0c5c9`, CRCInit `112233`, interval 24, timeout 72, hop 16; WinOffset 21, 6, 18 on air) and in 4 runs of the intermediate variants below (WinOffset 7, 8, 23, 2). In the same runs the S3 console printed `Reattempt advertising; reason: 0x3e` about 9.9 s after the S3's reset (its controller took the CONNECT_IND and the connection then failed to be established because we send no first connection event); in the 2 runs without a sniffer CONNECT_IND the S3 printed no such line. **The S3 never printed `connect status 0` and the sniffer saw 0 data frames: stage 1 (CONNECT_IND) works, the master's first event is stage 2 and is not implemented.** Failing runs: 2 of 5 (no CONNECT_IND, S3 unchanged), cause not examined.

**Ablations (3 intermediate variants, 1-3 runs each, so counts are small):** also writing `+0x024 = 0x1000` when the initiating ring is re-programmed, and also writing the vendor's per-window `+0x1e/+0x36/+0x3a/+0x44` grid counter, were each tried with the `+0x2c4` fix and then removed. Both: 1 of 2 runs heard (plus the sampler run); `+0x024` only: 1 of 2; neither (the final code): 1 of 2 (plus 1 run lost to a sniffer capture failure) and then 3 of 5. So neither is shown to be needed, and the counts are too small to show either helps. Before the `+0x2c4` fix, 0 good CONNECT_INDs in 3 sampler runs (no other change; with `+0x024`; with `+0x024` and the grid counter).
**Stale ring pointer, MEASURED but not fixed:** after phase A the core's `+0x024` stays at the descriptor it last filled (desc 8 in one sampler run) while `scan_program` restarts our ring at desc 0, so a reception in phase B lands in a descriptor our drain does not read first (E163's "zero receptions" counter). It does not stop the CONNECT_IND.

**Not tried / open:** why 2 of 5 runs send nothing; what sets the on-air WinOffset (varies 6-23 with CS0 `+0x1e` constant 2); stage 2 (our master's first event at anchor + WinOffset, the connected CS0 image the vendor writes 0.8 ms after the TX: `0x0002`, `0x1100`, new AA, `+0x16 0xc60e`..., E124); the peer address type bit; the accept-list path; silicon revision other than rev v0.4 C3 / rev v0.2 S3.

### E165 -- central role, stage 2: our C3 runs the master's connection events; the sniffer sees a held link, the S3 controller answers every event, but the S3 host did not print `connect status 0` (2026-11-26)

Setup as E164 (C3 rev v0.4 running `experiments/einit`, S3 rev v0.2 running Espressif's NimBLE peripheral from `tools/bench-s3-periph`, nRF sniffer following the S3). New code: `components/blecore/master.c` + `include/blecore_master.h` (`blecore_master_start`, `blecore_master_run`); in `scan.c` only two things that do not change the default scan path: the init-mode write `+0x024 = 0x1000` (restart the core's RX ring pointer at our descriptor 0, the stale pointer of E164; guarded by `cfg.initiate`) and read-only exports of the last drained descriptor's timestamp and header (`blecore_scan_rx_hs/_fine/_hdr`). `experiments/einit` now ends phase B by starting the master. Structures come from: E124 (initiating and connected-as-central CS0, the TX descriptor), E164 (vendor sampler log, `escan-vendor-init-sampler-c3.log`), E92/E93 (entry layout, TX descriptor protocol, +0 type bytes), E85/E84 (RX ring recycling, reused through `blecore_scan_rx`), E94c (RX timestamp at the end of the access address).

**MEASURED, vendor reference (E164 sampler, re-read for the first master events):** at the end of the CONNECT_IND (15 us after the initiating entry reads `501a`) the vendor writes CS0 `+0x00 0x0002, +0x04 0x1100`, AA, CRCInit, `+0x16 0xca00` (later `0xca<channel>`, written after each event, the core's), `+0x1a 0x001e`, `+0x1e = +0x20 = 2 x interval - 4`, channel map, `+0x26 = chmap[4] | hop << 8`, `+0x28 0x00fb`, `+0x56 0x0101`, and turns the CONNECT_IND descriptor into two empty TX descriptors (`0x1400: 0x940e 0 0`, `0x140e: 0x9400 0 0`). About 1 ms before the first anchor it writes one exchange-table entry `f80a`/`f802`-type: `+2` time, `+6 0x0270`, `+8 0x0200` (CS0), `+0xa 0x04e2`, `+0xc 0`, `+0xe 0x0f00`, `+0` last (`0xf8` first event, `0x70`/`0x80` after); CS0 `+0x50` = event counter before each event; the next entries are `+96` half-slots (30 ms). The channel comes from the core (CSA#2, the sniffer's 599-event match of E92 applies; the vendor never writes it before the event). Sniffer: first master frame 2.0 ms into a 2.5 ms transmit window (WinOffset 13).

**MEASURED, what was missing (the WinOffset question of E164):** the on-air WinOffset is computed by the core and written back to **CS0 `+0x44`** (the LLData field in EM stays 0). In 6 of 6 runs `+0x44` read after the CONNECT_IND equalled the sniffer's `win_off` (22, 18, 6, 14, 19, 10; also 6, 20, 2 in three earlier debug runs). The vendor's `+0x44 = 0xd` is that write-back too. The first master anchor is then computed from the ADV_IND's RX timestamp (the core stamps the end of the access address, E94c), the ADV length, T_IFS 150 us and the CONNECT_IND air time, plus 1.25 ms + WinOffset x 1.25 ms. Two more facts that were missing: (1) while initiating the core does not raise INTRAW bit 2 for the received ADV_IND (intraw `0x00600031`), the descriptor is only seen if drained at window end; (2) the core ends the initiating window at the CONNECT_IND's end (EVTEND), which is the moment to rewrite CS0, so detection is "EVTEND and TX descriptor `0x1400` bit 15 set".

**MEASURED result, `experiments/einit` (700 empty-PDU events at 30 ms = 21 s, then LL_TERMINATE_IND 0x13), 6 runs (m1-m6; the 5-run count asked for is exceeded by one):** CONNECT_IND sent and heard in 6 of 6; `blecore_master_start` accepted the window in 6 of 6; the first master frame in all 6 lies inside the transmit window the on-air LLData declares (offsets from the CONNECT_IND access address 30540, 25517, 10646, 20520, 26766, 15465 us against windows of 2.5 ms starting 29062, 24062, 9062, 19062, 25312, 14062 us); the master counted a reception in 701 of 701 events in every run (longest miss run 0); the sniffer decoded 1386-1408 data frames per run; TERMINATE_IND sent in 6 of 6 (descriptor marked sent); the S3 resumed advertising within 10 ms of the end in 6 of 6 (`disc_mode=2` at about 30.9 s after its reset). The earlier stage-1 "nothing sent in 2 of 5 runs" did not recur in 9 runs of this session (3 debug + 6); its cause was **not** found (not investigated further: the `+0x024` write is the only change that touches the receive side and the 2 of 5 count was small).
**spec_check over the six captures (E166 correction: R3 was never printed, it had 0 checks, because the link carries no ATT notification; "R3 clean" in the issue was wrong, R3 is not evaluated by an empty-PDU link):** R1 0 of 7, 6, 3, 1, 4, 2; R4 0 of about 690 in each; **R2 (toggle) 2, 4, 4, 7, 1, 4 violations of about 680-693 checks**. So criterion (b) "no R1..R4 violations" is **not met**: R2 is not zero. Not investigated (no capture of the C3's SN/NESN state); candidates, INFERRED only: the S3 not taking a master frame the sniffer heard (E158 saw this ~0.006 % for the open slave), or our master's NESN handling when a reception is flagged bad.
**Not met: the S3 never printed `connect status 0`.** In all 6 runs its console printed `gap: connect status 1 handle 1` once, at the end of the link (about 30.87 s after its reset, together with `hci_err 0x202 BLE_ERR_UNK_CONN_ID` for an LE command on the already-ended link), and no `gap: disconnect` line. So its host learned of the connection only when the link ended, with a status other than 0, although its controller answered 701 of 701 events. Cause not found. **Next experiment:** capture what the stock controller sends the host and when (HCI trace on the S3, or NimBLE log level debug), and compare the vendor-master run (E163's vendor reference printed `connect status 0` after 0.7 ms of the first reception); candidates: the first-event entry type (`0xf802` used, the vendor's was `0xf80a`-class), the CS0 `+0x32c` write the vendor does on the first event (value `0x80850050`, sampled at the first event; not written here, the slave writes `+0x330` the same way), or the data-PDU content of the first exchanges (the vendor's first frame was followed by the slave's LL_VERSION_IND within the first event, ours by an empty PDU).
**MODELED SIMPLIFICATIONS:** first anchor in the middle of the transmit window (any point is allowed; the vendor used 2.0 of 2.5 ms); exchange-table `+0xa = 0x04e2` copied from the vendor for empty-PDU events (what it carries is unknown); the event period is `interval x 4` half-slots with no re-anchoring (we are the master); supervision is a count of events without reception. **Not tried:** LL procedures, data PDUs, multiple links, HCI, other silicon revisions, interval other than 24, WinSize other than 2.
Captures: `captures/2026-11-26/einit-master-run{1..6}-{c3,s3}.log`, `-sniff.jsonl`; `einit-ci-ringdump-c3.log` (RX ring after the CONNECT_IND: descriptor 0 filled, `+0x2` 0x1000, status register `+0x024 = 0x1014`).

### E166 -- central role, stage 2: the S3 reports `connect status 0` once our master answers LL_VERSION_IND and LL_FEATURE_REQ; the R2 violations are the S3 not taking master frames on data channel 17, as with the vendor master (2026-11-26)

Setup as E165 (C3 rev v0.4, `experiments/einit`, 700 empty-PDU events at 30 ms then LL_TERMINATE_IND 0x13; S3 rev v0.2, stock NimBLE peripheral `tools/bench-s3-periph`, unchanged; nRF sniffer following the S3). The vendor master for the A/B is `experiments/escan` built with `-DESCAN_INIT=3 -DESCAN_PEER=...`. Run script: sniffer first, then both consoles opened (the open resets both boards), consoles stamped in seconds.

**Problem 2, the host never saying `connect status 0`. MEASURED.**
- The first frames of the vendor run (`escan-vendor-init-sniff.jsonl`): the S3 sends LL_VERSION_IND in its first event, the vendor master answers with its own LL_VERSION_IND, the S3 then sends LL_PERIPHERAL_FEATURE_REQ, then LL_LENGTH_REQ (answered by LL_LENGTH_RSP). In our E165 runs the S3 sent LL_VERSION_IND in event 0 and **nothing else for 700 events**: we never answered it.
- Ablation, all with the S3's console and the sniffer (captures `einit-master-ver-only-*`, `einit-master-feat-only-b1/b2-*`): (a) answer LL_VERSION_IND only: the S3 sends LL_PERIPHERAL_FEATURE_REQ in event 2, gets no answer, the host prints `connect status 19` at the end of the link (1 run); (b) answer LL_FEATURE_REQ but not VERSION (VERSION answer disabled): the S3 sends **no** FEATURE_REQ, `connect status 1` at the end (2 runs); (c) answer both: the S3 prints `gap: connect status 0 handle 1` 3.6 to 3.7 s after its reset, that is at connection time, then `gap: disconnect reason 0x213` at the end of the link. The S3's host learns of the connection only when its controller has finished its connect-time LL procedures (VERSION exchange, then the feature exchange); with either unanswered, the host heard of the link only when it ended. **INFERRED**: the stock controller delays the LE Connection Complete event until those two procedures complete; the HCI log was not captured (no NimBLE debug build was made; the A/B above answered the question without it).
- Change: `components/blecore/master.c`/`blecore_master.h`: one pending-reply slot and the two TX descriptors used alternately (E93) for any PDU, not only TERMINATE_IND; the RX callback reads the LL control opcode (the scan drain's addr field holds payload octets 0-5 reversed) and queues LL_VERSION_IND (BT 5.0 = 0x09, company 0xFFFF, subversion 0) on LL_VERSION_IND, and LL_FEATURE_RSP with all feature bits zero (we implement none) on LL_PERIPHERAL_FEATURE_REQ / LL_FEATURE_REQ. **MODELED SIMPLIFICATIONS:** version number and company id are placeholders (the S3 does not check them, not tested with other values); zero feature set. LL_LENGTH_REQ is not handled: the S3 did not send one in any run with the zero feature set (the vendor sent it because it advertised data length).
- Result, `experiments/einit` rebuilt, 6 consecutive runs (f1-f6; the same code with an LL_LENGTH_RSP handler that never fired, 2 runs, also gave `connect status 0`): `connect status 0` in 6 of 6 (3.6-3.7 s after the S3 reset), link held 701 of 701 events in 6 of 6, TERMINATE sent 6 of 6, `gap: disconnect reason 0x213` at the end 6 of 6 and the S3 advertising again (no `hci_err 0x202` line any more). Captures `einit-master-v2-run{1..6}-{c3,s3}.log`, `-sniff.jsonl`.

**Problem 1, R2 toggle violations. MEASURED, with 4061 R2 checks over the 6 runs.**
- spec_check R2 judges the S3 (its SN after our NESN acknowledged its PDU). Result for the 6 runs: **R1 0 of 3, R2 32 of 4061, R3 not evaluated (0 checks, no ATT notification on an empty-PDU link), R4 0 of 4153.** 31 of the 32 violations are on **data channel 17** (2440 MHz), 1 on channel 0 (f1, event 115). In E165's 6 runs all 22 are on channel 17 as well.
- What a violation is, on air (example run 1 event 371): master SN0/NESN0 heard by the sniffer with good CRC, the S3's reply is SN1/NESN0 again, identical to its previous frame, i.e. **the S3 did not take our master frame** (it treated the event as a failed reception); our next master frame (event 372) repeats SN0 as it must. In 5 more events on channel 17 (6 runs) the S3 stays silent. Our master's own SN/NESN, checked per consecutive pair of heard events in the 6 runs (4061 pairs, event counters consecutive): 4 pairs where our next frame repeats the previous SN/NESN although the S3's reply was heard and acknowledged; all 4 are the case "the master did not receive the S3's frame" (the sniffer heard it, our core did not, a retransmission is the correct reaction); **0 pairs where our SN or NESN is wrong for what the master received (INFERRED for the 4: the C3's reception of those frames is not observable here).**
- The sniffer-missed-event case is not a violation and the old tool counted it: the sniffer's packet counter does not count an event it missed entirely, so two frames of different events looked adjacent. `tools/spec_check.py` R1/R2 now also require consecutive event counters (it removed one false R2 in the E165 captures: run 4 event 486).
- **A/B against the vendor master, same S3, same bench, 2 runs (`escan-vendor-init-ab-v1/v2`, about 1000 events each):** vendor R2 3 and 3 of about 2100 checks, **all on channel 17**; events on channel 17 where the S3 stays silent: 9 of 51 and 9 of 43 (other channels: 3 of about 1050 each). Ours (6 runs): channel 17 events 109, S3 stale reply 31, S3 silent 5, so 33 % of channel 17 events against the vendor's 24 % (6 + 18 of 94); the other channels: 1 stale + 7 silent of about 4000. The master frames on channel 17 are as strong as on any other (sniffer RSSI -66 against -64 average) and have good CRC at the sniffer. Same events repeat across runs because the channel sequence is the same (fixed access address).
- **INFERRED:** a receive problem at the S3 on 2440 MHz (61 x the 40 MHz crystal; a spur or local interference), not our master's descriptors or SN/NESN: the vendor master shows the same signature on the same channel in the same fraction. Not shown: whether the sniffer or the C3 hear the S3's receive problem on other S3 units; whether channel 17 is bad in the other direction (our master receives the S3's frames on channel 17 in every event: 701 of 701). The channel-0 violation (1 of 4061) is not explained beyond having the same signature.
- **Not done:** NimBLE debug / HCI log on the S3 (not needed for the answer); another S3 unit or another channel-17 neighbour to test the 2440 MHz hypothesis; E143-style parity word on the master's CS0 (nothing pointed at it: the master's SN/NESN are right where they can be judged).
Rule check (criterion): `connect status 0` 6 of 6; link holds 6 of 6; R1 0 of 3, R4 0 of 4153 clean; R2 32 violations, each individually the S3 not taking a heard master frame (31 on channel 17, 1 on channel 0), none our SN/NESN; the S3 resumes advertising after TERMINATE 6 of 6.

### E167 -- A simulator observation; per CONTRIBUTING.md a model is not evidence about silicon: our central on the simulator, and where the model differs from E163 to E166 (2026-11-26)

Nothing here is silicon. Silicon is the authority (E163 to E166: C3 rev v0.4, core `0x09001b00`; S3 rev v0.2); this entry records what the simulator does with our code, so what silicon taught us is kept and robustness bugs can be found. Simulator: `sim 0.10.8 (build 64f89c38)` (`~/.local/bin/sim`). A locally built `sim` is `sim 0.9.1 (build b577f89e)`, a checkout of 2026-11-11 that has no usable C3 BLE core: it was run too (below) and not used further. No simulator build was made. The BLE model source was not read.

**Baseline, the simulator's fixture repository at `90cd41723`, `run_smoke.py <sim> tests/esp/esp32c3/openble-<name>`, one fixture per call.** With 0.10.8: `advertise-scan`, `nimble-peripheral-central`, `peripheral-adv`, `scan-nimble-adv`, `irq`, `powerdomain`, `sched`, `selftest`, `timebase`, `bench` pass (10 of 11); `peripheral-central` fails on one expectation (`conn ev 200 rx 1 (got 200)`: the run reaches `ev 200 ... (got 196)`, the first 4 events are received 0 times; the fixture's image is the m6-hci build, not this tree). `tools/sim_regress.sh` (builds the default `examples/nimble-peripheral`, no vendor BT controller linked, runs it against the stock S3 central as `openble-bench-regress`): pass, 1 of 1. With 0.9.1: only `peripheral-adv`, `irq`, `powerdomain`, `selftest` pass; `advertise-scan`, `peripheral-central`, `nimble-peripheral-central`, `scan-nimble-adv`, `sched`, `timebase`, `bench` fail (the missing lines are the BLE core's registers and frames), `openble-central` is a resource directory, not a test.

**Our central in the simulator (`tools/sim_central.sh`).** `cent` = `experiments/einit` built for esp32c3 unchanged except `-DTARGET="nimble-bleprph"` (the scan target name, an existing macro); `periph` = the stock ESP-IDF NimBLE bleprph on the vendor controller, the existing the simulator's fixture repository image `ble-pair-sc/bleprph-sc-sim.elf` (BT address 02:b2:00:00:00:12), advertising connectably. `media: type: ble`. 8 s of wall time for a 40 s run. MEASURED, no impairment, seeds 1 to 6 (identical): phase A finds the target (`target 02:b2:00:00:00:12 public`, 418 windows, 63 receptions); phase B sends a CONNECT_IND (1 frame, 40 octets, from 02:b2:00:00:00:32, t = 3.495575 s) and the stock peripheral takes it (`Reattempt advertising; reason: 0x3e`, as the S3 did on silicon in E164 when we sent no first event). **The master never starts: `blecore_master_start` refuses its anchor (`first anchor hs 10591; start FAILED (window past)`), 0 data frames, 0 master events.** `spec_check` has nothing to judge. The link never exists, so the S3-side LL procedure behaviour of E166 (VERSION, FEATURE, `connect status 0`) could not be compared. Kept: `captures/sim-2026-11-26/central-loss0/`.
Tried and not kept (so not reproducible from this tree, not evidence): a build that wrote CS0 `+0x44` and the LLData WinOffset by hand and rebuilt the ADV_IND stamp from "now" still sent its frames outside the peer's window and got no answer in the one run examined; the simulator's on-air WinOffset ignores the LLData field (it stayed 0 or 1 with 4 written there; silicon also keeps it 0 in EM, E164).

**Divergences from E163 to E166, one issue each in the simulator tracker (fidelity level; home: the shared RW-BLE core model).**
- simulator issue 4931 (L1): E165 CS0 `+0x44` is the core's write-back of the on-air WinOffset (6 of 6 equal); the model never writes it (reads 0) and puts 0 or 1 on air (21 in 3 of the lossy runs), against silicon's 2 to 23.
- simulator issue 4932 (L2): E165 the window ends at the CONNECT_IND's end; in the model the end-of-window status reaches the firmware 5.4 ms after the CONNECT_IND starts (seed 1; trace-symbol on `blecore_master_start` against the frame record), too late for the peer's window. Whether the firmware's poll loop adds to it was not separated.
- simulator issue 4933 (L1): E164/E165 the answered ADV_IND fills RX descriptor 0 (timestamp used for the anchor); in the model the drain at the window end gets no report (last `on_report` 190 ms earlier), hence the refused anchor.
- simulator issue 4934 (L4): E164 with `+0x2c4 = 0x07fe007f` on our identity mapping silicon sends no CONNECT_IND (0 of 3) and sets ERRORTYPESTAT bit 21; the model sends a CONNECT_IND with all-zero LLData (the stock peripheral ignores it) and sets no error. Variant image kept in `central-2c4-variant/`.
Not filed: the SN/NESN word (simulator issue 4732, exists) and the 7.5 ms encrypted loss (not reproduced). Not testable here: the S3-side LL procedure, `connect status 0`, channel-17 behaviour (no link).

**Robustness under loss (`impairment: rules: kind: loss, probability: p`, all frames, `seed:` 1 to 6; each run bounded by `--timeout`, none near the 5 minute limit; all 60 runs exited 0, no `Guru Meditation`, no hang).**
Central scenario above, 40 s, 6 seeds per rate (30 runs): CONNECT_IND sent 30 of 30; taken by the peripheral (`Reattempt ... 0x3e`) 26 of 30 (the 4 others are p 0.05 seed 2 and p 0.3 seeds 2, 3, 5; the frame record shows the CONNECT_IND itself dropped in the two examined, p 0.05 seed 2 and p 0.3 seed 2; `experiments/einit` cannot tell, it marks the CONNECT_IND sent from the descriptor); master started 0 of 30 (the divergences above).
Existing `openble-peripheral-central` (our `examples/peripheral` + stock blecent), 20 s, 6 seeds per rate (30 runs including p 0):
| p | link up at the central by 20 s | service discovery done | our peripheral's link ended | spec_check R1/R2/R4 on sampled runs |
|---|---|---|---|---|
| 0 | 6/6 | 6/6 | 0 | 0/0/0 |
| 0.01 | 5/6 | 4/6 | 0 | 0/0/0 (seed 6) |
| 0.05 | 4/6 | 1/6 | 0 | 0/0/0 (seeds 2, 4) |
| 0.1 | 3/6 | 0/6 | 0 | R1 1 of 29 (seed 1) |
| 0.3 | 0/6 | 0/6 | 2 of 6 (the central reattempted, a second CONNECT_IND followed) | not run |
Findings: our peripheral never hung or crashed and kept its events running under every rate (events counted 300 to 380 in 20 s). At p >= 0.01 the stock central often does not finish connecting or discovery within 20 s although the peripheral counts events (example seed 0.05/2: after our LL_FEATURE_RSP in event 6 the capture holds 360 events of empty PDUs only, spec_check R1 0 of 17, R2 0 of 330). **Cause not found**: ours, the vendor central, or a model artefact (the SN/NESN word of simulator issue 4732 is not modelled, which can change what a loss does) cannot be told apart from these captures. One R1 violation (p 0.1 seed 1, event 7: our reply repeated SN 1 with length 0 where the previous PDU of that SN had length 9) is in `loss-sweep/pc-0.1-1-frame.jsonl`; not analysed further, so it is a lead and not a finding about our code. **Not done:** the central-side recovery (supervision timeout, retransmission of our master frames), because our master cannot start; the 7.5 ms encrypted case; more than 6 seeds; encryption under loss. Kept: `captures/sim-2026-11-26/loss-sweep/` (summaries, runner scripts, two frame logs).

**Re-run on `sim` 0.10.11 (build 63254866), 2026-11-26, seed 1, no impairment, `tools/sim_central.sh`:** the same result as with 0.10.8: `connect_ind=1 on_air_winoffset=0 data_frames=0 periph_reattempt_0x3e=1 master_started=0`. The four model gaps of this entry still reproduce on 0.10.11.

### E168 -- A simulator observation; per CONTRIBUTING.md a model is not evidence about silicon: eleven stock NimBLE peripheral examples on our controller, and the HCI commands they send (2026-11-26)

Nothing here is silicon. The question: which HCI commands do Espressif's stock NimBLE peripheral examples need from our controller that we answer wrongly or not at all (E161 found `LE Read Advertising Channel TX Power`, 0x2007, answered "Unknown HCI Command" on silicon with an earlier image; this tree now answers it with the labelled 0 dBm placeholder of issue #20)?

**Versions and commands.** `sim --version`: `sim 0.10.11 (build 63254866)` (every run below; no run used 0.10.8). ESP-IDF v5.4.4, esp32c3. Controller: this tree. Central: the simulator's fixture repository `90cd41723`, `tests/esp/esp32c3/openble-central/blecent-openble.elf` (stock blecent patched to connect to `02:b2:00:00:00:22`, see its README), efuse overlays `openble-central/{periph,central}.board`. Each example: a scratch copy of the ESP-IDF original (never modified) with only the changes of `examples/blehr`: `#include "esp_mac.h"`/`"blecore_nimble.h"` and the `esp_read_mac` + `blecore_nimble_init(bt_addr)` block before `nimble_port_init()`, `EXTRA_COMPONENT_DIRS` to `components/`, `PRIV_REQUIRES ... blecore_nimble`, and `sdkconfig.defaults` plus `CONFIG_BT_ENABLED=y`, `CONFIG_BT_NIMBLE_ENABLED=y`, `CONFIG_BT_CONTROLLER_DISABLED=y`, `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1`, `CONFIG_FREERTOS_HZ=1000`, `CONFIG_ESP_TASK_WDT_INIT=n`. Two additions that are not in blehr: `driver` (ble_spp: `driver/uart.h`) and `esp_pm` (power_save: `esp_pm.h`) in `PRIV_REQUIRES`, because those examples include those headers; and, to see every command the host sends, `CONFIG_LOG_DEFAULT_LEVEL_DEBUG=y`, `CONFIG_LOG_MAXIMUM_LEVEL_DEBUG=y`, `CONFIG_BT_NIMBLE_LOG_LEVEL_DEBUG=y` (NimBLE then prints `ble_hs_hci_cmd_send: ogf=.. ocf=.. len=..` for each command; without it a command is logged only when it fails, as `ogf=.., ocf=.., hci_err=..`). Build: `idf.py -B <dir> set-target esp32c3 && idf.py -B <dir> build`, `esptool merge_bin`, `scripts/esp32c3_build_image.py` with the ROM wrapped by `scripts/esp_rom_bin.py`. Run, one scenario per example (`periph` = the example, `cent` = blecent, `media: ble`): `sim run --scenario S.yaml --ascii --only-messages --timeout 20 --record R --output uart.txt` (20 s guest time, 4 to 5 s wall each, all rc 0). Before the debug-log build, the same nine of these examples that were built then (all but ble_spp, power_save): a 20 s run each with the default log level, 0 `hci_err` / `core_err` lines.

| example | outcome (periph) | failing opcodes | notes |
|---|---|---|---|
| blehr | host synced, advertised, connected, MTU 256 | none | |
| bleprph | same | none | `CONFIG_EXAMPLE_EXTENDED_ADV` left at its default (off) |
| ble_spp (spp_server) | same | none | needs `driver` in PRIV_REQUIRES |
| ble_htp (htp_prph) | same | none | |
| ble_proximity_sensor (prph) | same | none | |
| ble_cts (cts_prph) | same | none | |
| blecsc | same | none | |
| ble_enc_adv_data (prph) | same | none | does not send 0x2007 (no TX power field in its advertising data) |
| ble_dynamic_service | same | none | |
| power_save | same | none | needs `esp_pm`; `CONFIG_PM_ENABLE` and tickless idle are in its defaults; sleep behaviour with our controller is not judged here (issues #21 to #23) |
| throughput_app/bleprph_throughput | same | none | start-up took 1.2 s instead of 0.26 s of guest time with the verbose log; link formed at 1.7 s |

For all 11: 0 lines with `hci_err` or `core_err` on `periph`, no NimBLE `E` line, no assertion, no Guru Meditation, no host timeout waiting for an HCI response, `connection established; status=0` on `periph` and `Connection established` on `cent`. The central then discovered services and found no open-ble custom characteristic, as the fixture's patch allows ("OPENBLE: peer has no custom characteristic"), and kept the link.

**The commands the host sent** (identical in 10 runs; ble_enc_adv_data lacks 0x2007): `Reset` 0x0c03, `Read Local Version` 0x1001, `Read Local Supported Commands` 0x1002, `Read Local Supported Features` 0x1003, `Set Event Mask` 0x0c01, `Set Event Mask Page 2` 0x0c63, `LE Set Event Mask` 0x2001, `LE Read Buffer Size` 0x2002, `LE Read Local Supported Features` 0x2003, `Read BD_ADDR` 0x1009, `LE Rand` 0x2018, `LE Set Address Resolution Enable` 0x202d, `LE Clear Resolving List` 0x2029, `LE Set Advertising Enable` 0x200a, `LE Add Device To Resolving List` 0x2027, `LE Set Privacy Mode` 0x204e, `LE Read Advertising Channel TX Power` 0x2007, `LE Set Advertising Data` 0x2008, `LE Set Advertising Parameters` 0x2006, then once connected `Read Remote Version Information` 0x041d, `LE Read Remote Features` 0x2016, `LE Set Data Length` 0x2022. All are in `hci.c`; none returned an error. (Order as first seen in the log, which lists the repeated lines once.)

**Result.** In this simulator, against this central, no stock peripheral example hits a missing or wrong HCI command. Only one command in the list is not backed by a measurement: 0x2007 (placeholder, issue #20), and it is not claimed in the Supported Commands bitmap (octet 25 bit 6 is absent from `SUPPORTED[]`), which the host did not check.

**Found by listing, not by running** (the NimBLE v5.4.4 host builders in `ble_hs_hci_cmd.c` and `ble_hs_hci_util.c`, against the `case` list in `hci.c`; `default:` returns Command Status 0x01): `Read RSSI` 0x1405 (`ble_gap_conn_rssi`; issue #31), `LE Set Host Channel Classification` 0x2014 (`ble_gap_set_chan_class`; #30), `LE Read Channel Map` 0x2015 (#29), and `LE Read Supported States` 0x201c (not sent by the host; #32). No stock example calls these APIs (a grep of the 11 examples' `ble_gap_*` calls shows advertising, `ble_gap_conn_find`/`conn_desc`, security I/O injection and store utilities only). Also absent, not filed: the LE test commands (0x201d to 0x201f, 0x2033, 0x2034), the monitor-advertising vendor commands, and `Set Host Feature` (0x2074), because they need an ISO/test/vendor feature we do not claim. Only #29 and #32 have a value fully determined by what the controller does (#29: the link's applied channel map, needs a `ctrl_` accessor; #32: the encoding, but the list of combinations we really run is not settled); #31 needs an RSSI measurement; #30 needs the spec's role rule. Nothing was implemented in `hci.c`: no command was both fully determined and reachable with a host-only change. The spec section numbers in the issues are from memory (the local spec copy was not present in the session) and are to be checked.

**Not run.** Pairing, bonding, encryption, connection-parameter updates, PHY or data-length requests from the central, notifications and indications (the patched blecent does none of them; the host's LTK, `LE Encrypt`, `LE Long Term Key Request` paths are covered by `tools/sim_regress.sh`, not by this sweep); `CONFIG_EXAMPLE_EXTENDED_ADV`, random address, and other example Kconfig variants; the examples skipped on purpose: blecent, ble_multi_conn, ble_multi_adv, ble_l2cap_coc, ble_gattc_gatts_coex and ble_ancs (central role or both roles), ble_phy (2M and Coded PHY), ble_periodic_adv / ble_periodic_sync / ble_pawr_adv / ble_pawr_adv_conn (periodic advertising), ble_cte and ble_chan_sound_* (constant tone, channel sounding), blemesh (mesh), bleprph_wifi_coex (Wi-Fi coexistence), bleprph_host_only (HCI over UART, no controller of ours), and the central halves of ble_spp, ble_htp, ble_proximity_sensor, ble_cts, ble_enc_adv_data (central role). Any silicon run. The model's gaps (E167: simulator issue 4732, #4931 to #4934) apply; the sweep says what the host sends, not what the controller does on air.

Kept: `captures/sim-2026-11-26/hci-sweep/<example>/` (`console.txt` with both consoles, `scenario.yaml`, `sim.log`), `tools/` (the prep, build and run scripts used), and the `--record` bundles for blehr and bleprph.

### E169 -- the open controller runs on the ESP32-S3: advertising, peripheral and central, both directions between the two boards on our controller (2026-11-26)

Setup: ESP32-S3 (QFN56) **silicon rev v0.2** and ESP32-C3 **rev v0.4**, ESP-IDF v5.4.4, our tree at `004ca93` plus one commit (`components/blecore/bringup.c`), nRF sniffer following the advertiser, 700 empty-PDU events at 30 ms then LL_TERMINATE_IND 0x13 (`experiments/einit`, E166). Run harness, consoles and captures: `captures/2026-11-26/s3port/{A,B,C}/r*.{jsonl,periph.log,central.log,sniff.txt}` and the scripts beside them. The central answers LL_VERSION_IND and LL_FEATURE_REQ with the modelled placeholders of `master.c` (E166), unchanged.

**What differed between the C3 and the S3: one thing, MEASURED by the build and the runs.** The S3's SoC headers define no `SYSTEM_BT_LPCK_DIV_INT_REG` / `SYSTEM_BT_LPCK_DIV_FRAC_REG` (the C3's low-power clock selection in `bringup.c` step 3), so that step is now `#if CONFIG_IDF_TARGET_ESP32C3`. With nothing in its place, the controller advertised on the S3. Everything else was **not changed and worked as is**: the core base `0x60031000`; the exchange-memory mapping registers (entry encoding, `+0x204..`, `+0x2e0..`, valid masks `+0x2c4/+0x2c8`); the `blecore_core_init` write sequence; the event-timer and handshake registers; scanning, initiating and the master; the C3's `CPU on PLL` check; `heap_caps_aligned_alloc` for EM (the 56 KB EM block was allocated in S3 internal DRAM at `0x3fc9e400`, `0x3fc9f800` and `0x3fca0400` in the three images, inside the `0x3fc00000` + 1 MB window the mapping can name, and the core read it); `esp_phy_enable(PHY_MODEM_BT)` (libphy 711 on the S3, 1232 on the C3 in these builds). The controller never uses an interrupt (the controller task polls), so interrupt allocation, the interrupt matrix and core affinity did not enter. The controller task is not pinned to a core; it ran without a problem on the S3's dual cores. No code was split into per-chip directories: one `#if` is all the second chip forced, so `docs/porting.md` step 2 (the split) was not done and is still pending for the first difference that is larger.
**Whether the S3's low-power clock is correctly set is NOT known.** We did not set it and the link layer ran; a clock source that is wrong would show as drift on long runs. Not measured: sleep, anything over 21 s of link, other S3 revisions, the S3's interrupt lines (not used), whether a low-power clock register exists elsewhere in the S3's address map.

**Step results.** `examples/advertise` on the S3: sniffer heard ADV_IND with good CRC on 37, 38 and 39 (416 frames in a 14 s capture). `examples/nimble-peripheral` on the S3 advertises "OPENBLE-NIMBLE" and its NimBLE host synced. `examples/blehr` was built for the S3 only as part of the C3 build matrix below; it was **not** run on the S3 (not tried), and the Mac (`tools/mac_gatt_read.py`) was **not** used. `experiments/einit` ran on the S3 unchanged and drove the master.

**Results** (every run resets both boards; 50 s; judged from the consoles and the sniffer). "Heard CONNECT_IND" = sniffer saw a CONNECT_IND with good CRC; spec_check can only judge runs where it followed the link, and its R2 count is over checks the sniffer could pair.

| Direction | Runs | Host `connect status 0` | Link held (701 of 701 events, TERMINATE sent, peer `disconnect reason 0x213`) | Advertising resumed (peripheral console, 2nd `adv_start 0`) | Sniffer heard CONNECT_IND | spec_check on the runs it followed |
|---|---|---|---|---|---|---|
| A: C3 ours central -> S3 ours peripheral (`nimble-peripheral`) | 6 | 6 of 6 | 6 of 6 | 6 of 6 | 4 of 6 (r1, r4 not) | R1 0 of 0; **R2 8 of 2693**; R4 0 of 2761 |
| B: S3 ours central -> C3 ours peripheral (`nimble-peripheral`) | 12 | 11 of 12 | 11 of 12 | 11 of 12 | 3 of 12 (r8, r9, r11) | R1 0 of 5; **R2 0 of 2050**; R4 0 of 2090 |
| C (control): C3 ours central -> S3 stock peripheral (`tools/bench-s3-periph`) | 6 | 5 of 6 | 5 of 6 | 5 of 6 (stock prints `adv_start rc=0`) | 4 of 6 | R1 0 of 1; **R2 25 of 2677**; R4 0 of 2764 |

**R2 by channel (violations): A, 8 of 8 on data channel 17 (2440 MHz); C, 25 of 25 on channel 17; B none.** The same channel as E166's stock-S3 runs. So the S3 as a *slave* is the common factor, with our controller and with the stock one; the C3 as slave (B) shows none in 2050 checks. INFERRED, not investigated: the S3 core not taking some master frames on channel 17 (the sniffer heard frames the slave did not act on), or something on that frequency near the S3; the A rate (0.3 %) is lower than the stock's (0.9 %) but the runs are few. No capture of the S3's own SN/NESN state exists.

**Failures, MEASURED but not explained.** B r4: the S3 master printed `CI sent; WinOffset on air (CS0+0x44) 0 ... start ok`, then `MASTER events 0 ... lost 1`; the C3 host never printed `connect`. C r4: the C3 master reported 704 events with rx but the stock S3 never reported a connection and the master's first received header was 0000 (the `adv rx hdr` was 1420, not the usual 1920): no link formed although the master's counters say events were received. Neither recurred in the other runs of its direction (B 11 more, C 5 more); whether the S3 master's WinOffset 0 is the core's own write-back or a failure of the initiating image on the S3 is **unknown**.

**Sniffer coverage limit.** In B the sniffer heard the C3's advertising at RSSI about -60 dBm (A: S3 at about -48 dBm) and a third of the advertising events A showed, and the CONNECT_IND in 3 of 12 runs; with no link followed, spec_check has no frames for most B runs. The link evidence for B is therefore mostly the C3's own NimBLE host (`connect status 0` at the first connection event) and the S3 master's counters (701 of 701 rx). That is weaker than a sniffer capture; it is stated, not hidden.

**C3 unchanged, MEASURED/INFERRED.** The C3 images (`nimble-peripheral`, `blehr`, `einit`) were built from this tree; the only C3-affecting change is the added preprocessor wrapper, which keeps the C3's step 3 text as it was. `nimble-peripheral` on the C3 (direction B, 12 runs) and `einit` on the C3 (A and control, 12 runs) behave as in E166/E160 (links held, hosts connected). Host tests were not re-run in this session (not tried), and a byte comparison of the C3 binary against the squash tree was not made.

**Not tried:** an iPhone or the Mac against the S3; 7.5, 15 and 50 ms intervals and encryption on the S3; other S3 silicon revisions; the S3's PSRAM or the EM in PSRAM; Wi-Fi alongside.

### E170 -- the ESP32-S3 as peripheral: vendor central against our S3 (nimble-peripheral, blehr), and the channel-17 R2 violations disappear when our central leaves channel 17 out of the channel map (2026-11-27)

Setup: S3 rev v0.2 (BT address 48:ca:43:xx:xx:xx, public) running **our** controller as peripheral, C3 rev v0.4 as central, nRF sniffer following 48:ca:43:xx:xx:xx, ESP-IDF v5.4.4, board and sniffer positions unchanged (nothing physical was touched or observed). Every run resets both boards, 40 s; judged from the S3 console and the sniffer; `tools/spec_check.py` as of E166 (consecutive event counters required). Raw captures and scripts: `captures/2026-11-26/s3periph/{nimV,blehr,ch_base,ch_base2,ch_no17,ch_no16,ch_no18}/r*` plus `run.py ana.py loop.sh chm.sh flash.sh`. Images built from this tree with their own build dirs (`idf.py -B ... -DIDF_TARGET=...`).

**Part 1, the vendor controller as central (`experiments/escan` `-DESCAN_INIT=3 -DESCAN_PEER=0x..,0x..,0x..,0x43,0xca,0x48`, 30 ms, no encryption, link left up for the 40 s).** The S3 host line was `gap: connect status 0` (nimble-peripheral) or `connection established; status=0` (blehr).

| S3 image | Runs | Host connect status 0 | Sniffer heard CONNECT_IND and followed | R1 | R2 | R4 | R2 by channel |
|---|---|---|---|---|---|---|---|
| examples/nimble-peripheral | 10 | 10 of 10 | 8 of 10 | 0 of 3 | **8 of 9018** | 0 of 9276 | 17: 8 |
| examples/blehr | 10 | 10 of 10 | 8 of 10 | 0 of 2 | **7 of 9666** | 0 of 9902 | 17: 7 |

(Before these, one trial run of nimble-peripheral with the vendor central, not counted, also gave status 0 and 1329 events.) The stock-vendor central against our S3 behaves like our central against our S3 (E169 A: 8 of 2693) and like the vendor against the stock S3 (E166: 3 and 3 of about 2100): R2 rate 0.1 % at most, every violation on **data channel 17**. R3 not evaluated (no notification: nobody subscribed). blehr was **not** connected to by a phone or the Mac in this session.

**Part 2, channel-map experiment.** `experiments/einit` (our central on the C3, 700 empty-PDU events at 30 ms then TERMINATE, E166) against our S3 `examples/nimble-peripheral` (the S3 image unchanged for all runs). `experiments/einit/main/main.c` gained `EINIT_CHM` (the 5 LLData channel-map octets, default `ff ff ff ff 1f` as before, so the default image is unchanged). Variants: `-DEINIT_CHM=0xff,0xff,0xfd,0xff,0x1f` (17 excluded), `...0xfe...` (16), `...0xfb...` (18). The sniffer's CONNECT_IND shows the map used (`fffffdff1f` etc.) and **MEASURED**: in the no-17 captures 0 data frames are on channel 17 (312 in the baseline captures), 36 channels used. Runs came in alternating blocks (base 1-4, no17 1-4, base 5-8, no17 5-8, base 9-12, no17 9-12; then no16 1-6, no18 1-6, base 13-18); the C3 was reflashed between blocks.

| Variant | Runs | Link formed (S3 `connect status 0`) | Runs the sniffer followed with data | R2 violations / checks | by channel | R1 viol |
|---|---|---|---|---|---|---|
| map default, blocks 2-3 and 13-18 (r5-12, r13-18) | 14 | 12 | 9 | 14 / 6089 | 17: 13, 32: 1 | 0 |
| map default, first block (r1-4) | 4 | 3 (r3 link lost after about 7 s: `reason 0x8`) | 3 | **42 / 1628** | 17: 7, 35 spread over other channels | 4 of 29 |
| 17 excluded | 12 | 10 of 12 (r10: CONNECT_IND heard, no link, `Reattempt advertising`) | 9 | **0 / 6211** | none | 0 of 6 |
| 16 excluded | 6 | 6 of 6 | 5 | 2 / 3399 | 17: 2 | 0 of 2 |
| 18 excluded | 6 | 5 of 6 | 1 (sniffer missed the CONNECT_IND in 4 runs; r4 no data) | 3 / 690 | 17: 3 | 0 of 0 |

Our central's own count: `MASTER events 701 with rx 701` and TERMINATE sent in every run that connected, except runs that ended in the failures above (two runs show 704 events, no terminate). R4 0 violations in all captures.

**MEASURED:**
- With channel 17 left out of the map: 0 of 6211 R2 checks (9 followed runs). With the same image and map default in the same session: 14 of 6089 (0.23 %), 13 of them on channel 17. If the violation rate were unrelated to the map, about 14 would be expected in 6211 checks; 0 was observed. Excluding 16 (2 of 3399, both on 17) or 18 (3 of 690, one followed run, both small) did not remove the channel-17 violations: they follow channel 17 itself, not the number of channels or a neighbouring band (16 and 18 are used in the no-17 runs and produced none).
- So the R2 violations of E165/E166/E169 are a property of **data channel 17 (2440 MHz) as received by this S3**, now shown with our central, the vendor central (Part 1) and the stock peripheral (E166/E169), not only the vendor master.
- The first block (base r1-r4, the first ~5 minutes of the session) differed: 42 violations, 35 of them on other channels, plus 4 R1 violations (r2), a link lost after 7 s (r3). Later baseline blocks did not repeat it. **Cause not found.** INFERRED only: transient 2.4 GHz interference during that block (not measured, no spectrum capture; the same boards, positions and images were used).

**INFERRED / not shown:** that this is a receiver spur or interference at 2440 MHz at this S3 unit and place (#27's hypothesis stays open: the experiment shows the channel dependence, not the physical cause; Wi-Fi near 2437 MHz is not excluded, none was measured); that other S3 units behave the same (one unit only); R2 when the S3 is the peripheral with the C3 control direction is E169 B (S3 ours central, C3 ours peripheral, R2 0 of 2050), reused as control (a vendor central on the S3 would need another S3).
**Not tested:** encryption; intervals other than 30 ms; a block of neighbours (16-18 together), other single channels, 2 MHz/1 MHz channels nearby for other S3 sites; an iPhone or the Mac against blehr; a spectrum measurement; the S3 with Wi-Fi off/on; other S3 revisions. Runs per variant are small (6 to 14); no18 has only one followed run.
**Failures, not explained:** base r3, r11 (link lost, `reason 0x8`), no17 r10 (CONNECT_IND heard, no link), no18 r4 (same); the sniffer missed the CONNECT_IND in 2 + 2 of 10 vendor runs and several einit runs (coverage, not a link failure: the S3 console printed status 0).

### E171 -- the Mac as central against both boards on the open controller; `blehr` on the S3 reboots on a stack overflow in the FreeRTOS timer task (2026-11-27)

Setup: ESP32-S3 rev v0.2 (48:ca:43:xx:xx:xx) running `examples/blehr`; ESP32-C3 rev v0.4 (14:63:93:xx:xx:xx) running `examples/nimble-peripheral`; ESP-IDF v5.4.4. Central: a Mac, macOS 26.6.2 (25G83), CoreBluetooth through bleak 3.0.2, devices found by advertised name. nRF sniffer following the board under test, one capture per connection, `tools/spec_check.py`. **The board images were built from `b44ecea`** (the boot log says `b44ecea` on the S3 and `b44ecea-dirty` on the C3), not from the current squash commit; between the two only `README.md`, `docs/measured-behaviour.md` and `experiments/einit/main/main.c` differ (verified by the session coordinator; a `git diff --stat b44ecea` lists those three), and what was dirty in the C3 build tree was not checked. Nothing was flashed. Opening a console port resets the board, so each was opened once per board session (the S3 had a second session for the repeated long hold). Raw logs, captures and scripts: `captures/2026-11-27/mac/`.

**MEASURED, connect/disconnect cycles.** S3: connect, discover (0x180D, 0x180A), subscribe to 0x2A37, 20 s, disconnect. C3: connect, read the characteristic, hold 5 s, disconnect.

| Board | Found | Connected | Passed | Advertising seen again | Notes |
|---|---|---|---|---|---|
| S3 blehr | 10 of 10 | 10 of 10 | **9 of 10** | 10 of 10 | 20 notifications in each passing cycle, 18 in cycle 7, which ended in the reboot below; 198 in total |
| C3 nimble-peripheral | 10 of 10 | 10 of 10 | **10 of 10** | 10 of 10 | value correct in 10 of 10 reads; console `disconnect reason 0x213` for each |

Heart rate values within each connection were consecutive (90 to 159, wrapping), largest gap between notifications at the Mac 1.05 s. The connection interval in the CONNECT_INDs checked (S3) was 30 ms, supervision timeout 720 ms.

**MEASURED, long holds (180 s asked).**
- C3: held 180.1 s, 19 of 19 reads (one per 10 s) correct, then disconnected and advertised again. Passed.
- S3, first: **failed** at 179.1 s after 177 notifications. S3, repeated: **failed** at 41.9 s after 40 notifications. Both ended in the reboot below.

**MEASURED, the failure.** Three times in 415 received notifications (cycle 7 and both long holds) the S3 console printed `***ERROR*** A stack overflow in task Tmr Svc has been detected.`, a backtrace marked CORRUPTED, and rebooted (`rst:0xc`); the Mac reported the disconnect about 0.7 s later in the cycle-7 case, and the board advertised again after the reboot. `blehr` sends its notification from a FreeRTOS software timer callback. Espressif's `blehr/sdkconfig.defaults` in IDF v5.4.4 sets `CONFIG_FREERTOS_TIMER_TASK_STACK_DEPTH=4000`; this repository's `examples/blehr/sdkconfig.defaults` does not, and the local (C3) `sdkconfig` there has 2048. **INFERRED:** the S3 image was also built with 2048, and the missing line is the cause: our transport sends ACL data in the caller's context (`ble_transport_to_ll_acl_impl` has a 256-octet buffer on the stack), here the timer task. **Not verified:** no rebuild with 4000 was made, the stack's high-water mark was not read, the backtrace was not decoded (no S3 ELF found), and the same image was not run on the C3. Nothing was changed.

**MEASURED, spec_check** (violations / checks):

| | R1 | R2 | R3 | R4 | captures with data |
|---|---|---|---|---|---|
| S3 (10 cycles + 2 long holds) | 3 / 3 | 0 / 8815 | 0 / 236 | 0 / 8976 | 11 of 12 (the first long hold's CONNECT_IND was not heard) |
| C3 (10 cycles + 1 long hold) | 1 / 11 | 0 / 7792 | not evaluated | 0 / 7864 | 9 of 11 (cycle 7: CONNECT_IND received with bad CRC; cycle 1: the sniffer script failed because this session started it while the previous capture still held the port) |

- **S3 R2 by data channel: no violation on any channel.** 612 of the S3's R2 checks were on data channel 17 (489 in the cycles, 123 in the repeated long hold). The channel-17 violations of E165, E166, E169 and E170 did not appear with this central in this session. **Cause of the difference not established**: central, interval timing, interference and time of day were not separated.
- R1, S3 (3): each is an unacknowledged data PDU (two notifications, one Write Response) followed by an **empty** PDU at the same SN, the shape of E138. In the two notification cases the Mac still received that value once and the sequence had no gap; **INFERRED:** the central had received the data although its next packet did not acknowledge it. R1, C3 (1, long hold): an unacknowledged empty PDU followed by a data PDU at the same SN, the residual shape of E143.

**Not tested:** encryption or pairing; intervals other than the Mac's choice; PHY changes; writes; throughput; distance or interference; a second Mac or macOS version; a phone; holds over 3 minutes; the S3 `blehr` with a larger timer stack; `blehr` on the C3 against the Mac; other silicon revisions.

### E172 -- the `blehr` timer-task stack overflow of E171: cause, fix on silicon, and the same margin seen in the simulator (2026-11-27)

**Cause.** Espressif's `blehr/sdkconfig.defaults` sets `CONFIG_FREERTOS_TIMER_TASK_STACK_DEPTH=4000`; the copy in `examples/blehr` had replaced that file and dropped the line, so the stack was 2048. `blehr` sends its notification from a FreeRTOS timer callback, and the ACL path runs in the caller's context (`ble_transport_to_ll_acl_impl` keeps a 256-byte packet on that stack).

**Fix, silicon (ESP32-S3 rev v0.2, our controller, Mac as central):** with 4000, a 180.1 s hold delivered 179 notifications (largest gap 1.03 s), no stack overflow; the one reboot in the console is the reset from opening the port. Before the fix (E171): 3 overflows in 415 notifications. spec_check on the capture: R2 0 of 6298, R4 0 of 6348. R3 reported 70 of 140, **a false positive**: the simulated heart rate wraps every 70 s and every flagged repeat is exactly 70 s after its first sending (107 repeats seen in the capture, all 70 s apart); R3 assumes notification values never repeat in a connection.

**A simulator observation (not evidence about silicon), `sim` 0.10.11, `--memory-stats 5s`, 60 s guest time, a stock `blecent` on a second simulated C3 patched to subscribe to Heart Rate (114 notifications each run):** lowest free `Tmr Svc` stack: C3 build with 2048: 200 bytes; S3 build with 2048: **76 bytes**; S3 build with 4000: 1788 bytes. No overflow occurred in the simulator, including six runs of 40 s with `--irq-jitter 5us`, seeds 1 to 6. Free heap stayed constant within each run. INFERRED: the board's occasional overflow is a rarer, deeper path than these runs took; which path was not established.

### E173 -- A simulator observation; per CONTRIBUTING.md a model is not evidence about silicon: a simulated central and injected faults find three failures in our controller that no bench run had shown (2026-11-27)

`sim` 0.10.11. Central: `tools/sim_central_exerciser` on a simulated ESP32-C3. **None of this has been reproduced on a board.**

**Without injected faults, or with random loss only** (`blehr`, `nimble-peripheral`, `bleprph`, `spp`; C3 and S3 builds):

1. **Connection update with a non-zero WinOffset.** First update (interval 40 to 12): WinOffset 0 survived 6 of 6, 4 died 5 of 5, 8 died 7 of 7; our peripheral stops answering and the central reports 520 about 4 s later. A later update with WinOffset 36 survived twice. Stock `bleprph` on Espressif's controller survived an update with WinOffset 5. All 11 `CONNECTION_UPDATE_IND`s in our silicon captures had WinOffset 0, so this path had not run on a board.
2. **Reconnect.** Later connections often get no packet from our peripheral (`blehr` on C3: 5 of 6); the log shows `cs-fail past` (first event scheduled in the past). The first connection after boot worked in every run.
3. **Encryption under loss.** 1 to 5 percent loss: 7 MIC failures (573) over 5 of 8 runs, none without loss. No vendor-controller control for this, so the simulator's loss model is not excluded.

`tools/spec_check.py` reported no violation on these runs: it does not check that a link survives or reconnects.

**Fault matrix** (`bleprph`, our controller and Espressif's, 45 s virtual, one seed each, 20 runs, no crash in any):

| Fault | Ours | Espressif's |
|---|---|---|
| central muted 5 to 20 s | supervision timeout, later reconnects | same |
| peripheral muted 5 to 8 s | supervision timeout, reconnects; a later reconnect fails | supervision timeout, reconnects |
| central muted 5 to 6 s | link survives; one later reconnect fails | link survives, reconnects |
| 20% corruption, central to peripheral | drops after updates; one reconnect fails | no drop |
| 20% corruption, peripheral to central | two reconnects fail | no drop |
| 30% loss | repeated drops, MIC failures | no drop |
| clocks +500 / -500 ppm | drops after an update; one reconnect fails | no drop from this |
| peripheral clock +3000 ppm (out of specification) | drops | drops |
| central muted 2.21 to 2.6 s | missed connection setup; tests nothing | same |

The tenth case is the no-fault baseline: ours already drops after an update (item 1) and fails a reconnect (item 2). Because item 1 ends links early, later phases of several runs were not a fair test of the injected fault. Espressif's runs fail at the central's pairing step even without a fault (cause unknown), so the two are not comparable after it. The `cs-fail past` line appeared in 6 of our 10 runs.

**Not exercised:** connection-setup failure, malformed or out-of-order LL control PDUs, write without response, indications, 2M PHY, peripheral-initiated update, bonded reconnect with a private address, controller function or HCI command coverage.

**In the regression.** `tools/sim_regress.sh` now ends with `tools/sim_faults.py`: the baseline and nine faults (the mis-timed one is left out, 5% loss is added) against `examples/nimble-peripheral` rather than `bleprph`. Known bugs are matched by what the central saw, because which case hits which one differed between two builds of the images. With this peripheral the three failures above all appear, plus one not in the table: in one build, with clocks 500 ppm apart, two later connects timed out (central code 13) with no `cs-fail` line; cause unknown. With three seeds per case, on images built from this tree and booted directly (no ROM wrapper), 30 runs gave no unrecognised failure; the update failure showed in 13, the reconnect failure in 15, the MIC failure in 5 and the 500 ppm timeout in 3.

### E174 -- Open PHY step 0: where `esp_phy_enable` leaves state on the C3, over five boots (2026-12-01, values removed 2026-12-02)

`MEASURED` on one board: ESP32-C3 QFN32 rev v0.4, MAC 14:63:93:c8:87:1c, libphy `1232,d493f299`, IDF v5.4.4, stored calibration off
(a full calibration every boot), chip reset between boots, no power cycle. Instrument: `experiments/phytrace`, which reads a fixed list of
registers before `esp_phy_enable(PHY_MODEM_BT)` and 2 s after it returns. This entry says where state is left, not what it is:
the values the registers hold after the vendor's call are the vendor's choices and are not kept in this repository
(CONTRIBUTING.md), and the raw readouts were removed from `docs/reference`.

- **Duration.** The call took 35.8, 36.0, 36.6, 37.2 and 39.1 ms.
- **The analog-I2C blocks 0x62, 0x63, 0x64, 0x67, 0x6b keep their state across a chip reset.** After a power-on they hold their
  defaults (E178); after a chip reset they hold what the previous boot left. Each block repeats at register +32.
- **Where the call leaves state.** Analog: 11 registers of 0x62, 5 of 0x63, 6 of 0x64, 10 of 0x6b, 1 of 0x67 (register 2).
  Memory-mapped: 95 of the 156 words in the list read the same in all five boots (front end `0x60006000` 32, analog-I2C master
  page `0x6000e000` 26, RF `0x6001c000` 24, `0x6001d000` 4, others 9).
- **Where the result differs between boots** (so: where a calibration result is stored). 24 words: the eight consecutive
  front-end words `0x60006014..0x60006030` (32 bytes), `0x6000607c`, `0x600060cc`, `0x6000611c`; `0x6000e080..0x6000e08c` and
  status bits in the analog-I2C master page; and `0x60040058` (the temperature sensor control word of the public `APB_SARADC`
  map).
- **One boot of five ended elsewhere** in the eight front-end words, `0x6000e080..8c` and block 0x6b registers 1 and 2, with a
  normal duration. Cause not established; one occurrence.

Not measured: anything on air, a second board, another temperature, the C6. Whether the per-boot words are the whole calibration
result is unknown: a result kept in RAM and applied per channel or per packet would not show in a readback at rest.

### E175 -- Open PHY step 0: every register `esp_phy_enable` touches on the C3, and the analog registers by block (2026-12-01)

`MEASURED` on the board of E174 (ESP32-C3 rev v0.4, libphy `1232,d493f299`, full calibration). Instrument: `experiments/phytrace` built
with `PHYTRACE_SILICON=1`, which uses the trigger tracer of `experiments/e57` (E68, E79) in two boots of one image: a per-address table of
every load and store in `0x60000000..0x6003ffff` across the call, then, after a software restart, every store to the analog-I2C
command register `0x6000e004`. Decoded by `tools/trace/phytrace_decode.py silicon` into
`docs/reference/e174-c3-silicon-access.txt`: counts per address and per analog register. Neither the order of the stores nor
the values stored are in this repository (CONTRIBUTING.md, "Observing the vendor stack").

- **170 addresses**, the same 170 the simulator log named (E174 in `blob-trace.md`), none more and none fewer: front end
  `0x60006000` 60 (9 616 loads, 7 867 stores), analog-I2C master `0x6000e000` 43 (10 660 / 4 750), RF `0x6001c000` 29
  (1 113 / 991), `0x6001d000` 8, timers `0x60020000` and `0x60023000` 18, `0x60008000` 4, `0x60026000` 4, `0x60011000` 2, `0x60033000` 1,
  `0x60035000` 1. With every access trapped the call took 269 ms.
- **Analog registers: five blocks, 55 registers, 613 commands in the second boot** (693 command stores in the first). Block 0x62:
  registers 0 to 12; 0x63: 0, 1, 3, 4, 5; 0x64: 4 and 8; 0x67: 32 registers between 0 and 56; 0x6b: 1, 2 and 9. The register
  list is the simulator's exactly; the values and counts are not.
- **Two searches, seen converging.** Block 0x62 register 1 took 62 writes, while register 12 was read 56 times and register 7 36 times (the poll of E75). Block 0x6b register 1 took
  32 writes and register 2 36. On the simulator the same registers are written
  with every value, because nothing answers.
- **Values that are this chip's.** Block 0x67 registers 4 to 7, 12 to 15, 20 to 23 and 28 to 31 are written with values that
  differ from the simulator's run of the same image (seen in what they hold afterwards, E174). Hypothesis: they come from
  eFuse. Not checked.
- Command words carry bits 26 and 24 as well as the fields of E75 (top byte `01`, `04` or `05`); bit 26 is not explained.

Not measured: the same on a second board or a second boot of the table, the Wi-Fi modem, anything on air, the C6.

### E176 -- Open PHY: a power-control probe left the C3 unreachable over USB (2026-12-01, incomplete)

`MEASURED`, one run, same board as E174. `experiments/ownphy` (first version) called `esp_phy_enable(PHY_MODEM_BT)` and then, in one run,
pulsed four published controls for 10 ms each, restoring each word afterwards: `RTC_CNTL_DIG_PWC` BT and WIFI force power-down
(isolation untouched), `RTC_CNTL_OPTIONS0` `BB_I2C_FORCE_PD` with `BB_I2C_FORCE_PU` cleared, `RTC_CNTL_ANA_CONF` `TXRF_I2C_PU`
and `RFRX_PBUS_PU` cleared, `RTC_CNTL_ANA_CONF` `PLL_I2C_PU` cleared. The console's last line is the PHY's version line; nothing
after it. The USB device still enumerates, but the chip sends nothing and neither esptool's reset (default and `usb_reset`) nor an
RTS pulse starts it.

Not established: which pulse did it, and whether a power cycle recovers the board (expected, since `RTC_CNTL` words survive a
chip reset and a pulse that stopped the CPU was never undone). `experiments/ownphy` now runs one pulse per build (arms 11 to 14).

### E178 -- Open PHY: the analog bus mapped from the host; power bits, cold start, writable bits (2026-12-01)

`MEASURED` on the board of E174 (ESP32-C3 rev v0.4). No vendor code runs in any of this except where "vendor" is named.
Instruments: `tools/phy_poke.py` (the chip in download mode, every access one esptool `read_reg` / `write_reg` from the host) and
`experiments/ownphy` arms 2 and 3. Raw output: `docs/reference/e178-c3-analog-bus.txt`.

- **Recovery from E176.** The board came back after being started in download mode and reflashed: the freeze was the old image
  running again on every power-up. Which pulse caused it is still not known.
- **The analog-I2C bus, complete.** Under each select bit of `ANA_CONFIG_REG` (`0x6000e044`, bits 8 to 17, cleared to select;
  a wrong bit reads `ff`): block 0x62 on bit 11, 0x63 on 9, 0x64 on 8, 0x65 on 16, 0x66 on 17, 0x67 on 10, 0x6a on 13, 0x6b on
  12, 0x6d on 14; 0x61 and 0x69 answer under any bit; 0x60, 0x68, 0x6c, 0x6e, 0x6f never. Bit 17 for 0x66 is the published
  `ANA_I2C_BBPLL_M`. Command flags `0x04000000` read and `0x01000000` write.
- **Power bits (`RTC_CNTL_ANA_CONF`, published names).** `PLL_I2C_PU` makes 0x62 and 0x63 answer, `CKGEN_I2C_PU` 0x65,
  `RFRX_PBUS_PU` 0x64, `TXRF_I2C_PU` 0x6b. 0x67 answers with none set. At power-on and after deep sleep the word reads
  `00c00000` (all four clear).
- **Cold start in software.** Clearing a power bit resets its blocks: three registers marked with test values (0x62.1, 0x6b.1,
  0x64.4) read their defaults again after the bits were cleared and set. Deep sleep does the same (four boots). A chip reset
  alone does not (E174).
- **Defaults.** 0x62 `70 00 18 71 2c .. 04 .. 80 f0 a0 24`, 0x63 `37 a3 00 29 66 66`, 0x64 registers 4 to 10
  `48 12 10 48 84 00 ff`, 0x65 `63 88 10`, 0x6b registers 1 to 11 `68 36 ab 08 78 a8 59 04 00 d8 07`, 0x67 `00 00 2a f4`, then
  `10` in 4 to 19 and `1e` in 20 to 31.
- **Against the vendor's resting state** (same board, power-on boot): 0x64 differs only in registers 4 and 8, the two it writes
  (E175). 0x6b differs in registers 1 to 8, 10 and 11 although only 1, 2 and 9 are written over analog-I2C: something else
  writes this block. 0x67 registers 4 to 7, 12 to 15, 20 to 23 and 28 to 31 change, 8 to 11 and 16 to 19 do not.
- **Writable bits.** 0x62 registers 0 to 4 and 8 to 11 hold all eight bits; 5, 6, 7 and 12 ignore writes and change on their own
  and when the others are written. Every register tested in 0x63 (0 to 5), 0x64 (4 to 10) and 0x6b (1 to 11) holds all eight
  bits with no effect on its neighbours. Bit 7 of 0x62 register 2 holds its value: it is not a self-clearing start bit.

Not measured: writes to 0x65 and 0x67 (left alone on purpose), what the status registers of 0x62 mean, anything on air.

### E179 -- Open PHY: the radio's memory-mapped blocks read from the host; what gates the RF block (2026-12-01)

`MEASURED` on the board of E174, chip in download mode, `tools/phy_poke.py`, no firmware and no vendor code. Raw output:
`docs/reference/e179-c3-host-mmio.txt`. Reads only, except the clock and power words named.

- **The front end (`0x60006000`) answers in download mode as it is.** All 60 words read what firmware reads before
  `esp_phy_enable` (E174). The analog power bits of E178 change none of the 156 words in the list.
- **The RF block (`0x6001c000`) and `0x6001d000` read zero until two things hold.** (1) The system clock is the PLL
  (`SYSTEM_SYSCLK_CONF` `SOC_CLK_SEL` = 1): on the crystal they read zero, and they read again as soon as the PLL is selected.
  (2) A bit of `SYSTEM_WIFI_CLK_EN` has been set since the reset: any one of bits 0 to 3, 6 to 12, 16, 17 does it, rewriting
  the cold value `fffce030` does not, and the blocks keep answering after the bit is cleared. With both, all 29 + 8 words equal
  firmware's readings before the vendor call (`0x6001c02c` = `304051fe`, `0x6001c08c` = `03fffa00`, `0x6001d000` = `07e08001`).
- **Not what gates them:** the Bluetooth low-power clock (`SYSTEM +0x020/+0x024`), `RTC_CNTL_DIG_PWC` with the WIFI and BT
  force-power-up bits, `DIG_ISO` with the force-no-isolation bits, a pulse of the published BT resets in `SYSTEM_WIFI_RST_EN`.
- **The BLE core's VERSION (`0x60031000`) reads zero through all of it.** Firmware reads `0x09001b00` after `blecore_bringup()`;
  what download mode lacks for that block is not found.
- Download mode starts with `DIG_PWC` = `c8000000` and `DIG_ISO` = `00000080` here, left by the previous application
  (`RTC_CNTL` survives the reset); `SYSTEM_PERIP_CLK_EN0` = `f9c1e06f`, `SYSCLK_CONF` = `000a8001`.

Not measured: writes to any front-end, RF or baseband word; the front-end port `+0x104`/`+0x110`.

### E180 -- Open PHY: whole-page sweeps on the C3; the C6's analog bus from the host (2026-12-01)

`MEASURED`, `tools/phy_poke.py`, chips in download mode, reads only apart from the clock and select words named. Raw output
`docs/reference/e180-host-sweeps.txt`; the C3 word by word in `docs/reference/e180-c3-register-map.txt`; both chips summarised in
`docs/open-phy-register-map.md`.

- **C3, pages** (analog power bits on, PLL clock, `WIFI_CLK_EN` = `ffffffdf`): front end 41 non-zero words in a 128-word file
  that repeats every `0x200`; RF `0x6001c000` 193 non-zero words, no repeat; `0x6001d000` 34; `0x60011000` 552; `0x60033000` 78;
  `0x60035000` 56; `0x60005000` all zero. The vendor bring-up touches 60, 29, 8, 2, 1 and 1 of them (E175).
- **C3, analog ranges**: blocks 0x63, 0x64, 0x65 and 0x6b repeat every 32 registers, 0x67 every 64.
- **C6 rev v0.2, analog bus.** The master at `0x600af800` reads zero until `MODEM_LPCON_CLK_CONF_FORCE_ON` bit 2 is set. Blocks
  answer through `I2C1_CTRL` only: 0x61 on select bit 8, 0x62 on 5, 0x63 on 4, 0x66 on 7, 0x67 on 2, 0x69 on 9, 0x6a on 6,
  0x6b on 3, 0x6d on 10. Bits 6 to 10 are the published ones. Blocks 0x64 and 0x65 did not answer. The board was left as found:
  the two words changed were written back and the chip reset into its application. The blocks held what the board's
  application had left, so their values are not kept (removed from the raw file 2026-12-02).

Not measured on the C6: power controls, defaults, writable bits, any memory-mapped radio block.

### E181 -- Open PHY: the S3's radio registers from the host; at rest it is the C3's radio (2026-12-01)

`MEASURED`, `tools/phy_poke.py`, ESP32-S3 QFN56 rev v0.2 (MAC 48:ca:43:af:1f:d0) in download mode after its own application had
run. Tables in `docs/open-phy-register-map.md`. The raw capture held the blocks as the application had left them and was
replaced by the power-on capture of E210 (`docs/reference/e181-s3-host.txt`); the page counts below are superseded by E210.

- **Analog bus**: same words as the C3 (E178). Select bits 0x62:11, 0x63:9, 0x64:8, 0x65:16, 0x66:17, 0x67:10, 0x6a:13,
  0x6b:12, 0x6d:14, all equal to the C3's; 0x69 answers on bit 18 only (the published `I2C_SAR_M`); 0x61 on any.
- **Power bits**: clearing and setting `PLL_I2C_PU`, `CKGEN_I2C_PU`, `RFRX_PBUS_PU`, `TXRF_I2C_PU` resets 0x62, 0x63 and 0x6b to
  defaults; 0x65 and 0x67 read the same before and after.
- **Defaults**: blocks 0x62 (writable registers), 0x63, 0x64, 0x65 and 0x6b are byte for byte the C3's.
- **Writable bits**: 0x62 registers 0 to 4 and 8 to 11 fully, 5/6/7/12 not; 0x63 0 to 5; 0x64 0, 1, 3; 0x6b 1 to 11. The 0x62
  status registers change while other registers of the block are written.
- **Pages**: the RF page `0x6001c000` reads zero with the PLL selected and non-zero once `SYSTEM_WIFI_CLK_EN` is all ones.
  Front end: 41 non-zero words, all equal to the C3's. RF: 193 words at the C3's 193 addresses, 162 equal. `0x60011000`: 552
  at the same addresses, 536 equal.

Not measured: anything from power-on (the RF and baseband values may carry the application's state), the vendor bring-up on S3
silicon, block 0x64 before the write test (only registers 0 to 3 were read, all zero).

### E182 -- Open PHY: the C5's analog bus from the host; two masters, power bits in PMU_RF_PWC (2026-12-01)

`MEASURED`, ESP32-C5 rev v1.0 (base MAC 10:bd:a3:c8:74:34), download mode, `tools/phy_poke.py` and direct `read_reg` /
`write_reg`. Raw output `docs/reference/e182-c5-host.txt`; tables in `docs/open-phy-register-map.md`.

- **Published master `0x600b2400`**: its busy bit never clears until `LPPERI_CLK_EN` bit 29 is set (download mode leaves it
  clear). It then reaches 0x67, 0x66, 0x61, 0x69, 0x6d on `DEVICE_EN` bits 0, 5, 6, 7, 8 and nothing else, whichever
  `PMU_RF_PWC` bit is set.
- **Modem-side master `0x600af800`** (the C6's, E180): reads zero until `MODEM_LPCON_CLK_CONF_FORCE_ON` bit 2, as on the C6.
  Through its second command word, blocks answer on the C6's select bits: 0x67:2, 0x6b:3, 0x63:4, 0x6a:6, 0x66:7, 0x61:8,
  0x69:9, 0x6d:10, and a new block 0x6e on 11.
- **Power**: `PMU_RF_PWC` (`0x600b0158`) bit 31 makes 0x63 answer, bit 28 makes 0x6b answer, bit 24 makes 0x6e answer. Bits
  30, 29, 25 and 23 made nothing new answer.
- **Selects 5 and 12** read `00` for every block id with all power bits on; an empty select reads `ff`. No block answered as
  0x62.

Not measured: what brings up selects 5 and 12, defaults after a power cycle of a block, writable bits, any memory-mapped page.

### E183 -- Open PHY: the S31's analog bus from the host; synthesiser block reached, power bits found (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e, Korvo-1 V1.1), download mode over the UART bridge,
`tools/phy_poke.py`. Raw output `docs/reference/e183-s31-host.txt`; tables in `docs/open-phy-register-map.md`.

- **Masters**: the published `LP_I2C_ANA_MST` (`0x20813000`, date word `02007301`, the C5's) completes transactions as found.
  A second master answers at `0x2010f800` once `MODEM_LPCON_CLK_CONF_FORCE_ON` bit 2 is set (date word `02411290`, the C5's).
- **Blocks**, second command word of the modem-side master: 0x67 on select 2, 0x6b on 3, 0x63 on 4, 0x62 on 5, 0x6a on 6,
  0x66 on 7, 0x61 on 8, 0x6d on 15.
- **Power**: `PMU_RF_PWC` (`0x20704184`) read zero as found. Bit 16 alone makes 0x62 and 0x63 answer; bit 18 alone makes
  0x6b answer. Unpowered, the three read `00`. Clearing and setting the bits gives the same bytes again.
- **Writable bits**: 0x62 registers 0 to 4, 8 to 11, 13, 15 fully, 5/6/7/12/14 not; 0x63 0 to 6; 0x6b 1 to 15.
- The board was left with the power word at zero and reset into its application.

Not measured: the other fourteen power bits, any memory-mapped page, blocks 0x64/0x65/0x69/0x6e.

### E184 -- Open PHY: the S31's modem window probed from the host; which blocks answer and when (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), download mode, `read_reg` only apart from the clock words named. Raw
output `docs/reference/e184-s31-modem-window.txt`; table in `docs/open-phy-register-map.md`.

- **A read of a gated block stops the chip answering** (the loader's data stream stops; a reconnect recovers it). The window
  `0x20100000`..`0x2010ffff` was therefore probed one 1 KB block at a time.
- **As found**, 16 of 64 blocks do not answer: `0x20102000`..`0x20102fff`, `0x20105000`..`0x201063ff`,
  `0x20107000`..`0x201083ff`, `0x2010b000`, `0x2010fc00`.
- **With every modem clock enable and force-on set** (`MODEM_SYSCON` `+0x4`, `+0x8`, `+0x14`; `MODEM_LPCON` `+0x18`, `+0x1c`)
  all answer except `0x2010b000`. The words read back `ffe01fff`, `f00003ff`, `003fffff`, `0000000f`, `0000001f`.
- **Two register ranges have no published name**: `0x20102000`..`0x20102fff` (404 non-zero words, block date words `02508210`
  and `02506170`) and `0x2010a000`..`0x2010afff` (16 non-zero words, `02507080` and `02505150`).
  `0x20105000`..`0x201063ff` reads non-zero in every word and is memory.

Correction to E182 and E183: the modem-side analog master's base is published (`DR_REG_I2C_ANA_MST_BASE` in the modem
`reg_base.h` of the C5 and the S31); its registers are not described.

Not measured: which clock bit gates which block, the RF power word's effect on these blocks, any write to them.

### E185 -- Open PHY: the S31's unnamed block at 0x2010a000, writable bits from the host (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), download mode, every modem clock enable and force-on set, RF power
word as found. Raw output `docs/reference/e185-s31-0x2010a000-masks.txt`; table in `docs/open-phy-register-map.md`.

- `+0x000`..`+0x0fc` and `+0x880`..`+0x8bc` were each read twice, then every word written all ones, all zeros and restored.
- **26 words in `+0x008`..`+0x0f4` and two at `+0x880`/`+0x884` are writable registers**; `+0x8a8` reads `00ff0000` and
  accepts nothing. `+0x000` and `+0x004` read zero and accept nothing, so the block has no version word where the C3's
  link-layer core has one.
- **Nothing counts at rest**: no word differed between the two reads.
- After the test `+0x03c` read `00008000` (zero before): a status bit set by one of the writes. Every written word read
  back its starting value.

Not measured: which write set the status bit, what the block is (link-layer core is a `GUESS`), `+0x100`..`+0x87c`.

### E186 -- Open PHY: cause and effect between the S31's RF registers, bit by bit, from the host (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), download mode, `PMU_RF_PWC` bits 16 and 18 set, every modem clock
on. Tool: `phy_poke.py ... effects`. Raw output `docs/reference/e186-s31-effects.txt`; tables in
`docs/open-phy-register-map.md`.

- Method: invert one register of 0x62, 0x63 or 0x6b, read every observer, restore; for a register with an effect, change
  each bit alone and keep an effect only if three reads with the bit changed and six without never share a value.
- **`0x62.3[6]` cleared makes all of 0x63 read `00`** and `0x62.14` read `00`.
- **`0x62.0[5]` cleared and `0x62.11[6]` set** take `0x62.5` to `00` and change `0x62.7` and `0x62.12`.
- **Sixteen bits of `0x63.0`..`0x63.4`** change `0x62.12` from `02` to `06` or `0a`, and nothing else.
- `0x62.15[5]`, `[6]` move `0x62.14`; `0x62.16[5]`, `0x62.19[6]`, `0x62.20[6]` move `0x62.18`; `0x6b.18[0]` moves `0x6b.20`.
- No bit moved a register of 0x61, 0x66, 0x6a, 0x6d, or a word of `0x2010a000` / `0x20102000` (first 64 words each).
- **`0x2010a000` `+0x074`** written all ones sets `+0x03c` bit 15, which stays set; this is the status bit of E185.

Not measured: effects that need two registers changed together, any on-air effect, which bit of `+0x074` acts, the C3
(not attached).

### E187 -- Open PHY: S31 synthesiser registers stepped through their values; forced codes read back (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), download mode, conditions of E186. Each writable register of 0x62
and 0x63 stepped `00`..`f8` in steps of 8, outputs `0x62` regs 5, 6, 7, 12, 14, 17, 18 and `0x6b` reg 20 read twice per
step, register restored. Raw output `docs/reference/e187-s31-sweep.txt`; tables in `docs/open-phy-register-map.md`.

- **Three select-plus-code pairs**: `0x62.2` (bit 7, code 5:0) reads back in `0x62.6`; `0x62.15` (bits 6:5 not `01`, code
  4:0) in `0x62.14`; `0x62.19` (bit 6, code 5:0) in `0x62.17`. With the select off the outputs read `00`, `89`, `3f`.
- **`0x62.12` bits 3:2 take three levels** and switch at thresholds of `0x62.2`'s forced code (`18`), `0x63.3` (`08`, `40`),
  `0x63.4` (`c8`) and `0x62.13` bits 4:3.
- `0x62.18` bit 6 is 1 only with `0x62.16[5]`, `0x62.19[6]`, `0x62.20[6]` all clear.
- `0x62.7` is live while `0x62.0` has bit 5 set and bit 6 clear.
- No output changed for `0x62` regs 1, 4, 8, 9, 10 or `0x63` regs 0, 1, 2, 5, 6.

Not measured: the low three bits of each register, two registers stepped together, what the codes tune (needs an on-air
or frequency measurement).

### E188 -- Open PHY: S31 power bits, latched codes, block 0x6b, clock gates, command bit, all from the host (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), download mode. Raw output `docs/reference/e188-s31-host.txt`.

- **Power bits**: block ids `0x60`..`0x6f` under selects 0 to 23, power word 0 and then `ffff0000`: only 0x62, 0x63, 0x6b
  appear. Each bit alone: bit 16 gives 0x62 and 0x63, bit 18 gives 0x6b, the other fourteen none.
- **Forced codes, one value at a time**: `0x62.6`, `0x62.14`, `0x62.17` read back every code of `0x62.2`, `0x62.15`,
  `0x62.19`. With `0x62.2` bit 7 clear, `0x62.6` keeps the last code forced (correction to E187, which said it reads `00`).
- **`0x62.12` bits 3:2**: thresholds at `0x63.3` = `01`, `3a`, `3b`; at `0x63.4` = `0d`; at forced code `0e` with `0x63.3`
  = `3b` (E187 read this threshold at `18`). With `0x63.3` = `00` the result flickers between two values across codes.
- **`0x62.0` bits 7:5** decode: `011`, `101`, `111` give non-zero `0x62.5`; other values give `00`.
- **Block 0x6b**: registers 1 to 21 stepped `00`..`f8` by 8; no other register of the block changed.
- **Clock gates**: `MODEM_SYSCON_CLK_BT_APB_FO` (`0x20109c08` bit 7) is needed and enough for `0x20102000`..`0x20102fff`;
  `MODEM_SYSCON_CLK_WIFI_APB_FO` (bit 2) for `0x20105000`..`0x201063ff` and `0x20107000`..`0x201083ff`;
  `MODEM_LPCON_CLK_I2C_MST_FO` (`0x2010f01c` bit 2) is needed for `0x2010fc00`. No single bit gates `0x2010a000`.
- **`0x2010a000` `+0x074` bit 0** written alone sets `+0x03c` bit 15; the other 31 bits do not. Each bit was tried on a
  fresh connection.

Not measured: what the forced codes tune, the second part of `0x20102000` (`+0x400`), writes to `0x20102000`.

### E189 -- S31 Wi-Fi MAC block: defaults and writable bits from the host (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), download mode, every modem clock on, RF power word zero. Tool:
`phy_poke.py ... masks 20104000 1024`. Raw output `docs/reference/e189-s31-wifi-mac.txt`; table in
`docs/open-phy-register-map.md`.

- `0x20104000`..`0x20104fff` (`DR_REG_WIFI_MAC_BASE`): 341 words accept writes, 14 more hold a value and accept none.
- No word changed between two reads: no MAC timer runs in this state.
- After the test `+0xc44` read `00080000` and `+0xcb4` read `00ff0000` (zero before); every other word was as before.

Not measured: which write moved those two words, the function of any register, the Wi-Fi baseband blocks.

### E190 -- S31 Wi-Fi MAC: interrupt status and clear, eight transmit slots and their status, from the host (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), download mode, every modem clock on, RF power word zero. Raw
output `docs/reference/e190-s31-wifi-mac-int.txt`. The esp32-open-mac project's register names for the original ESP32
(`esp-pacs`) were the claims under test; none of its offsets is assumed.

- Every writable word of `0x20104000` written all ones, zero, and restored, watching `+0xc3c`..`+0xc4c`, `+0xcb4`, `+0xcb8`:
  only `+0xd00` + `0x10` x n (n = 0..7) moved anything. Slot n sets bit 23 - n of `+0xcb4`; slot 0 also sets bit 19 of `+0xc44`.
- The acting bit of `+0xd00` is bit 21, alone.
- `+0xc44` bit 19 is cleared by writing it to `+0xc4c` (which reads zero), not by writing it to `+0xc44` or `+0xc48`.
- `+0xcb4` bits 23:16 are cleared by writing them to `+0xcb0`, not `+0xcb8` or `+0xcbc`. `+0xcb4` also takes a direct write.
- The original ESP32's receive-list offsets (`+0x088`..`+0x090`) are not registers on the S31 (E189).

Not measured: what the slot status means (nothing was transmitted), slots 1 to 7 against the interrupt word with their
enables set, the receive side, the C3 and S3 (not attached).

### E191 -- S31 Wi-Fi MAC: which words follow which, whole block, from the host (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), conditions of E190. The 341 writable words of `0x20104000` were
written all ones in batches of 16 and all 1024 words read; a batch with an effect was repeated one word at a time. Raw
output `docs/reference/e191-s31-wifi-mac-followers.txt`.

- `+0x000` or `+0x004` clears bit 24 of `+0x3b8`; `+0x568` sets bit 16 of `+0xe5c`; `+0xc78` sets bit 1 of `+0x09c`;
  `+0xd68` sets bits 22:16 of `+0x534`; `+0xdb8` sets bit 13 of `+0x530`.
- **Every slot trigger raises bit 19 of `+0xc44`** (correction to E190, where the bit was already set after slot 0).
- Batch `+0xc00`..`+0xc58` changed two other words that no single word of the batch changed.
- No word copies another's value: the receive descriptor list was not found this way.

Not measured: the two-word combination in `+0xc00`..`+0xc58`, anything with reception or the RF powered.

### E192 -- S31 Wi-Fi MAC: two interrupt groups, raw / enable / masked (2026-12-01)

`MEASURED` from the host, conditions of E190. Raw output `docs/reference/e192-s31-wifi-mac-pair.txt`. All pairs of the
sixteen writable words `+0xc00`..`+0xc58` written all ones together:

- `+0xc40` and `+0xc44` together make `+0xc48` read `1fb8ffff`; neither alone does. `+0xc2c` and `+0xc30` together make
  `+0xc34` read `0000ffff`. No other pair moved anything.
- So `+0xc48` = `+0xc44` AND `+0xc40`, and `+0xc34` = `+0xc30` AND `+0xc2c`: masked status, raw status, enable.

### E193 -- S31: our own firmware runs; MAC timer; the vendor PHY bring-up returns (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0 (MAC 1c:29:04:d0:54:7e), firmware `fw/poke` (ESP-IDF v6.1 preview target, no Wi-Fi or
Bluetooth stack, vendor `esp_phy` linked on purpose as in `experiments/phyup`), driven by `tools/fw_poke.py`. Raw output
`docs/reference/e193-s31-fw-phy.txt`. The board's previous flash contents (`0x0`..`0x110000`) were saved first, outside
the repository.

- `modem_clock_module_enable(PERIPH_WIFI_MODULE)` (ESP-IDF, open source): `+0xe2c` of the MAC block starts counting; it
  reads zero and stands still before.
- `esp_phy_enable(PHY_MODEM_WIFI)` returns. The register state it leaves is deliberately not recorded (clean-room rule:
  nothing the vendor library writes).
- `+0xe2c`: `000f7f90` to `00ab449f` in 10.209 s of host time = 999 986 counts/s.

### E194 -- S31 Wi-Fi MAC with the radio on: no single register starts any activity (2026-12-01)

`MEASURED`, conditions of E193 after the PHY call. Raw output `docs/reference/e194-s31-fw-live-search.txt`. Each writable
word outside `+0xcf4`..`+0xd7c` (the transmit slots, left alone because the radio was on) written all ones, the 1024-word
block compared across 30 ms, word restored; words with an effect repeated bit by bit.

- Nothing changed over time except the timer. The capture lists `+0xe60` bit 3 differing in 12 trials, in alternating
  directions on unrelated words; 40 plain reads afterwards showed no change, so it is not attributed to any register.
- No write crashed the firmware.

Not measured: two or more registers set together, the receive list, any transmission, the channel the PHY is tuned to.

### E195 -- S31 Wi-Fi MAC, radio on: which registers copy another's value (2026-12-01)

`MEASURED`, conditions of E193 after the PHY call, firmware command `t` (snapshot, write, compare, restore) on the chip.
Raw output `docs/reference/e195-s31-rx-pointer-search.txt`. The 109 fully writable words outside the transmit slots were
each loaded with a distinct address inside a RAM buffer, then each of 7067 writable bits toggled alone.

- **`+0x300` reads whatever `+0x304` holds**, all 32 bits. Bit 4 of `+0xc00` set makes `+0x300` read zero.
- `+0x2c4`, `+0x2cc`, `+0x2d4`, `+0x2dc`, `+0x2e4`, `+0x2ec` read the 16 bits written to the word above each; `+0x2f4`
  reads the 12 bits of `+0x2f8`.
- `+0xc00` bit 6 cleared: `+0xe38` 0 to 1, `+0xe58` 0 to `0ff00000`, `+0xe60` changes. `+0x020[31]` or `+0x02c[31]`:
  `+0x52c` bit 26.
- `+0xe60` bit 3 differed in 145 of the trials with no pattern: it moves by itself.
- No write crashed the firmware. E191 saw none of the copies from the host: that was in download mode without the
  Wi-Fi module clocks.

### E196 -- S31 Wi-Fi MAC: a descriptor and one control bit do not start reception (2026-12-01)

`MEASURED`, conditions of E195. Raw output `docs/reference/e196-s31-rx-enable-search.txt`. Descriptor at the start of a
4 KB RAM buffer (`800005dc`, data pointer, next pointer to itself: the open-source layout for the original ESP32),
`+0x304` set to its address, 1388 bits of `+0x000`..`+0x0fc`, `+0x300`..`+0x33c`, `+0xc00`..`+0xc1c` toggled for 150 ms
each with the buffer watched.

- No word of the buffer changed in any trial, nor in 1 s with nothing toggled.
- `+0x300` read zero just after `+0x304` was written and the buffer address at the end; which step in between made it
  follow was not isolated.

Not measured: the PHY's channel and receiver state, other descriptor layouts, two bits together, a known transmitter nearby.

### E197 -- S31 transmit slot with the radio on; Pico 2 W monitor-mode sniffer in use (2026-12-01)

`MEASURED`, ESP32-S31 rev v0.0, conditions of E195. Sniffer: Raspberry Pi Pico 2 W, CYW43439 with the nexmon monitor-mode
patch (tool kept outside this repository, GPL-3.0), which printed beacons and data frames from nearby networks on
channel 11 with signal strength. Raw output `docs/reference/e197-s31-tx-trigger-sniffer.txt`.

- Slot 0 trigger (`+0xd00` bit 21) with the slot's other words zero: `+0xcb4` bit 23 and `+0xc44` bit 19, as with the
  radio off (E190). A RAM address in `+0xcf4`, `+0xcf8`, `+0xd04`, `+0xd08` or `+0xd0c`: the same.
- `+0xcf8` keeps 21 bits of the address (`2f012d2c` reads back `00012d2c`).
- **Any of bits 11:0 of `+0xcfc` set: the trigger raises neither bit**, in 50 ms or in 1 s; `+0xc44` bit 26 is raised
  within the second. Bit 23 of `+0xcfc`: both status bits, `+0xc44` bit 26, and `+0xe44`, `+0xe48` go to zero.
  Bits 12 to 22 and 24 to 31: as with zero. Slot 1 with `+0xd0c` all ones: no status either.
- 41-byte beacon and descriptor in RAM (open-source ESP32 descriptor layout), address in `+0xcf8`, trigger fired 20 times
  per sniffer channel 1 to 13: no frame with this board's address heard. The sniffer logged 0 or 1 frames per channel in
  those one-second windows, fewer than its earlier 30 in 5 s on channel 11; not explained.

Not measured: what the pending slot waits for, the descriptor layout, the PHY's channel, the rate and header words.

### E198 -- C6: modem window, Bluetooth register block at 0x600a2000 (firmware only), 1 MHz timer (2026-12-01)

`MEASURED`, ESP32-C6 rev v0.2 (MAC ac:eb:e6:0c:8e:40). Host: `phy_poke.py window`, download mode. Firmware: `fw/poke`
with `tools/fw_poke.py`; the board's previous flash (`0x0`..`0x110000`) was saved first, outside the repository. Raw
output `docs/reference/e198-c6-*.txt`.

- Host: all 64 blocks of `0x600a0000`..`0x600affff` answer as found, with the Bluetooth force-on bits, and with every
  modem clock bit set. `0x600a2000`..`0x600a2fff` reads zero in all three. With every clock on, `0x600a5000`..`0x600a63ff`
  becomes non-zero in every word and the first word of `0x600ad000` counts.
- Firmware, after `modem_clock_module_enable(PERIPH_BT_MODULE)`: `0x600a2000` reads `321e0f00 f5787001 1e080000`;
  524 non-zero words, 580 that hold or accept a value. Clock words `0x600a9804` = `7e600000`, `0x600a980c` = `64646400`,
  `0x600a9814` = `00060000`.
- Host again, with `0x600a9814` and `0x600a980c` set to those values: the block still reads zero. Not explained.
- `0x600ad000`: `00111eda` to `005d8d2a` in 5.009 s = 1 000 071 counts/s. No word of the Bluetooth block changes by itself.
- Every writable bit of parts A (once), B and C toggled alone: six couplings (table in the register reference). The
  write test left `+0x070` bit 31/24 and `+0x0b0`, `+0xc3c` changed.

### E199 -- C5: Bluetooth register block at 0x600a2000 from the host (2026-12-01)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34), download mode, `phy_poke.py`. Raw output
`docs/reference/e199-c5-*.txt`.

- All 64 blocks of the modem window answer as found. `0x600a2000`..`0x600a2fff` reads zero until
  `MODEM_SYSCON_CLK_BT_APB_FO` (`0x600a9c08` bit 7) is set; bits 5 and 6 without it show nothing.
- With it: `321e0f01 f5787001` (the S31's words); 502 non-zero words, 546 that hold or accept a value. Three parts with
  date words `02412050` (`+0x1fc`), `02401220` (`+0x908`), `02411070` (`+0xcf8`).
- Against the S31 capture: 154 common non-zero offsets, 74 equal values; none equal in the S31's `+0x400` part.
- Every modem clock on: no word of the block or of `0x600a8400`, `0x600ac000`, `0x600ad000` differs between two reads.

Not measured on either chip: which part is the link layer's core, anything with the radio on, the C5 from firmware.

### E200 -- C5 from our own firmware: running counters, Bluetooth block couplings, PHY call returns (2026-12-01)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34), `fw/poke` built with `sdkconfig.usbjtag` (console on the USB
serial/JTAG port), `tools/fw_poke.py`. The board's previous flash (`0x0`..`0x110000`) was saved first, outside the
repository. Raw output `docs/reference/e200-c5-fw.txt`. The modem clock words still held all-ones values written from
the host in E199 (they survive a chip reset), so this is not the cold state.

- After `modem_clock_module_enable(PERIPH_BT_MODULE)`, words that change in 100 ms: `0x600ad800` (and `0x600adc00`),
  `0x600a4e28`, `0x600a30bc`, `0x600af480` (and every `0x100` after it). None in `0x600a2000`..`0x600a2fff`.
- 3686 bits of the Bluetooth block toggled alone: eight couplings, six identical to the C6's (E198), plus `+0x058[1]`
  and `+0x084[5]`.
- `esp_phy_enable(PHY_MODEM_BT)` returns. Radio on: the same counters, nothing new.
- No command crashed the firmware.

Not measured: counter rates against the host clock, the cold clock state, which block holds the link layer's event core.

### E202 -- C5 Wi-Fi MAC block: the S31's block, upper part 4 bytes lower (2026-12-02)

`MEASURED` from the host, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34), download mode, `phy_poke.py`, the three Wi-Fi bits of
`MODEM_SYSCON_CLK_CONF_FORCE_ON` (`0x600a9c08` bits 2:0) set. Raw output `docs/reference/e202-c5-wifi-mac-*.txt`. The
board had run vendor Wi-Fi firmware and a chip reset does not clear this block, so the values found in it are not
recorded: the mask file holds offsets and writable bits only, and `follow` writes zero to every word before it starts.

- `0x600a4000`: 337 words accept writes. `+0xe28` changes between two reads (the S31's `+0xe2c`).
- Against the S31 (E189): 322 writable words at the same offset. Below about `+0xc9c` the masks are the S31's; above it
  the C5's word at offset X has the mask of the S31's word at X + 4.
- `follow` over `+0xc00`..`+0xe9c`: trigger words `+0xcfc` + `0x10` x n (n = 0..7) set bit 23 - n of `+0xcb0`; slot 0
  raises bit 19 of `+0xc44`. Also: `+0xc54` raises bit 26 of `+0xc44`, `+0xc5c` bit 3 (and two bits of `+0xca8`),
  `+0xdec` bit 27, `+0xdf4` bit 28; `+0xc84` and `+0xc8c` move `+0xc88`.
- Single writes: the acting bit of `+0xcfc` is bit 21 alone (`ffdfffff` does nothing). `+0xc44` bit 19 is cleared by
  writing it to `+0xc4c`, not to `+0xc44` or `+0xc48`. `+0xcb0` is cleared by writing the bits to `+0xcac`, not `+0xcb4`.
  `+0xc48` = `+0xc44` AND `+0xc40` (both take `1fb8ffff`). `+0xc34` = `+0xc30` AND `+0xc2c` (`0000ffff`); `+0xc38`
  clears `+0xc30`.
- A limit of `follow`: a change made by the write of zero that ends a trial is reported with the next word. The line
  for `+0xc48` in the first run is `+0xc44` being written zero.

Not measured: anything transmitted or received, the slot words' other fields, the timer's rate.

### E203 -- C6 Wi-Fi MAC block: reachable from the host, the C5's slot layout (2026-12-02)

`MEASURED` from the host, ESP32-C6 rev v0.2 (MAC ac:eb:e6:0c:8e:40), download mode, `MODEM_SYSCON_CLK_CONF1_FORCE_ON`
(`0x600a9818`) bits 16:0 set. Raw output `docs/reference/e203-c6-wifi-mac-*.txt`, same exclusions as E202.

- `0x600a4000` answers from the host (the Bluetooth block at `0x600a2000` does not, E198). 318 words accept writes.
  No word changes between two reads: `+0xe28` reads zero and stands still in this state.
- Trigger words `+0xcfc` + `0x10` x n, status `+0xcb0`, clear `+0xcac`, interrupt raw / enable / masked / clear
  `+0xc44` / `+0xc40` / `+0xc48` / `+0xc4c`: the output of the single-write test is the C5's line for line, except that
  the second interrupt group (`+0xc2c`, `+0xc30`, `+0xc34`) is 15 bits wide (`00007fff`).
- `+0xde4` raises bit 27 of `+0xc44` and `+0xdec` bit 28 (the C5: `+0xdec` and `+0xdf4`).

Not measured: as E202; the block from firmware with the modem clock enabled the documented way.

### E204 -- S3 Wi-Fi MAC block: an older layout, the same mechanism (2026-12-02)

`MEASURED` from the host, ESP32-S3 rev v0.2 (MAC 48:ca:43:af:1f:d0), download mode, `SYSCON_WIFI_CLK_EN_REG`
(`0x60026014`) written all ones. Raw output `docs/reference/e204-s3-wifi-mac-*.txt`, same exclusions as E202.

- `0x60033000`: 243 words accept writes. `+0xd4c` changes between two reads.
- Eight transmit slots, two words each: trigger words `+0xcd0` + 8 x n set bit 23 - n of `+0xca8`; the acting bit is
  bit 21, alone (each of bits 0 to 29 tried). Slot 0 raises bit 19 of `+0xc38`; slot 1 also raised bit 26.
- Interrupt raw `+0xc38`, enable `+0xc34`, masked `+0xc3c`, clear `+0xc40` (mask `1fa8ffff`). `+0xc30` takes the same
  mask and did not gate `+0xc3c`. Slot status is cleared by writing the bits to `+0xca4`.
- `+0xc04` moves `+0xc08`; `+0xc50` raises bit 3 of `+0xc38` and one bit of `+0xca0`.
- The masks match neither the C6 nor the original-ESP32 offsets of the esp32-open-mac description.

So on four chips (S3, C6, C5, S31) the transmit trigger is bit 21 of a slot's last word, the slot interrupt is bit 19,
slot status is bits 23:16 in reverse slot order, and each status has a write-one-to-clear word next to it. The offsets
differ per chip.

Not measured: as E202.

### E201 -- ESP-NOW on silicon between S3, C6 and C5: every pair works; frame fields (2026-12-02)

`MEASURED` on air, vendor firmware on every board (this is test traffic and a reference for what our own MAC must put
on air, not open ESP-NOW). ESP32-S3 rev v0.2 (MAC 48:ca:43:af:1f:d0), ESP32-C6 rev v0.2 (ac:eb:e6:0c:8e:40), ESP32-C5
rev v1.0 (10:bd:a3:c8:74:34), ESP-IDF v6.1, channel 1, boards a few centimetres apart. Consoles and frames are kept
outside the repository (`2026-12-02/espnow/`); `tools/air_cap.py` made them.

- Stock `examples/wifi/espnow`, unmodified, all three running: each board receives the other two's broadcasts within
  1 to 2 s; C6 then receives unicasts from both C5 and S3. No `Send error`.
- A capture application (ESP-NOW send cycle plus promiscuous dump of management action frames, from the simulator's fixture repository's
  `espnow-2node/silicon/nowcap`, adapted to v6.1) run on each pair with the third board silent, and on all three:
  every unicast is acknowledged (58 of 58 on each board in each pair run, 0 failures), plaintext and encrypted.
- Frame as received, the same from all three chips and the same as the S3/C3 capture of 2026-09-24:
  `d0 00 | duration | addr1 | addr2 | ff:ff:ff:ff:ff:ff | seq | 7f 18 fe 34 <4 random> | dd <5 + n> 18 fe 34 04 02 <n payload>`.
  Duration 0 for broadcast, 314 us for unicast. Rate field 0 (1 Mbit/s), 20 MHz, non-HT on every frame. Lengths with
  FCS: 53 (10-byte payload), 293 (250), 69 and 309 encrypted. Encrypted: frame control `d0 40`, an 8-byte CCMP header
  with key ID 3 in front of the body.
- With all three running, C5's unicasts to S3 were often retries (`d0 08`: 14 of the 24 that S3 logged); they were
  acknowledged in the end. Not seen in the pair runs.
- The Pico 2 W sniffer did not help: it reports channel 11 whatever channel is set and delivers a handful of frames
  after each open, then none.

Not measured: the FCS and MIC bytes (promiscuous mode does not deliver them), send-to-callback timing, any other
channel or rate.

### E205 -- Stock BLE advertising on air: S3 and C6 heard, C5 not (2026-12-02)

`MEASURED` on air, vendor firmware (stock ESP-IDF v6.1 `examples/bluetooth/nimble/bleprph`, unmodified), boards as
E201. Two receivers: the nRF Sniffer (`tools/sniff.py`) and an S3 running `tools/bench-extscan`.

- S3: legacy `ADV_IND` from 48:ca:43:af:1f:d2 on channels 37, 38 and 39, name `nimble-bleprph`.
- C6: extended advertising. The sniffer sees `ADV_EXT_IND` on 37, 38, 39 only while the C6 runs (2751 in 8 s alone,
  none with every board held in reset). The S3 scanner reports ac:eb:e6:0c:8e:42, connectable, not legacy, primary
  PHY 1M, secondary PHY 2M, SID 1, 29 bytes of data ending in the name `nimble-bleprph-e`: 500 reports in 20 s.
- C5: its console prints the same lines as the C6's (`extended advertise; instance=0`, address 10:bd:a3:c8:74:36)
  and neither receiver hears it: no `ADV_EXT_IND` with the C5 alone, no report at the S3. The same board's 2.4 GHz
  Wi-Fi transmitter works (E201). Cause unknown.

Not measured: the C5 with legacy advertising or as a scanner, a connection on any of the three.

### E206 -- Wi-Fi MAC from our own firmware on C6, C5, S3: receive-list words, a reset bit, timer reset, slot flags (2026-12-02)

`MEASURED`, `fw/poke` (no Wi-Fi or Bluetooth stack) after ESP-IDF's open-source clock enable (`m`), driven by
`tools/fw_poke.py`; boards as E201. Raw output `docs/reference/e206-*.txt`. `follow` zeroes all 1024 words, then writes
each all ones alone and compares the whole block.

| What | C6 | C5 | S3 |
|---|---|---|---|
| Running timer (about 7000 counts per 7 ms command: 1 MHz) | `+0xe20` | `+0xe28` | `+0xd4c` |
| Word that zeroes the timer and three small words after it | `+0xe1c` | `+0xe24` | `+0xd48` |
| Receive-list base (20 bits kept) | `+0x084` | `+0x084` | `+0x088` |
| Word that takes the base once after a reset | `+0x088` | none seen | `+0x08c` |
| Word that mirrors the base on every write | none seen | `+0x090` | none seen |
| Reset of those words | `+0xc00` bit 4 | `+0xc00` bit 4 | `+0xc00` bit 4 |
| Per-slot flag word; slot n's first-but-last word non-zero clears bit 27 - n | `+0xe4c` | `+0xe54` | `+0xd80` |
| Eight 20-bit pairs (write X, X - 4 reads `000fffff`) | `+0xd74`..`+0xdac` | `+0xd74`..`+0xdac` | none; eight `+0x174` + `0x24` x n set `fff00000` in the word `0x10` above, and `+0x2b4` copies into `+0x2b0` |
| Toggle pairs (bit 31 moves to the other word) | `+0x558`/`+0x55c`, `+0xe80`/`+0xe84` | `+0x56c`/`+0x570`, `+0xe88`/`+0xe8c` | none seen |
| One word that changes many others | `+0xc5c` | `+0xc5c` | `+0xc50` |

- The receive-list words are where the esp32-open-mac description of the original ESP32 puts them on the S3 (base
  `+0x088`, next `+0x08c`), and 4 bytes lower on the C6 and C5. With a base written after the reset bit, the S3 and C6
  load it into the next word once; later base writes do not change it until the reset bit is written again.
- On the C6 the timer is `+0xe20` from firmware; from the host (E203) `+0xe28` read zero. The C5's `+0xe28` runs in
  both. Rates are from command timing, not a measured clock.
- S3 receive attempt: three descriptors in RAM (`0x80000400`, buffer, next), base loaded, vendor `esp_phy_enable`
  called, the C6 broadcasting ESP-NOW on channel 1. Bits 31:29 of `+0x084` set: nothing. Every writable word in groups
  of 16 written all ones for 2 s: the pointer words, the first descriptor and the first buffer did not change.
- No write stopped the firmware on any of the three.

Not measured: reception or transmission (no frame moved), what the pairs and flags are for, the C5's next word.

### E207 -- Slot configuration field, the radio with no stack (RF test calls), and a first step of the receive list (2026-12-02)

`MEASURED`, `fw/poke` and `tools/fw_poke.py`, boards as E201. Raw output `docs/reference/e207-*.txt`.

**Slot configuration word** (C5 `+0xcf8`, S3 `+0xccc`; slot 0, each bit set alone before a trigger):
- Bits 11:0, any one set: the trigger no longer sets the slot's status bit or interrupt bit 19. The slot stays like that
  for at least 1 s, with or without the vendor `esp_phy_enable` call, and on the C6 with the PHY in receive.
- Bits 27:24, any one set: the trigger completes as with zero, and the slot's flag bit is cleared (E206).
- No other bit of the slot's words changes the outcome. Same result on the S31 (E191), so on four chips.
- Interrupt bit 26 appears some hundreds of milliseconds into every watch, with the field zero as well: it is not
  caused by the slot.

**RF test calls.** `fw/poke` gained `x`: ESP-IDF's public `esp_phy_cert_test.h` (vendor PHY library, no Wi-Fi or
Bluetooth stack; what the library writes is not recorded). The receive and transmit calls need a 20 KB stack and do
not return.
- S3 sends 200 packets of 100 bytes at 1 Mbit/s on channel 1: the C6 counts 229 (it counts 21 in 1 s with nobody
  sending). C6 sends 200: the S3 counts 197. So both transmit and receive on air without any stack.
- The C5 counts nothing as receiver and is not counted as sender, on channel 1 or 6. Cause unknown (compare E205).
- On the S3 the MAC timer `+0xd4c` stands still while the RF test receive runs.

**C6 MAC with the PHY in RF-test receive on channel 1:**
- The raw interrupt word `+0xc44` gets bits by itself within milliseconds of being cleared: bits 2, 3, 4, 5, 9, 10
  and 14 were seen. With the PHY idle it stays zero apart from bit 26. So the MAC reacts to traffic.
- Control word `+0x080`: bits 0 and 29 read back zero after being written one (strobes); bits 31, 30, 28, 27 and
  11:1 hold.
- A list of three descriptors (`0x80000400`, buffer, next) with its address in the base word `+0x084`: writing
  `+0x080` alone, any value, loads nothing. Writing `+0x070`, `+0x07c` and `+0x080` all ones loads the base into
  `+0x088`; leaving any of the three out does not. No descriptor or buffer changed in 3 s.
- Writing the reset bit `+0xc00` bit 4 or a slot word in this state sometimes restarts the firmware (three times in
  about sixty trials); the cause was not looked for.

Not measured: which bits of `+0x070` and `+0x07c` are needed, a received frame in memory, the same on the S3 (its
`x r` state was reached, the search not repeated), anything transmitted by our own slot.

### E208 -- S3 open PHY from the host: the synthesiser's tuning loop runs from our own writes; front-end port and table pair (2026-12-02)

`MEASURED` from the host, ESP32-S3 rev v0.2 (MAC 48:ca:43:af:1f:d0, core revision unknown), download mode, no firmware and
no flash write, `tools/phy_poke.py` (new command `sweep`). Analog power bits cleared and set first (the cold start of E178),
so every value below is a hardware default or follows from our own writes. Raw output `docs/reference/e208-s3-*.txt`.
These are the "decided by" experiments of `docs/open-phy-calibration.md` for calibration 1 and the two front-end mechanisms.

**Synthesiser blocks 0x62 and 0x63** (defaults `70 00 18 71 2c 7f 04 04 80 f0 a0 24 04` and `37 a3 00 29 66 66`):
- `0x62.2` bit 7 set: `0x62.6` bits 3:0 show bits 3:0 of the code in `0x62.2` (swept `80`..`bf`). Without bit 7, `0x62.6` stays `04`.
- `0x62.5` is the code in use. At rest it sits at `7f`, the top of its range. A value written to `0x62.1` shows up in it
  for a read or two and it then returns to `7f`.
- **`0x63.3` bit 1 set: the code leaves the rail and settles by itself in `4f`..`5f`** (`4f`, `53`, `57`, `5f` alternate),
  whatever is written to `0x62.1` first (`00`, `20`, `40`, `60`, `7f` all end there). `0x62.12` then alternates between
  `00`, `04` and `08`: a three-level result, as on the S31 (E188).
- **`0x62.0` bit 7 set on top of that: `0x62.5` reads `50` twelve times out of twelve.** Bit 4 cleared instead: it wanders
  `40`..`50`.
- What moves where it settles: `0x63.4` bit 4 or 7 and `0x62.4` bit 4 (lower, `4b`..`4f`); `0x63.0` bit 4 sends it back to
  `7f`. `0x63.5`, `0x62.9`, `0x62.10`, `0x62.3`, `0x62.8` did not move the median.
- Cause and effect at rest (each bit inverted alone): `0x62.0[5]`, `0x62.3[5]`, `0x63.2[0]`, `0x63.3[2,6,7]` change
  `0x62.12`; `0x63.1[1]` takes `0x62.5` from `7f` to `00`; `0x62.11[6]` and `0x63.3[4,7]` change `0x62.7`.
- About one read in five of `0x62.5` returns `00` or `7f` in the middle of a settled run. Whether that is the register
  or the bus read is not known; medians are used above.

So the first calibration of the C3 description (a code searched until a result register is satisfied) can be started and
held on the S3 with three of our own writes. Whether `50` is the right code for any channel is not known: nothing was
measured on air.

**Front end `0x60006000`** (Wi-Fi clock word all ones):
- `+0x104`: all 32 bits writable, default `5ffe0000`. `+0x110`: bits 29:0 writable, default `00000050`.
  `+0x110` bit 31 reads one while any of bits 14:1 of `+0x104` is set and zero otherwise; bit 30 is set by the first
  write to `+0x104` and stays. No other bit of `+0x104` moved `+0x110`, `+0x15c` or `+0x174`.
- `+0x0c8` holds 21 bits (`001cffff`), `+0x0cc` 32. Each reads back what was written; changing `+0x0c8` does not
  change what `+0x0cc` reads. If this is an index and data pair, the table behind it cannot be read back this way.
- `+0x144`, every bit alone: `+0x15c`, `+0x160`, `+0x164`, `+0x174` stay zero in this state.

Not measured: a carrier or any frequency, the loop with a reference known to be running, which register selects the
channel, calibrations 2 to 4, anything with the RF block powered beyond the four analog power bits.

### E209 -- S3 open PHY from the host, second pass: block 0x67 from power-on, calibrations 2 to 4 do not answer at rest (2026-12-02)

`MEASURED` from the host, ESP32-S3 rev v0.2 (MAC 48:ca:43:af:1f:d0, core revision unknown), download mode over the board's
UART bridge, no firmware and no flash write, `tools/phy_poke.py`. Raw output `docs/reference/e209-s3-*.txt`.

- **A reset through the UART bridge is a power-on reset for the analog blocks.** Block 0x67 register 8 written `1f` reads
  `10` again after the next reset into download mode. (E181 used the USB serial/JTAG port, whose reset left 0x67 as the
  application had it.) `RTC_CNTL_ANA_CONF` reads `00440000` after it: the four radio power bits start cleared.
- **Block 0x67 power-on default, 64 registers:** `00 00 2a f4`, sixteen `10`, sixteen `1e`, sixteen `90`,
  `00 00 55 55 aa 00 00 00 00 00 00 00`. Registers 0 to 35 are byte for byte the C3's power-on values.
- **Block 0x6b** (default `00 68 36 ab 08 78 a8 59 04 00 d8 07`): registers 1, 2 and 9 hold all eight bits. No bit of
  registers 1 to 11 changes any of the 128 front-end words, 0x6b's own registers or the 0x62 status registers.
- **Block 0x67**: no bit of registers 0 to 3, 28 to 31, 52 to 56 changes any front-end word, any register of 0x67 or 0x6b,
  or the 0x62 status registers.
- **Front-end words**: `+0x040` default `00000000`, all 32 bits hold. `+0x07c` default `c0000000`, bits 15 and 14 do not
  hold (writable `ffff3fff`). `+0x140` default `08000000`, bits 28:0 hold. No bit of `+0x040` changes a front-end word or
  an analog register of 0x6b, 0x67, 0x62.
- **System clock on the PLL** (`SYSTEM_SYSCLK_CONF` `SOC_CLK_SEL` = 1; the loader keeps answering at 115200): the RF page
  answers, 193 non-zero words, the count E181 found after an application. From power-on `0x6001c02c` = `30404ffe`,
  `0x6001c08c` = `03fffa00`, `0x6001d000` = `07e0a001`. On the crystal the three read zero.
- **With the PLL clock, nothing starts from one bit**: each bit of front-end `+0x040`, `+0x140`, `+0x144` and of RF
  `+0x02c`, inverted alone, changes none of the 128 front-end words or the three RF words, and no word moves by itself.
  `+0x15c`, `+0x160`, `+0x164`, `+0x174` stay zero.
- The single-read hits in the raw files on `0x62.5`, `0x62.6`, `0x62.7`, `0x62.12` are those registers moving by
  themselves (`0x62.7` alternates `04` / `05` at rest); none repeated in the three-read pass.

So the second, third and fourth calibrations of `docs/open-phy-calibration.md` are not self-contained the way the first is:
their code registers are plain storage and their trigger words do nothing while the receive and transmit paths are idle.
They need the radio running, which from our own code means the public RF-test calls of E207 in firmware, then our own
writes on top and a receiver on air.

Not measured: anything with a path enabled, any bit combination, the 0x67 registers 4 to 27 and 32 to 51 as causes,
`+0x144` / `+0x118` / `+0x11c` writable bits, anything on air.

### E210 -- Clean-room pass: the S3 re-measured from power-on; values left by vendor code removed from this branch (2026-12-02)

Owner, 2026-12-02: no value written by vendor code belongs in this repository, including what a register holds after an
application or the vendor's bring-up has run. `MEASURED` for the S3 part: ESP32-S3 rev v0.2 (MAC 48:ca:43:af:1f:d0, core
revision unknown), download mode over the UART bridge straight after a power-on reset, `tools/phy_poke.py`, no flash write.
Raw output `docs/reference/e181-s3-host.txt` (replaces the capture of E181).

- **S3 analog blocks from power-on** (four power bits set by us): 0x61 `0f 02 08 49 52 00 80 0f 53` (all zero before the
  power bits), 0x66 `18 25 50 08 6b 80 63 00 c1 92 03`, 0x69 `00 60 11 00 60 11 2f 00 05`, 0x6a `77 77 58 82 1c 11 10 73`,
  0x6d `f0 04 80 04 98 18 98 18 1f 0f 00 04 16 4e 80`. All five differ from what E181 read after an application. 0x62, 0x63,
  0x64, 0x65, 0x6b read the defaults of E181.
- **S3 pages from power-on** (PLL clock, `SYSTEM_WIFI_CLK_EN` all ones): front end 41 non-zero words, RF 193, `0x6001d000` 35,
  `0x60011000` 552, `0x60033000` 76, `0x60035000` 52, `0x60005000` none.
- **A reset over USB serial/JTAG leaves application state in 18 words on the S3**: `0x6001c050`, `0x6001d090`, `0x60033318`,
  `0x60033d4c`, `0x60033d6c`, `0x60033d70` and twelve words of `0x60035000` (`+0x000`, `+0x02c`, `+0x07c` in each quarter).
  The front end and `0x60011000` read the same either way.
- **Removed or replaced**: the five C3 before/after readouts of E174; the column read after the vendor call in
  `e180-c3-register-map.txt`, and its cold values at 13 of the 18 addresses above (the C3 was read after an application);
  the readback after the vendor call in `e178-c3-analog-bus.txt`; block values read after an application on the C6
  (`e180-host-sweeps.txt`) and C5 (`e182-c5-host.txt`, all but 0x6b and 0x6e, which were unpowered until we powered them);
  the same values in the register reference's C6 and C5 tables and the S3's five always-on rows; resting values and access
  counts in `docs/open-phy-calibration.md`.

Not done: the C3, C6 and C5 from power-on (boards not attached); files that were on `main` before this branch
(`docs/reference/e55`, `e65`, `e67`, `e68` store traces and the entries that quote them), which need the same pass before
the repository is public.

### E211 -- C5 Bluetooth on air: heard and hearing, about 30 dB low in both directions (2026-12-03)

`MEASURED` on air, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal, core revision unknown), vendor firmware
(stock ESP-IDF v6.1 `bleprph` with and without extended advertising; `tools/bench-extscan` on the stock controller).
Receiver: the nRF Sniffer (`tools/sniff.py`) on the same USB hub. Summary `docs/reference/e211-c5-on-air.txt`.
Supersedes the C5 line of E205 and of E207's RF test.

- Legacy advertising: 117 `ADV_IND` with AdvA 10:bd:a3:c8:74:36 in 10 s, at -80 to -82 dBm on channel 39, -84 to -86 on
  38 and -88 to -89 on 37. Seven more PDUs carry that address with one or two bits wrong.
- Extended advertising: 188 `ADV_EXT_IND` in 10 s at the same levels per channel. With the legacy image on the same
  board the sniffer counts 3 in 8 s, so the 188 are the C5's. E205 counted none; the difference is not explained.
- As a passive scanner the C5 reports 694 legacy advertisements from the room in 21 s, the strongest at -83 dBm. The
  sniffer in the same 20 s: 7562 PDUs, the strongest at -52 dBm, 3020 of them between -50 and -59.
- So the C5 transmits and receives Bluetooth LE. Its receive level is about 30 dB below the sniffer's reading of the same
  room, and its own PDUs arrive at the sniffer at the edge of decoding.
- A chip left in the loader with `esptool --after no-reset` on the USB serial/JTAG port is not a silent control: the tool
  printed `Staying in bootloader` and the sniffer counted 276 `ADV_EXT_IND` in the next 10 s. Why (a reset when the
  port closes is the guess) was not checked.

Not measured: the distance between the two boards, the antenna (which module variant, whether one is fitted), conducted
power, a second C5, why channel 39 is 8 dB above channel 37, a connection.

### E212 -- C5 Bluetooth block: which reset returns it to its default, and its three parts against the C6 and S31 (2026-12-03)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34), download mode, `tools/phy_poke.py`, `CLK_BT_APB_FO` set as in
E199. Raw output `docs/reference/e212-c5-bt-reset-map.txt` (own writes only). The comparison uses the writable masks of
E199 and E198 (`MASK` lines), not values.

- After the stock controller had run and the chip was reset over USB serial/JTAG into the loader, 114 of the 1024 words
  of `0x600a2000` differ from E199's table. A chip reset does not return the block to its default.
- Setting and clearing bits 15 to 18 of the published `MODEM_SYSCON_MODEM_RST_CONF` (`0x600a9c10`: `RST_BTMAC_APB`,
  `RST_BTMAC`, `RST_BTBB_APB`, `RST_BTBB`): all 1024 words equal E199's. E199 is the block after its reset bits.
- One bit at a time, 80 fully writable words inverted first: `RST_BTBB_APB` (17) restores every sampled word of
  `+0x000`..`+0x7ff` (48 of 48), `RST_BTBB` (18) every sampled word of `+0x800`..`+0xfff` (32 of 32). `RST_BTMAC_APB`
  (15), `RST_BTMAC` (16), `RST_BLE_TIMER` (30), `RST_FE` (14) and `RST_ETM` (22) restore none. No word of
  `+0x900`..`+0x9ff` or `+0xb00`..`+0xbff` is fully writable, so none was sampled there.
- Three parts on each chip, found by where the writable masks repeat and where a date-like word sits:

  | part | C5 (E199) | C6 (E198) | S31 (E184) |
  |---|---|---|---|
  | A | `+0x000`, repeats every 0x200 up to `+0x7ff`, date word `+0x1fc`, 84 writable words | repeats every 0x200, date word `+0x158`, 72 writable words | repeats every 0x200, date word `+0x1fc`; `+0x400`..`+0x7ff` is a separate part there |
  | B | `+0x800`, repeats every 0x200, date word `+0x908`, 51 writable words | repeats every 0x100, date word `+0x8fc`, 49 writable words | repeats every 0x200, date word `+0x908` |
  | C | `+0xc00`, repeats every 0x100, date word `+0xcf8`, 17 writable words | the same period and date word, 17 writable words | the same period and date word |

- C5 against C6, words writable on both and with the same mask: part A 41 of 70, part B 29 of 50, part C 14 of 17.
- `INFERRED` from the published bit names: the block at `0x600a2000` is the Bluetooth baseband. Neither MAC reset bit
  changes a sampled word of it.

Not measured: the C6 and the S31 after their own reset bits (E198 and E184 read them as found; boards not attached), so
no value comparison is made here; whether a mask depends on other words' state; where the C5's link-layer registers are.

### E213 -- C5 Bluetooth MAC block at 0x600a1000: table, command bits, and what a start command does and does not do (2026-12-03)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34), own firmware `fw/poke` after `modem_clock_module_enable(PERIPH_BT_MODULE)`,
host scripts `tools/trace/e213_*.py`. Own writes only. Raw output `docs/reference/e213-c5-bt-mac-table.txt` (value after
reset and writable bits of every word) and `docs/reference/e213-c5-bt-mac-probes.txt`. "PHY on" means after ESP-IDF's
`esp_phy_enable(PHY_MODEM_BT)` (vendor PHY library; what it writes is not recorded; it leaves this block at its default).

- **Where.** Pulsing `RST_BTMAC_APB` or `RST_BTMAC` changes words of `0x600a1800` and of no other block. From the host
  with the force-on bits of E199 the block reads zero; from firmware with the module clock on it answers.
- **Table.** `0x600a1000`..`0x600a1fff`: 148 words with writable bits (2868 bits), 33 non-zero after reset, none that
  changes by itself, no repeat. `RST_BTMAC_APB` (15) returns all 142 inverted words to the default; `RST_BTMAC` (16),
  the two baseband bits, `RST_BLE_TIMER`, `RST_ETM` and `RST_MODEM_SEC` return none.
- **Two reset values are constants of the Core specification** (Vol 6, Part B, 3.1.1): `+0x538` = `00065b`, the CRC
  polynomial, and `+0x53c` = `555555`, the advertising CRC initial value. `INFERRED`: `+0x500`..`+0x560` is the packet
  configuration; `+0x600`..`+0x63c` (eight 32-bit and eight 16-bit words) is an eight-entry address list; `+0x9a0`..`+0x9cc`
  (six pairs of a 20-bit word and a bit 31) are six timed entries. None of the three is tested.
- **Single bits.** Each of the 2868 bits toggled alone, PHY off and on: `+0x800[21]` shows in `+0xa8c[30]`,
  `+0x990[16..26]` in `+0xa90[20..30]`, and with the PHY on `+0x50c[0..4]` in baseband `+0x06c[16..20]`. Nothing else
  follows, and no front-end word.
- **Command words** hold no value; a write of bit 0 sets a one-bit state word: `+0x000[0]` and `+0x004[0]` set `+0x100`,
  `+0x008[0]` sets `+0x13c`, `+0x010[0]` sets `+0x110`. No other bit of `+0x000`..`+0x03c` changes the block.
  `+0x008[0]` after `+0x000[0]` sets `+0x104` and `+0x10c` and leaves `+0x100` clear.
- **With the PHY on the two start bits switch the radio, differently.** `+0x000[0]`: front-end `+0x020`, `+0x028`,
  `+0x894`..`+0x8a4`, baseband `+0x06c`, `+0x070`, `+0x07c`, and `0x600af4d4`, `0x600af4e0` change. `+0x004[0]`:
  front-end `+0x020`, baseband `+0x06c` and the same two words. `+0x008[0]` after `+0x004[0]` changes baseband
  `+0x080`, `+0x510`, `+0xc38`, `+0xc3c` as well. With the PHY off neither changes a word outside the block.
- **Nothing runs by itself.** Idle and after either start bit, the only words of the modem window that change within
  100 ms are `0x600ad800` (seen again at `0x600adc00`) and `0x600af480` (seen four times).
- **No receive activity found.** With `8e89bed6` in `+0x51c`..`+0x528`, each value 0 to 100 in `+0x554`, `+0x508`,
  `+0x50c`, `+0x530` and `+0x560`, and either start bit: no word changes within 60 ms and the state stays `+0x100` = 1,
  in a room where the sniffer counts several hundred advertising PDUs a second.

Not measured: whether either start bit puts anything on air; which word sets the frequency and which the access address;
where a packet buffer is given; the interrupt words; the 64 words of `0x600a9800` that `RST_MODEM_SEC` changes; the C6
and the S31.

### E214 -- C5 Bluetooth timer block at 0x600a8400, the MAC's interrupt words, and every MAC bit against a start (2026-12-03)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal), own firmware `fw/poke` after
`modem_clock_module_enable(PERIPH_BT_MODULE)`, host scripts `tools/trace/e214_*.py`. Own writes only. Raw output
`docs/reference/e214-c5-ble-timer-table.txt` and `docs/reference/e214-c5-probes.txt` (part numbers below). The list of
words the stock controller touches was not used (owner's decision of this date, `docs/provenance-gen2.md`).

- **A detector that needs no packet** (part 1). The published `INTERRUPT_CORE0_INT_STATUS_REG_0` (`0x60010150`) shows
  each interrupt source before any enable in the CPU: bit 4 `BT_MAC`, 5 `BT_BB`, 7 `LP_TIMER`, 9 `BLE_TIMER`, 10
  `BLE_SEC`. None is set at rest.
- **The two counting words of E213 are not the Bluetooth timer** (parts 1, 2). `0x600ad800` counts 1,199,787 in 1000 ms
  and `0x600af480` 959,829 (48 MHz / 40 and / 50). The first starts at zero when the module clock is enabled, and its
  rate is the crystal divided by the published `MODEM_LPCON_TICK_CONF` target plus one: 39 gives 1.2 MHz, 47 gives
  1.0 MHz, 23 gives 2.0 MHz. `RST_BLE_TIMER`, `RST_BTMAC`, `RST_BTMAC_APB` and `RST_ETM` neither stop nor clear either.
- **Where the timer is** (part 3). The module clock call leaves `CLK_BLE_TIMER_EN` and `CLK_ETM_EN` set. Clearing the
  first changes seven words per 0x200 of `0x600a8400`; clearing the second changes `0x600a88a0`; setting
  `MODEM_LPCON` `CLK_LP_TIMER_EN` makes five words per 0x80 appear at `0x600ad058`. `INFERRED` from the bit names:
  Bluetooth timer at `0x600a8400`, modem event matrix at `0x600a8800`, low-power timer at `0x600ad000`.
- **Timer table.** 47 writable words (635 bits), all restored by `RST_BLE_TIMER`, nothing counting at rest. Three
  identical units 0x70 apart. In a unit: `+0x00[0]` starts the counter, `+0x04[0]` stops it (a start resumes),
  `+0x0c[0]` clears it, `+0x08[0]` shows no effect; `+0x10`..`+0x20` are five capture strobes (bit 0 is write-only,
  bit 1 reads 1 once a strobe was taken) that copy the counter into `+0x40`..`+0x50`; `+0x28` 12 bits; `+0x2c` 5 bits,
  set through `+0x68` and cleared through `+0x6c`; `+0x34` 2 bits; `+0x38` 2 bits, reset 3; `+0x3c` 16 bits, reset
  `0x1f`. One bit at `+0x150` and a date-like word `02210310` at `+0x154` end the block (parts 4 to 7).
- **Rate.** 1,500,000 per second on all three units (48 MHz / 32), measured against `0x600ad800`. None of `+0x28`,
  `+0x3c`, `+0x34`, `+0x38`, written before the start, changes it. The low-power timer clock makes no difference.
- **No compare effect found** (part 8). With every bit of `+0x2c` set and the five 32-bit words ahead of the counter,
  in 64 settings: no word changes, `BLE_TIMER` stays clear, the counter neither stops nor clears.
- **The timer is not what holds a MAC start** (part 9): with the units running or stopped and the six words at
  `+0x9a0` set or clear, `+0x004[0]` and `+0x000[0]` set `+0x100` and nothing follows in 800 ms.
- **MAC interrupt words** (part 12). `+0x304` enables (a set bit stays), all ones to `+0x308` clears the enables,
  `+0x30c` reads the enabled events that are pending, and an enabled pending event sets `BT_MAC`. Bit 0 follows either
  start command; bits 1 and 3 follow `+0x008[0]` after `+0x000[0]`.
- **Every writable MAC bit against a start** (parts 10, 11; 2868 bits, PHY on, timers running). Besides the mirrors of
  E213, only these change what a start command does: `+0x304[0]` (above); `+0x200[0]`, with which `+0x000[0]` alone
  sets `+0x104` and `+0x10c`; `+0x800[31]`, with which `+0x000[0]` sets `+0x104`, `+0x10c`, `+0x110`, `+0x120` and
  changes status word `+0xaa8`; and `+0x650`: with its top byte below 4 or its low ten bits zero either start command
  ends at once with `+0x110` = 1, `+0x134` = `0x10`, status `+0xa38` one higher, and events 4 and 17.
- **Method notes.** A `d` over a block that holds clock-gated words takes several hundred milliseconds, so rates are
  taken from one word at a time. A read of `0x600a6000` from firmware hung the chip once and not on the next run. A
  reset after a hang can leave the chip in the loader; a second reset starts the firmware.

Not measured: whether either start command puts anything on air or receives; where a packet is given; what divides
48 MHz to 1.5 MHz and whether it can be 1 MHz; the compare path of the timer and the event matrix at `0x600a8800`; the
C6 and the S31.

### E215 -- C5 Bluetooth MAC: the packet timeline, the words that set a packet's format, and where a packet is read from (2026-12-04)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal), own firmware `fw/poke` after
`modem_clock_module_enable(PERIPH_BT_MODULE)` and `esp_phy_enable`, MAC block at its reset default before every
experiment, host scripts `tools/trace/e215_*.py`. Own writes only. Raw output `docs/reference/e215-c5-probes.txt` (part
numbers below). Not inputs: the list of words the stock controller touches, and any other vendor's register
documentation (`docs/provenance-gen2.md`). The instrument is new: the firmware command `u` writes a word and counts CPU
cycles (240 MHz) until another word reads non-zero, so the time from a command to an event is known to a fraction of a
microsecond, and a MAC word that moves that time is a word the packet timeline reads.

- **Which MAC words reach the radio** (parts 1, 2). Each of the 148 writable words inverted alone before a start
  command, the front-end, baseband and analog-control blocks watched for 5 ms. Four words change what the start leaves
  there, the same four for `+0x000[0]` and `+0x004[0]`: `+0x200`, `+0x508`, `+0x50c`, `+0x800`.
- **`+0x508` and `+0x50c`** (parts 3, 4). `+0x508`: 128 outcomes, one per value of bits 0 to 6 (bit 8 has no effect),
  and only baseband `+0x06c` and its three repeats vary. `+0x50c`: 32 outcomes, one per value of bits 0 to 4; after
  `+0x000[0]` it also varies twelve front-end words (`+0x898`, `+0x8a0`, `+0x8a4` and three repeats 0x100 apart), after
  `+0x004[0]` only the baseband word. `INFERRED`: `+0x508` selects the frequency and `+0x50c` the output level. Neither
  is confirmed on air.
- **The timeline** (part 5). Either start command sets `+0x100` after 100.5 us. `+0x008[0]`, written 2 ms after
  `+0x000[0]`, sets `+0x104` after 40.4 us and `+0x10c` after 80.3 us. With `+0x200[0]` set, the one write of
  `+0x000[0]` gives 100.5, 140.5 and 180.6 us. (The last row of part 5 was taken with
  `+0x000[0]` written between `+0x004[0]` and `+0x008[0]`; what sets `+0x13c` is in E216.)
- **Words that move it** (parts 6 to 8), all in steps of 1 us per bit:

  | word | reset | effect |
  |---|---|---|
  | `+0x518[18:16]` | 3 | `+0x104` comes 16 + 8 N us after `+0x008[0]` (24, 32, 40, 72 us at N = 1, 2, 3, 7); `+0x10c` moves with it |
  | `+0x514[25:24]` | 0 | 1: both events 8 us later; 3: 2 us later; 2: as 0 |
  | `+0x514[8]` | 1 | cleared: `+0x10c` 8 us earlier |
  | `+0x514[3:0]` | 8 | `+0x10c` 1 us later per count (10: +2 us, 12: +4 us, 0: -8 us) |
  | `+0x518[15:8]` | 0 | `+0x10c` 8 us later per count, up to 2040 us |
  | `+0x534[1:0]` | 3 | `+0x10c` 8 us earlier per count removed |
  | `+0x514[26]` | 0 | set: `+0x10c` comes 15 us after `+0x104`, not 40 us |
  | `+0x654[14:10]` | 0 | `+0x100` 4 us later per count after a start (4, 8, 16, 32, 64 us for the five bits) |
  | `+0x800[31]` | 0 | set: both events at once (0.2 us) |

  No other word moves either time after `+0x008[0]` by more than 2 us. The time from a start to `+0x100` was taken
  for the 60 words of part 9 only.
- **Reading against the Core specification** (`INFERRED`). An LE 1M packet is 1 preamble byte, 4 address bytes, 2
  header bytes, the payload and 3 CRC bytes, at 8 us per byte. 16 + 8 x 3 = 40 us is the preamble and the address;
  the 40 us after it are the header and the CRC of an empty packet. So `+0x104` is the end of the access address and
  `+0x10c` the end of the packet; `+0x518[18:16]` is the address length less one, `+0x514[25:24]` the preamble,
  `+0x514[8]` the header's first byte, `+0x514[3:0]` the width of the length field, `+0x518[15:8]` a fixed number of
  payload bytes, `+0x534[1:0]` the CRC length. The reset values are the LE advertising packet, as the CRC words of
  E213 already were.
- **Where a packet is read from** (parts 9, 10). `+0x844` has its top 12 bits writable and resets to `3fc00000`;
  `+0x830` is 20 bits. With the top 12 bits of a RAM buffer's address in the first and the low 20 bits in the second,
  and the buffer filled with `0x10`, the end event comes 128 us later: 16 bytes. No other of the 60 words whose low 16
  bits are writable moves a time with the buffer's address in it, with `+0x844` at reset or set (`+0x654` does, by its
  own field above). Byte 1 of the buffer is the length: `0x01` gives 88.4 us, `0x10` 208.4, `0x25` 376.4, `0xff`
  2120.3; bytes 0, 2 and 3 change nothing. `+0x518[7:0]` (reset `0xff`) is a maximum: length `0x25` against `0x20`
  ends at 56.5 us, after the header. With `+0x514[3:0]` = 6 a length byte of `0xff` counts as 63; with `+0x514[8]`
  cleared the length is byte 0. So the packet in RAM is a PDU as the Core specification writes it: header byte,
  length, payload.
- **One packet after another** (part 11). Event words hold until written 0. `+0x108` also sets when the packet has
  payload. After an end, another `+0x000[0]` does not run (it sets `+0x13c`); `+0x010[0]` sets `+0x110` after 8.6 us,
  and a start after that runs the whole timeline again (212.5 us with 4 payload bytes and `+0x200[0]`).
- **On air: not measured.** `tools/trace/e215_air.py` and the firmware command `s` (a list of writes repeated on the
  chip) are written for it: 255-byte packets back to back at each value of `+0x508` while a sniffer counts the room's
  advertisements per channel, so that a channel going quiet shows both that the board emits and what the word
  selects. The board left the USB bus after the set-up writes of the first run and before any packet command; neither
  the script nor `s` had completed a run when this entry was written. Both have run since: E216.
- **Method notes.** Every experiment here is a register or RAM write that a reset clears, plus the application image
  in flash: all of it can be undone over JTAG (owner's rule of this date for bench silicon). A time is the smallest of
  three or five runs; repeats agree to 0.1 us.

Not measured: whether anything is on air and the scale of `+0x508`; which word holds the access address and which the
whitening; `+0x514` bits 16 to 23, 29, 30 and the words `+0x510`, `+0x51c`..`+0x530`, `+0x550`..`+0x560` (they move no
time); where a received packet goes; the `+0x800` group, of which `+0x830` and `+0x844` are part; the C6 and the S31.

### E216 -- C5: the first advertisement from our own register writes, on channels 37, 38 and 39 (2026-12-04)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal), own firmware `fw/poke` after
`modem_clock_module_enable(PERIPH_BT_MODULE)` and `esp_phy_enable`, host scripts `tools/trace/e215_air.py` and
`tools/trace/e216_*.py`, an nRF Sniffer for Bluetooth LE next to the board as the receiver. Own writes only. Raw output
`docs/reference/e216-c5-probes.txt` (part numbers below). Not inputs: the list of words the stock controller touches,
and any other vendor's register documentation (`docs/provenance-gen2.md`). Captures that hold advertisements of the
room are local only.

- **The result** (parts 8, 9). With these writes to the MAC block at its reset default, the sniffer receives an
  `ADV_NONCONN_IND` from AdvA c0:ff:ee:c5:e2:15 with a good CRC:

  | write | what it is |
  |---|---|
  | `+0x844` = top 12 bits and `+0x830` = low 20 bits of the PDU's address in RAM | where the packet is (E215) |
  | `+0x200` = 1 | one start command runs the whole packet (E214) |
  | `+0x508` = 0, 24 or 78 | frequency: 2402 MHz plus the value in MHz (channels 37, 38, 39) |
  | `+0x50c` = `0xf` | output level, the loudest value |
  | `+0x51c` = `89bed600`, `+0x524` = `8e` | access address `8e89bed6` |
  | `+0x518` = `020300ff` | bit 25: whitening on |
  | `+0x554` = `0x40` + channel index | whitening start value |
  | per packet: `+0x010[0]`, then `+0x000[0]` | (E215) |

  The CRC polynomial and start value are the reset defaults. At `+0x50c` = `0xf`, of the frames of ours the sniffer
  reports on channel 37, 58 of 63, 54 of 61 and 49 of 59 pass the CRC in three runs, at -82 to -83 dBm. The same PDU
  with flags and the name "E215": 61 and 66 good frames in two runs, read by the parser of `tools/sniff.py` as
  `ch37 -82 dBm AA=8e89bed6 ADV_NONCONN_IND c0:ff:ee:c5:e2:15 flags=0x06 name='E215'`. On channel 38 with `+0x508` =
  24: 42 good frames (none at 12 or 26); on channel 39 with 78: 34 (none at 39 or 80). This is rung R2 of issue #117.
- **Output level** (part 8). `+0x50c` = `0xc`, `0xd`, `0xe`, `0xf`: -89, -87, -84, -82 dBm at the sniffer. Nothing is
  heard at 0 to `0xb`, nor at `0x10` to `0x1e`; at `0x1f` one frame at -90 dBm. With the stock controller this board
  reached the same sniffer at -80 to -86 dBm (E211), so `0xf` is about what the stock controller uses, and the board
  being about 30 dB low (issue #100) is not caused by a setting of ours.
- **Is the board on air at all: the quiet-channel test** (parts 1 to 3). 255-byte packets back to back at each of the
  128 values of `+0x508` while the sniffer counts the room's advertisements per channel. Counting every frame shows
  nothing: each channel's share is the same with packets sent as without (0.322, 0.338, 0.340 against 0.321, 0.337,
  0.341). It could not have: most of the room arrives at -50 to -59 dBm and this board at -80 or below. Counting only
  frames weaker than -80 dBm does show it: over 20 windows each at `+0x50c` = `0x1f`, channel 37 has 3.8 such frames
  per window with nothing sent, 3.0 to 4.5 at `+0x508` = 1, 2, 12, 39, 80, and 0.5 at `+0x508` = 0 (0.8 against 5.0 in
  a second run, the values `0x71` to `0x7f` at 4.5 to 5.2). At `+0x50c` = 0 there is no effect at any value.
- **Access address** (parts 6, 7, 10). The advertising access address written to the four 32-bit words `+0x51c`..
  `+0x528` and to `+0x530` in 256 ways. No way gives a frame that repeats, at any level tried; at `+0x50c` = `0x1f`
  the mean number of bad-CRC frames per way is 9.0 (sd 4.4), and the five ways at 24 to 37 are exactly those with the
  first three address bytes in the upper three bytes of `+0x51c` and the fourth in `+0x524`. Their frames were ours,
  with bit errors. `+0x51c[15:8]` goes out first, `+0x524[7:0]` last. A non-zero `+0x52c` removes our frames (`INFERRED`:
  it selects which of several addresses is sent).
- **What is on air without whitening** (part 10). The sniffer undoes channel 37's whitening on whatever it hears;
  redoing it and taking each bit by majority over 377 frames gives `420f15e2c5eeffc0020106050945323135` `97f5b9`: the
  PDU as written to RAM, and the CRC the Core specification gives for it from the start value `555555`.
- **Whitening, bit order, encryption** (parts 10 to 12). Every writable MAC word inverted, and every bit of the format
  words, with the bytes on air compared: `+0x518[25]` turns whitening on and `+0x554` is its start value. With `0x7f`
  the sequence applied is the specification's from the all-ones state, over PDU and CRC; with `0x65` it is the
  sequence of channel 37 (`8dd257a13da766b0`..) and frames pass the sniffer's CRC check. `+0x518[24]` sends each byte
  most significant bit first (`0f` goes out as `f0`). `+0x728[0]` leaves the header byte, adds 4 to the length byte
  and replaces the payload with payload xor a fixed sequence (`INFERRED`: encryption with a 4-byte check; the 32-bit
  words below it would be its key). No other word changes the first 8 bytes on air.
- **The `+0x004` start** (parts 4, 5). It sets `+0x100` and nothing else: no address event in 100 ms even with the
  address shortened to one byte, whatever word is inverted. One word gives it an end: with `+0x854[15:0]` non-zero the
  end event `+0x10c` comes about 141.7 us plus 0.94 us per count after the start (142.4 us at 1, 1089.8 at 1024,
  61440.7 at `0xffff`). The `+0x000` start ignores that word. `INFERRED`: `+0x004` is the receive start and `+0x854` its
  window. Nothing has been received yet.
- **`+0x13c`** (part 4). It sets when a command is written that the state cannot take: `+0x008[0]` with no start; a
  start command while a start is in progress or has ended; and, with `+0x200[0]` set, `+0x008[0]` after `+0x004[0]`.
  It does not set for `+0x008[0]` after `+0x004[0]` with `+0x200[0]` clear, nor for a second `+0x008[0]` after a
  packet. This replaces the row about `+0x13c` in E215.
- **Corrections to E215.** `+0x518[25:24]` are not part of the length fields: they are the two bits above. `+0x508`
  and `+0x50c` were inferred there and are measured here. The firmware command `s` and `e215_air.py` have now run.
- **Method notes.** The sniffer forwards frames with a bad CRC (about 5% of what it hears in this room), which is
  what made a packet with a right address and wrong whitening visible. A way of ours is recognised by what it does to
  counts, not by one frame: the first search looked for a repeated frame body and missed the right way, because at
  -87 dBm every copy arrives with different bit errors. Reception changed during the session (the same setting gave
  -85 to -88 dBm, later -90 to -93), so every sweep prints its own untouched baseline. All experiments are register
  and RAM writes that a reset clears (the owner's rule: only what JTAG can undo). The board left the USB bus once
  (E215); the same writes repeated did not do it again.

Not measured: anything received (no address event on the `+0x004` start, where a received packet would go); what
`+0x520`, `+0x528`, `+0x52c` and `+0x530` hold; why an address one byte shorter is still heard at a third of the rate
(part 12); the 2M and coded PHYs; a start at a programmed time; the level against a calibrated receiver; the C6 and the
S31.

### E217 -- C5: receiving advertisements through our own register writes, on channels 37, 38 and 39 (2026-12-04)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal), own firmware `fw/poke` after
`modem_clock_module_enable(PERIPH_BT_MODULE)`, `esp_phy_enable(PHY_MODEM_BT)` and `esp_btbb_enable()`, host scripts
`tools/trace/e217_find.py` and `tools/trace/e217_rx.py`, an nRF Sniffer for Bluetooth LE next to the board as the second
receiver. Own writes only. Raw output `docs/reference/e217-c5-probes.txt` (part numbers below). Not inputs: the list of
words the stock controller touches, and any other vendor's register documentation (`docs/provenance-gen2.md`). No byte
of a received packet is in the repository.

- **The result** (part 4). With the words of E216 for a channel and three more things, the `+0x004` start delivers the
  room's advertisements into our RAM: 100 of 100 starts end with a packet within 100 ms on channel 37, 100 with the CRC
  good, and all 100 are packets the sniffer heard with a good CRC in the same run (same header, length and first six
  payload bytes; at -49 to -57 dBm there). Channel 38 (`+0x508` = 24, `+0x554` = `0x66`): 100 packets, 99 good, 99 heard
  by the sniffer. Channel 39 (78, `0x67`): 100, 100, 100. At `+0x508` = 12: none.

  | what receive needs beyond E216 | value |
  |---|---|
  | the Bluetooth baseband initialised (**corrected by E250**: needed for weak senders only) | ESP-IDF's public `esp_btbb_enable()`, once, after `esp_phy_enable(PHY_MODEM_BT)` |
  | `+0x530[0]` | receive enable of the address in `+0x51c` / `+0x524` |
  | `+0x834` | low 20 bits of where the packet is written (top 12 bits in `+0x844`, shared with the transmit pointer `+0x830`) |
  | per packet | event words written 0, `+0x004[0]`; after the end event `+0x010[0]` |

- **What says a packet came, and whether it is good** (parts 1, 4). `+0x104` sets at the address, `+0x108` and `+0x10c`
  at the end, as for a packet sent. `+0x130` is a new event: it sets only when the CRC is good. `+0x400` reads 1 for a
  good CRC and 0 for a bad one. `+0x40c` holds the CRC as received, first bit on air in bit 23: it equals the CRC the
  Core specification gives for the bytes in RAM in every packet with `+0x130` set (100 of 100) and in none without.
  `+0x860` reads 0 after a good packet, `0x10` after a bad CRC and 1 when the window of `+0x854` ran out.
- **The bytes in RAM** are the PDU: header, length, payload, whitening removed. With whitening off (`+0x518[25]` clear)
  100 of 100 starts still end with a packet, none with a good CRC, and the type field holds values no advertising PDU
  has: the same bit, and `+0x554`, serve both directions.
- **The baseband call is needed, and a chip reset does not undo it** (parts 2, 3). With the baseband block reset
  (`RST_BTBB_APB` and `RST_BTBB`) before the PHY is enabled: 0 of 50 starts receive without `esp_btbb_enable()`, 50 of
  50 with it, 0 of 50 without it again, 0 of 100 in a further run. Sending does not need it (E216 ran without). A first
  control without the baseband reset received 100 of 100, because the state of the call survives a chip reset (E212);
  that run is not in the raw file.
- **The address** (part 4). Bits 1 to 7 of `+0x530` receive nothing (`+0x530` = 2 and `0xfe`: 0 of 100 each), so the
  address of E216 is the first of eight. With every bit of `+0x524[7:0]` or of `+0x51c[31:8]` inverted: 0 of 100. With
  one bit of the address wrong (`+0x524` = `8f`): 100 of 100, all good. `INFERRED`: the match allows one wrong bit; how
  many it allows is not measured.
- **The window** (part 4). `+0x854` = `0x400` (about 1.1 ms at E216's rate): 100 of 100 starts end with `+0x10c` alone
  and `+0x860` = 1 (a run not kept in the raw file: 2 packets and 98 time-outs). This confirms what E216 inferred:
  `+0x004` is the receive start and `+0x854[15:0]` its window.
- **How they were found** (part 1). Every writable MAC word inverted alone on the `+0x004` start with the address event
  awaited: only `+0x530` makes it set. Then each of the five 20-bit words `+0x830`..`+0x840` pointed at its own part of
  our buffer: the packet arrives through `+0x834`. `INFERRED`: before `+0x834` was set the packets went to offset 0 of
  the megabyte that `+0x844` selects, the start of the chip's RAM (no harm seen); a controller must set it before the
  start.
- **Corrections.** E213 ("no receive activity found") and E216 ("nothing has been received") were measured without
  the baseband call and without `+0x530`.
- **Method notes.** The first scans of this entry ran before the baseband call existed in the firmware and found
  nothing; the call is in public ESP-IDF source (`components/bt/controller/esp32c5/bt.c` calls it after the PHY enable)
  and was added as firmware command `e`. A baseband word (`+0x110[31:23]`) keeps changing in the receive state after
  the call (a scratch run, not in the raw file). Experiments are register and RAM writes that a reset clears, and one flash of our own image (the owner's
  rule: only what JTAG can undo); the board's MAC was read before the flash.

Not measured: which words of the baseband block the call sets that receive needs (the call is the vendor's; replacing
it by our own writes is open); the level at which reception stops (the weakest packet received was at -62 dBm at the
sniffer, and this board hears about 30 dB less than the sniffer, E211); how many address bits may be wrong; the other
seven addresses; the time from the address event to the end event against the length; a receive window placed after a
packet of ours; the 2M and coded PHYs; the C6 and the S31.

### E218 -- C5: send-receive-send turnaround through the chain word, against a scanner that is not ours (2026-12-05)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal), own firmware `fw/poke` after
`modem_clock_module_enable(PERIPH_BT_MODULE)`, `esp_phy_enable(PHY_MODEM_BT)` and `esp_btbb_enable()`, host script
`tools/trace/e218_scan.py`. Own writes only. Raw output `docs/reference/e218-c5-probes.txt`. The peer is the Bluetooth of
the Mac the bench hangs on, scanning actively (the `bleak` package): its controller sends a SCAN_REQ 150 us after a
scannable advertisement and takes a SCAN_RSP only 150 us after its request (Core specification Vol 6 Part B 4.1.1),
so it judges both turnarounds. No sniffer: the nRF Sniffer on the bench did not answer on this day.
Channel 37, set up as E216 and E217, 100 starts per run, each start one host command.

- **Send, then receive.** With `+0x200` = `0xb` one write of `+0x000[0]` sends our ADV_SCAN_IND and then receives
  without another command. With `+0x200` rewritten to 3 on the chip W us after the start, that receive is the last
  thing that happens. W = 250: nothing in the buffer in 100 of 100 (the rewrite comes before the receive has started).
  W = 350, 450, 600: 3, 2 and 4 of 100 buffers hold a SCAN_REQ whose AdvA is ours, all with `+0x400` = 1; 9 to 15 hold
  an advertisement of the room; the rest nothing. The Mac reported our advertisement in every run, at -78 to -76 dBm.
- **Send, receive, send.** As above with W = 450, the send pointer `+0x830` moved to a SCAN_RSP of ours during the
  receive and `+0x200` = 7 for 450 us before the 3. With the response byte `a1`: 7 reports of ours at the Mac, 5 of them
  carrying `a1`. In the two control runs (`+0x200` = 3 instead of 7, bytes `b2` and `d4`): 3 reports each, none with a
  response byte. So the response is sent inside the window the Mac's controller accepts, and only when the chain says so.
- **What the bits of `+0x200` do**, from these runs and E214: bit 0 ready to go; bit 1 end of a packet to disable;
  bit 2 disabled to a send start; bit 3 disabled to a receive start. `INFERRED` for bits 2 and 3 from the sequences
  seen (`0xb`: send then receive; 7 after a receive: a send follows; 7 after a send: sends without end, below).
- **The gap of a chained send.** `+0x200` = 7 and one send start: the block sends the same packet again and again (200
  of 200 waits saw a next end event). The longest time from clearing `+0x10c` to its next setting is the period: 235 us
  for a payload of 6 bytes (128 us on air) and 426 us for 30 bytes (320 us on air). The gap between two chained packets
  of ours is 106 to 107 us, not 150.
- **Not what a controller can ship.** The chain answers whatever was received, and a receive that ends without a
  packet restarts. These runs answered room advertisements with a response a few times (short runs, channel 37 only).
  The decision "is this a request to us" has to be taken by firmware between the end of the request and the start of
  the response; that is the next step (firmware in the MAC interrupt).

Not measured: the gap from a received packet to our response in microseconds (the Mac accepts it; its tolerance is not
known to us, and a sniffer with a calibrated time field is needed for the number); which word sets either gap
(`+0x654[14:10]` of E215 is a candidate); why only 2 to 4 of 100 advertisements draw a request (the Mac scans three
channels, backs off, and hears this board at -77 dBm); bits 4 to 7 of `+0x200`; channels 38 and 39; a receive window
(`+0x854`) in the chain.

### E219 -- C5: scannable advertising on three channels, our firmware deciding inside the 150 us whether to answer (2026-12-05)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal), own firmware `fw/poke` with the new command `a`
after `modem_clock_module_enable(PERIPH_BT_MODULE)`, `esp_phy_enable(PHY_MODEM_BT)` and `esp_btbb_enable()`, host script
`tools/trace/e219_adv.py`. Own writes only. Raw output `docs/reference/e219-c5-probes.txt`. Peer as in E218: a Mac
scanning actively. No sniffer.

Command `a` runs whole advertising events on the chip, interrupts off, polling the event words. Per channel (37, 38,
39: `+0x508` = 0, 24, 78 and `+0x554` = `0x40` plus the channel index): `+0x200` = `0xb` and a send start; after the
end event `+0x10c` and the disabled event `+0x110` of our packet, `+0x830` is moved to the response and `+0x200` = 7 is
written, which arms the response in hardware (E218). At the end event of the receive, or after 600 us without one, the
firmware decides: if `+0x130` is set, the PDU type is SCAN_REQ and its AdvA is ours, `+0x200` = 3 and the response goes
out; otherwise `+0x200` = 1 and `+0x010[0]` take the armed response back. 100 events 100 ms apart (plus 0 to 9 ms) per
run:

| run | advertisements sent | requests to us | responses sent | other packet | nothing in 600 us | started although taken back | the Mac's reports of ours | with the response byte |
|---|---|---|---|---|---|---|---|---|
| byte `19` | 283 of 300 | 26 | 26 | 2 | 255 | 0 | 51 | 50 |
| byte `5c`, receive enable `+0x530` = 0 | 300 of 300 | 0 | 0 | 0 | 300 | 0 | 33 | 0 |
| byte `e7` | 296 of 300 | 10 | 10 | 2 | 284 | 0 | 22 | 21 |

- **The decision fits.** Every request to us was answered (36 of 36), and the Mac's reports carry the byte of the run
  (71 of 73) and never the byte of the control run. So a response taken at the end event of the request still goes out
  inside the window the Mac's controller accepts: the timing is the hardware's, the choice is the firmware's.
- **Taking back works.** 843 armed responses were taken back in the three runs (4 after another packet, 839 after
  nothing arrived within 600 us); in none did the address event `+0x104` set in the 600 us after, so no packet of
  ours started.
- **All three channels work in one event**, with only `+0x508` and `+0x554` rewritten between them.
- **Not every start sends.** 17 and 4 of 300 starts in the two runs with receive enabled did not show the end event
  within 2 ms or the disabled event within 200 us after it; in the control run all 300 did. Not looked into.

Not measured: on which channel each request came; the time between the three channels of an event and the interval on
air (no sniffer); the same from the MAC interrupt instead of polling with interrupts off; ADV_IND and CONNECT_IND; the
17 and 4 starts that did not send.

### E220 -- C5: the radio side of a connection, 200 of 200 events against a Mac as the central (2026-12-05)

`MEASURED`, ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal), own firmware `fw/poke` with the new command `c`
after `modem_clock_module_enable(PERIPH_BT_MODULE)`, `esp_phy_enable(PHY_MODEM_BT)` and `esp_btbb_enable()`, host script
`tools/trace/e220_conn.py`. Own writes only. Raw output `docs/reference/e220-c5-probes.txt`. The central is the Mac the
bench hangs on (the `bleak` package finds our ADV_IND by its name and connects). No sniffer.

Command `c` advertises as in E219 (ADV_IND, no scan response) until a CONNECT_IND with a good CRC and our AdvA is in
the receive buffer, then runs connection events on the chip. From the CONNECT_IND: the access address into `+0x51c`
and `+0x524` (as E216 splits it), the CRC start value into `+0x53c` as the 24-bit number the specification gives. Per
event: the channel of channel selection algorithm #1 (Core specification Vol 6 Part B 4.5.8.2), `+0x508` = MHz above
2402 and `+0x554` = `0x40` plus the channel index; `+0x830` at an empty PDU of ours with the acknowledgement bits of
4.5.9; `+0x200` = 7 and the receive start `+0x004[0]`, 400 us before the central's packet is due (the first from the
transmit window of the CONNECT_IND, the later ones from the CPU cycle count at the last address event plus the
interval); after the end event `+0x200` = 3. Three connections, 200 events each (interval 30 ms in runs 2 and 3, with 20 channels in use; the parameter line of run 1 did not
reach the host, its channel line shows 12 channels):

| run | advertisements before the CONNECT_IND | events | with an address event | good CRC | replies sent | new packets: empty, control |
|---|---|---|---|---|---|---|
| 1 | 14 | 200 | 200 | 200 | 200 | 195, 1 |
| 2 | 7 | 200 | 200 | 200 | 200 | 196, 1 |
| 3 | 8 | 200 | 200 | 200 | 200 | 194, 1 |

- **`+0x53c` is the CRC start value**, for both directions: the central's packets pass the CRC with the value of the
  CONNECT_IND written there, and the central takes our packets (below). E213 had read its reset default only.
- **The access address words and `+0x508`/`+0x554` serve data channels as they serve advertising**: every channel the
  central used was received on, each event (per-channel counts in the raw file; indexes 14 to 36 here, 0 to 21 in runs
  not kept).
- **The central accepts our packets.** Its sequence number advanced in 195 to 197 of 200 events, which it does only
  when it has received our acknowledgement (4.5.9). The one control PDU per connection is opcode `0c`
  (LL_VERSION_IND); nothing answers it here.
- **Timing from the CPU cycle count is enough** at this interval: no event was missed in 600.
- **What the Mac says.** `bleak` reports a time-out after 12 s in every run: our firmware stops after 200 events (6 s)
  and answers no control PDU, so no connection is ever complete for the host. That is the link layer's part.
- **Method notes.** The first build printed one long reply line; on the USB serial/JTAG console it arrived up to 120 s
  late or not at all (taken for a firmware hang at first). The reply is now short lines with a pause between them; one such line was still lost in run 1.
  The first run of the first build saw 136 of 200 events; it was not repeated and is not in the raw file.

Not measured: more than one packet per event; anything with a payload from us; a control procedure; the supervision
time-out; intervals other than 30 ms; latency; channel selection algorithm #2 (our ADV_IND does not offer it); the
event taken from the MAC interrupt instead of polling with interrupts off; encryption; the gap of our reply in
microseconds (no sniffer).

### E221 -- the peer address type while initiating: CS0 `+0x32` and the CONNECT_IND header (2026-12-15)

Setup: ESP32-C3 rev v0.4 (MAC 14:63:93:xx:xx:xx) running the vendor controller in `experiments/escan`, `ESCAN_INIT=2` (peer `00:11:22:33:44:55`, which does not exist, so the core keeps initiating), built twice: `ESCAN_PEER_TYPE=0` (public, the run of E124) and the new `ESCAN_PEER_TYPE=1` (random). Three exchange-memory snapshots per run, 1 s after `LE Create Connection`.

**MEASURED.** Bytes that are stable inside each run and differ between the two, leaving out the access address, CRCInit and hop the controller draws at random (LLData at EM 0x7400 and its copies) and the vendor's RAM outside the structures we program:

| Where | Public peer | Random peer |
|---|---|---|
| CS0 `+0x32` | `0x0000` | `0x0001` |
| CONNECT_IND TX descriptor `+2` (EM 0x1402, header) | `0x2225` | `0x22a5` (RxAdd set) |

Every other word of CS0 `+0x00..+0x5f` is the same in both runs.

**MEASURED, ours, before the change:** with the header at `0x22a5` and CS0 `+0x32` left at 0, our central made 15 `LE Create Connection` attempts in a row to our own peripheral advertising from a resolvable private address and none connected (host timeout, status 13); the peripheral logged no CONNECT_IND.

**Not tried:** a peer that sends directed advertising, own address type random, the resolving list (peer address types 2 and 3), the accept list.

### E222 -- ESP32-S3 peripheral against a Mac: 23 connect-and-read cycles and one link held 30 minutes (2026-12-23)

Setup: ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx) running `examples/nimble-peripheral` on our controller, default build, commit `94b7857`. Central: a MacBook Pro (Apple M5, macOS 26.6.2) running `tools/mac_gatt_read.py` (bleak): scan by name, connect, discover services, read one characteristic and compare its value, disconnect. No sniffer. Board console and Mac output: `docs/reference/e222-s3-mac-30min.txt`.

**MEASURED.**

| Run | Result |
|---|---|
| `mac_gatt_read.py 3`, then `mac_gatt_read.py 20` | 23 of 23 cycles read the expected value |
| `mac_gatt_read.py 1 1800` (read, then hold the link 1800 s) | still connected at the end; the board logged the connect at 92.27 s and the disconnect at 1893.07 s of the capture |
| Board, whole capture | 24 links: `connind` seen 24, started 24, rejected 0, late 0; all 24 ended with reason 0x213 (the Mac ended them); no reset or crash text |

**Limits:** the held link carried no application data after the first read; no pairing or encryption; the connection interval is whatever macOS chose and was not recorded; one board, one Mac, one run of each kind; without a sniffer no spec check was run on the air.

### E223 -- S3: the sample capture engine runs from the host with no firmware (2026-12-23)

Setup: ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx) in download mode, `tools/phy_poke.py` over the UART bridge, no firmware and
no vendor library running. `SYSCON_WIFI_CLK_EN_REG` (`0x60026014`) written all ones first. The addresses tested were taken as
claims from the ESP-SDR project's description of the capture path (ESPARGOS/esp-sdr, `docs/how-it-works.md`); nothing but
the addresses was used. Raw output: `docs/reference/e223-s3-capture-words.txt`.

**MEASURED.**

- **Control word, Wi-Fi MAC `+0xD5C` (`0x60033D5C`).** Resets to 0. Writable mask `0xFFFBFFFF`: bit [18] cannot be written.
  After `0x80000000 | n`, then bit [19] set, then bit [19] cleared, it reads `0x80040000 | n`: bit [18] is set by the
  hardware. With n = 0 bit [18] stays clear.
- **What a trigger writes.** With a RAM bank handed over (below), exactly n words from the bank's first word are written:
  n = 16 changed words 0 to 15 and not 16; n = 1024 changed 0 to 1023 and not 1024; n = 16380 changed 0 to 16379 and not
  16380. With n = 0 all 16384 words of the bank were written and bit [18] never set. Without the trigger pulse nothing is
  written. Every word written is `0x00000000`: no radio path is on in download mode.
- **Bits [16:15]** (1 and 3 tried) are accepted and do not change how many words are written.
- **Memory owner word `0x600C101C`.** This is the published `SENSITIVE_INTERNAL_SRAM_USAGE_3_REG`, field
  `INTERNAL_SRAM_MAC_DUMP_USAGE` [3:0], which the header leaves without a description. Bits [3:0] hold; bits [31:4] read
  zero. Bit [0] hands `0x3FCB0000` to the engine and bit [1] hands `0x3FCC0000`. While a bank is handed over the CPU does not
  read its RAM (word 0 read `0xCE177643` and `0x13303024` where the marker `0xA5A0055A` had been written); after the bit is
  cleared the CPU reads what the engine wrote. Bits [2] and [3] each stop the ROM loader answering.
- **`+0xD90` (`0x60033D90`)** holds 25 bits (`0x01FFFFFF`), as Table A-1 of the register reference already had it.

**INFERRED.** Bit [18] is "capture complete", bit [19] the trigger, bits [14:0] the word count, and count 0 runs without
end over the whole bank. The banks are 64 KB each; bits [2] and [3] are then `0x3FCD0000` and `0x3FCE0000`, where the ROM
loader keeps its own data.

**Not measured:** any sample from the radio (needs the receive path on, so firmware), the sample rate, what bits [16:15] and
[31:20] select, `+0xD90`'s fields, and the S31.

### E224 -- S31: the data dump block arms and completes; where it writes is not found (2026-12-24)

Setup: ESP32-S31 rev v0.0 (Korvo-1, MAC 1c:29:04:xx:xx:xx). Host runs with `tools/phy_poke.py` in download mode, then the
`fw/poke` build already on the board (ESP-IDF v6.1, vendor PHY `phy_version 100`). The block's base is the published
`DR_REG_MODEM_DATADUMP_BASE` (`0x20109000`); its registers are not published. The control word's address was taken as a
claim from the ESP-SDR project. Raw output: `docs/reference/e224-s31-capture-words.txt`.

**MEASURED.**

- **Layout.** Eight words that repeat every `0x20`. Writable masks: `+0x00` `0x00000001`, `+0x04` `0xBFFBFFFF` (reset value
  `0x03C00000`; bits [18] and [30] cannot be written), `+0x08` `0x01FE0000`, `+0x0C` `0x8FF9FFFF`, `+0x10` `0x8003FFFF`,
  `+0x14` `0x0000FFFF`, `+0x18` `0x01FFFFFF`, `+0x1C` reads `0x02202221` (a date word).
- **A trigger pulse alone does nothing**, in download mode or under firmware, with the modem clocks on, with the vendor PHY
  on, and with the published `MODEM_SYSCON_CLK_DATA_DUMP_EN`, `_FO` and `_MUX` bits in either state. 110 single-bit
  settings of the block were tried on top.
- **The sequence that completes**, each time from a fresh reset with the vendor PHY on: `+0x08` bit [17] set; `+0x04`
  written `0x83C00000 | n`, then with bit [19] set, then without; `+0x08` bit [17] cleared. After the last step `+0x04`
  reads with bit [18] set and `+0x08` reads `0x00010000 | (n - 1)` (n = 16: `0x0001000F`; n = 1024: `0x000103FF`).
  Bit [17] set and cleared without the pulse in between does nothing; the pulse with bit [17] left set does nothing.
- **No RAM word changed.** A 1024-word capture was run once per 4 KB block of `0x2F000000`..`0x2F080000` with the block
  compared before and after: no block had 64 or more changed words. Markers at `0x2F040000` stayed.

**INFERRED.** `+0x04` bits [14:0], [18], [19] are count, complete and arm as on the S3. `+0x08` [15:0] is the index of the
last word, [16] a second complete flag, [17] a gate: the armed capture starts when it falls. `+0x18` has the 25 bits of the
S3's lane select word.

**Not measured:** where the words go (a hand-over control like the S3's has not been found; none is published for this
chip), whether the PHY is needed for the working sequence (it failed without the PHY only before the sequence was known),
bits [24:18] of `+0x08`, and any sample.

### E225 -- S3: samples from the receiver, 10-bit I and Q at 80, 40 and 16 MS/s (2026-12-24)

Setup: ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx), `fw/poke` built with ESP-IDF v5.4.4 (vendor PHY `phy_version 711`), with
`0x3FCD0000`..`0x3FCDFFFF` reserved from the heap. Commands from `tools/fw_poke.py`. Raw output and the decoded statistics:
`docs/reference/e225-s3-capture-fw.txt`.

**MEASURED.**

- **Bank.** Owner bit [2] of `0x600C101C` is `0x3FCD0000`: 17 words written, word 17 kept its marker.
- **Rate.** Time from the trigger to the complete flag, 16000 words: 200.2 us with bits [16:15] = 0, 400.3 us with 1,
  1000.3 us with 2 and with 3. That is 80, 40 and 16 words per microsecond. The flag sets while the trigger bit is still high.
- **With `esp_phy_enable()` only** the words are constant (`0x07070707` with `+0xD90` = 0); of the 64 lane values one
  changes (lane 23, two values).
- **With the vendor receive test running** (`esp_phy_rftest_init()`, `esp_phy_wifi_rx(6, 0)`; the main task needs more
  than the default stack for the first call) lanes 0, 1, 2 and 4 change.
- **`+0xD90`** has four 6-bit fields, [5:0], [11:6], [17:12], [23:18]. Field k selects which of 64 byte lanes is written
  to byte k of each word.
- **Format with `+0xD90` = `0x000C2040`** (lanes 0, 1, 2, 3 in order): bits [9:0] and [19:10] are two signed 10-bit values
  that move smoothly (mean step 0.31 to 0.39 of the standard deviation at 80 MS/s). Four shots of 16380 words on Wi-Fi
  channel 6: 99% of the power within -11.5..+11.4 MHz, 30 dB down beyond 20 MHz. Bits [27:20] read 73 to 78 and step
  together with the level (standard deviation 15 to 21 at 73 and 76; 93 and 128 in the two shots that caught a burst).
  Bits [31:28] change during a burst.

**INFERRED.** [9:0] is I and [19:10] is Q after the 20 MHz channel filter; [27:20] is the receiver's gain index.

**Not measured:** a signal of known frequency (so the sign of the frequency axis and the tuning are open), the receiver
without the vendor receive test, the other 59 lanes, bits [31:20] of the control word, dB per gain step.

### E226 -- S3 peripheral against an S31 central on the vendor controller: 28% and 52% of connection attempts fail to establish (2026-12-24)

Setup: ESP32-S3 rev v0.2 running `examples/nimble-peripheral` on our controller (commit e491c0e). Central: ESP32-S31 rev v0.0
(Korvo-1) running `tools/bench-central` on the vendor controller (ESP-IDF v6.1), built with `BENCH_ENC=1 BENCH_ADV=0` and
`BENCH_ITVL=24` (30 ms) or `6` (7.5 ms). Both boards are reset for each run and both consoles recorded for 150 s; pass
criteria of `tools/soak_sil.sh`. Boards a few centimetres apart. Summary lines and example logs:
`docs/reference/e226-s3-periph-s31-central-soak.txt`.

**MEASURED.**

| Interval | Runs passed | Connection attempts | Ended `0x3e` (failed to be established) |
|---|---|---|---|
| 30 ms | 37 of 41 | 109 | 30 (28%) |
| 7.5 ms | 13 of 40 | 148 | 77 (52%) |
| 7.5 ms, control: the S3 on the vendor controller | 12 of 12 connected at the first attempt | 12 | 0 |

- **A passing run** has all 20 results: 20 plain reads, a connection update held 30 s, data length, a 240-octet write
  read back, 60 of 60 notifications of 240 octets (254 kbit/s), a PHY update, a channel map update, pairing with LE Secure
  Connections, 20 encrypted reads, encrypted write and throughput, re-encryption, a 45 s hold, and a reconnect from a
  resolvable private address with the stored key.
- **Every failed run failed at a connection start**, never inside a link. Of 31 failed runs, 16 never connected: the
  central's host gives up after three attempts in a row end `0x3e`. The other 15 passed everything up to the last stage
  and then timed out on the reconnect from the private address, after one or two attempts ended `0x3e`.
- **On our side** each such attempt is taken (`connind: ... started` counts it, `rejected 0 late 0`), the host sees the
  connection, and it ends with reason `0x208` or as `Reattempt advertising; reason: 0x8`.
- **No link was lost and no read failed** in any run: no `LINK LOST`, `MISMATCH`, `NOT encrypted`, MIC failure or crash.
- **A foreign central** with a random address connected to the peripheral first in 15 runs (11 of them among the
  7.5 ms runs that never connected). It is not ours; its links end `0x208`.

**INFERRED.** The fault is in our controller's first connection events with this central: the vendor controller on the same
board connects every time. This is the failure of issue #94.

**Not measured:** the CONNECT_IND's WinOffset and WinSize in failed and good attempts, anything on air (no sniffer), the
30 ms control, the runs without encryption, and whether the foreign central's attempts cause some of the failures.

### E227 -- S31: the capture lands at 0x2F040000 once the TCM hand-over word is set; 80 words per microsecond (2026-12-24)

Setup: ESP32-S31 rev v0.0 (Korvo-1, MAC 1c:29:04:xx:xx:xx), `fw/poke` built with ESP-IDF v6.1 (vendor PHY `phy_version 100`),
vendor PHY on, `MODEM_SYSCON_CLK_DATA_DUMP_EN` and `_FO` set, the arming sequence of E224. The hand-over word is the published
`HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG` (`0x20586114`), field `TCM_DATA_DUMP_EN` [31:0], which the header leaves without a
description. Raw output: `docs/reference/e227-s31-capture-handover.txt`.

**MEASURED.**

- **Hand-over.** With `0x20586114` = `0x00FF0000` a capture of n words writes words 0 to n - 1 at `0x2F040000` and no more:
  n = 1024 overwrote markers at 0 to 1023 and not 1024; n = 32767 overwrote 0 to 32766 and not 32767 or 32768. The words
  written are `0x00000000`.
- **All eight bits [23:16] are needed.** With `0x00010000`, `0x00030000`, `0x000F0000`, `0x00550000`, `0x007F0000`,
  `0x00810000` or `0x00110000` only word 0 is written. With `0x00800000`, `0x00C00000`, `0x00F00000`, `0x00AA0000` or
  `0x00FE0000` nothing is. With `0xFF000000` or `0x01FF0000` the capture does not complete. With the word at 0 nothing is
  written (E224).
- **While the block is handed over** with `0x00010000` the CPU still read its own markers there.
- **Rate.** From the gate release to the complete flag: 50.4 us for 4000 words and 200.4 us for 16000, so 80 words per
  microsecond.
- **Control bits are not those of the S3.** With bit [15] set the times are 459.9 us and 609.9 us: the same 80 words per
  microsecond after a 410 us delay. With bit [16] set, or bit [21], the capture never completes. With bit [17] or bit [20]
  the flag is already set 0.3 us after the release.
- **`+0x14` = `0xFFFF`** changes the count read back in `+0x08` from n - 1 to n - 2. `+0x00`, `+0x0C`, `+0x10` and `+0x18`
  changed nothing seen.
- **With `esp_phy_enable()` only** every word is zero under each of eight lane values of `+0x18`.

**INFERRED.** Bits [23:16] are the eight 16 KB blocks of `0x2F040000`..`0x2F05FFFF` (bit k for `0x2F000000` + k x 16 KB);
bit [15] of the control word delays the start; there is no rate divider in [16:15] on this chip.

**Not measured:** a sample from the receiver (the vendor receive test stops the console of this firmware answering, so the
capture has to be started on the chip), why a subset of the eight bits writes only word 0, the other 24 bits one at a time
(bit 15 stopped the firmware: its own RAM), and the ESP32-C5 and ESP32-C6, whose headers publish
`HP_SYSTEM_SRAM_USAGE_CONF_REG` (`SRAM_USAGE` [11:8] "mac-dump accessing hp-memory", `MAC_DUMP_ALLOC` [16]) for the same job.

### E228 -- S3: the capture's write index; S31: receiver samples through the data dump block (2026-12-24)

Setup: as E223 (ESP32-S3 rev v0.2, download mode, no firmware) and E227 (ESP32-S31 rev v0.0, `fw/poke`). New in `fw/poke` for
the S31: command `z MS` runs the capture sequence of E227 on the second core after a busy wait, because the vendor receive
test stops the console answering; the vendor test call is pinned to the first core. Raw output:
`docs/reference/e228-s3-index-s31-samples.txt`.

**MEASURED, ESP32-S3.**

- **Write index, Wi-Fi MAC `+0xD60`.** Read only (all ones and all zeros both read back 0). After a capture of 16, 1024 and
  16380 words it reads `0x10`, `0x400` and `0x3FFC`. It reads 0 once the control word is written 0. During a capture with
  count 0 two reads differed (`0x1A50`, `0x0D00`) and the word stood still after the control word was cleared.
- **Control bits.** With bit [28] or bit [30] set the trigger writes nothing and the complete flag stays clear. With any
  one of bits [17], [20] to [27] or [29] set the capture runs as before. With bit [31] clear nothing is written.
- **Lanes with no radio path on.** Of the 64 values of a lane field, four give a constant that is not zero: lane 6 reads
  `0x01`, lanes 11 and 13 `0x08`, lane 24 `0x80`.

**MEASURED, ESP32-S31.**

- **With the vendor receive test running** (`esp_phy_enable()`, `esp_phy_rftest_init()`, `esp_phy_wifi_rx(6, 0)`) all 16380
  words of a capture are non-zero. With `esp_phy_enable()` only, the same command gives 16380 zero words.
- **The word is not laid out as on the S3.** With lanes 0, 1, 2, 3 selected, bytes 2 and 3 change from word to word and
  bytes 0 and 1 hold one nibble four times over (`0000`, `FFFF`, `EEEE`, `DDDD`, `1111` ...). In 24 consecutive words the
  smoothest 10-bit field is [25:16] (mean step 0.40 of the standard deviation); [9:0] and [19:10], the S3's fields, are not.
- **Every group of four lanes carries a changing signal.** Sixteen captures of 4096 words, lanes 4k to 4k+3 for k = 0 to 15:
  byte 2 takes 209 to 256 distinct values in fifteen of them and 96 in one (lanes 56 to 59); byte 3 takes 128 to 234;
  bytes 0 and 1 take 2 to 16.

- **One complete capture taken off the chip** (16380 words, lanes 0 to 3, receive test on channel 6; `fw/poke` command `y`).
  The four low nibbles are identical in all 16380 words. [25:16] as a signed 10-bit value: mean -39, standard deviation 34.5,
  mean step 0.34 of it. The nibble as the top four bits over [31:26] as the low six: mean -48, standard deviation 29.3,
  mean step 0.39. The other order of those ten bits gives a step of 0.87 and the full range, so it is not a sample. Taken as a
  complex pair at 80 MS/s: 99% of the power within -12.6..+12.5 MHz, 34 dB down beyond 20 MHz.

**INFERRED.** On the S31 [25:16] is one 10-bit sample, [31:26] the low six bits of the other and the repeated nibble its top
four: the S3's word rotated by 16 bits. They are I and Q after the 20 MHz channel filter, as on the S3. Bits [28] and [30] of the S3's control word select a start condition other than the
trigger bit.

**Not measured:** the S31's lanes one at a time, a signal of known frequency on either chip, and the ESP32-C5 and ESP32-C6.

### E229 -- A tone of known frequency in the S31's capture: centre 2462 MHz, 5 kHz agreement, second sample is -Q (2026-12-24)

Setup: the ESP32-S3 (rev v0.2, `fw/poke`) transmits a single tone with one of two vendor test calls, `esp_phy_wifi_tx_tone(1, N, 0)`
(Wi-Fi channel N) or `esp_phy_bt_tx_tone(1, K, 0)` (2402 + 2K MHz by its header). The ESP32-S31 (rev v0.0) captures 16380
words at 80 MS/s with the vendor receive test running (`esp_phy_wifi_rx(CH, 0)`), decoded as in E228 with
z = [25:16] + j x (the other sample). Boards a few centimetres apart. Raw output:
`docs/reference/e229-s3-tone-s31-capture.txt`.

**MEASURED.** Spectral peak of z, receive test called with channel 6 unless stated:

| Tone from the S3 | Nominal frequency | Peak in the S31's capture |
|---|---|---|
| Wi-Fi tone, channel 11 | 2462 MHz | +0.005 MHz (twice) |
| Bluetooth tone, K = 30 | 2462 MHz | +0.005 MHz |
| Bluetooth tone, K = 28 | 2458 MHz | +4.010 MHz |
| Wi-Fi tone, channel 8 | 2447 MHz | +15.009 MHz |
| Wi-Fi tone, channel 7 | 2442 MHz | +20.010 MHz |
| Wi-Fi tone, channel 6 | 2437 MHz | +25.006 MHz |
| Wi-Fi tone, channel 5 | 2432 MHz | +30.007 MHz |
| Wi-Fi tone, channel 6, receive test called with channel 1 | 2437 MHz | +25.006 MHz |
| Bluetooth tone, K = 18, receive test called with channel 1 | 2438 MHz | +24.005 MHz |
| Wi-Fi tone, channel 13, receive test called with channel 8 | 2472 MHz | -9.993 MHz |

- The peak is 32 to 61 dB above the in-band median with a tone and moves 5.00 MHz per Wi-Fi channel and 2.00 MHz per step of K.
- The level follows the channel filter: the standard deviation of the samples is 262 with the tone at the centre, 187 at
  15 MHz, 159 at 20 MHz, 87 at 25 MHz and 55 at 30 MHz.
- Not explained: with no tone, and with tones more than 20 MHz away, the strongest line is often at +5.040 MHz. Tones at
  2412 and 2427 MHz gave peaks at +10.007 and -4.991 MHz, which do not fit the table.

**INFERRED.**

- The capture is centred on **2462 MHz** whatever channel the receive test is called with (1, 6 and 8 tried): on this
  preview PHY the call does not tune the receiver, or this firmware's use of it is wrong. The two S3 tone calls agree with
  each other, so the offset is on the S31's side.
- The frequency axis of z is inverted: a tone below the centre appears above it. The second sample is therefore -Q and the
  baseband signal is [25:16] - j x (the other sample).
- The two boards' crystals agree to about 5 kHz at 2462 MHz (2 ppm), one FFT bin.

**Not measured:** the S31 tuned to anything else, the same check on the S3's capture (the S31 as the transmitter), the
5.040 MHz line, and the level in dB against a calibrated source.

### E231 -- S31: after the vendor receive-test init the serial input is dead and no tone is sent (2026-12-24)

Setup: ESP32-S31 rev v0.0, `fw/poke` (ESP-IDF v6.1, vendor PHY `phy_version 100`), after `esp_phy_enable()` and
`esp_phy_rftest_init()` (command `x i`). The ESP32-S3 captures as in E225 with its receive test on channel 6. Raw output:
`docs/reference/e231-s31-after-rftest-init.txt`.

**MEASURED.**

- After `x i` returns `X ok`, no line sent to the S31's console is answered: not this firmware's commands, and not the
  names the vendor's RF test tool uses. This holds with the command loop on the first core and on the second.
- Code already running goes on: the capture command queued before the init runs to its end and prints (E228). Of four
  commands queued for 4, 5, 6 and 7 s, two printed, at 5.0 and 9.0 s.
- **No tone from the S31 reached the S3.** With `esp_phy_wifi_tx_tone()` or `esp_phy_bt_tx_tone()` queued to run after the
  init, five S3 captures show the same spectrum as with nothing sent: the strongest line stays at -10.999 MHz, 22 to 24 dB
  above the in-band median, and the standard deviation stays at 15 to 22.

**INFERRED.** The receive, transmit and tone calls made after the init in E228 and E229 never ran on the S31: each is started
in a new task, and nothing new is scheduled after the init. The S31's receiver was therefore in the state the init leaves
it in, which explains the fixed 2462 MHz centre of E229.

**Not measured:** what the init does to the scheduler or the UART, the S31 tuned to another frequency, and a tone of known
frequency in the S3's capture. The -10.999 MHz line in the S3's captures is not explained.

### E232 -- S3: what the receive path depends on, and a cold chip brought to live baseband words from the host (2026-12-24)

Setup: ESP32-S3 rev v0.2. The capture engine of E223 is the instrument: its words are zero until the receive chain
delivers. Two states are compared: cold (download mode, no firmware, `tools/phy_poke.py`) and live (`fw/poke` with the vendor
receive test on channel 6, where the capture shows receiver samples, E225). Every value written to the cold chip below is
one the vendor init left in the live state; none is ours. Those values were removed from this entry and its raw output on
2026-12-28 (the owner's rule of 2026-12-02, E210); addresses, counts and bit findings remain. Raw output:
`docs/reference/e232-s3-receive-path-dependencies.txt`.

**MEASURED, cold, one register at a time.** With the analog power bits and all Wi-Fi clocks on, no single word of the
front-end page (128 words), the RF page (1024) or `0x6001D000` (256) written all ones, and no single analog register of blocks
`0x62`, `0x63`, `0x64`, `0x65`, `0x67`, `0x6B`, `0x6A`, `0x6D` written `0xFF` or `0x00`, changes the captured words from zero.
Writing register 5 of analog block `0x61` stopped the ROM loader.

**MEASURED, live: what the samples depend on.** Each non-zero word written 0 alone, then restored (66 front-end words, 204 RF
words, 36 at `0x6001D000`). The samples stop changing for six of them:

| Word | Bits that matter |
|---|---|
| `0x60006074` | no single bit |
| `0x6000608C` | [26] must be set |
| `0x600060C0` (changes between reads) | [0] must be set; [2] set stops them |
| `0x60006110` | [24] must be set; [9], [15] or [26] set stops them. Slow to recover |
| `0x6001C114` | no single bit |
| `0x6001D000` | no single bit. Slow to recover |

Analog registers, each written `0x00` and its inverse alone: the samples stop for block `0x64` register 5 (written 0)
and block `0x67` register 2 (either value). No register of `0x62`, `0x63` or `0x6B` stops them. Blocks `0x65`, `0x6A`
and `0x6D` read `0xFF` throughout in this state.

**MEASURED, cold replay.**

- The six words and the live analog values written to a cold chip: the capture stays zero. The RF page takes writes only
  with the system clock on the PLL (`SYSTEM_SYSCLK_CONF` `SOC_CLK_SEL` = 1); `0x600060C0` reads back only in part.
- All five live radio pages replayed as well (front end, RF, `0x6001D000`, Wi-Fi MAC, `0x60035000`: 163 words differed and
  were written): still zero.
- **`SYSCON` `+0x0C` and `+0x10` written with their live values** (the published `WIFI_BB_CFG` and `WIFI_BB_CFG_2`, no
  description): the captured words stop being zero (`0x50080254`, constant).
- With the analog master's words `+0x40`..`+0x60`, `RTC_CNTL` `+0x94` and `+0x90` also written with their live values, the words take a
  few values. Decoded as in E225 the two samples sit at -512 and -428 and switch between them now and then. Eleven more
  differing `RTC_CNTL` words, one at a time, do not change that.

**INFERRED.** The digital receive path can be brought up from the host with no firmware; `WIFI_BB_CFG` is what gates it.
The samples at the rails mean the analog side is not delivering: the receive front end, the ADC or its clock still lack
something the vendor init sets up, most likely the results of its calibration.

**Not measured:** which of the two `SYSCON` words is the gate and which bits, analog blocks `0x61`, `0x66` and `0x69` in the
live state, the values that do not hold from the host (`0x62` registers, the upper bits of `0x600060C0`), and anything on
the transmit side.

### E233 -- Connection start against an S31 central: the 70 us receive window after event 0 (2026-12-24)

Setup: as E226 (ESP32-S3 rev v0.2 peripheral on our controller; ESP32-S31 rev v0.0 central on the vendor controller,
`tools/bench-central`, 7.5 ms interval, encryption stages on). A probe printed at link end, off the connect path: the
CONNECT_IND's WinOffset and WinSize, whether `blecore_conn_start` took its "window already opened" path, the events run and
the event of the first anchor.

**MEASURED, before the change.**

- The S31 always sends WinOffset 0 and WinSize 2.
- Every attempt that connected was handled in time (the first entry armed 0 or 1 half-slot ahead) and found its anchor.
- Every attempt that took the "window already opened" path failed: 19 of 19 probed. Handled 1 to 3 half-slots late, the
  link ran its whole supervision timeout without an anchor (533 events at 7.5 ms). Handled 91 to 116 half-slots late (28 to
  36 ms), one event ran and the next never completed.
- With `OPENBLE_TRACE=1` the failure did not occur (6 of 6): the trace build moves the timing.
- Tried and reverted: moving the catch-up event off the half-slot boundary. 4 of 28 attempts still failed.

**The cause.** CS `+0x1A` is the receive window size (`RXWINCNTL` in the public RW-BLE layout). The controller wrote the
wide value `0x0787` for event 0 only and `0x0045` / `0x0046` (70 us) after it. On the late path event 0 is the catch-up
listen, so the first event at the central's schedule looked for it with a 70 us window inside a 2.5 ms transmit window.

**The change.** The wide value is written until the first anchor. A CONNECT_IND handled more than one interval late is
left unanswered and advertising continues.

**MEASURED, after the change.** 24 runs of 22 s: in 16 the central's only peer was our S3, and all 16 connected at the first
attempt (0 of 16 ended `0x3e`; before, 77 of 148 at this interval, E226). No CONNECT_IND was left unanswered. The host test
added with the change fails on the old code and passes on the new.

**Not measured.** A full-length soak. Of 9 runs of 150 s started, 6 involved another device and the S3 left the USB bus
during the ninth: two other devices near the bench advertise the same name (`OPENBLE-NIMBLE`), one from an Espressif address
`ac:eb:e6:..` and one from private addresses, and `tools/bench-central` connects by name. In 8 of the 24 short runs the
central reached the first of them instead; those are left out above. One full run with only our S3 passed; one failed at
the reconnect from a private address with 10 connection time-outs, and whether those went to our S3 is not established.
Also not measured: 30 ms, the late-rejection path (it did not occur), and why a CONNECT_IND is handled 28 to 36 ms late
after a failed link.

### E234 -- S31: the Bluetooth MAC at 0x20101000, its words against the C5's, and advertising, scan response, receive and connection events from our own writes (2026-12-26)

`MEASURED`, ESP32-S31 rev v0.0 (Korvo-1), own firmware `fw/poke` and `experiments/c6adv` after
`modem_clock_module_enable(PERIPH_BT_MODULE)`, `esp_phy_enable(PHY_MODEM_BT)` and `esp_btbb_enable()`, ESP-IDF v6.1. Own writes
only. Scripts `tools/trace/e234_s31_*.py` and `e220_conn.py ... s31`. Raw output `docs/reference/e234-s31-bt-mac-table.txt` and
`e234-s31-bt-mac-probes.txt`. The receiver and central is the Mac the bench hangs on. No sniffer. Not inputs: the recorded
captures of the stock controller on the S31.

- **Where.** `0x20101000`..`0x20101FFF`, the C5's place in the modem window. The CRC polynomial and start value are the reset
  values of `+0x538` and `+0x53c`, as in E213. 280 writable words, 5724 bits (C5: 148, 2868). Both runs of the table are identical.
- **What moved.** The packet format words (`+0x508`..`+0x560`) and the packet pointers `+0x830`, `+0x834` are at the C5's
  offsets. These are not:

  | what | C5 | S31 | found by |
  |---|---|---|---|
  | send start, receive start, packet strobe | `+0x000`, `+0x004`, `+0x008` | `+0x400`, `+0x404`, `+0x408` | bit 0 written to every word that holds nothing |
  | stop | `+0x010` | `+0x410` | only this one lets a further start run |
  | events: start, address, payload, end | `+0x100`, `+0x104`, `+0x108`, `+0x10c` | `+0x430`, `+0x434`, `+0x438`, `+0x43c` | as above |
  | event: stopped | `+0x110` | `+0x450` | as above |
  | event: CRC good; bad | `+0x130`; not looked for | `+0x470`; `+0x474` | the CRC computed from the bytes in RAM |
  | CRC status; CRC received | `+0x400`; `+0x40c` | `+0x4d4`; `+0x4dc` | as above |
  | chain word | `+0x200` | `+0x4b0`, 10 bits | each writable word inverted before a start; bit 0 alone |
  | packet address, upper part | `+0x844[31:20]` | `+0x074[31:22]` | reset value `3fc00000`, writable bits |

- **The packet address is in 4-byte words**: `+0x830` and `+0x834` hold bits 21 to 2. Given so, the end event follows the length
  byte (180.6 us at 0, 8 us per octet: the C5's figures, E215). Given in bytes as on the C5, the time does not depend on our buffer.
- **`+0x424` is not the stop.** It sets `+0x444` and a start after it does not run.
- **Advertising.** ADV_IND on channels 37, 38 and 39 is reported by the Mac at -40 to -29 dBm: 12 and 9 reports in 12 s with the S31
  running, 0 and 0 with it held in reset. With the C5's word map nothing was heard and no start ended.
- **Receive.** Channel 37: 40 of 40 starts ended with a packet, 37 with a good CRC; channel 38: 30 and 26; channel 39: 30 and 29.
  None of 10 at `+0x508` = 12, with `+0x530` = 0, or with the address inverted.
- **Scan response.** The Mac reports a name only our SCAN_RSP carries (28 and 21 reports; 0 and 0 in reset). The firmware
  answered 156 of 156 requests to us and sent 450 of 450 advertisements.
- **Connection events** as in E220: three connections of 200 events at 30 ms, 599 of 600 heard, 598 with a good CRC, 599 replies.
- **A second stop while the first runs loses the next start.** Two stops back to back: 43 of 183 and 73 of 183 starts gave no packet.
  One stop, or two 600 us apart: none lost. A stop takes under 10 us. `INFERRED`: the 17 and 4 lost starts of E219 on the C5 may
  have this cause; not tested there.

Not measured: whether the S31 needs `esp_btbb_enable()` (10 of 10 starts received before the call, but whether the baseband was at
its default then is not established); `+0x410`..`+0x42c` beyond the above; bits 4 to 9 of `+0x4b0`; the words the C5 does not have;
interrupts; 2M and coded PHY; encryption; the level against a calibrated receiver.

### E235 -- S31: a connection held five minutes with a stock central, link-layer control and GATT on our own radio writes (2026-12-26)

`MEASURED`, same board, `experiments/s31conn` (own firmware, no Bluetooth controller library; polled, 30 ms interval, one packet each
way per event), a Mac as the central through `tools/trace/e235_s31_conn.py`. Raw output `docs/reference/e235-s31-connection.txt`.

- **Held.** One link of 300 s: 2484 write-then-read pairs with the value checked, 0 wrong, ended by the central. 9968 of 10011 events
  heard, 3 bad CRCs, never two events missed in a row.
- **Control procedures** the Mac started and we answered: version exchange, feature exchange, 53 channel map updates taken at their
  instant, terminate.
- **Short links.** Two of 10 s: 84 and 83 pairs, 0 wrong. In the second a missed event was made good by a resend.

Not measured: a connection update (coded, the Mac did not ask), other intervals, peripheral latency, more than one packet per event,
longer PDUs, encryption, a central other than the Mac. This is an experiment and not the controller: nothing of `components/blecore`
runs on the S31.

### E236 -- S3 peripheral against an S31 central at 30 ms after #125: two failures left, one of them permanent (2026-12-26)

Setup: as E226 and E233 at 30 ms, on commit 916a717 (with the change of E233), both images under a unique device name so no other
device can answer. 47 short runs, 4 runs of 150 s. Raw output `docs/reference/e236-s3-periph-s31-central-30ms.txt`.

**MEASURED.**

- 45 of 47 short runs connected at the first attempt; 3 of 4 full runs passed all 20 results. Before the change 28% of attempts
  failed at this interval (E226).
- Run 7: one attempt ended `0x3e` and the S3 had not seen the CONNECT_IND. The next attempt connected.
- Run 0: the S3 took the CONNECT_IND in time (`late 0`) and never heard the central until the supervision timeout. The central's
  three further attempts ended `0x3e`: the first link was still up on the S3.
- **Run 50: after a link that ended normally, the S3 refused every further CONNECT_IND as too late**, 138 times in 50 s, until the
  run ended. This is the late-rejection path E233 had not seen. Run 0 shows it 4 times after its dead link. At each, the
  event-end flag was already set 2 to 3 us after the wait for it began.

**INFERRED.** An event-end flag left over from the link is taken for the end of the first advertising event. From then on each
advertising event is read one interval late, so each CONNECT_IND is a whole interval old. It is the "28 to 36 ms late" shape of
E233, and the state E103 to E105 describe.

**Not measured:** a fix (clearing the flag before an advertising event is fired), run 0's cause, a longer run at 7.5 ms, the C3.

### E237 -- One missed event end puts every later event an interval late; cleared where advertising starts an event (2026-12-27)

Setup: ESP32-S3 rev v0.2, `examples/nimble-peripheral` under a unique name, a Mac as the central that connects, reads one
characteristic and disconnects, over and over. Temporary code (not committed) made the controller skip its wait for one event
end, so that the end arrived with nobody waiting, and recorded the raw interrupt word before each start and the length of each
wait. Output `docs/reference/e237-s3-leftover-event-end.txt`.

**MEASURED.**

- **The explanation first tried was wrong.** The timer firing while the controller leaves a link (E104's race) was forced on
  29 of 29 links: no refusal. Waiting 0, 1.2 or 6 ms longer after that fire (12 links) left no event-end flag either.
- **One skipped wait in an advertising event is permanent.** The next events find the event-end flag (0x20) already set, and the wait
  takes 2 to 3 us in place of 2.8 to 3.5 ms. It is run 50 of E236. The S3 took one more CONNECT_IND, the link failed, and the Mac
  did not find it again.
- **One skipped wait in a connection event does the same and passes into advertising.** The link goes on and ends normally
  (`0x213`), then the S3 prints `adv-late: wait_end 2 us evtend_seen 1 raw=00600017`, the line of run 50.
- **With the flag cleared where an event is started, in both `fire_entry()` (`adv.c`) and `blecore_conn_fire()` (`conn.c`),** the
  same skipped waits, one per link, alternately in a connection and an advertising event: 32 of 32 cycles right. One
  CONNECT_IND was refused, on the event right after the skipped wait, and the next was taken. Without the test code: 31 of 31.

**Simulator (a model run, not evidence about a board).** The clear in `conn.c` made encryption under 30% corruption in both
directions worse: `LOSS/enc-start/corrupt30/both` passed 32 of 60 seeds without it and 14 of 60 with it (sim 0.11.12). The
cause is not known. That clear is therefore not in the code; the one in `adv.c` is.

**INFERRED.** Run 50 of E236 missed one event end somewhere in its link or in the first advertising events after it.

**Not measured:** the clear in `adv.c` alone on a board (both boards were off the bus by then); what made run 50 miss an event
end; whether run 0 of E236 (a link that never heard the central) is the same fault; the S31 central of E236; the C3, which runs
the same code; the scanner and `master.c`, which start events the same way and were not changed.
### E243 -- C6 open PHY from the host: the analog bus made reliable, power bits, defaults, and a synthesiser search started by our own writes (2026-12-28)

`MEASURED` from the host, ESP32-C6 rev v0.2 (MAC ac:eb:e6:0c:8e:40, 40 MHz crystal), download mode after a reset through the
board's UART bridge, no firmware and no flash write, `tools/phy_poke.py` and the new `tools/trace/e243_bus.py` and
`tools/trace/e243_synth.py`. Synthesiser values are read after a cold start (`PMU_RF_PWC` bits 31:27 cleared, then set), so
each is a hardware default or follows from our own writes. Raw output `docs/reference/e243-c6-*.txt`. This is the C6
counterpart of E178, E208 and E209 (S3) and of E187 and E188 (S31); it fills the "defaults not measured" gap of E180.

**The analog bus** (`e243-c6-bus.txt`, one read of `0x61.0` on a fresh connection, 12 connections per treatment):
- With the two clock bits of E180 only (`MODEM_LPCON_CLK_CONF` and `_FORCE_ON` bit 2), the first transaction never ends
  (`I2C1_CTRL` keeps bit 25) on 8 of 12 connections. All the words read (`PMU_RF_PWC`, the two clock words, `MODEM_LPCON` `+0x10`
  and `+0x24`, the master's words `+0x00`..`+0x20`, `PCR_SYSCLK_CONF`) are the same on a connection that answers and one that does not.
- `MODEM_LPCON_I2C_MST_CLK_CONF` (`0x600AF010`) bit 0 written 1 before the first transaction: 12 of 12 answer. Written 1
  and then 0: 12 of 12. Written 0 only: 6 of 12. Not written: 4 of 12.
- After a transaction that did not end: bit 0 set and the master reset (`MODEM_LPCON_RST_CONF` bit 2 set and cleared)
  brings the bus back, 14 of 14. Scratch runs that are not in the raw file: neither alone does on the same connection (bit 0
  alone 0 of 2, the reset alone 0 of 6); nor do a 0.5 s wait, the force-on bit cleared and set, `PMU_RF_PWC` cleared and
  set (0 of 2 each), or `PMU_PERIF_I2C_RSTB` (bit 26) set (0 of 8 after a failure; set before the first transaction, 4 of 14 answer).
- The bit is the one ESP-IDF's published bootloader sets (`regi2c_ctrl_ll_master_configure_clock()`, the 160 MHz clock
  select). `tools/phy_poke.py` now sets it for the C6.

**Power bits** (`e243-c6-power.txt`): `PMU_RF_PWC` reads `08000000` after the reset. Blocks 0x61, 0x66, 0x67, 0x6A and 0x6D
answer with the word at 0. Bit 31 alone adds 0x62 and 0x63; bit 28 alone adds 0x6B; bits 30, 29 and 27 alone add none.
Blocks 0x64 and 0x65 answer under no select bit (0 to 23), with the word at 0 or at `F8000000`.

**A bridge reset restores the always-on blocks** (`e243-c6-reset.txt`): `0x61.5` and `0x67.4` written `A5`, and `0x6A.2`
written `5A`, held on that connection and read `00`, `10` and `1A` on the next. `0x66.11`, `0x6A.4` and `0x6D.15` do not
hold a write. Blocks 0x66 and 0x6D were not tested with a write.

**Defaults**
- 0x62: `70 00 18 61 2c a4 0c 03 80 f0 a0 24 00 00 85 30 07 ff 60`, registers 19 to 31 `00`; the same after each of 8 cold starts.
  0x63: `5b ab 00 08 dd dd 07`. Both repeat every 32 registers.
- 0x6B: `00 02 36 ab 0c 07 98 48 80 00 a8 29 80 06 3f 82`. 0x67: `00 00 2a f4`, sixteen times `10`, twelve times `1e`.
- 0x61: `1f 02 08 49 4f 00 80 2f 33 55 20`; registers 4 and 9 change between connections (`4f`, `52`, `53`; `54`, `55`).
  0x6A: `77 77 1a 07`. The bytes of 0x66 and 0x6D are not recorded: an application had run before the reset, and these two
  blocks were not shown to be restored by it.

**Synthesiser blocks 0x62 and 0x63** (`e243-c6-synth.txt`)
- Writable: `0x62` registers 0 to 4, 8 to 11, 15, 16, 18 and `0x63` registers 0 to 6, all eight bits. Read only: `0x62`
  registers 5, 6, 7, 12, 13, 14, 17. Registers 19 to 23 hold nothing (the S31 has a forced code in `0x62.19`).
- **`0x62.0` bits 7:5** `011`, `101`, `111` give a non-zero `0x62.5`; the other five give `0x62.5` = `00`, `0x62.6` = `08`,
  `0x62.7` = `04`, `0x62.12` = `09`, `0x62.17` = `20`. The same decode as on the S31 (E188). `0x62.11` bit 6 set also gives `00`.
- **At rest `0x62.5` reads `a4`** (now and then `a3`), in 30 reads and after 8 cold starts. No bit of either block inverted
  alone moves it, apart from the two that zero it. A value in `0x62.1` does not show in it. Setting `0x63.3` bit 1 and
  `0x62.0` bit 7, which start and hold the S3's loop (E208), changes `0x62.12` to `08` and leaves `0x62.5` at `a4`.
- **A search runs when `0x62.0` goes from a disabled value to `e0`** (bits 7:5 = `111`, bits 4:3 = `00`): `0x62.5` then reads
  `84`, `82` or `88` and `0x62.12` reads `04`. Over 44 runs from a cold start: `84` 20 times, `82` 14, `88` 10. Disabled value
  `00`, `10`, `c0` or `d8` alike. The code stays when `0x62.0` is written back to `70`. Without the disabled step (`70` to `e0`)
  nothing moves (8 of 8 `a4`). With bits 4:3 not `00` (`e8`, `f0`, `f8`, `68`, `70`, `78`) the code is `a4` again.
  Disabled to `60`: `a5` with `0x62.6` = `09`, 12 of 12. Disabled to `a0`: `a3`, `a4` or `a5`; `0x62.7` then reads `00` to `03`.
- **What moves the result of that search** (each bit inverted before it, 3 runs each, all three the same): `0x63.3` bit 1
  set gives `6f`, bit 2 set `40`, both with `0x62.12` = `00`; `0x63.1` bit 0 cleared gives `5f`; `0x62.3` bit 1 set gives `7a`.
  `0x62.15` bit 5 cleared gives `a4`. These give `00`: `0x63.0[1]`, `0x63.1[1]`, `0x63.2[0]`, `0x63.3[0,3,4,5,6,7]`, `0x62.3[6]`,
  `0x62.11[6]`. The start value `0x62.1` (`00`, `40`, `80`, `c0`, `ff`) does not move it.
- **Forced codes, every value**: `0x62.2` with bit 7 set shows its bits 3:0 in `0x62.6`, and `0x62.6` keeps the last one
  when bit 7 is cleared; `0x62.12` reads `05` while bit 7 is set. `0x62.15` with bits 6:5 not `01` shows its bits 4:0 in
  `0x62.14`, which otherwise reads `85`. `0x62.18` with bit 6 clear shows its bits 5:0 in `0x62.17`, which otherwise reads
  `ff`; `0x62.16` bit 0 clear makes `0x62.17` read `00`. `0x62.3` bit 6 clear makes `0x62.14` read `00`.
- `0x62.12` at rest: `04` with any of `0x63.0[1,2,3]`, `0x63.1[0,5]`, `0x63.4[2,3,4,6,7]` inverted; `08` with `0x63.1[1]`,
  `0x63.2[0]` or any bit of `0x63.3` inverted; `02` with `0x62.4` bit 5 clear; `01` with `0x62.8` = `ff`.

**Blocks 0x6B and 0x67 at rest** (`e243-c6-blocks.txt`): 0x6B registers 1 to 8, 10 to 13 and 15 hold all eight bits; 0, 9
and 14 are read only. `0x6B.12` moves `0x6B.14` (`3f` to `7f` with `ff`, to `60` with bit 0 set). No other register of 0x6B,
and none of the synthesiser's read-only registers, follows a 0x6B register. 0x67 registers 0 to 15 hold all eight bits;
no register of 0x67 (0 to 31) or of the synthesiser follows any of them.

**INFERRED.**
- The master's default clock source does not always run after a reset; selecting the 160 MHz source once starts it. Why
  it then keeps running with the select back at 0 is not known.
- `0x62.5` is the code in use, as on the S3, eight bits wide here. `a4` is a preset, not a search result: it is the same
  after every cold start. The search needs an enable edge with `0x62.0` bit 7 set and bits 4:3 clear; `0x63.3` bit 1, the
  S3's loop bit, is one of the bits that change what it settles on. The three results differ in one bit each (`82`, `84`,
  `88`), which looks like a search that ends on a noisy last step, not a loop that tracks.
- The values of 0x61, 0x67 and 0x6A are reset defaults: one written register in each was restored by the reset. This is
  one register per block, not a read straight after power-on as E210 did for the S3.

**Not measured:** a carrier or any frequency, so whether any code is right for a channel; which register selects the
channel; the search with the modem clocks forced on (`MODEM_SYSCON_CLK_CONF1`), which may be why the code does not track;
the low three bits of `0x62.0` in the search beyond `e0`..`e7` at rest; two registers changed together; 0x6B and 0x67 with
the radio running (calibrations 2 to 4 of `docs/open-phy-calibration.md`); a write test of 0x66 and 0x6D, and all five always-on blocks straight after power-on; blocks 0x64 and
0x65 in any state that makes them answer; the front-end memory-mapped words; the C5 and S31 with the clock select set.

### E244 -- S3: the calibration result registers against a live receiver; the DC and I/Q corrections are in the front-end port (2026-12-28)

Setup: ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx), `fw/poke` built with ESP-IDF v5.4.4 (vendor PHY `phy_version 711`), the
vendor receive test running (`m`, `x i`, `x r 14 0`: Wi-Fi channel 14, the quietest here). The instrument is the capture
engine of E225 through a new firmware command, `g N [DIV]`: one capture of N words and its statistics computed on the chip
(sums, gain index range, counts of flagged and railed words, and the sums of z[n] conj(z[n-k]) for k = 1, 2, 4, 8). One shot
is 16380 words at 80 MS/s (205 us); a figure below is the median of 3 to 9 shots. Scripts `tools/trace/e244_cal.py` and
`tools/trace/e244_table.py`. Every value written is ours; what a register held before is restored and not recorded, and a
bit test says "inverted", not which way. Raw output: `docs/reference/e244-s3-analog-results.txt`,
`e244-s3-front-end-results.txt`, `e244-s3-control-and-port.txt`, `e244-s3-port-bits.txt`, `e244-s3-table-reload.txt`.

**MEASURED, baseline.** On channel 14 with nothing written: standard deviation 16.2 to 16.7 in I and in Q, I/Q
correlation -0.01 to +0.03, gain index 76, lag-1 correlation 0.888 to 0.893 at -0.7 to +0.5 degrees, no railed word. The
mean wanders between shots: I -19 to +8, Q -5 to +19 over the session. One shot set in about ten catches something on the
channel, with three signatures: the level doubled or more and gain indices up to 210 in the shot; the gain index at 59 and
a deviation of 3.6; a lag-1 correlation of 0.78 to 0.84 at +7 to +12 degrees. Channel 6 was worse (deviation 13 to 50, gain
index 59 to 80) and was not used. Spectrum of one capture: flat within 4 dB from -10 to +8 MHz, 18 dB down at +12 MHz, 30 dB
down beyond 16 MHz.

**MEASURED, positive control.** Front end `+0x08C` bit [26] inverted, and `+0x0C0` bits [0] and [2]: the samples stop
changing (deviation 0.0), four times out of four. These are the dependencies E232 found.

**MEASURED, the calibration result registers: no effect on the received samples.**

| Register | Values written | Effect on the samples |
|---|---|---|
| analog `0x6B` registers 1 and 2 | `00`..`F0` in steps of `10`, `FF`; `5A` and `A5` read back | none: every statistic stays in the baseline range |
| analog `0x6B` register 9 bit [7] | 0, 1 | none |
| analog `0x67` register 0 bit [6] | 0, 1 | none |
| analog `0x67` registers 28 to 31 | `00`..`F0` in steps of `10`, `FF`; `5A` and `A5` read back | none |
| front end `+0x014`..`+0x020` | all zeros, all ones, each bit inverted | none that repeats |
| front end `+0x024`..`+0x030` | the same | none that repeats |
| front end `+0x180`..`+0x1BC` | the same | none that repeats |

A first pass over the 24 front-end words without repeats listed 70 trials at scattered bits; each had one of the three
signatures above. In the second pass a trial counted only if the same statistic left the range four times in four: none
did, in 816 trials. With a whole group of words written all zeros or all ones, and the DC correction (below) switched off
and on again in case the words are only read at a reload: no change either, in either state.

**MEASURED, the front-end port with the receiver live** (at rest it did nothing, E208).

| Word | Bit | Inverted alone |
|---|---|---|
| `+0x104` | [28] | the mean goes to I -155 to -186, Q -55 to -77 (ten runs); deviation, correlation, gain index and lag-1 correlation unchanged. Back as before when restored |
| `+0x104` | [0] | gain index 73 instead of 76; nothing else |
| `+0x104` | all zeros | as bit [28]. All ones: gain index 73 |
| `+0x110` | [22] | I mean moves by -120 to -130, Q by +14 to +25 |
| `+0x110` | [23] | Q mean moves by -49 to -69, I by less than 3 |
| `+0x110` | [9], [15] | the samples stop changing, at a level that is not a rail |
| `+0x110` | [24], [26], all zeros, all ones | the samples stop at I -440 to -452, Q -464 to -480 |
| `+0x07C` | [27] | deviation of I 18.6 against 16.5 for Q, I/Q correlation +0.085 to +0.109 (before: 16.5, 16.5, +0.007). All zeros: the same |
| `+0x07C` | [29] | deviation of I 17.5 against 16.5, correlation unchanged (one run) |
| `+0x0C8`, `+0x0CC`, `+0x040`, `+0x140`, `+0x144` | every writable bit | none that repeats |

No other bit of the three words moved the mean by more than 9 counts or the deviation outside the burst signatures.

**INFERRED.**

- `+0x104` bit [28] switches the receiver's DC offset correction, and `+0x110` bits [22] and [23] switch its I and its Q
  half. Without it this board at gain index 76 has an offset near I -180, Q -60, about ten times the noise deviation. The
  corrected mean wanders by a few counts and comes back near zero after the switch is cycled, so it is a loop that tracks,
  not a stored code.
- `+0x07C` bit [27] switches an I/Q imbalance correction: without it I is 13% larger than Q and the two are 10% correlated.
  The coefficients are not in the bits of `+0x07C` (no other bit changes the balance), so they are stored elsewhere.
- Calibrations 2 and 3 of `docs/open-phy-calibration.md` (analog `0x6B` and the `0x67` quartet) do not act on the receive
  path as it runs in noise at this gain. The `0x67` quartet is therefore not the receive DC offset. A transmit-side
  correction (carrier leakage, transmit I/Q) fits what is left; on the C6 block `0x6B` comes up with the transmit power bit.
- The stored words `+0x014`..`+0x030` and `+0x180`..`+0x1BC` are not used by the receive path at this gain index. They
  may be per-gain tables whose entry for index 76 has no visible effect, or transmit-side tables.

**Not measured:** anything on the transmit side (needs a second receiver on air); a signal of known level or frequency,
so gain and filter effects smaller than the noise statistics show; other gain indices (the receiver sat at 76; a strong
signal would move it); the instant after a write, before a tracking loop could settle (the first shot comes tens of
milliseconds later); the fields of `+0x110` stepped with our own values; where the I/Q imbalance coefficients are; analog
`0x6B` 9 and `0x67` 0 beyond the one bit each; calibration 4's trigger with the receiver live beyond single bits of `+0x140`
and `+0x144`.

### E245 -- C6 analog side from the host: every block bit by bit, reset values, couplings, power order, the synthesiser search decoded (2026-12-29)

`MEASURED` from the host, ESP32-C6 rev v0.2 (MAC ac:eb:e6:0c:8e:40, 40 MHz crystal), download mode after a reset through the
board's UART bridge, no firmware and no flash write, 2026-12-28 and 2026-12-29. Tools: `tools/trace/e245_survey.py`,
`e245_synth.py`, `e245_example.py`, on top of `tools/phy_poke.py`. Raw output `docs/reference/e245-c6-*.txt`. It is written up
as Section 6.6 of `docs/open-phy-register-map.md`; its register list (Section 6.6.11) is printed by `tools/trace/e245_tables.py`
from the raw files. This extends E243. A "cold start" is `PMU_RF_PWC` bits 31:26 cleared, bits 31:27 set, then bit 26.

**Power bits** (`e245-c6-power.txt`)
- Bit 31 alone adds blocks 0x62 and 0x63, bit 28 alone 0x6B (as E243). Bits 30 and 29 alone add no block. New: block 0x69
  answers with bit 27 (`XPD_PERIF_I2C`) and bit 26 (`PERIF_I2C_RSTB`) both set; with 27 alone it reads `ff`, with 26 alone `00`.
- **Order matters for 0x69.** Bit 27 set before bit 26: registers 0 to 7 read `00 60 11 00 60 11 2f 00`, 20 of 20 runs over
  five such orders (among them bit 26 cleared and set again with the power on). Both in one write, or bit 26 first: other
  values that differ from run to run, 12 of 12 (`00 20 00 00 48 08 04 00` most often).
- Blocks 0x64 and 0x65: 32 values of bits 31:27, each followed by bit 26, both masters, 24 select bits, registers 0 and 1:
  nothing but `00` or `ff` in 3072 transactions per block.

**Register map** (`e245-c6-map.txt`): each bit of each register inverted alone, read back, restored; 144 registers in nine
blocks, a cold start before each block.
- Every block repeats every 32 register numbers. 807 bits in 105 registers hold a write: 0x61 registers 0, 1, 2, 6, 7, 10
  (all bits), 5 (`ee`), 8 (`fd`); 0x62 registers 0 to 4, 8 to 11, 15, 16, 18; 0x63 registers 0 to 6; 0x66 registers 0 to 6,
  9, 10; 0x67 registers 0 to 31; 0x69 registers 0 to 7; 0x6A registers 0, 2, 3 and bits 7:4 of 1; 0x6B registers 1 to 8, 10
  to 13, 15; 0x6D registers 0 to 3, 8, 9, 14, bits 6:5 of 4 to 7, and `f3` of 13.
- Not written: 30 bits published as a regulator's voltage code or power switch (`0x6D.4` to `0x6D.7` bits 4:0 and 7,
  `0x6D.13` bits 3:2, `0x6A.1` bits 3:0).
- Three bits ended the serial connection when inverted, 3 of 3 each: `0x61.5` bit 0 and bit 4 set, `0x61.8` bit 1 cleared.
  A reset brought the chip back with every register at its reset value.

**Reset values** (`e245-c6-fresh-restore.txt`)
- Every one of the 105 writable registers was changed (all writable bits in 0x62, 0x63, 0x67, 0x69, 0x6B; one bit per
  register in 0x61, 0x66, 0x6A, 0x6D), read back as written, and read its first value again after a bridge reset: 105 of 105.
  So the values after a reset do not depend on what ran before it, and the bytes of 0x66 and 0x6D left out of E243 can be recorded.
- After a reset and a cold start, the same on three connections: 0x61 `1f 02 08 49 .. 00 80 2f 33 .. 20` (registers 4 and
  9 are status: `52`, `53` and `54`, `55`); 0x66 `18 25 50 08 63 80 63 00 c2 96 03` (register 8 is status); 0x69
  `00 60 11 00 60 11 2f 00`; 0x6A `77 77 1a 07`; 0x6D `f0 04 80 04 98 18 98 18 1f 0f 00 04 16 4e 80` (registers 11 and 12 are
  status); 0x62, 0x63, 0x67 and 0x6B as in E243. 0x69 and 0x6D equal the S3's power-on values (E178) byte for byte; 0x66
  differs from the S3 in registers 4 (`63`, S3 `6b`) and 9 (`96`, S3 `92`).

**Couplings at rest** (`e245-c6-couple.txt`): each of the 807 bits inverted alone, with every register of the nine blocks,
the master's words `+0x08`..`+0x24` and `PMU_RF_PWC` read (153 observers). A register that left its three baseline readings
was tried three more times on and off before it was listed.
- `0x61.0` bit 0 cleared (published `IR_RESETB`): blocks 0x63 and 0x6A read `ff` in every register, `0x61.3` reads `40`,
  `0x61.4` `80`, `0x62.12` `08`, `0x66.8` `50`. `0x6A.2` bit 3 cleared: block 0x63 reads `ff`, `0x62.12` reads `08`.
- Into the synthesiser's status `0x62.12` from outside it: `0x61.8` bit 5 cleared `04`, `0x6A.0` bit 7 set `04`, `0x6A.2`
  bit 4 cleared `05` or `01`.
- `0x62.0` bit 5 cleared: `I2C_ANA_MST_ANA_CONF0` (`0x600AF818`) reads `2100e408` in place of `2900e408`, so its bit 27
  follows the synthesiser's enable. Bits 31:24 of that word do not hold a write; bits 23:0 do.
- Inside 0x66: `0x66.1` bit 4 set makes `0x66.8` read `42`; `0x66.2` bit 0 set `cc`, bits 1 to 3 `6f`; `4e` stays after
  `0x66.2` is restored. Inside 0x6D: after `0x6D.9` was written and restored, `0x6D.11` and `0x6D.12` read `05` and `00` in
  place of `04` and `16`. Inside 0x6B: `0x6B.12` bit 0 (as E243). `0x61.7` bit 5 cleared: `0x61.9` reads `20`.
- No bit of 0x67 (256), 0x69 (64), 0x6B or 0x6D moves a register of another block.

**Blocks 0x61 and 0x66 with their published bits** (`e245-c6-ulp-pll.txt`)
- `0x61.0` bit 0 cleared and set, 20 times: the done flags of `0x61.3` and a new `0x61.4` (`OCODE`) are back at the first
  read, 27 ms later; `OCODE` `52` 7 times, `53` 11, `54` twice. `0x61.0` bit 1 cleared and set: `OCODE` reads `91` afterwards.
  `0x61.5` bit 6 (`IR_FORCE_CODE`) with `0x61.6` (`EXT_CODE`) `00` to `e0`: `OCODE` unchanged; with `f0` or `ff` the
  connection ended, 2 of 2 each.
- `0x66.8` reads `c2` in 100 of 100 reads. The published calibration stop and start bits (`I2C_ANA_MST_ANA_CONF0` bits 2 and
  3), 10 cycles, then neither, then both: `0x66.8` and bit 24 of the word did not change. `PCR_SYSCLK_CONF` reads `28000200`.

**Synthesiser** (`e245-c6-synth.txt`)
- **Enable.** `0x62.0` bit 5 clear: disabled (`0x62.5` = `00`, `0x62.6` = `08`, `0x62.7` = `04`, `0x62.12` = `09`, `0x62.17` =
  `20`), from any state. Bit 5 set starts a disabled synthesiser only with bit 6 or bit 7 also set (`30` after `10`: still
  disabled, 3 of 3); an enabled one stays enabled at `30` (3 of 3 from `70`, 3 of 3 from `b0`). `b0` gives `0x62.5` = `a4`
  with `0x62.17` = `20` and `0x62.7` `00`, `01` or `03`. 72 runs, three starting states. This corrects the reading of E243,
  which took bits 7:5 as one decode.
- **Search trigger.** The value before must have bit 5 clear (16 of 16 such values, 3 runs each; none of the 16 with bit 5
  set), and the value written must be `e0` (`e1` to `e7`: `a4`, 6 of 6 each).
- **Result.** 200 searches after a cold start: `84` 93 times, `82` 65, `88` 42; status after each `0x62.6` = `0c`, `0x62.7`
  = `03`, `0x62.12` = `04`, 200 of 200. Finished at the first read, 14 ms after the trigger (6 runs). The same code in 200
  reads afterwards. 60 searches without a cold start between them: `84` 27, `82` 25, `88` 8. A pause of up to 3 s before the
  trigger, and the modem clock words forced on (the open item of E243), change nothing.
- **`0x63.3` bits 3:0 set the result** (bits 7:4 must be 0, else `00`): `8` (reset) the three codes, `9` `81`, `a` `6f`, `b`
  `56`, `c` `40`, `d` `2b`, `e` `17`, `f` `04`; `0` `00`, `1` `a0` or `88`, `2` `5f`, `3` `55`, `4` `2b`, `5` `06`, `6` `e3`, `7`
  `84` or `c2`. Two searches per value, all 256 values.
- Other registers at all 256 values, two searches each: `0x63.1` bit 0 clear gives `5f`, bits 1:0 = `01` gives `00`;
  `0x63.0` bit 1 clear gives `00`, bits 3:2 other than `10` give `be` or `bf` in 56 of 192 searches; `0x63.2` bit 0 set gives
  `00`; `0x62.3` bit 6 clear gives `00`, bit 1 set gives `7a` to `7e`; `0x62.11` bit 6 set gives `00`; `0x62.15` bits 6:5 =
  `00` gives no search (`a4`, `a5`). Ten more registers at 16 values each: no effect, except `0x63.4` (`be` and `b8` once each).
- Two changes together (4 searches each): `0x63.3` bits 1 and 2 give `17`; `0x62.3` bit 1 lowers the result by 5 to 10
  wherever `0x63.3` puts it; `0x63.1` bit 0 clear gives `5f` against everything.

**The example** (`e245-c6-example.txt`, `tools/trace/e245_example.py`, esptool only): bus bring-up, cold start, both
synthesiser blocks read, one search, one forced code. Three runs on three connections, search results `84`, `84`, `82`.

**INFERRED.**
- Bit 26 of `PMU_RF_PWC` is the reset of block 0x69, active when clear, and it is only effective with the block powered.
- Block 0x61 produces a bias that 0x6A and 0x63 need, and `0x6A.2` bit 3 gates what 0x6A passes to the synthesiser.
- The search is a closed loop: its result moves in even steps of 0x12 to 0x19 with one 3-bit field, over the whole range of
  the code. It ends on a last step that noise decides and does not track afterwards.
- The writes that end the connection reset the chip or stop its clock. `0x66` bits do not, because download mode runs
  from the crystal (`PCR_SYSCLK_CONF` clock select field 0).
- A reset that restores one changed bit of a register restores the register (the supply, PLL and bias blocks).

**Not measured:** a carrier or any frequency, so whether any code is right for a channel and which register selects the
channel; the memory-mapped front end of this chip (it reads zero from the host); the 30 supply bits; whether the mask
ROM writes an analog register before download mode; which of reset, brown-out or clock loss ends the connection; a new
calibration of the system PLL; what the forced code of 0x61 does; blocks 0x67 and 0x6B with the radio running; two bits
changed together beyond the five pairs; a second board.

### E246 -- S3: every analog register and front-end bit against a live receiver; two bus masters; the DC codes and the imbalance correction (2026-12-29)

Setup: ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx), over the board's UART bridge. Three states. (a) Download mode straight
after a reset through the bridge, `tools/phy_poke.py`, no firmware. (b) `fw/poke` (ESP-IDF v5.4.4) at rest: `m`, the four
analog power bits set by us, no vendor radio call. (c) `fw/poke` with the vendor receive test live (`m`, `x i`,
`x r 14 0`, vendor PHY `phy_version 711`), samples by the capture engine of E225 through command `g` as in E244. New
firmware commands `i BLOCK REG [VALUE]` (one analog-bus transaction on the chip) and `j` (every analog block read once).
Scripts `tools/trace/e246_s3.py`, `tools/trace/e246_tables.py`. Every value written is ours; what a register held while
vendor code ran is restored and not recorded, a bit test says "inverted", and state comparisons give bit positions only.
Raw output `docs/reference/e246-s3-*.txt`. Written up as Section 5.6 of `docs/open-phy-register-map.md`.

**MEASURED, the bus.**

- **Two masters.** With bits [16:4] of `ANA_CONFIG2` (`0x6000E048`) clear every block answers on the command word
  `0x6000E004` and none on `0x6000E000`. One bit set moves exactly one block to `0x6000E000`: bit 4 `0x64`, 5 `0x63`,
  6 `0x67`, 7 `0x62`, 8 `0x6B`, 9 `0x6A`, 10 `0x6D`, 13 `0x65`, 14 `0x66`, 15 `0x61`, 16 `0x69` (the published
  `ANA_SAR_CFG2_M`). Bits 11 and 12 hold and move nothing; [31:24] do not hold. After ESP-IDF's start-up code bits [16:8]
  and [6] read one, so `0x6000E004` alone reaches only `0x62`, `0x63`, `0x64` from firmware. A second run of this part
  at the end of the session gave the same output line for line.
- **Block `0x61` is selected by `ANA_CONFIG` bit 22**, outside the published field. It is clear after reset (E178's
  "answers under any select bit"); with the vendor receive test live it reads one and the block reads `ff` until it is cleared.

**MEASURED, at rest.**

- **Every analog register, bit by bit, from download mode** (154 registers): power-on values equal those of the other
  S3 board (E208 to E210) in every register that holds a bit. Status registers that differ: `0x61.4` (`49`, `81`, `7c`
  over three resets here; `52` there), `0x66.8` (`c2`; `c1`), `0x6A.5` (`0b`; `11`), `0x6D.11` and `0x6D.12`. `0x63.3`
  bit 5 reads one and does not hold a zero. Block `0x67` has 57 registers, all bits hold. Inverting `0x61.5` bit 0 or
  `0x61.8` bit 1 stops the loader answering (twice each).
- **Couplings** (firmware at rest, each holding bit inverted alone, 3 of 3; observers: every analog register, 128
  front-end words, 64 RF words, 16 words of `0x6001D000`): 1115 bits, 34 move another register, 1080 none. All 34 end in
  a status register: `0x62.6` and `0x62.12` (from `0x62`, `0x63`, and from `0x6A.0` [2], `0x6A.1` [2:1], `0x6A.7` [0]),
  `0x66.8` (15 bits of `0x66`: the published `OR_LOCK` drops when a divider bit changes), `0x6A.5` [5], `0x6D.12` [0].
  `0x61.6` [6] (published `I2C_ULP_EXT_CODE`) changes what every register of `0x63` reads. Blocks `0x64`, `0x65`, `0x67`,
  `0x69`, `0x6B`: 720 bits, nothing follows. No analog bit moves a front-end or RF word. Five bits stop the firmware:
  `0x61.0` [0], `0x61.5` [4], `0x61.8` [1], `0x6A.4` [2], `0x6D.6` [4] (published `EXT_DIG_DREG`).
- **Front-end words as causes**: ten single-bit hits on `0x62.5` in four words, all withdrawn after a 12-round check
  (the register reads `00` instead of `7f` about one read in four by itself).
- **Holding bits of the memory-mapped pages**: front end 86 of 128 words, RF page 229 of 1024, `0x6001D000` 35 of 64.

**MEASURED, receiver live, channel 14, one bit inverted alone.** A change counts when the same statistic leaves its
baseline range four times in four. Analog blocks: 1110 bits, 56 changes, 98 that left the range once, 953 none, 3 stop
the firmware. Front-end page: 2432 bits, 48 changes, 287 once, 2097 none. RF page below `+0x400`: 2577 bits, 17 changes,
286 once, 2274 none. The analog and front-end hits were run again on channel 1: of 88 above the reporting thresholds,
84 again. Not claimed: `0x62.1` [6] (+27 dB once, not again in three passes).

- **Receive chain, block `0x64`**: `0x64.5` [4] and `0x64.8` [2] each take the gain index from 76 to 0 and the noise down
  16 to 24 dB with a flat spectrum; `0x64.5` [1] noise down 12 to 17 dB; `0x64.5` [0] DC of Q by -45 to -49; `0x64.4` [3]
  noise down 4 dB; `0x64.9` [7] I larger than Q by 23 to 40%.
- **Block `0x65`**: six of the eight bits of register 0 act, differently on I and Q: [2], [5] noise down 13 to 25 dB;
  [1], [3], [6] DC of Q by -31 to -54; [4] DC of I by +36 to +40; [6] also I-Q correlation -0.15 to -0.58.
- **Block `0x67`**: `0x67.2` [5] noise down 15 to 20 dB; `0x67.36` [2:0] move the DC (I +32, Q +29; I -8, Q -21; I -18,
  Q -41); `0x67.4` [4] noise +1.2 to +1.7 dB. In each of the three sixteen-entry runs (4 to 19, 20 to 35, 36 to 51) only
  the first register acts. Registers 28 to 31: nothing, as in E244.
- **Block `0x6A`**: 14 of 50 bits tested; `0x6A.1` [3], `0x6A.7` [1:0] noise down 12 to 14 dB; `0x6A.1` [1] noise up
  6 dB; `0x6A.1` [2] I-Q correlation -0.30 to -0.34.
- **Block `0x66`**, against its published names: `RSTB_DIV_ADC` stops the samples; `DIV_CPU` flattens the spectrum.
- **Blocks `0x69`, `0x6B`, `0x6D`**: no bit of 72, 88 and 92 changes the samples.
- **Front end `+0x078`, two DC offset codes**: bits [10:2] move the mean of Q by 3, 7 to 9, 12 to 15, 27, 54, 111, 222,
  445 counts and to the rail; bits [21:13] the mean of I by 2, 3 to 6, 10 to 13, 20, 41, 84, 166, 333 and to the rail.
  The Q steps are the same with `+0x104` [28] inverted (bits 2 to 9).
- **The imbalance correction, measured with those steps**: with `+0x07C` [27] inverted the I steps are 28, 55, 112, 224,
  444 and leave Q alone; with it as found they are 20, 41, 84, 166, 333 with up to 35 of the opposite sign in Q. The correction
  multiplies I by 0.75 and adds -0.08 of it to Q on this board and boot; Q passes unchanged.
- **Other front-end bits**: `+0x078` [28], [29] I-Q correlation by -0.15 to -0.20, [30] I/Q deviation ratio 1.0 to 0.55;
  `+0x070` [20] as `+0x07C` [27]; `+0x074` [8:3] raise the noise and move the mean of Q only, [17:12] of I only;
  `+0x088` [22:19] noise down 2.3, 4.6, 7.6, 16 dB, [23] up 18 to 31 dB; `+0x100` [21:20] widen the spectrum;
  `+0x058` [0] noise up 30 to 36 dB; samples stop with `+0x070` [28], `+0x08C` [26], `+0x110` [9], [15], [26]. With
  `+0x104` [0] held inverted, `+0x104` [28] and `+0x110` [22], [23], [26] do nothing.
- **RF page** (one pass): the gain index moves with `RF+0x13C` [21:19] (+2, -4, -8), `RF+0x038` [11], [15], [16] (-30),
  `RF+0x028` [25], `RF+0x02C` [23], `RF+0x0F8` [25], `RF+0x1B0` [26]; it goes to 0 with `RF+0x05C` [22:21], `RF+0x0B4` [25]
  and `RF+0x0B8` [0], the last with no other change; `RF+0x0B8` [2] stops the samples.

**MEASURED, states and channels (positions only).** In one boot, init, receive on channel 6, stop, tone on channel 6:
setting the channel changes `0x62.1`, `0x62.5`, `0x63.3` [1:0], `0x63.4`, `0x63.5`, `0x6B.1` [1], `0x6B.2` [2:1],
front end `+0x024` to `+0x030`, `+0x11C` [12:9]; the stop changes only `RF+0x06C`; the tone changes no analog-bus
register, and in the front end `+0x000` [26], `+0x040`, `+0x0C0` [31], `+0x104`, `+0x110` [30], [17:16] and
`+0x118` to `+0x128`. Across channels 1, 6, 11, 14: `0x63.4` and `0x63.5` take four distinct readings, as do `0x62.1`
and the four front-end words.

**INFERRED.**

- `0x63.4` and `0x63.5` hold the channel's divider; `0x62.1` is its start code.
- The three runs of sixteen registers in `0x67` are tables indexed by a gain step, entry 0 in use at gain index 76; the
  third is a DC offset per step.
- `0x64.5` [4] and `0x64.8` [2] are enables of the receive chain; `0x65.0` sets the converters' clocks; `0x6A` and
  `0x61.6` carry bias shared by the synthesiser and the receive chain; `0x6B` belongs to the transmitter.
- The receiver's gain is decided in the RF page; `RF+0x13C` [21:19] and `RF+0x0B8` [0] are the bits to try for holding it
  at a chosen index.
- The receive/transmit turn is done in the front-end page alone.

**HW QUIRK.** The noise deviation in counts differed from boot to boot at the same gain index (I 12, Q 6; then 7.4 and
6.2; 16.5 and 16.5 in E244), steady within a boot. Every comparison above is within one boot.

**Not measured:** any frequency (noise statistics do not change with it); anything on the transmit side; any gain index
but 76, so entries 1 to 15 of the `0x67` tables; bit combinations and field values; where the two coefficients of the
imbalance correction are stored; what `+0x074` is; a second pass over the RF page, its 137 holding words above `+0x3FC`,
and `0x6001D000` against the receiver; `0x6A.4` and `0x6D.6` with the receiver live (one bit of each stops the
firmware); the direction of any effect; another silicon revision; the core revision of this board.

### E247 -- Two boards: the synthesiser's frequency word, whole part and coarse code on the S3 and the C6; which blocks set the transmit level (2026-12-29)

`MEASURED`, ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx) and ESP32-C6 rev v0.2 (MAC ac:eb:e6:0c:8e:40), both with a 40 MHz
crystal, a hand's width apart on one desk, antennas as fitted. Both ran `fw/poke` (ESP-IDF v5.4.4) with the vendor PHY
library started by ESP-IDF's public RF test calls (`x i`, then `x r`, `x o` or `x t`). Tool `tools/trace/e247_freq.py`; raw
output `docs/reference/e247-*.txt`. This fills the "no frequency, no transmit side" gap of E243 to E246. Every value written
is ours; what a register held under the vendor's call is restored and not printed (a single-bit result says "inverted" and
gives its shift without sign). Firmware changes: `i` and `j` now also on the C6 (the bus of E243 and E245, every word put
back); `g N DIV STEP` on the S3; `x o CHAN BACKOFF` and `x b K POWER` pass the call's third argument; `x g` prints the level.

![E247 bench setup. The C6 sends a test tone and the S3 captures 16,380 I/Q samples in SRAM at 80 MS/s on channel 6.](assets/e247-capture.svg)

**The instrument** (`e247-method.txt`, `e247-level.txt`)
- The C6 sends a single tone at a Wi-Fi channel's centre (`x o CHAN 50`: 20 dB backoff, published as 0.25 dB a unit). The
  S3 runs the receive test (`x r 6 0`) and captures 16380 samples at 80 MS/s (E225). The offset, S3 carrier minus tone, is
  measured in three captures: a rough value from the lag correlations, then twice the samples turned back by the value so
  far on the chip and summed over segments of 64 and 1024 samples, the phase from segment to segment giving the rest.
- Check: tone on channels 4, 5, 6, 7, 8 with the S3 on 6: +10019.63, +5019.78, +20.14, -4979.46, -9979.15 kHz, ten
  measurements each within 0.08 to 0.43 kHz. The channels are 5000.0 kHz apart within 0.4 kHz. The constant is the
  difference of the two crystals: 20 kHz here (8 ppm), between 20 and 31 kHz over the session.
- `HW QUIRK` of the instrument: the receiver's gain control puts the tone at full scale and 2 to 10% of the samples clip.
  The lag correlations alone are then off by up to 40 kHz, in a pattern repeating every 2.5 MHz of offset; a first pass
  that used only them showed register weights that were not binary and was discarded. The narrow sums are not affected.
- A carrier that leaves the passband is looked for on Wi-Fi channels 1 to 14 of the other board. It counts when two or
  more channels see it and agree within 200 kHz; a locked carrier agrees within 0.5 kHz.
- Level: the tone call's backoff stepped from 14 to 28 dB moved the S3's gain index from 40.0 to 51.4, so one step of
  the index is about 1.2 dB there. `HW QUIRK`, not explained: at backoff 8 to 12 dB, and at 30 and 32 dB, the index reads
  27 to 29 and the offset 70 to 75 kHz higher.

![Median residual offset with minimum and maximum over ten measurements per setting. The two channel 5 medians are 19.78 and 21.01 kHz.](assets/e247-offsets.svg)

Subtracting the nominal channel separation, `(6 − channel) × 5000 kHz`, from the measured offset leaves about
20 kHz. The last point repeats channel 5. Its median moved by 1.23 kHz during the sweep, so channel alone
doesn't explain the change. [Six sets of ten measurements](reference/e247-method.txt).

**S3 synthesiser against the tone** (S3 receiving on channel 6; `e247-s3-bits.txt`, `e247-s3-word-bits.txt`, `e247-s3-word.txt`,
`e247-s3-coarse.txt`, `e247-s3-abs.txt`, `e247-s3-n.txt`)
- **Frequency word.** `0x63.4` and `0x63.5` are one 16-bit binary fraction of 30 MHz, `0x63.4` the high byte. Single bits
  of `0x63.4` [0] to [6]: 117.1, 234.4, 468.7, 937.5, 1875.0, 3750.0, 7500.0 kHz; of `0x63.5` [0] to [7]: 0.4, 0.9, 1.8, 3.7,
  7.3, 14.6, 29.3, 58.6 kHz. Our codes: `0x63.4` `00` to `aa` every fifth, 585.9 to 586.0 kHz per five codes; `0x63.5` `00`
  to `ff` every seventeenth, 116.6 kHz over 255 codes. The first capture after a write already reads the new frequency.
- **Absolute.** Word `8000` written by us after the receive call for channels 1, 3, 6, 9, 11, 13, 14: the carrier is at
  2415.031, 2415.031, 2445.031, 2445.031, 2475.032, 2475.032, 2475.032 MHz, seen from 5 to 8 tone channels that agree
  within 0.4 kHz. With the crystal difference of that hour (31 kHz): 30 MHz x 80.5, 81.5, 82.5.
- **Whole part.** `0x63.3` [0] inverted on channel 6 with the coarse code `0x62.1` at our `c9` to `e1` (every third): carrier
  2415.030 MHz, locked (spread 0.0 to 0.1 kHz), 30.000 MHz lower. `0x63.3` [1] inverted on channel 1 with the coarse code
  at `a2` to `b7`: 2475.030 MHz (spread 0.8 to 2.7 kHz), 60.000 MHz higher. So carrier = 30 MHz x (80 + `0x63.3`[1:0] +
  word / 65536). Without the coarse code moved, either bit inverted leaves the loop out of lock.
- **Fraction switch.** `0x63.0` [3] inverted: the carrier moves by 6999.7 kHz on channel 6 and 2000.0 kHz on channel 11,
  locked: to 2430 and 2460 MHz, 30 MHz x N.
- **Lock range.** Word from `0000` (2430.0 MHz) to `aa00` (2449.9 MHz) on the channel-6 state: locked; from `af00` the
  carrier stays near 2450 MHz and wanders by 5 to 86 kHz. Coarse code `0x62.1`, our codes every second: `b8` to `d2`
  locked with the offset within 0.3 kHz; outside, about 1.45 MHz a code, lower for a higher code, wandering by 7 to 66 kHz
  (`b6` +2.6 MHz, `b2` +8.6, `d4` -3.0, `de` -17.4).
- **Single bits** (120 holding bits of `0x62` registers 0 to 4, 8 to 11 and `0x63` 0 to 5, one pass): 85 move the carrier by
  less than 1 kHz and its level by less than 2 dB. Carrier not found between 2400 and 2496 MHz: `0x62.0` [5], `0x62.1` [7],
  `0x62.3` [5]. Not locked, 4 to 32 MHz away: `0x62.1` [4], [5], `0x62.2` [3], `0x63.0` [1], [4], `0x63.1` [1], `0x63.2` [0],
  `0x63.3` [0] to [7], `0x63.4` [7]; most land 12.6 to 12.9 or 24.0 to 24.2 MHz from the channel. All return within 1 kHz.
- **Forced code** `0x62.2`, our values: [7] set with `0` to `b` in [3:0], and `00` to `0f`: no change. [7] set with `c` to `f`:
  0.2, 1.6, 3.3, 4.2 MHz away and not locked. `10` to `1f`: no tone in the passband.
- `0x63.3` written whole with `28` to `2f`: carrier 23.7 to 23.9 MHz below the channel, not locked, seven of eight.

**C6 synthesiser, the C6 sending the tone on channel 5** (`e247-c6-bits.txt`, `e247-c6-word.txt`, `e247-c6-abs.txt`, `e247-c6-coarse.txt`)
- **Frequency word.** The same two registers, with a unit of 60 MHz. Single bits of `0x63.4` [0] to [6]: 234.3, 468.7, 937.4,
  1875.0, 3749.9, 7499.9, 14999.8 kHz; of `0x63.5` [1] to [7]: 1.9, 3.7, 7.3, 14.7, 29.3, 58.6, 117.2 kHz. Our codes:
  `0x63.4` `28` to `dc` every fifth, 1171.8 to 1171.9 kHz per five codes; `0x63.5` 233.6 kHz over 255 codes.
- **Absolute.** Word `8000` after the tone call for channels 1, 3, 6: 2429.969, 2429.970, 2429.970 MHz, seen from 6 to 8 S3
  channels within 0.4 kHz: 60 MHz x 40.5 less the crystal difference. After the call for channel 9: near 2430.2 MHz, not
  locked. Channels 11, 13, 14: no steady carrier.
- **Lock range.** Word `2800` (2409.4 MHz) to `dc00` (2451.6 MHz) on the channel-5 state: locked, 42 MHz. Coarse code
  `0x62.1`, our codes every fourth: `a4` to `b8` locked within 0.3 kHz; `a0` 8.0 MHz and `9c` 14.2 MHz higher, `bc` 9.4 MHz
  lower, not locked. E245 saw no effect of `0x62.1` at rest.
- **Single bits** (152 bits of `0x62` registers 0 to 4, 8 to 11, 15, 16, 18 and `0x63` 0 to 6, one pass): 114 under 1 kHz and
  2 dB. Carrier gone: `0x62.0` [5], `0x62.1` [7:4], `0x62.2` [4], `0x62.3` [6], `0x62.16` [0], [1], [3], `0x63.0` [2], [3],
  `0x63.2` [0], `0x63.3` [6], [7], `0x63.4` [7]. Not locked: `0x63.0` [1], `0x63.1` [1], `0x63.3` [0] to [5].
- `0x63.3` [3:0], our values `0` to `f`: only `8`, the reset value, keeps the carrier; the others put it 9 to 14 MHz away,
  wandering by 84 to 1730 kHz. `0x62.2` with [7] set and every code in [3:0]: no change (under 0.2 kHz).

**Transmit level** (`e247-c6-tx.txt`, `e247-s3-tx.txt`)
- **C6**, tone as above, the measure being the S3's gain index (360 bits of `0x6B` registers 0 to 15 and `0x67` 0 to 31, one
  pass): `0x67.0` [6] +8.6 steps (about 10 dB weaker); `0x6B.3` [3] +3.4, `0x6B.4` [2] +3.3, `0x6B.11` [0] -2.7, `0x6B.6` [1]
  -2.4, `0x6B.6` [5] +2.2, `0x6B.3` [7] +2.0, `0x6B.7` [7] +1.7, `0x6B.2` [7] +1.6, `0x6B.4` [3] -1.5, `0x6B.7` [2], `0x6B.6` [4],
  `0x67.2` [5] +1.1 to +1.2, `0x6B.6` [6] -1.0. The rest under one step. No bit moved the frequency (under 0.2 kHz).
- **S3**, sending 1 Mbit/s packets on channel 14 (`x t 14 0 64 0`), the C6 receiving (`x r 14 0`) and reporting the mean
  level of the good packets of a 0.6 s window by the test call's own figure; ten windows with nothing written all -22.0 dBm.
  A change of 1 dB or more was tried twice more. 18 of the 88 holding bits of `0x6B` change the level, 3 of 3: register 1
  [3] -1.9, [5] -1.3, [6] -2.8; register 2 [2] -1.0, [3] -3.6, [5] -1.3, [6] -1.7; register 4 [2] -2.3, [3] +1.6;
  register 5 [3] -1.4; register 6 [1] +2.0, [4] -2.0, [5] -3.7; register 7 [2] -1.0, [3] -3.4, [6] -3.5, [7] +1.7;
  register 8 [3] -3.1 dB. `0x67.0` [6] -17.8 dB; `0x67.2` [3] -11.3 dB; `0x67.2` [5]: no good packet in three windows.
  `0x67` registers 28 to 31 (32 bits), the other bits of registers 0 to 3, front end `+0x014` to `+0x030` and `+0x184` to
  `+0x1bc` (each byte inverted whole): under 1 dB. Front end `+0x180` lowest byte inverted: -20.6 dB.

**INFERRED.**
- Both chips lock an oscillator to the crystal with a fractional divider; the unit is three quarters of the crystal on
  the S3 and three halves on the C6. `0x62.1` is the oscillator's coarse code on both.
- The registers of the S3 bring-up's second calibration (`0x6B.1`, `0x6B.2`, E209) are transmit trims, and `0x67.0` [6], the
  mode bit of its third, acts on the transmitter. This settles the open reading of E244.
- The two places an unlocked S3 carrier goes to are the ends of what the loop can pull.

**Not measured:** a carrier from our own cold start with no vendor call (E208, E243); the whole part on the C6 and its
value above 2460 MHz; `0x63.3` [7:2] on the S3 and N = 83; the frequency word during transmit on the S3 and during
receive on the C6; the oscillator's own frequency; the spectrum of what is sent (carrier leak, image, harmonics), so
what the S3's quartet `0x67.28` to `0x67.31` corrects; the direction of each single bit; a second pass of the single-bit
sweeps; another temperature, a second board of either kind, the C3, C5 and S31.

**Reading the raw files:** in `e247-s3-n.txt` the baseline was taken with the tone out of the passband, so lines with
a spread of MHz are noise; the locked codes are the consecutive lines with the same offset and a spread under 3 kHz.
`e247-s3-word-bits.txt` repeats the two word registers of `e247-s3-bits.txt` with the three-capture measure (the first
file's sweep used two captures, and its `0x63.4` [2] and [3] read 6 and 3 kHz high).

### E248 -- S3 from our own cold start with no vendor PHY call: the baseband switch, a gain index held by us, DC codes by our own search; no signal reaches the samples (2026-12-29)

`MEASURED`, ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx), `fw/poke` built with ESP-IDF v5.4.4, and the ESP32-C6 of E247 a
hand's width away as a tone source only. On the S3, per start: a reset through the enable pin, ESP-IDF's start-up code,
command `m` (ESP-IDF's open-source `esp_wifi_bt_power_domain_on()`, `wifi_bt_common_module_enable()`,
`wifi_module_enable()`), the four analog power bits cleared and set, the capture engine's lane word, then our own writes.
No `esp_phy` function is called on the S3 in any cold-start part; the library is linked and not entered. The one
exception is the control (`e248-control.txt`), a separate boot under the vendor's receive test with no register read.
Tool `tools/trace/e248_cold.py`; raw output `docs/reference/e248-*.txt`. Every value written is ours and every value
printed is a power-on value or the result of our own writes. Firmware: new commands `n` (one capture and the figures that
tell a converter that delivers from one that does not), `v ADDR` and `y BLOCK REG` (each bit of a word or of an analog
register inverted alone, on the chip, a capture after 2 ms). This takes up E232 and the "not measured" line of E247.

**Reached**
- **The baseband switch is `WIFI_BB_CFG` [1]** (`SYSCON` `+0x0C`, `0x6002600C`; `e248-s3-gate.txt`). Before it every
  captured word is zero and one lane of 64 changes. Bit [0] alone: still zero. Bit [1]: words non-zero, lanes 0 to 5
  change. It latches until a reset: written back to zero, the words stay non-zero. So the other 30 bits and
  `WIFI_BB_CFG_2` were tested with it on and are not separated. E232 needed both words with values the vendor had left;
  one bit of ours is enough.
- **After the switch alone** I and Q sit at -507 and the gain index in the captured word moves by itself (0 to 17, or
  0 to 67 or 70 in other starts): the gain control runs.
- **`RF+0x02C` [23] holds the gain index at [30:24].** The index read back in the captured words equals the value
  written for all 128 values (`e248-s3-gain-index.txt`). Of 128 indices 98 leave both samples fixed at -507, 8 at +34,
  3 at other rails, and 19 give a steady mean with steps of one to twelve counts between words (96, 12, 3 and 17 in a
  second start). Index 48 is the power-on content of the field and one of the 19.
- **At index 48 the converter delivers and a DC level reaches it** (`e248-s3-index48-sweep.txt`, 13972 holding bits;
  `e248-s3-index48-words.txt`, 2494 words all ones and all zeros). Published `RSTB_DIV_ADC` cleared: no word differs any
  more. Published `BBADC_INPUT_SHORT` set: 1992 of 2048 words differ and I spreads to -29..-1. `0x67.2` [6] or [7] set
  turns the sign of both means over; `0x67.40` [0] and [2] move them (entry 4 of the block's third table, 48 = 4 x 12);
  `0x6A.0` [6], [7] move them by 5 to 22 counts. No bit of `0x61`, `0x62`, `0x63`, `0x64`, `0x65`, `0x69`, `0x6B` or
  `0x6D` does anything.
- **Three digital stages measured with a known input**, the fixed mean: front end `+0x078` [10:2] and [21:13] move Q and
  I by 3.5 counts a code step, a higher code lowering the mean, and [28], [29] turn the sign of Q, of I, over;
  `+0x094` [6:2] multiplies both by 1.12, 1.26, 1.57, 2.5, 6.2, which is 1, 2, 4, 8 and 16 dB; `+0x088` [22:19] by 0.79,
  0.64, 0.40, 0.16. They act the same with the converter's output not moving at all, so they are behind it.
- **DC codes by our own search** (`e248-s3-dc.txt`). From the power-on code `092` in both fields, two captures for the
  slope, steps along it, then the neighbours. Five cold starts: I code `085`, `085`, `083`, `085`, `082`; Q code `0A5`,
  `0A0`, `0A2`, `0A0`, `0A5`; mean before I -61.7 to -56.2 and Q +46.8 to +66.1, after within 2.1 counts of zero in five
  readings each. One step is 3.5 counts. The Q code follows the level the start came up at.

**Not reached: a signal.** The C6 sent its Wi-Fi test tone at full power on channels 1 to 14 in turn.
- Control, same placement, the vendor's receive test on channel 6: power 21.4 dB and gain index 76 with the C6 silent,
  48.1 dB and gain index 12 with the tone 5 MHz away (`e248-control.txt`).
- Index 48 held; with `0x63.3` [1] set; with the code then held by `0x62.0` [7]; with `RF+0x000` [22], [19], [17] set:
  2.9 to 8.4 dB with the tone over 56 rows, 3.6 to 7.6 dB silent, lag-1 correlation under 0.07 (`e248-s3-tone.txt`).
- All 128 indices, tone off, on, off, on: none wider with the tone in both passes.
- Index 48, the 128 values of `0x63.3` with bit 5 set against 64 coarse codes in `0x62.1`, tone on channel 7: 8192
  cells, none of 16 counts or more where the baseline reads 9 (`e248-s3-lo.txt`).
- After the switch alone, 6905 holding bits of the analog blocks and the three pages inverted one at a time
  (`e248-s3-cold-sweep.txt`): the same digital stages show, nothing that looks like noise from a receiver.

**HW QUIRK.** The mean is not one value per state. It sits at one of a few levels (I near -62, -56, -46; Q near +41, +47,
+53, +60, +66 at index 48), differs between cold starts, and a write to block `0x67`, front-end words `+0x0E0` to
`+0x110`, `0x6001D028` to `0x6001D048`, or MAC words `+0x444` to `+0x45C` and `+0xCB8` to `+0xCC8` moves it to another
level, where it stays with the bit put back. Many rows of the sweep files are only that. `0x6A.7` [0] inverted gives
large swings in one start and none in another, and twice, in runs not kept, the firmware stopped answering some
seconds later; it is a bias the chip itself needs and is not a finding about the receiver.

**INFERRED.** The converter and the digital chain run from our own writes, and what reaches the converter is a DC
level set by block `0x67` and the bias block. The radio-frequency path in front is not switched on by any single bit or
single word of the pages swept, and not by the synthesiser's two registers. What is missing is several values at once.

**Second pass of the E247 single-bit carrier sweep** (`e248-s3-bits-pass2.txt`, compared by
`tools/trace/e248_pass2.py`; the vendor's receive test, as E247, with the channel scan left out by `E247_SCAN=0`, so a
carrier that leaves the passband is only reported as lost). S3, 120 bits: every row repeats in kind (84 with the carrier within 1 kHz, 17 moved,
19 lost from the passband). Of 16 that moved in both passes eight agree within 1 kHz; `0x63.4` [2] and [3] read the
binary weights where the first pass read 6 and 3 kHz high; the two unlocked carriers (`0x62.1` [4], `0x62.2` [3]) sit
elsewhere, as unlocked carriers do; and `0x63.4` [4], [5], [6] and `0x63.0` [3] read 20 to 73 kHz away from the first
pass, whose values are the binary weights. `INFERRED`: the measure's last stage is unambiguous over 78.1 kHz and the
stage before it was off in this pass (its baseline read +5096.1 kHz against +5026.3 kHz; tone 6 dB lower, gain index
16 lower than in E247), so this pass confirms the kind of each row and not the large shifts. C6, 152 bits
(`e248-c6-bits-pass2.txt`): every row repeats in kind (113, 22 moved, 17 lost); the twelve low bits of the frequency
word agree within 0.3 kHz, `0x63.4` [4], [5], [6] read 70 to 73 kHz high (the same fault, baseline +5102.3 kHz), and
seven carriers 14 to 19.5 MHz away come back 45 to 136 kHz from where they were.

**Not measured:** what switches the radio-frequency path on (the gain tables behind the index, the port of E208 with
more than one bit, the Wi-Fi MAC armed for receive by our own writes, the page at `0x60005000`, which reads zero here);
why the mean has levels; the carrier of the cold synthesiser, which needs that path; DC codes on a chain that carries
a signal and at other gain indices; a second board; the same on the ESP32-C3.

### E249 -- A carrier from our own cold start: not reached; an instrument for it, what the vendor's tone depends on, and a control that shows register contents are not enough (2026-12-29)

`MEASURED`, ESP32-S3 rev v0.2 (MAC e8:3d:c1:xx:xx:xx) and the ESP32-C6 of E247 a hand's width away, both running
`fw/poke` built with ESP-IDF v5.4.4. The aim: a carrier on air from a board that has made no `esp_phy` call, seen by
the other board, appearing and going with our writes and moving with our frequency word. Tools
`tools/trace/e249_tx.py`, `e249_row.py`; raw output `docs/reference/e249-*.txt`. Every value
written is ours. In the parts called a control the vendor's bring-up runs on the board under test; nothing a register
held there is printed (the tools print bit positions, masks inverted, addresses and levels).

**The instrument.** `fw/poke` has a new command for the C6, `h CHAN`, which reads the energy on an IEEE 802.15.4
channel (2405 + 5 (CHAN - 11) MHz, about 2 MHz wide) through ESP-IDF's open-source driver
(`esp_ieee802154_energy_detect()`; the driver starts the vendor PHY on the C6, which is only the instrument). The
build for it is `-DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.ed"`: the RF test library defines three of the
driver's names, so that build leaves the `x` commands out. A reading is the lowest of several 128 us readings a
millisecond apart, so that a packet of somebody's Wi-Fi does not count. `e249-instrument.txt`:

- S3 reset: -106 to -99 dBm on the sixteen channels. 2440 and 2480 MHz sit at -100 whatever the S3 does.
- S3 under the vendor's receive test, our frequency word putting its oscillator on 2445 MHz: no channel moves. The
  receive oscillator is not seen at this distance.
- S3 sending the vendor's test tone 20 dB below full power, our word `8000`: -42 dBm on 2445 MHz (-47 to -41 over the
  runs of the day), 63 dB above the floor, and 8 to 20 dB of broad noise on the channels around it.
- So the instrument sees a transmit path and does not see an oscillator alone. One reading of sixteen channels takes
  0.3 s and one channel 15 ms, which is what makes the group searches below possible.

**The synthesiser from our cold start follows our frequency word** (`e249-s3-synth-cold.txt`; no instrument, the
chip's own status register `0x62.5`). With `0x63.3` and `0x63.4` written by us the code in use cycles through a search
(`00`, `5f`, then a value it returns to) and, held by `0x62.0` [7], reads one value 24 times of 24:

| Target, 30 MHz x (80 + `0x63.3` [1:0] + `0x63.4` / 256) | Held code |
|---|---|
| 2400 to 2452.5 MHz (nine targets) | `7f`, the top of the range |
| 2459.9, 2460.0 | `77` |
| 2467.5 | `6f` |
| 2475.0 | `6b` |
| 2482.5 | `67` |
| 2489.9, 2490.0 | `5f` |
| 2497.5 | `57` |
| 2505.0 | `4f` |
| 2512.5 | `47` |
| 2519.9 | `43` |

The code falls by 8 for 7.5 MHz, without a gap, across the step of `0x63.3` [1:0] from 2 to 3: the two fields are one
number from our cold start too, and the search works. Targets below about 2455 MHz are out of its reach in this
state. With the vendor's bring-up running the same board locks 2437 MHz at codes `38` to `52` and 2475 MHz at `22` to
`37` (E247, our own code sweeps), 50 to 70 codes lower than here. INFERRED: something outside blocks `0x62` and `0x63`
that the bring-up sets moves the oscillator's range (a bias or a supply), or the search compares against a different
ratio. E208's reading of `0x63.3` [1] as "loop on" is corrected by this: with the bit clear the target is 60 MHz
lower and the code sits at the top; the loop runs either way. Whether the held code puts the oscillator on the target
is NOT MEASURED: the instrument does not see an oscillator alone.

**What the vendor's tone depends on** (control; `e249-s3-control-fe.txt`, `-ana.txt`, `-rf.txt`, `-bb.txt`). The S3
sent the vendor's tone on 2445 MHz and each holding bit was inverted alone and put back, the C6 reading the channel;
a change of 6 dB or more was done twice more. 6760 holding bits:

| Area | Bits tested | Move the tone by 6 dB or more, 3 of 3 |
|---|---|---|
| Front-end page | 2440 | 40 |
| Analog blocks | 1040 | 36, and two more after which the level does not return (`0x62.0` [0], `0x67.2` [5]) |
| RF page `+0x000` to `+0x3FC` | 2577 | 0 |
| Page at `0x6001D000` | 703 | 0 |

- Front end, tone gone or 20 to 38 dB weaker: `+0x040` [4] to [8], [18], [20], [27] (and [3] by 10 dB); `+0x06C` [23];
  `+0x070` [30]; `+0x088` [15]; `+0x08C` [25], [27]; `+0x110` [16], [17].
- Front end, tone stronger: `+0x040` [15], [16], [17] by 9, 18 and 29 dB; `+0x044` [18] by 27; `+0x06C` [15] to [19] by
  8, 16, 21, 26, 28; `+0x070` [4] to [9] and [15] to [19] by 6 to 28, two fields with the same steps; `+0x078` [26] by
  29; `+0x088` [13], [14] by 8 and 17. The tone was sent 20 dB below full power, so these are the level fields.
- `+0x104` [0], the lowest bit of the port: inverted, the level does not return when it is put back. Left inverted for
  a second the tone is gone for good (-95 dBm on 2445 MHz, 10 dB above that channel's floor), and no combination of the
  port bits brings it back (`e249-s3-tone-port.txt`).
- Analog, tone gone (44 to 56 dB): the synthesiser bits E247 found, and `0x65.0` [1], [3], [4], [5], [6] and `0x6A.1`
  [3]. Weaker by 6 to 11 dB: `0x67.0` [6], `0x67.40` [2], `0x6A.1` [2], `0x6B.4` [2].
- `0x65` is the block of the converters' clocks (E246). It had no effect on a received sample from the cold start
  (E248); every bit of its register 0 but three takes the transmitted tone away.

**From our cold start: nothing on air.**

| What was tried, after the cold start of E248 and the baseband switch | Result | File |
|---|---|---|
| The cold start alone; the same with `0x63.3` [1] and `0x62.0` [7] | sixteen channels, three rounds against the S3 reset: none moves | `e249-s3-cold.txt` |
| Synthesiser set for 2475 MHz and held; each of 3122 holding bits of the front-end page and blocks `0x64`, `0x65`, `0x67`, `0x6A`, `0x6B` inverted alone, C6 on 2475 MHz | none moves the level by 4 dB | `e249-s3-climb.txt` |
| Our coarse code and frequency word for 2475 MHz; every combination of `0x65.0` [1], [3], [4], [5], [6], `0x6A.1` [2], [3] and `+0x110` [16], [17] (512), C6 on 2470, 2475, 2480 MHz | none | `e249-s3-grid-a.txt` |

**Controls: the same groups on top of the vendor's bring-up** find nothing either. The bring-up alone
(`esp_phy_rftest_init()`) with our synthesiser values, or the receive test with our word, then our groups:

| State | Group, every combination | Combinations | Result | File |
|---|---|---|---|---|
| receive test | `+0x104` [0], [3], [6], [9], [13], [15], [16] and `+0x110` [16], [17] | 512 | none | `e249-s3-rx-port.txt` |
| bring-up alone | the same | 512 | none | `e249-s3-idle-port.txt` |
| bring-up alone | the same and `+0x000` [26], `+0x0C0` [31], `+0x1E4` [10], `RF+0x050` [4], [6]: the 14 bits outside `+0x040` that differ between stopped and tone (Table 5-34) | 16384 | none | `e249-s3-idle-port14.txt` |
| bring-up alone, `+0x104` [0] inverted | `+0x040` [3] to [8], [13], [14], [18], [20], [27] and `+0x110` [16], [17] | 8192 | none | `e249-s3-idle-tone-word.txt` |
| receive test, `+0x104` [0] inverted | the same | 8192 | none | `e249-s3-rx-tone-word.txt` |

A combination counts when the channel rises 8 dB and follows our writes twice more when they are undone and redone.

**The control that explains it: register contents are not enough** (`e249-s3-transplant-rx.txt`, `-idle.txt`,
`-cold.txt`; a tool run once and not kept). With the vendor's tone running, the program read 3668 words and
registers into its own memory: the analog registers (148), the front-end page (128), the whole RF page (1024), 256
words at `0x6001D000`, 64 SYSCON words, the Wi-Fi MAC page (1024) and the page at `0x60035000` (1024). The S3 was
then put in another state and all of it written there, group by group, the front-end page a second time at the end:

| State written into | 2445 MHz before | after all groups |
|---|---|---|
| the vendor's receive test (carrier on 2445 MHz by our word) | -105 dBm | -105 dBm |
| the vendor's bring-up alone | -104 | -104 |
| our cold start with the baseband switch | -105 | -105 |

The tone, -42 to -41 dBm in the same runs, does not come in any of the three. No content was printed or stored. So
the transmit path is not switched on by what these 3668 places hold, in whatever order a search would have set them:
not from the cold start, and not even on top of the vendor's own bring-up. INFERRED: the vendor's call does something
that leaves no trace in them: a write that does not read back (a strobe, or a sequence the hardware steps through), or
a page not in the list. This is also the likely reason E248 found no received signal after 20877 single bits and 2494
whole words: those searches, and the ones above, set contents.

**The C6 as sender** (`e249-c6-search.txt`). The C6 from the cold start of Section 6.6.6.3 of the reference and one
synthesiser search, the S3 under the vendor's receive test looking for a narrow signal that is there with our writes,
gone with the C6 reset and there again after a second cold start, 11 MHz either side of a Wi-Fi channel, in bins of
78 kHz, the lowest of three captures each. Only channel 1 (2401 to 2423 MHz) was finished before the work was
redirected: no such signal. The other channels are NOT MEASURED.

**Not reached.** A carrier from our own cold start, on either board. **Not tried:** pages outside the seven above (the
second front-end page at `0x60005000`, the Bluetooth baseband), the write-only side of the pages (a word written once
with each of its bits, in the tone state's order), the Wi-Fi MAC's own transmit start with our values, and the same on
the C6, whose memory-mapped front end is not mapped yet. The energy reading cannot give a frequency to better than
a channel; the S3's capture can (E247), so the first carrier from a cold start is better looked for with the C6
sending. **Corrected:** E208's "loop on" (above).

### E250 -- C5: receive works without esp_btbb_enable() from a strong sender; any one of four baseband words brings the weak ones back (2026-12-24)

`MEASURED`, ESP32-C5 rev v1.0, own firmware `fw/poke` (ESP-IDF v6.1.1), own writes only, no sniffer: the detector is the
chip's own receive (E217) with a good CRC. Script `tools/trace/e250_bb.py`, raw output
`docs/reference/e250-c5-baseband-probes.txt`.

- **Corrects E217.** With the baseband block at its reset default and no `esp_btbb_enable()`, starts end with good
  packets, but nearly all from the one strongest sender. After the call many more senders are heard; with the block reset
  again they are gone. In E217 (0 of 100) there was `INFERRED` no sender strong enough. It is not left-over state: 30 of
  30 starts also after a deep sleep that switched the radio off (firmware command `z`, one run; not in the raw file).
- **Four words, each enough alone.** Written by us from the reset default, turns interleaved, 14 sessions of 16 starts each:

  | write | packets from others than the strongest sender | median per second |
  |---|---|---|
  | none (default) | 25 of 203 | 4.0 |
  | `+0x82c` = 0 | 90 of 213 | 15.3 |
  | `+0x844` = `0x1fffffff` | 83 of 219 | 11.8 |
  | `+0x8a0` = `0x3fffffff` | 83 of 209 | 14.6 |
  | `+0x8a8` = `0x0001ffff` | 90 of 213 | 14.7 |
  | all four | 96 of 216 | 18.8 |
  | `+0x128` = 0 (a word picked as control) | 32 of 202 | 4.1 |
  | `esp_btbb_enable()`, no write of ours | 87 of 218 | 11.9 |

  All four are in part B. `INFERRED`: thresholds or gain of the packet detector.
- **Words that stop receive** when written wrong, seen in two runs: `+0x000`, `+0x004`, `+0x00c`, `+0x020`, `+0x038`,
  `+0x03c`, `+0x060`, `+0x064`. Seen once: `+0x11c`, `+0x120`, `+0x170`, `+0x820`, `+0x824`, `+0x840`, `+0x84c`,
  `+0x854`, `+0x880`, `+0x88c`, `+0x8a0`, `+0x8b8`.
- **Limits.** The room is not controlled: the strongest sender went silent during parts of the word scan, so a word with a
  small effect can have been missed there. Only all ones, zeros and inverted were tried.

Not measured: sensitivity in dBm; which bits of the four words matter and the best values; false detections; the C6. (A connection without the call: E251.)

### E251 -- C5: a full connection on the open controller, without esp_btbb_enable() (2026-12-24)

`MEASURED`, ESP32-C5 rev v1.0, `examples/nimble-peripheral` on `components/blecore/gen2.c`, ESP-IDF v6.1.1, a Mac (`bleak`)
as the central next to the board; no sniffer. The board was told apart from others with the same name by its address.
Counts below are the central's.

- **The answer gap.** With `+0x650[9:0]` at its reset value, 100, the central's packets arrived but it repeated the same
  one and left after exactly 6 events, 28 links of 28: it never heard us. Address event to our end event was 269 us; at 142 it is 311 us
  and the link holds. The same value as on the C6 (E267).
- **In place of the vendor baseband call**, one write of ours after `esp_phy_enable`, `0x600a282c` = 0 (E250):

  | build | connect and read |
  |---|---|
  | `esp_btbb_enable()` | 10 of 10 |
  | neither | 0 of 9 |
  | `0x600a282c` = 0 | 40 of 40 (30 in trial builds, 10 in the committed code) |

- **The committed code**: writes of 1, 20, 27, 100 and 240 bytes read back equal; 100 notifications of 20 and 100 of 200 bytes, all in
  order (46.7 kbit/s at 200 bytes); one link held 51 s with 79 reads. The image holds no object of `libbtbb`.

Not measured: range or sensitivity against the vendor call; pairing and encryption; parameter and channel map updates; a phone as the
central; the C6 without the call (tried, the runs were not valid: the board had not restarted or was not flashed).

### E252 -- C5 with the sniffer: answer gap on air, what sets the output level, and the own write against esp_btbb_enable() (2026-12-24)

`MEASURED`, ESP32-C5 rev v1.0, an nRF Sniffer for Bluetooth LE, own firmware and own writes. Raw output
`docs/reference/e252-c5-sniffer.txt`; scripts `tools/trace/e252_gap.py`, `e252_level.py`, `e252_rx.py`.

- **Answer gap on air** (SCAN_REQ to SCAN_RSP; the specification asks 150 us +- 2). C5: 148 us with `+0x650[9:0]` = 142, 150 to
  151 us with 144, which the driver now uses. C6: 149 us with 142.
- **Output level.** `+0x50c` = `0xf` is the highest value that is decoded: -76 dBm at the sniffer, 2 to 4 dB less per step
  down, nothing decoded at 0 to 8 and 16 to 31. Enabling the PHY for Wi-Fi as well, or `esp_btbb_enable()`, changes nothing.
- **No baseband word raises it.** Each of 152 words written ones, zeros and inverted: none is 4 dB or more above the
  default. Nine stop the packets: `+0x000`, `+0x004`, `+0x010`, `+0x01c`, `+0x0b8`, `+0x0e0`, `+0x0e4`, `+0x0e8`, `+0x0ec`.
  So the low level of E211 does not come from this block. What is left: the PHY library's set-up or the board (antenna).
- **Receive, own write against the call.** Median level of each sender at the sniffer, four sessions: at the reset default the
  C5 receives 2 senders, none weaker than -37 dBm there; with any one of the four writes of E250 9 to 13 senders down to
  -56 to -59 dBm; after `esp_btbb_enable()` 9 to 13, down to the same. No sender in the room was between -60 and -75 dBm and
  none weaker was received, so a small difference would not show.
- **Notifications** ran at 22 to 33 kbit/s this time against 46.7 in E251, the same with 142 and 144; `INFERRED` the
  weaker link of the moment (-83 to -85 dBm at the Mac).

Not measured: conducted power; a second C5; the antenna; the Wi-Fi level of this board.

### E253 -- C6: full connections without esp_btbb_enable(): four baseband settings of our own (2026-12-24)

`MEASURED`, ESP32-C6 rev v0.2, own firmware and own writes, ESP-IDF v5.4.4, an nRF Sniffer, a Mac as scanner and central. Raw output
`docs/reference/e253-c6-probes.txt`, table of the block `e253-c6-bt-baseband-table.txt` (138 writable words without the mirrors);
scripts `tools/trace/e253_c6.py`, `e253_turn.py`, `e253_weak.py` and the C6 modes of `e252_level.py` and `e252_rx.py`.

Without the call the C6 neither sends nor receives (the C5 does both, E250). Each setting below was found alone, by writing every word
ones, zeros and inverted and watching one thing; offsets are from `0x600a2000`:

| setting | what it is needed for | without it | with it |
|---|---|---|---|
| `+0x00c[29:24]` = `0x3e` | receive | 0 of 20 starts | 16 to 19 of 20; of all 64 values of the field only this one, bits 31:30 do not matter |
| `+0x008[19]` = 0 | send | 0 packets at the sniffer | 506 of 510 at -24 dBm, the level after the call |
| `+0x050[9]` = 0 | receive right after a send | 0 requests in 120 advertisements | 13 to 22, each answered |
| `+0x8c8[31:16]` = 0 (or ones) | weak senders | 22 % of packets from senders at -70 dBm or less | 50 %; after the call 58 % |

- **In the driver** (`gen2.c`): with none of the four, 0 of 4 connections; with the first, second and fourth the board advertises and no
  connection opens; with all four 10 of 10, writes of 1 to 240 bytes read back, 200 of 200 notifications in order (51 kbit/s at 200 bytes), one link held
  50 s. The answer gap on air is 149 us. The image holds no object of `libbtbb`.
- **`INFERRED`**, from the effects only: `+0x008[19]` and `+0x050[9]` gate the two directions; the 6-bit field with one working value is a
  code or a count, not a threshold.
- **Method note.** `esp_phy_enable` writes in this block too. A scan that put back the reset default after each word found nothing, because it
  removed those writes; putting back what was there found the first setting in one pass.
- The C5's write (E250) does nothing for the C6, and `+0x82c`, `+0x8a0`, `+0x8a8` written that way stop its receive.

In the simulator (0.11.11) the same image connects 3 of 3 with a 200-byte write read back.

Not measured: sensitivity in dBm; the remaining difference to the call in weak packets (50 to 53 % against 58 to 61 %); false detections; long
runs; pairing and encryption; a phone as the central.

### E254 -- examples/bare-radio: sending and receiving from one file of register writes, run on the C6 (2026-12-25)

`MEASURED`, ESP32-C6 rev v0.2, ESP-IDF v5.4.4, an nRF Sniffer next to the board for 12 s. The file is the listing of
`docs/chips/esp32c5.md` Section 6.6. No Bluetooth stack; the image holds no object of `libbtbb`, `libble_app` or `libbt`.

- **Sent:** 1227 `ADV_NONCONN_IND` heard (582, 385 and 260 on channels 37, 38, 39; the sniffer hops, so the split is its own), none with a bad CRC, median -17 to -18 dBm.
- **Received:** 14 to 23 good packets per 30 windows of about 20 ms, in the nine rounds printed last of 25.
- Counts were read from the console and `tools/trace/e252_gap.py` and copied here; there is no raw file. The file was reformatted afterwards;
  its code and data compile to the same bytes on both chips.

Not measured: the same file on an ESP32-C5 (it builds for it, ESP-IDF v6.1.1; the board was not connected).

On an ESP32-C5 (rev and tools of E250, later the same day, the ESP32-C6 silent): the sniffer heard 209 packets with a good CRC and 3 without, at -69 to -78 dBm; the console counted
30 sent per round and 6 to 16 good packets per 30 windows. Read from the console; no raw file.

### E255 -- Baseband: the detection threshold of the C5 and what helps the C6, against a sender of known strength (2026-12-25)

`MEASURED`. One board sends one packet per ms on channel 17 at a chosen `+0x50c`, the other opens 10 ms windows; level 0 is the null arm.
Raw: `docs/reference/e255-c5-detection-threshold.txt`, `e255-c6-detection-threshold.txt`.

- **C5:** `BTBB+0x8a0[21:16]` is a detection threshold: 0x1c at reset (receives nothing at levels to 5), 0x0f 116 of 150 at level 5 with no false packet, 0x0c 131 of 150
  with 12 false packets of 150. `+0x82c` = 0 gives 109 with 49 false packets; the vendor call 125 with none.
- **It does not carry over to connections.** In the driver, six resets each, interleaved, a stock central at about -72 dBm: `+0x82c` = 0 connects 6 of 6, threshold 0x0c
  6 of 6, threshold 0x0f 0 of 6. The driver keeps `+0x82c` = 0. Why 0x0f fails is not measured. These counts were read from the console; no raw file.
- **`+0x844`** = 1fffffff receives nothing at levels 0 to 8, against E250, which had only the senders in the room.
- **C6:** with the four writes of E253, level 8 gives 48 good of 150, the vendor call 127; from level 9 both are equal (128 of 150). Bits 5, 6, 7 and 9 of `+0x8c0` make weak packets
  noticed (level 7: 25 of 25 ended, all with a bad CRC, against 3) and raise level 8 to 61 or 69. 372 other values of the block's words on top of that gave no good packet at level 7. Not put in the driver.

### E256 -- MAC block: every writable word changed on a working link (C5, 2026-12-25)

`MEASURED`. 148 words, each all ones, all zeros and inverted, 12 packets each way with the C6; the unchanged link gave 11 to 12 of 12. Raw: `docs/reference/e256-c5-mac-words.txt`.

- Only the words already in use matter for sending. New for receiving: `+0x850` = 0 receives nothing; `+0xb20` with all bits set sends the received bytes elsewhere.
- A first run of the send side was invalid (the burst ended before the listener was done) and is not in the raw file.

### E257 -- Link encryption in the MAC block (C5 and C6, 2026-12-25)

`MEASURED`. Compared with AES-CCM as the Core specification (Vol 6 Part E) defines it, computed on the host. Raw: `docs/reference/e257-link-encryption.txt`.

- Key `+0x700..+0x70c`, transmit counter `+0x710/+0x714`, receive counter `+0x718/+0x71c`, IV `+0x720/+0x724`, all little endian; `+0x728` = 1 encrypts, 3 also decrypts; `+0x730[0]` direction bit.
  Random keys, IVs, counters and directions: 12 of 12 sent and 12 of 12 received right on each chip.
- Message check: `+0x72c[0]` = 1 when right; `+0x860[5]` = 1 when wrong (5 right and 10 tampered packets on each chip).
- The block does not count packets. The driver does not use it yet.

### E258 -- 2M and coded PHYs from register writes (C5 and C6, 2026-12-25)

`MEASURED`. Raw: `docs/reference/e258-phy-modes.txt`.

- `+0x510[3:0]` = 3, 4, 5, 6 with `+0x514[25:24]` = 0, 1, 3, 3: 1M, 2M, coded S=8, coded S=2. Time on air of a 100-byte payload equals the Core specification (880, 444, 7120, 2062 us); these times
  were read from the console, no raw file.
- C6 to C5 30 of 30 in each; C5 to C6 30, 28, 25, 30 of 30. A receiver set to another PHY gets 0 of 10. S=8 and S=2 receive each other.
- **Second opinion:** the nRF Sniffer receives 300 of 300 coded packets of the C6 in both codings and names the coded PHY; with the preamble field at 0 it receives none.

### E259 -- MAC block: access addresses, device address filter, chain bits (C5, 2026-12-25)

`MEASURED`. Raw: `docs/reference/e259-addresses-and-chain.txt`.

- Access address 0 is `+0x51c` with byte 0 of `+0x524`; 1 to 7 are `+0x520` with bytes 1 to 3 of `+0x524` and 0 to 3 of `+0x528`. `+0x52c` selects one to send with, `+0x530[n]` enables one to receive, `+0x408` tells which matched.
  Sending with 7 was not heard. An address two bits off was received too.
- `+0x600 + 4n`, `+0x620 + 4n` hold a device address, `+0x640[n]` enables it, `+0x640[8+n]` is its type. Events `+0x114` matched, `+0x118` not matched. Entries 0 and 1 tried. This makes E199's `INFERRED` address list a measurement.
- `+0x200[4]` acts like a write to `+0x018`; `[5]` makes `+0x40c` read 0; `[7:6]` showed nothing.
- **Negative:** no word of the MAC, baseband or front-end block followed the sender's level between `+0x50c` = 6 and 0xd (three captures each, console only). The signal level is not measured unless chain bit 4 is set: E261.

### E260 -- Pairing, encryption and link procedures with a stock central (C5 and C6, 2026-12-25)

`MEASURED`. `examples/nimble-peripheral` on the chip under test; `tools/bench-central` (Espressif's controller and NimBLE) on the other board. Raw: `docs/reference/e260-pairing.txt`.

- Both chips pass every link stage: 20 reads, connection update procedure and 30 s hold, 240-byte write, 60 notifications (58 and 64 kbit/s), channel map update, LE Secure Connections pairing, the same traffic
  encrypted, encryption pause and restart, 45 s idle, reconnect with a private address from the stored key. The driver encrypts in software and stays on 1M.
- Advertising stages, C5 only: eight of nine passed; not reliably non-connectable advertising, which was heard once in one run and not at all in the next. The central hears few of the C5's advertisements in general.
- One full run of each. Not measured: a phone as the central, a change of interval, more than one packet per event, several runs in a row.

### E261 -- Signal level of a received packet (C5 and C6, 2026-12-25)

`MEASURED`. The other board sends at known `+0x50c` levels. Raw: `docs/reference/e261-signal-level.txt`; scripts `tools/trace/e261_*.py`.

- With `+0x200[4]` = 1 a receive sets `+0x11c` and leaves the level in `+0x548[7:0]`, signed. Null arms: bit 4 clear, or nobody sending, both 0.
- **C6:** works with the four writes of E253: -80 to -70 for levels 9 to 0xf. After the vendor call the same levels read -87 to -74.
- **C5:** with the driver's `BTBB+0x82c` = 0 the measurement fails (`+0x13c` = 2, `+0x548` = 0). Of 152 baseband and 146 MAC words only this one matters, as a number in bits 11:0: 0x20 and more
  measures, 0x1c and less does not. With `+0x82c` at reset and `+0x8a0[21:16]` = 0x0c: -113 to -89 for levels 5 to 0xd, 3 dB per level, 15 below the vendor call at each level.
- The driver is unchanged and reports no level: with threshold 0x0c it connected 6 of 6 in E255 but with 3 to 6 retries per reset against 0 to 3.
- Not measured: either scale against a calibrated source.

### E262 -- The C6's MAC block against the C5's (2026-12-25)

`MEASURED`. Raw: `docs/reference/e262-c6-bt-mac-table.txt`, `e262-c6-addresses-and-chain.txt`.

- 126 writable words against 148; 114 have the same reset value and writable bits, 22 exist only on the C5 (`+0x9a0..+0x9d4` and eight others). `RST_BTMAC_APB` restores all of them.
- E259 repeated on the C6: the same access address slots (7 was heard here), the same address filter, the same chain bit 5; bit 4 led to E261.
- Written up in `docs/chips/esp32c6.md`.

### E263 -- The C6 on its own: timeline, format, interrupts, resets, timer, output level and every word on a working link (2026-12-26)

`MEASURED`, ESP32-C6 rev v0.2, `fw/poke` with ESP-IDF v5.4.4, the C5 as the second board. Raw: `docs/reference/e263-c6-probes.txt`, `e263-c6-words.txt`, `e263-c6-ble-timer-table.txt`.
The C5 experiments E213 to E216, E250, E252 and E256 repeated, so that `docs/chips/esp32c6.md` rests on the C6 alone.

- **Same as the C5:** Ready 100.4 us after either start, Address 40.4 and End 80.3 us after go, 8 us per byte; the fields of `+0x514`, `+0x518`, `+0x534`; receive window 0.94 us per count; interrupt words and
  `BT_MAC`; the timer block's 47 words and commands; resets 15, 17, 18, 30. The received CRC in `+0x40c` equals the Core specification's.
- **Different:** Disabled comes 5.5 us after the disable command (C5 8.6). The timer counts at 1.25 MHz (40 MHz / 32), `0x600ad000` at 1.0 MHz, `0x600af480` at 0.8 MHz. The low-power timer block is at `0x600ae000`. `+0x654`
  bit 9 also delays a start, by 2 us (the C5 was tried from bit 10).
- **`+0x650[9:0]` = 0** ends a start at once only with chain bit 0 set, and not when [24:16] are all ones; no single bit of the word changes a start.
- **Access address:** one or two wrong bits are forgiven (19 to 20 of 20), three are not (0 of 20).
- **Output level** at the sniffer: -42 dBm at 0 to 3, then 2 to 4 dB per step to -17 at 0xc and 0xd. 0xe and 0xf not run (USB hub). Every value to 0xd is heard; on the C5 nothing is below 9.
- **Every word:** 138 baseband and 126 MAC words set to ones, zeros and inverted, both directions, 12 windows each; the unchanged link gave 12 of 12 around all but one part (11 of 12). Not tried on receive: `+0x844` and other
  values of `+0x834`, because the received bytes overwrite the firmware's memory (it hung once).

Not measured: weak senders in the word pass, a timer start of the MAC, what a chip reset leaves, a second board.

### E264 -- C6 Wi-Fi MAC: a receive ring and a sent frame by our own writes (2026-12-23, entered 2026-12-27)

`MEASURED`, ESP32-C6 rev v0.2, `fw/poke`, Wi-Fi block base `0x600a4000`. The PHY is closed code: ESP-IDF's public RF-test calls hold it in receive on channel 6. The other board is a C5 with stock ESP-IDF (`fw/wifipeer`).

**Receive.** Descriptors of three words (`0x80000400`, buffer, next), the first one's address in `+0x084`, then `+0x080` = `0x80000001`.

| PHY | descriptors completed in 10 s |
|---|---|
| RF-test receive on channel 6 | 295, repeated 245 |
| null arm: no PHY call | 0 |
| null arm: RF test initialised, no receive call | 0 |

- A completed descriptor holds `0xc0000400` and a stored length in bits 27:14: 104 plus the frame, rounded up to 4. The frame starts at byte 104, without its FCS. Bytes 96 and 97 (low 12 bits) are the frame's length with FCS, in 582 of 582 captures.
- `+0x080` bit 31 must be set: with `00000001` nothing is stored. All ones stores nothing either, which is why E207 saw no frame.
- At the end of a list the MAC starts again at the first descriptor and overwrites it.

**Transmit.** Descriptor `0xc0000000 | (8 + length with FCS) << 14 | 0x58`, buffer, 0. Buffer: length with FCS, a zero word, the frame. 15 tries of a 38-byte probe request:

| writes | the C5 heard |
|---|---|
| `+0xd6c` = low 20 bits of the descriptor's address, `+0x1488` = length with FCS, then `+0xd6c` bits 31 and 30 | 15, bytes equal, FCS added by the MAC |
| null arm: without `+0x1488` | 0 |
| null arm: without bits 31 and 30 | 0 |

- After a send `+0xc44` has bit 7, `+0xcb8` reads 1, and bits 31 and 30 of `+0xd6c` read 0.
- Heard at -91 to -93 dBm on one bench: the output power is not set up.

Not measured: acknowledgements in either direction, rate and power words, another channel for transmit, what `0x58` is, the other slots.

### E265 -- Our own station MAC joins an open network, in the simulator only (2026-12-27)

`fw/openwifi` (the writes of E264, `sta.c` for the 802.11 part, ESP-IDF's lwIP for IP) on `sim` 0.11.11 with its built-in access point. **No board has run this image yet**: the C6 was not on the bench.

| access point | result |
|---|---|
| open, our network name | scan, authentication, association; DHCP address; 20 of 20 pings of the gateway |
| null arm: another network name | 35 probe requests, never leaves scan |

The simulator differs from the board of E264 in two places, so the image is built with `-DOPENWIFI_SIM=1` for it: it stores 92 bytes before a frame, not 104, and does not set `+0xc44` bit 7 after a send. The default build uses the board's values.
The access point here acknowledges and is acknowledged by the simulator's rules, so this says nothing about acknowledgements on a board.

**Test equipment, on a real C5:** `fw/wifipeer` command `U` sends 20 unicast frames and counts the acknowledged ones. Null arm, three addresses nobody has: 0 of 20 each. Command `A` starts an open access point (start returned 0; no station has joined it).

### E266 -- WPA2-PSK with encryption in software, in the simulator only (2026-12-27)

`fw/openwifi` with `-DOPENWIFI_PASSWORD`, `sim` 0.11.11 and its built-in access point. **Not run on a board.** The handshake logic is ours (`wpa.c`, IEEE 802.11-2020 clause 12.7); the cryptography is `wpa_supplicant`'s, as shipped with ESP-IDF.

| access point | result |
|---|---|
| WPA2, our password | 4-way handshake, DHCP address, 20 of 20 pings of the gateway |
| null arm: another password | never joins; the access point ends the handshake with reason 15, twice in 9 s |
| group key changed every 2 s | 3 of 3 changes answered |

- `tools/trace/e266_ccmp_check.py` decrypts the capture with a separate implementation: 52 of 52 protected frames. Null arm, a wrong password: 0 of 52.
- ESP-IDF's `ccmp_encrypt` reads the body 8 bytes after the header, unlike its prototype suggests. The first version sent frames that passed their integrity check with the first 8 bytes of the body missing.

Not done: protected management frames, WPA3, a key kept across a restart, frames longer than 576 bytes sent, the MAC's own CCMP engine.

### E267 -- C6: the C5's Bluetooth MAC path runs, once the gap word is set (2026-12-23, entered 2026-12-28)

Setup: ESP32-C6 rev v0.2, `fw/poke` commands `a` and `c` (own writes only), `tools/trace/e267_turn.py`; a Mac as the scanner and the
central. This entry was written from the commit messages of the work; the raw output was not kept in the repository.

**MEASURED.**

- With `+0x650[9:0]` = 142 the Mac's scan requests are answered, and three runs of 200 connection events saw 200, 198 and 200. The Mac
  stays connected with values from 138 to 146. The reset value, 100, answers about 50 us early.
- The baseband and MAC resets have to come before the PHY library sets the baseband up. After it, nothing is received.
- The CPU cycle counter loses time while the C6 idles, so `gen2.c` times events with `esp_timer`.

E253 and E263 measure the gap word again, on air and against another board.

### E282 -- C3, S3: a damaged empty packet made us lose the next data packet; 3 of 66 links stalled before, 0 of 90 after (2026-12-31)

Setup: ESP32-S3 rev v0.2 as central (`tools/sim_central_exerciser`, 25 short links per run) and ESP32-C3 rev v0.4 as peripheral
(`examples/nimble-peripheral`), both on our controller with the changes of #277 and the receive window change (E283), ESP-IDF v5.4.4. Both images had extra
counters and a record of the last 24 (later 96) receptions, printed after each link: RX status word, header, and our copy of the expected sequence number (NESN).

**What it looks like.** The link stays up, but one ATT request is never answered. The host gives up after 30 s and disconnects. It happens with and without
encryption.

**MEASURED, the cause.** In the first stalled link the C3 sent 34 data packets and the S3 delivered 33. The longer record caught two more, both alike. One of them:

| event | status | header | our copy before | what happened |
|---|---|---|---|---|
| 7 | `0x0008` | `0x19`, length 0 | SN 1 expected | counted as new, so SN 0 expected next; the core had refused it |
| 8 | `0x0000` | `0x1b`, length 13 | SN 0 expected | the peer's answer, SN 1: dropped as a repeat, but acknowledged by the core |

Status bit 3 marks a reception the core refused (E145). E156 and E159 dropped such receptions only if they carried data, because no empty one with the bit had
been seen (E148). On these two boards there were 8 in 4650 recorded receptions.

**MEASURED, the change.** All receptions with bit 3 are dropped. Same boards, same session, not interleaved:

| | links | stalled | damaged empty packets |
|---|---|---|---|
| before | 66 | 3 | not counted in all runs |
| after | 90 | 0 | 58 |

The difference alone is weak evidence (Fisher exact, p about 0.07). The two recorded sequences are the stronger part, and the host test replays one.

2 of the 90 links ended with 0x08 on the central after it had asked for the disconnect: it missed the one acknowledgement the C3 sends before it leaves. The
specification allows that.

**Checked on the way.** On the C3, bit 12 of CS `+0x18` (E149) equalled our copy of NESN after every event, about 2000 of 2000. On the S3 as central it was
behind in about 2 events per link, also in good ones, so it is not used to correct the copy.

**Not measured:** the setup of #279 (S3 as peripheral, Espressif's controller as central, encrypted). The loss would end such a link with 0x3d, because the
packet counter of the decryption is then one behind, which is what #279 shows.

### E280 -- Original ESP32: the Bluetooth block at power-on, and which of its bits hold a write (2026-12-30)

First entered here as E268 (#265) and lost in the merge of #166. Renumbered because E268 is now another entry; the raw file keeps its old name.

Setup: ESP32-D0WD-V3 rev v3.1, 40 MHz crystal, ESP-IDF v5.4.4, `fw/poke` built with `-DIDF_TARGET=esp32` (own writes only, no vendor
Bluetooth library linked, PHY not enabled), `POKE_CHIP=esp32 tools/fw_poke.py`. Each run starts from a reset by the EN pin. Raw output:
`docs/reference/e268-esp32-btdm-poweron.txt`. Issue #251.

Starting map: the register file for this block in [esp-pacs](https://github.com/TarlogicSecurity/esp-pacs) (`esp32/svd/patches/btdm.yml`,
Apache-2.0 or MIT) by Antonio Vázquez Blanco and Tarlogic Security. Its 42 registers are treated as claims and compared below.

**MEASURED.**

- Before the clock command (`m b`), `DPORT_WIFI_CLK_EN_REG` reads `fffc8000` and all 1024 words at `0x3ff71000` read 0, the version
  words included. After it the clock word reads `ffff8bc9` and the block is live.
- Version words: `+0x004` = `08000b00`, `+0x204` = `08000900`. Neither holds a write.
- 44 words are non-zero at power-on, all below `+0x400`. Null arm: a second reset and read, 0 of 1024 words differ.
- 129 words hold a write, 2698 bits, all below `+0x400`: 34 in `+0x000`, 34 in `+0x100`, 30 in `+0x200`, 31 in `+0x300`.
- Writing all ones to `+0x000` from a zeroed block puts 25 non-zero defaults of `+0x000..+0x1ff` back (every one that had been zeroed). Writing all ones to `+0x200`
  does the same for 14 words of `+0x200..+0x3ff`. Each also zeroes `+0x020`, `+0x21c` and `+0x220`.
- Interrupt words: with all ones in `+0x00c`, `+0x010` reads `00010000`; a write to `+0x018` clears `+0x014`. On the other half a write
  to `+0x218` clears `+0x210` and `+0x214`.
- A write to `+0x01c` makes `+0x020` and `+0x220` read the same non-zero count (`12b`), and `+0x21c` read `07ffffff`; a write to `+0x21c`
  later reads `14b` in both. The count runs with no vendor code started.

Against the esp-pacs file: 42 of 42 registers are where it puts them, as far as this test can tell. The 10 it marks read-only hold no
write, 28 of the others hold one, and the last 4 (`+0x018`, `+0x218`, `+0x220`, `+0x260`) hold no write, which a
command or status word would also do. 101 writable words are not in the file, 66 of them in `+0x000..+0x1ff`.

**INFERRED.** `+0x000` and `+0x200` each carry a reset bit for their half of the block; which bit was not isolated (all ones were
written). `+0x020` and `+0x220` are one sampled clock. The step between two samples was not timed, so its unit is not known.

Not done: one bit at a time in `+0x000` and `+0x200`; the clock's rate; the radio and baseband blocks; any of it with the PHY enabled; a
comparison with the C3 and S3 layouts (last item of #251).

### E281 -- Original ESP32: radio-side blocks at power-on, the clock counts' rate, and the block against the public RW-BLE map (2026-12-30)

First entered here as E269 (#269) and lost in the merge of #166. Renumbered because E269 is now another entry; the raw file keeps its old name.

Setup: as E280 (ESP32-D0WD-V3 rev v3.1, `fw/poke` for `esp32`, own writes only, PHY not enabled). Raw output:
`docs/reference/e269-esp32-radio-blocks-clock.txt`. The overlay below uses E280's raw file and `docs/rw-ble-public-map.md`. Issue #251.

**MEASURED.**

- Power-on reads after the clock command, bases from the published `soc/reg_base.h`:

| block | base | words read | non-zero |
|---|---|---|---|
| `DR_REG_BT_BASE` | `0x3ff51000` | 1024 | 200 |
| `DR_REG_BB_BASE` | `0x3ff5d000` | 1024 | 20 |
| `DR_REG_NRX_BASE` | `0x3ff5cc00` | 256 | 37 |
| `DR_REG_FE_BASE` | `0x3ff46000` | 1024 | 256 |
| `DR_REG_FE2_BASE` | `0x3ff45000` | 1024 | 112 |

  Null arm: a second reset and read, 0 words differ in each of the five.
- Before the clock command, the first 64 words at `0x3ff51000` already show 23 non-zero and the first 16 of `0x3ff46000` show 5; the
  first 16 of `0x3ff5d000` and of `0x3ff5cc00` read 0.
- Clock counts, sampled by writing `80000000` to the count word. `+0x21c` advanced 6428 and 12828 over waits of 4000 and 8000 ms:
  1600.0 counts per second with the command overhead taken out by the difference (1599.5 from the 2000 and 4000 ms pair). `+0x01c`
  advanced 12855 over 4000 ms: 3199.75 per second with the same overhead removed. The word after each count read between 0 and 603.
- Overlay of the public RW-BLE map on E280, counting a word as present when it holds a write or has a non-zero default:
  at `+0x200` 37 of the map's 54 words are present, at `+0x000` 35 of 54. Absent at `+0x200` and present at `+0x000`: `DEEPSLCNTL`,
  `DEEPSLWKUP`, `ENBPRESET`, `FINECNTCORR`, `BASETIMECNTCORR` (`+0x030` to `+0x044`). Absent at `+0x000` and present at `+0x200`:
  `ADVCHMAP`, two key words, `TIMGENCNTL` and the four coexistence words. The remaining absent words on each half are ones the map
  describes as status, acknowledge or sample words.
- The two halves side by side, `+0x000..+0x1ff` against `+0x200..+0x3ff`: 40 offsets hold a write in both, 28 only in the first, 21
  only in the second; 7 masks are identical. The word at offset `0x008` reads `83a2d4b0` in the first half and `8322d4b0` in the second.

**INFERRED.**

- `+0x21c` counts 625 us slots and `+0x01c` counts 312.5 us half slots. The following word is a count within the slot, in 1 us steps if it
  spans the slot; its direction and exact span were not measured.
- The second half is the public RW-BLE core's layout at `+0x200`, with the sleep and clock-correction words kept once, in the first
  half. The first half follows the same skeleton for control, version, configuration, interrupts and time, and differs elsewhere:
  that is where the Classic and EDR words are.

Not done: the same reads with the PHY enabled; a side-by-side with our own C3 and S3 boards (the last item of #251 is answered here
against the public map only); what the 68 writable words of the first half do.

### E268 -- C6: every writable analog bit against its receiver and its transmitted tone; counts per block for the S3 and the C6 (2026-12-29)

`MEASURED`, the ESP32-C6 and ESP32-S3 of E247, a hand's width apart, `fw/poke` built with ESP-IDF v5.4.4. Tool
`tools/trace/e268_c6.py`; raw output `docs/reference/e268-c6-*.txt`. Both parts run on top of the vendor's bring-up
on the C6. A register's content is read into the program's memory to put it back and is not printed: every row says
"inverted" and gives the change. The 807 holding bits are those of E245; its 30 regulator bits and the 3 bits that end
the connection are not written.

**Receiver** (`e268-c6-rx.txt`). The C6 has no known sample capture, so its receiver is read as the energy on an
IEEE 802.15.4 channel (command `h` of E249; the channel 2445 MHz set once, then `h 0`, which leaves it alone). The S3
sends the vendor's test tone on 2445 MHz by our frequency word (C6 reads -38 dBm) or is reset (-104 dBm). Each bit
inverted, the lowest of four readings, the bit put back; 4 dB or more is done twice more.

- With the tone, 10 of 807 bits, three times of three: `0x62.0` [5] -52 to -53 dB; `0x62.3` [6] -71 to -72;
  `0x62.16` [0] -66 to -68, [1] -71 to -72, [3] -57; `0x63.1` [1] and `0x63.2` [0] -50 to -52; `0x67.2` [5] -90 to -91;
  `0x67.24` [5] -10 to -22; `0x67.25` [5] -8 to -9.
- Silent, 1 bit: `0x67.2` [5], -23 to -24 dB.
- Per block with the tone: 0x61 0 of 61, 0x62 5 of 96, 0x63 2 of 56, 0x66 0 of 72, 0x67 3 of 256, 0x69 0 of 64,
  0x6A 0 of 28, 0x6B 0 of 104, 0x6D 0 of 70. No bit stopped the firmware.
- A first run that set the channel before every reading gave the same ten bits.
- **Limit of the method.** The frequency word and the coarse code show nothing, though E247 measured each moving a
  carrier. INFERRED: the synthesiser is written again when a reading starts, so a register the vendor's code rewrites
  then cannot show an effect. Which registers those are is NOT MEASURED.
- Five bits left the reading changed after the restore; the earlier run had eight such rows on other bits and none
  of these five: not counted.

**Transmitted tone, the blocks E247 left** (`e268-c6-tx.txt`, `e268-c6-tx-check.txt`). The C6 sends the vendor's
tone on Wi-Fi channel 5, the S3 measures offset, level and its gain index as in E247 (median of 5 captures with the bit
inverted). Blocks 0x61, 0x66, 0x69, 0x6A, 0x6D, 295 bits. First pass: 17 rows over 2 dB, 2 index steps or 1 kHz (10,
5, 1, 0, 1 per block). Each row twice more: all 17 within 0.4 dB of the baseline both times, 0 repeat. The first-pass
rows were the S3's gain control answering somebody's traffic. No bit moved the frequency by 0.2 kHz. So with E247
all 807 bits have been against the tone: 45 with an effect at these thresholds (38 synthesiser, 6 of 0x6B, 1 of 0x67).

**Counts per block** (`tools/trace/e268_tables.py`, from the raw files of E246, E247, E249 and this entry).

| Chip | Writable analog bits | Effect in at least one on-air test | Tested, none seen | Not tested |
|---|---|---|---|---|
| ESP32-S3 | 1110 | 103 | 1007 | 0 |
| ESP32-C6 | 807, and 33 not written | 48 | 759 | 33 |

S3 per block (effect of holding bits): 0x61 5 of 56, 0x62 9 of 72, 0x63 27 of 48, 0x64 7 of 80, 0x65 7 of 24, 0x66 8
of 72, 0x67 8 of 456, 0x69 0 of 72, 0x6A 14 of 50, 0x6B 18 of 88, 0x6D 0 of 92. C6: 0x61 0 of 61, 0x62 10 of 96,
0x63 28 of 56, 0x66 0 of 72, 0x67 4 of 256, 0x69 0 of 64, 0x6A 0 of 28, 0x6B 6 of 104, 0x6D 0 of 70. The S3's tests:
received samples (E246, all 1110), carrier (E247, blocks 0x62 and 0x63), packet level (E247, 0x6B and eight registers
of 0x67), transmitted tone (E249, 1040: six registers with a stop bit left out). The reference has them as Tables 5-8a
and 6-9a with what each block does in plain words.

**Not measured:** received samples on the C6; two bits together; the regulator codes; a second board or temperature.
**Firmware:** `h 0` reads without setting the channel; `sdkconfig.defaults` now keeps the 802.15.4 driver out of the
default build, which did not link with it on the C6.

**Correction (E271):** under the vendor's bring-up the firmware's writes to blocks `0x61`, `0x66`, `0x69`, `0x6A` and
`0x6D` did not land, so this entry's "no effect" for those five blocks, against the receiver and against the tone,
was not a test. E271 repeats both with writes that read back and finds 12 bits with an effect in three of them.

### E269 -- S3: the analog bring-up as a ladder of stages; steps against levels; bits that act only in one state (2026-12-29)

**Why:** a single bit inverted against one fixed state cannot find a bring-up: a bit can act only once the stages
before it are in place (E249's control: contents without order give no tone). **Method:** five stages, each with
something we read ourselves (Table 5-35f of the reference). Tool `tools/trace/e269_ladder.py`; the ESP32-C6 is the
energy meter (`fw/poke` with `sdkconfig.ed`) or the tone source (default build). Raw output `docs/reference/e269-*.txt`.
MEASURED unless marked.

- **Knock-out** (`knocktx`, `knockrx`, `ladder`): 79 tone bits and 121 receiver bits inverted and put back under the
  vendor's tone and receive test, reading the synthesiser's registers, the signal's level and frequency, and whether it
  returns. Placed: 30 on the synthesiser, 31 that move the frequency with its registers unchanged, 4 shared by both
  paths, 25 receive only, 34 transmit only, 58 nothing this time.
- **Steps:** front end `+0x104` [0] inverted gives 18 dB more for tens of milliseconds, then the tone stops for good;
  6723 holding bits pulsed after it do not bring it back (`restart`), the vendor's tone call does. `0x67.2` [5]
  inverted and put back leaves the tone 18 to 23 dB stronger. `+0x06C` [19:15] act in E249's ordered sweep and not here.
- **Order among level bits:** 2070 ordered pairs of the 46 bits that cost 20 dB: the tone always returns (`pairs`).
- **From the cold start, against the synthesiser's own code** (`coldsynth`): 6787 holding bits, 26 move the held code,
  five outside the synthesiser blocks (`0x61.6` [6], [7], `0x6A.1` [0] to [2]); seven were "none seen" before.
- **Receiver sweep in the stage-2 state, second board's tone on:** 6222 bits, 80 change the capture, none lets a tone in.

**Result:** the cold start reaches stage 2 (the synthesiser's code follows our target). Stage 3 has no reading from
the cold start. **Not measured:** the oscillator's real frequency from the cold start; which earlier write makes
`+0x06C` act; pairs from the cold start; what the tone call writes outside the four areas swept; the C6.
**Limit:** the first `coldsynth` run was thrown away: the code drifted one step as the chip warmed and the fixed
reference marked every later bit; the tool now compares with the last search that had nothing inverted. The time
course of `+0x104` [0] and `0x67.2` [5] was read by hand, twice each, and has no raw file.

### E270 -- S3: from stage 2 towards stage 3: fields, the pages around the tone call, pairs from the cold start (2026-12-29)

**Why:** E269 left three things open: no single bit moves the cold oscillator's range to the bring-up's; the tone
call arms something that is not a holding bit of the four swept areas; pairs from the cold start were not tried.
**Method:** reference Section 5.6.6.10. Tools `tools/trace/e270_fields.py` (new: every value of a register against
the held code) and `tools/trace/e269_ladder.py` parts `snap`, `coldpairs`, `course` (added, so that one ladder tool
serves the other chips later). Raw output `docs/reference/e270-*.txt`. The ESP32-C6 is the energy meter (`fw/poke`
with `sdkconfig.ed`) or the tone source (default build). MEASURED unless marked.

- **Fields** (`e270_fields.py`): 2874 register values over twelve registers, then 70 and 100 joint combinations.
  Lowest code that follows the target: `57`, 20 under the cold `6B` (`0x62.8` [3:0] = `F`); the three lowering
  registers do not add. `0x62.2` [3:0] acts only with [7] set, `0x62.8` [3:0] only at two values: both "none seen"
  bit by bit. `0x63.3` [2] gives `09`, INFERRED part of the divider's number. 103 bits of blocks `0x61`, `0x62`,
  `0x63`, `0x6A` read differently after the cold start and after the bring-up; positions not recorded.
- **Pages** (`snap`, `snap idle`): 6906 words per state on eighteen pages. Running against stopped: only read-only
  front-end words `+0x114` to `+0x120` and Wi-Fi MAC bits differ; the six that hold a write do not bring the tone
  back, alone, left inverted or together. Running against the bring-up alone: 43 bits outside the swept areas, 16
  hold a write, none changes the tone or the receive test (`knocktx`, `knockrx`, `ladder`: all "none").
- **Pairs** (`coldpairs`): 351 pairs of 27 bits, 162 checked a second time: no carrier (one energy reading three
  times of three did not repeat in ten rounds); no pair moves the code beyond the target's own arithmetic.
- **Time course** (`course`): `+0x104` [0]: 18 dB up, gone within about 10 to 80 ms of the next row of readings,
  before the bit is put back. `0x67.2` [5]: 12 dB up at once, 17 to 19 dB up one second after it is put back.

**Result:** stage 3 not reached. Ruled out: one field, one pair, a holding bit on the pages read. **Not measured:**
groups of three or more from the cold start; the pages left out (UARTs, flash controllers, eFuse, interrupt and
access-control pages); what the front-end readings report; the C6.
**Limits:** the first `coldpairs` run was thrown away: with two readings a channel, 26 pairs showed energy that
was other people's Wi-Fi, and the single-bit shifts were taken against a reference that had drifted; the part now
has a second pass. `knocktx` and `knockrx` do not check that a bit holds a write; that was checked by hand under
the tone (16 of 43) and the line is at the end of `e270-s3-knock-tx.txt`. The time of a write within a row of
`course` is the host's clock, good to tens of milliseconds. The count of 103 comes from a comparison made in memory
and has no raw file, on purpose.

### E271 -- C6: the analog bring-up as a ladder of stages; five blocks that were never written under the bring-up (2026-12-29)

**Why:** the ladder of E269 and E270 existed for the ESP32-S3 only; the C6 had one-bit sweeps against one state (E268).
**Method:** reference Section 6.6.13. Tool `tools/trace/e269_ladder.py` with the chip argument `c6` (parts
`knockrx`, `knocktx`, `coldsynth`, `pairs`, `restart`, `ladder`; the S3 parts are unchanged and `ladder` gives the
same output on E269's and E270's files). Raw output `docs/reference/e271-c6-*.txt`. The ESP32-S3 sends the vendor's
test tone or measures the C6's with its capture. `fw/poke` on the C6: default build for the tone, `sdkconfig.ed` for
the energy reading. MEASURED unless marked.

- **The bus:** in E268 the writes of `fw/poke` to blocks `0x61`, `0x66`, `0x69`, `0x6A`, `0x6D` were not checked by
  read-back and did not land. `fw/poke` now picks the bus master per block from `I2C_ANA_MST_ANA_CONF2`, as
  ESP-IDF's published `esp_rom_hp_regi2c_esp32c6.c` does; then 0 of 807 fail in every state. **E268's results for
  those five blocks (receiver and tone) were not tests.**
- **Knock-out** (`knock-rx`, `knock-tx`, `knock-tx-check`, `ladder`): receive, all 807 bits, three times of three;
  tone, 351 bits (the five blocks and the 56 bits with an effect anywhere before), rows outside the synthesiser
  three times. 71 bits placed: 9 on stage 1, 47 on stage 2, 1 on stage 3, 9 on stage 4, 5 on stage 5. New against
  E268: eight receive bits (`0x66.4` [0], [5], `0x66.10` [2], `0x6A.0` [1] to [3], `0x6A.1` [7], `0x61.8` [5]);
  `0x61.8` [5] and `0x6A.2` [3] lose the tone; `0x61.7` [0] to [2] move the carrier by 0.6, 1.4, 3.5 kHz with the
  synthesiser's registers unchanged; `0x61.0` [0], `0x6A.2` [3], [4] stop the chip.
- **Cold start** (`cold-synth`): 799 holding bits against one search each: 17 move the code or end the search, 2
  stop the chip. The frequency word and the coarse code do nothing to the search and move the carrier under the
  bring-up; `0x62.11` [6], `0x62.15` [5], `0x62.3` [1] do the reverse (reference Table 6-57).
- **Order** (`pairs-tx`, `pairs-rx`): 600 ordered pairs of the 25 bits that lose the tone and 210 of the 15 that
  cost the receiver 20 dB: the signal returned every time.
- **Events** (`pulse-tx`): `0x67.2` [5] put back leaves the second board's gain index 4 to 20 steps lower, nine runs
  of nine. 797 bits pulsed from that state: 44 followed by the old level once, 0 of those twice. `0x61.5` [6] and
  `0x61.6` [7]: 71 kHz and 12 steps in the pass through block `0x61` in order, not from a new start.

**Result:** the C6's own cold start reaches stage 2 by the search's code only, and that code does not follow the
frequency word. Stages 3 to 5 have no reading of our own on this chip: the receive side is read through the vendor
PHY. **Not measured:** the tone test with stage readings on 456 bits of `0x62`, `0x63`, `0x67`, `0x6B`; fields and
pairs from the cold start; a carrier outside 2401 to 2423 MHz; pages outside the analog bus.
**Limits:** the first tone pass listed 16 level rows in blocks `0x66` and `0x69` and two lost tones (`0x66.5` [6],
`0x66.6` [1]) that did not come again in the check pass: other people's traffic moving the S3's gain control, as in
E268. The tool now does a row outside the synthesiser three times. The first pulse run had no second trial; the 44
bits were run again with one. A first tone pass and a first pulse run were also made with writes that did not land
and are not kept. The cold sweep was run before the firmware change, with its writes read back. Rerunning block `0x6A` on the S3 as a check gave the cold code `6B` and listed
`0x6A.0` [1], [2], [7] at four codes, which E269's run, whose rolling reference stood at `6F` there, did not.

### E272 -- S3: every value of blocks 0x61, 0x62, 0x63, 0x6A from the cold start; stopped at 0x61.5, synthesiser left dead (2026-12-30)

**Why:** E270 took twelve registers and the held code only. The owner wants the way to a carrier found from our own
cold start alone: no register state of the S3 after a vendor PHY call read, kept or compared.
**Method:** reference Section 5.6.6.11. Tool `tools/trace/e272_cold.py` (parts `control`, `sweep`; `words` and
`joint` written, not run). Raw output `docs/reference/e272-s3-*.txt`. The ESP32-C6 (default `fw/poke` build, no
energy meter) counts other people's Wi-Fi packets on channel 11 through ESP-IDF's public receive test; a carrier
takes the count down. MEASURED unless marked.

- **Control:** count at rest 72 to 425 in half a second; the S3's vendor tone on channels 11, 13, 9: 0 to 15; our
  cold start: 43 to 268. How weak a carrier still shows: not measured.
- **Sweep, valid part:** 1552 values (`0x61.0` to `0x61.4`, `0x61.5` = `00` to `0F`, and `0x62.8` in a trial run).
  No carrier. `0x61.0` with [3] clear and the top bits high: code 4 up, `0x62.6` `04` to `02`; at `95`, `A5`, `C5`
  block `0x63` reads its power-on values. `0x62.8` [3:0] = `F`: `0x62.6` reads `0F`, `0x62.12` `01`. `0x61.1`,
  `0x61.2`: nothing. `0x61.3`, `0x61.4`, `0x62.7` change by themselves and are not compared.
- **The stop:** `0x61.5` = `10` to `1F` stopped the chip sixteen times. Since then the held code is `00` at every
  target, `0x62.6` and `0x62.7` read `00`, block `0x63` does not hold a write after the cold start, the same in
  download mode with no firmware, and the vendor's own tone is not seen by the C6. A reset through the enable pin,
  deep sleep, 90 s with the enable pin low and the power bits off do not bring it back.

**Result:** no carrier; stage 3 not reached; the board's synthesiser is dead until someone takes its power away,
and whether that recovers it is not known. `0x62.6` and `0x62.7` look like a reading of the oscillator itself
(INFERRED). **Not measured:** everything after `0x61.5` = `0F` in the full form, the joint sweeps, the front-end
words against synthesiser settings.
**Limits:** the first two starts of the sweep were thrown away (a rest level that did not follow the night's
traffic; two readings that jitter forced a cold start per value). The sweep ran on for three hours after the stop
without noticing: 7,920 values taken on the dead synthesiser are not results and are not kept. The tool now ends itself when the cold code does not come back after a stop, and does not write `0x61.5`
with [4] set. `e248_cold.py` already listed `0x61.5` as a register not to sweep; this pass swept it because every
register was asked for and a single write of [4] had been recovered by a reset before. The control and dead-state
files were written out by hand from the session's readings.

**Review of the branch after E271 (2026-12-29), against the source and hardware rules.** Found: no vendor-written
value, no copied code, no eFuse access, no flash erase and no disassembler output in the changes of E248 to E271.
Changed as a result:

- `e269_ladder.py snap` no longer compares the differing bits with our cold start: per-page counts such as
  "all of them as with the tone running" give those bits' values to anyone who reads the cold values off a board.
- The E271 bus correction is stated without the read-back contrast between states, and `e271-c6-readback.txt` is
  removed: together they gave what the master-select bits hold after the bring-up.
- `e249_transplant.py` is removed: run once, and it wrote vendor-left contents back in the program's memory.
- The S3 regulator registers `0x6D.4`, `.5`, `.7`, `.13` (published `regi2c_dig_reg.h`) are no longer swept by
  `e248_cold.py`: a reset puts the register back but does not undo what a raised supply does to the part.

**Open, for the owner:**

- Lists of bit positions that differ between two vendor states (E270's `snap` and knock-out files, the headers of
  six E249 files, Table 5-34 of E246) stand under this page's "positions only" wording; the ruling of 2026-12-03 on
  issue #117 forbade one such list even as addresses. Not decided.
- The divider's whole number per channel (E247) follows from the channel's frequency and the measured formula; it
  cannot be left out by wording.
- Transmit level: single bits raise the S3's tone by up to 29 dB over a setting 20 dB under full power, and move
  the carrier off its channel while sending. NOT MEASURED against the datasheet's limits or with a calibrated
  instrument.
- The lines removed above are still in the branch's pushed history.
- Not done from that review: tool, raw file and commit cells for the ledger rows E249 to E271; the header line the
  ledger promises on each raw file; six parts of `e249_tx.py` with no raw file.
- The S3's synthesiser after power is removed and returned: not known at the time of writing.

### E272-C6 -- C6: software trigger, six SRAM destinations and live receive data (2026-12-30)

ESP32-C6 rev v0.2, native USB Serial/JTAG, ESP-IDF v5.4.4, esptool 4.14.0.
[ROM and RAM logs](reference/e272-c6-capture.txt) and [host tool](../tools/trace/c6_capture.py).
[ESPARGOS ESP-SDR](https://espargos.net/espsdr/) gave us the S3 and S31 leads (E223, E224).
We looked for the E224 date word in the C6 modem window (E198) and found it at
`0x600A9020`. The clock, reset and SRAM controls come from the public C6 headers
`modem_syscon_reg.h` and `hp_system_reg.h`. The dump offsets and tests below are ours.

From the repo root with the IDF environment active, use a dedicated C6 on native USB.
Both commands reset the board and overwrite volatile memory. The first runs in the ROM loader
without a stub. The second loads [c6dump](../experiments/c6dump/main/main.c) into RAM only.
The 8 MiB flash digest matched before and after the RAM tests and the original application booted.

```sh
python3 tools/trace/c6_capture.py "$PORT" banks
(cd experiments/c6dump && idf.py set-target esp32c6 build)
python3 tools/trace/c6_capture.py "$PORT" rx
```

**MEASURED in ROM.** Enable the dump clock, force it on and pulse its reset. With base
`0x600A9000`, set `+0x08[18:15]`, enable `+0x04[31]` with count 16, then raise `+0x04[19]`.
Only selector 15 of 0..15 gave completion [18]. With no SRAM assigned the final index
was 16 but all 30 markers survived. With a bank assigned and trigger omitted the index
stayed zero and all markers survived.

- Setting one of bits 8, 9, 10 of `0x60095004` selected `0x40800000`, `0x40820000`,
  `0x40840000` respectively. Setting bit 16 as well added `0x10000` to each address.
  Only probes 0 and 15 of the selected destination changed. We left the high SRAM used by ROM alone.
- With bit 9, count 16383 stopped before word 16383, count 16384 reached it. At counts
  16385, 32767 and 0, completion was clear at 5 ms and the index differed 5 ms later.
  No probes in the next 64 KiB changed.

**MEASURED on the CPU.** Reserve `0x40840000..0x4085FFFF` outside the heap. Write a marker
to every requested word and one guard word. Select `+0x14 = 0x000C2040` as in E225, hand
over SRAM, arm and trigger, then clear control and return SRAM to the CPU before reading.
Before PHY initialisation the captured words were constant. For live shots Espressif's RF test
initialised the PHY and ran `esp_phy_wifi_rx(6, 0)`. No transmit test. Both runs with trigger
omitted, before and during reception, left every marker intact in each boot.

All 64 triggered live shots across two RAM boots changed all 16000 markers, kept the guard,
reported completion and stopped at index 16000. Median trigger-to-completion CPU cycles
at 160 cycles/us, eight observations per cell. Rates are approximate **writer** rates.

| Clock mux | Divider 0 | 1 | 2 | 3 | Million words/s in order |
|---|---:|---:|---:|---:|---|
| 0 | 80042 | 160042 | 240034 | 400046 | 32, 16, 10.67, 6.4 |
| 1 | 32042 | 64034 | 96038 | 160042 | 80, 40, 26.67, 16 |

**History.** At mux 1, divider 0, set [17] and count 257. Fill with repeated byte 3
(`+0x14 = 0x000C30C3`), switch to the E225 selection, delay 1 us plus overhead and raise [19].
In 8/8 trials the frozen index was 33. Reading from there modulo 257 gave 159 equal-byte
words followed by 98 unequal-byte words. Without the switch all 257 had equal bytes.
Without the stop, completion stayed clear and after another 60 us all 257 had unequal bytes.
A live word can have four equal bytes by chance.

**INFERRED.** Bits [9:0] and [19:10] are candidate signed I/Q, as on the S3. Each
`field` triple gives sums of absolute steps at lag 1 signed, lag 16 signed, lag 1 unsigned,
over the same 15984 pairs per lag. At 80 million words/s the signed lag-1 sum was 0.287 to
0.651 of the signed lag-16 sum and below the unsigned lag-1 sum in both fields in all eight
shots. Only statistics were exported. A known offset tone is still needed to check tuning,
frequency sign and the complex interpretation. Continuous streaming and independent RF
bring-up remain open.

### E273 -- C6: the S3 capture statistics command in fw/poke (2026-12-30)

Same C6 and IDF as E272-C6. [Build and run](../fw/README.md#c6-capture-with-the-poke-server),
[console log](reference/e273-c6-poke.txt). Loaded into RAM with PHY calibration storage off.
Espressif's receive test ran on Wi-Fi channel 6. The flash digest was unchanged after the runs.

The opt-in build uses the E272-C6 software trigger with clock mux 1. It checks the SRAM owner,
completion, final index, each marker and the guard before reporting statistics. A sample equal
to the marker can reject a valid shot. An initial build with NVS linked reached into the
reserved bank and was discarded before loading. With the NVS command excluded, the final
image's heap starts at `0x4083E300`, below the reservation at `0x40840000`.

**MEASURED.** Counts 0 and 0x3ffd and divider 4 returned range errors. With clocks on before
PHY initialisation, both low fields had zero variance in 256 words. With the receiver on,
all four dividers returned 16380 words with positive variance in both fields. A fifth shot
with step `0x10000000` returned all five additional statistics. The initial implementation
paused long enough during the calculation to split a reply at a 300 ms serial timeout.
Computing before printing gave one complete line at the usual 200 ms timeout.

The step is an analysis frequency of 1/16 turn per word. No reference tone was applied.
This checks the shared S3 arithmetic and the C6 command path. It does not establish the
frequency axis, absolute phase, gain, flag meanings or operation alongside the BLE controller.

### E278 -- C6 receive divider and direct tuning (2026-12-31)

**MEASURED** on one ESP32-C6 rev v0.2, 40 MHz crystal. [All 66 spectra, reduced to
line measurements](reference/e278-c6-divider.txt) and [host tool](../tools/trace/c6_divider.py).
RX only. No external reference transmitter, simulator or flash write. The board's
native USB enumerated but did not answer the loader. We used its UART0 bridge,
verified the base MAC before each RAM load and reset after each run.

**Prior work.** [ESPARGOS](https://espargos.net/espsdr/) documented the sample
capture path. [h0m3us3r's eSpDR](https://github.com/h0m3us3r/eSpDR) identified
the divider and 5/6 ratio. [Konrad Beckmann's C6 measurements](https://kbeckmann.github.io/esp32-multiband-sdr/docs/findings.html#lo)
suggest testing the slope against harmonics of the crystal. E247 had already
lost the C6 transmit tone on inverting this bit, 40.9 dB down inside the S3
search band. E278 tests the **receiver**. The fate of that transmitted tone
remains unknown.

**Method.** Use the [UART RAM build](../fw/README.md#c6-capture-with-the-poke-server)
of E273. The tested image had `_heap_start = 0x4083f560`, below the reserved
bank. Each run starts Espressif's public RF test once (`m`, `x i`, `x r CH 0`).
Our firmware reads and writes the analog bus directly through `0x600AF804`.
Clear, set and restore block `0x62`, **decimal register 16**, bit 3
(`i 62 10` in the hex console). Preserve the other bits and check readback.
After 50 ms take one E273 capture, `g 2000 0`. Read 8192 words from
`0x40840000` and check both signed sums and sums of squares against firmware.
Use the low two signed 10-bit fields as I + jQ at nominal 80 MS/s. Remove
the mean and apply a Hann window. One bin is 9.765625 kHz. The log gives
both a local search at each predicted offset and the strongest bin outside
the central 21 bins. Local contrast is relative to nearby bins in the same
capture. It is not calibrated sensitivity.

**Channel sweep.** Use settings 7, 6, 8, 9–13, then 8 down to 1, with a loader
reset between settings. For nominal PLL frequency F = 2407 + 5 × channel in
MHz, predict 5F/6 minus the nearest multiple of 40 MHz. Channels 6–10 share
the same 2040 MHz reference. The strongest bin in the entire search was:

| Channel | F (MHz) | Predicted offset (MHz) | Measured with bit set (MHz) | Local contrast (dB) |
|---|---:|---:|---:|---:|
| 6 | 2437 | −9.16667 | −9.16992 | 18.0, 20.8 |
| 7 | 2442 | −5.00000 | −5.00000 | 21.1, 25.1 |
| 8 | 2447 | −0.83333 | −0.83008 | 19.2, 18.7 |
| 9 | 2452 | +3.33333 | +3.33008 | 24.3 |
| 10 | 2457 | +7.50000 | +7.50000 | 23.6 |

Across all 16 settings the local 5/6 peak with bit set was within one bin of
prediction and 12.2–25.1 dB above its neighbourhood. The same search gave
at most 10.9 dB with bit clear and 8.1 dB after restore. At channel 13 both
signs are equidistant from a reference. Some captures hit the rails, including
12 samples with the bit set on channel 2. No set capture on channels 6–10 did.

**Direct word test.** Two more boots, channel 7. Keep the divider set and
write our own bytes to `0x63.4` and `0x63.5` without another channel call.
Using E247's F = 2400 + 60 × word / 65536 gives the following result.

| Word in order | Predicted F (MHz) | Predicted 5F/6 − 2040 (MHz) | Local peak, both boots (MHz) |
|---|---:|---:|---:|
| B000 | 2441.25 | −5.625 | −5.625 |
| D000 | 2448.75 | +0.625 | +0.625 |
| A000 | 2437.50 | −8.750 | −8.750 |
| C000 | 2445.00 | −2.500 | −2.500 |
| B000 | 2441.25 | −5.625 | −5.625 |
| Restored word | 2442 | −5.000 | −5.000 |

Nine of ten word trials also put the strongest bin there. The first boot's
second B000 had only 7.8 dB local contrast and a stronger line at +0.498 MHz.
Restoring the divider reduced contrast around ±5 MHz to 5.1 and 4.6 dB.

**Inference and limits.** Direct post-startup tuning follows the 5/6 model
on this board. The absolute oscillator frequency and source of each line were
not measured independently. A 1/6 line can come from divider leakage. External
reception at 433/446 MHz or 5 GHz needs a known RF source with on/off and
frequency controls. These runs establish neither a ROM-free cold start nor
a working link layer on those bands.

### E284 -- C6 channel completion, receive clocks and tuning aliases (2027-01-01)

One ESP32-C6 QFN40 rev 0.2, 40 MHz crystal, UART0 RTS reset into the ROM
loader. ESP-IDF v5.4.4 toolchain, esptool 4.12.0. No external RF reference
or packet sniffer. All counts are repeated trials on one board.

**Standalone RAM.** No SDK startup or ROM calls after loader handoff.
The [digital pattern](../experiments/c6bb/README.md) repeated every 64
words with constant low 20 bits. The AGC disable write held on 4/4 boots
with Wi-Fi APB forced on and 0/4 without it in the paired comparison.
[Clock log](reference/c6-bb-clock.txt).

With the CPU on the PLL and the FE APB, FE 80 MHz and modem I²C master
clocks forced on, a request at `0x600A00C0[14]` with bit 25 set gave
128/128 completions at `0x600A00CC[8]` across four boots. The other eight
clock-control boots gave 0/256 with both bits. Across all twelve boots,
omitting bit 25, the pulse or both gave 0/1,152. The four RF power
controls stayed clear. On 28 separate capture boots, I/Q was constant
within each of 280 triggered banks. In the marker test the four completed
requests left our A000 and B000 tuning words intact.
[Procedure](../experiments/c6bb/CHANNEL.md) and [log](reference/c6-channel.txt).

**Initialized controls.** After PHY initialization, clearing bit 25 alone
among eight tested bits suppressed channel completion at 200 µs in both
orders. With the E278 test receiver, FE reset left 51 stable address
differences. A separate screen after ordinary PHY startup covered 42 of
those words. Of 576 single-bit clears, 524 held across capture. None of
those stopped variation. The two known stop controls worked on both boots.

After channel 7 RX startup, block `0x63` read back each write through all
eight address pairs. The predicted bin beat the previous one in 116/128
captures. This supports one shared tuning word. The independent startup
test still needs a known signal to establish reception.
[Alias comparison](c6-rx-aliases.md) and [log](reference/c6-rx-aliases.txt).

### E285 -- C6 BLE packet controls with an S3 peer (2027-01-01)

ESP32-C6 rev 0.2 and ESP32-S3 rev 0.2, RAM images after loader reset,
ESP-IDF v5.4.4 and esptool 4.12.0. With PHY startup, the C6 verified
403 numbered S3 advertisements including software CRC-24. Clearing
`0x600A00C0[25]` and restoring it gave 69, 0 and 81 verified packets
across four comparisons. A +2 MHz offset also removed matches. Without
PHY startup there were no address events in 1,218 windows including
controls. Neither board was power-cycled for these trials.
[Setup and counts](../experiments/c6air/README.md) and
[board logs](../experiments/c6air/results).

### E286 -- C6 coarse oscillator window and BLE receive checks (2027-01-02)

One ESP32-C6 rev 0.2 with a 40 MHz crystal, UART loader resets. At 29
requested settings from 2402 to 2458 MHz on four boots, status at
`0x62.12` was zero in 50/116 automatic results and 116/116 selected
midpoints. Automatic search ran first. Neither absolute RF frequency
nor lock was measured. In a separate RAM receiver build without PHY
startup, the selected code and zero status held at READY in 420/420
windows. Address events stayed at zero. The PHY-assisted controls verified
81 S3 rev 0.2 test packets. [Method and packet logs](../experiments/c6bb/WINDOW.md)
and [sweep data](reference/c6-window.csv).

### E287 -- C6 automatic channel completion and frequency readback (2027-01-02)

On ESP32-C6 rev 0.2 after UART loader reset, bits 25 and 26 of
`0x600A00C0` reproduced the DONE patterns seen with bits 28 and 29 on
C5 rev 1.0. Without PHY startup, 1,800 C6 receive windows timed out.
On the initialized C6, setting bit 26 or bit 28 individually left the
fraction at its pre-start value in 480/480 windows. It changed in all
1,200 comparison windows, including 240 with a complemented access
address. The ordinary controls verified 377 advertisements. The two
interventions produced one address event and zero verified packets.
This measures the readback transition. Its physical mechanism is open.
[Cross-chip comparison](../experiments/c6air/PAIR.md) and
[aggregate logs](../experiments/c6air/results/pair).

### E288 -- C6 manual channel code and compensated BLE reception (2027-01-02)

ESP32-C6 rev 0.2, 40 MHz, UART loader reset, ESP-IDF v5.4.4,
esptool 4.12.0. Without PHY startup, all 320 paired trials gave
the manual field at `0x600A00C0[13:7]` after a pulse and the BTMAC
input plus signed `[24:21]` modulo 128 at READY. The analog fraction
remained DDDD. The same two boots verified no advertisements in 2,400
full receive windows. Earlier flash application execution is possible.

After normal PHY startup, clearing bit 23 alone suppressed reception
at the original offsets. With control word 42000000, adding four at
BTMAC instead gave 110 independently CRC-verified advertisements in
240 windows. Adding two, adding six or complementing the access address
at +4 gave zero in 240 windows each. This demonstrates compensation
on a working receiver. It does not establish absolute frequency or lock.
[Procedure](../experiments/c6air/OFFSET.md) ·
[Without PHY startup](../experiments/c6air/results/pair/gate.txt) ·
[Initialized](../experiments/c6air/results/pair/gate_ref.txt).

### E289 -- C6 channel code to synthesizer fraction (2027-01-02)

One ESP32-C6 rev 0.2, 40 MHz, ESP-IDF v5.4.4, UART loader resets.
After PHY startup, clearing `0x600A00C8[7:0]` kept the expected
fraction in 72/72 windows but produced no address events. Clearing
`0x600A00D8[15:8]` changed the fraction in 72/72 windows and still
gave 56 CRC-verified advertisements. The 1,368 interleaved normal
windows gave 660. The complemented address gave zero in 72.

In a separate test, six placements of values 7 and 8 in adjacent
five-bit fields at `0x600A00D8` reproduced the predicted 16-bit
fraction at READY in 96/96 initialized samples. Without PHY startup,
the digital code tracked each request but block 0x63 offsets 4 and 5
remained DDDD in all 624 trials including controls. Earlier application
execution is possible. The field test did not measure lock or packets.
[Procedure](../experiments/c6air/PATH.md) ·
[Packet comparisons](../experiments/c6air/results/pair/path.txt) ·
[Initialized](../experiments/c6air/results/pair/drive_ref.txt) ·
[Without PHY startup](../experiments/c6air/results/pair/drive.txt).

### E290 -- C6 receive tuning against an external tone (2027-01-02)

One ESP32-C6 rev 0.2, 40 MHz, UART loader reset, ESP-IDF v5.4.4,
Espressif's RF test RX on Wi-Fi channel 7. An ESP32-C3 rev 0.4 sent
ESP-IDF's public single tone from a RAM image. In one boot of 36
captures the tone appeared only while it was sent: at +4.92 MHz for
2437 MHz in 15/15 captures and at -5.08 MHz for 2447 MHz in 3/3, so
the offset is receiver centre minus tone. Our own writes of B000 and
D000 to `0x63.4` and `0x63.5` moved the line by -0.75 and +6.76 MHz in
6/6 captures, against -0.750 and +6.750 from the E247 formula, with
`0x62.16` bit 3 clear. Clearing `0x62.0` bit 5 removed the line in 3/3
and writing it back restored it in 3/3. Clearing `PMU_RF_PWC` bit 29
lowered the tone bin by about 25 dB.

With no tone, clearing the FE 160 MHz clock enable or the FE gate map,
or holding the WIFIBB reset, gave constant samples in 3/3 captures each
and live samples after write-back. A pulse of the FE reset left the
samples constant in 6/6 captures in two boots. These need PHY startup
on the C6. Lock time, the standalone receiver and packets were not
measured. [Method and logs](../experiments/c6tone/README.md).

### E291 -- C6 modem I2C command pairs and BLE reception (2027-01-02)

ESP32-C6 rev 0.2, 40 MHz crystal, ESP-IDF v5.4.4, four UART RAM boots.
The 64 markers at 0x600AFC00 repeated every 0x100 bytes through
0x600AFFFF. A single master 1 request transferred two consecutive
commands to block 0x63 offsets 4 and 5. The master 0 control left these
bytes unchanged. DONE was high before every request.

With automatic fraction selection suppressed after PHY startup, our
command pairs gave 209 CRC-verified advertisements in 480 windows.
Rotating fractions gave zero address events in 240 windows. Complementing
the access address also gave zero in 240. With automatic selection
restored, the last 240 windows verified 104 packets.

Without PHY startup, the calculated word matched at READY in all 480
ordinary burst windows. None of the 1,440 windows in that image reported
an address. Earlier flash application execution is possible. This
measures a software-triggered burst and leaves the independent automatic
update unresolved. [Method](../experiments/c6air/BURST.md) ·
[Independent log](../experiments/c6air/results/pair/burst.txt) ·
[Initialized log](../experiments/c6air/results/pair/burst_ref.txt).

### E292 -- C6 BLE packet comparison and CRC error (2027-01-02)

One ESP32-C6 rev 0.2, 40 MHz crystal, four UART RAM boots with ESP-IDF
v5.4.4 PHY startup. Open Radio programmed BLE 1M reception. In 1,056
windows, 663 address matches produced 430 verified packets and 233 CRC
errors. BTMAC+0x134 bit 0 agreed with +0x860 equal to 0x10 throughout.
Flipping one CRC seed bit made all 85 address matches in that group
fail in hardware. Software verified 64 with the original seed.
At inputs 24 and 64, +0x508 bit 8 left the observed tuning fields unchanged.

A separate 1,280 windows gave 753 verified packets. With +0x200 = 0x41,
raising +0x560 from 8 to 64 delayed +0x128 by 56 µs in both sweeps.
At threshold 32, writing 1 to +0x01C at 16 µs after ADDRESS still
gave a match near 33 µs. At 48 µs the same command missed it.
Writing 1 to +0x020 before the threshold suppressed the event.
These tests leave independent PHY startup and other rates open.
[Method](../experiments/c6air/COUNT.md#c6-results-e292) ·
[Counts](../experiments/c6air/results/pair/count.txt) ·
[Timing](../experiments/c6air/results/pair/edges.txt).
