# Contributing

## Clean-room rule — non-negotiable

**Do not decompile or disassemble Espressif's ROM, `libbtdm_app.a`, or any other
vendor binary while working on this repository.** Not with Ghidra, not with
IDA, not with `objdump`, not with a decompiler MCP tool, not "just to check".

This project implements a BLE controller from a **behavioural specification** —
public documentation plus our own measurements — never from vendor code. That
separation is what makes the result ours to license.
The Bluetooth controller is not built on third-party reverse-engineering write-ups (see
"Related work" in `docs/status.md`, which names the one exception, in the Wi-Fi register
exploration). If you cite one in a PR, say so, and the claim still needs
your own measurement behind it. Reading vendor code while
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

The same holds for the **values** the blob writes, in any order or as a set: they are
the vendor's choices, not the hardware's. Record which registers are accessed and how
often; do not record or publish what the blob wrote, and that includes what a register
holds afterwards. A dump taken after an application or the vendor's bring-up has run is
a list of vendor-written values: measure defaults after a power-on reset or a power-bit
reset instead, and say in the capture's header which one it was.

The test: *would this experiment give the same answer if a completely different
firmware were driving the hardware?* If yes, you are measuring silicon. If the
answer depends on how Espressif's code happens to be written, you are copying it.

### If you think you need the decompiler

You do not. State the question as "what does the hardware do when I write X?"
and answer it by writing X on a devkit and measuring. That answer is worth more
anyway, because it is about silicon rather than about one firmware's opinion of
silicon.

## The simulator firewall

The simulator this project's CI runs on has its own model of this core. That
model was written outside this project and has not been held to the clean-room
rule above, so it is **off limits as a reference**. Taking a register name,
offset, bit meaning or sequencing detail from it would bring in knowledge whose
origin this project cannot vouch for.

**The rule, in one line:** esp-open-radio firmware may *run on* the simulator;
esp-open-radio contributors may not *read* the BLE model's source.

- **Allowed.** Running `fw/selftest` or any other firmware from this repo under
  the simulator, in CI or locally, and treating a failure as a regression in
  *our* code. We are testing our firmware, not learning from the model.
- **Allowed.** Reading the non-BLE parts of the platform (CPU, SRAM, UART, SPI,
  timers) -- those are TRM-documented silicon with no vendor controller involved.
- **Not allowed.** Taking a register name, offset, bit meaning, or sequencing
  detail for the BLE core from the model into this repo.

**A model is never an oracle.** Even setting provenance aside, the simulator is
downstream of somebody's understanding of the hardware. If our firmware passes
under it, that means our firmware has not regressed -- it says nothing about
silicon. Every claim in `docs/measured-behaviour.md` must come from a devkit.

If a measurement here and the model disagree, the measurement wins and the model
has a bug. If they agree, that is pleasant and is still not evidence.

### The vendor controller running on a model

Running the vendor controller on a simulator is observing the vendor stack, and
"Observing the vendor stack" above applies to it exactly as it does on silicon.
A simulator makes an ordered log of every access easy to get. That does not
make the log ours to use.

- **Allowed.** Record *which* registers the vendor controller accesses and how
  often, and use that to choose the next hardware experiment.
- **Not allowed.** Recording or keeping the order of its writes, or the values
  it writes.
- **Unchanged.** Nothing from a simulator is ever a claim. What is observed
  there says which experiment to run, and the devkit says whether it is true.

Work in this repository from before this rule did use ordered logs and recorded
values (E45 to E99 in `docs/measured-behaviour.md`), and the core bring-up in
`components/blecore/core.c` still rests on them. Replacing that with our own
measurements is tracked in issue #3. Do not add to it.

### An instrument certifies itself, and every comparison ships its null

Three results in a row were withdrawn for the same reason, and none of them
looked wrong at the time. E45 read a register faster than the hardware could
update it and reported a clean zero. E51 built one binary five times because
`idf.py -D EXTRA_CFLAGS=...` never reaches the compiler (it is an environment
variable: `EXTRA_CFLAGS=-DFOO=1 idf.py build`) and reported a difference
between two identical runs. E52 compared masked against unmasked, never START
against no START, and attributed to its own write an event that happens
without it (E53). In each case the instrument produced a plausible,
differentiated-looking number for a comparison it had not actually made.

So, for any experiment that feeds `docs/measured-behaviour.md`:

- **The firmware reports its own build conditions in its output** -- the
  compiled variant, and a run-time flag set by the code path that actually did
  the thing. A build variant has no default; a build that did not receive its
  flag fails to compile rather than silently running one arm. Check
  `compile_commands.json` for the flag before flashing.
- **Every manipulation ships with the arm that removes it.** Same instrument,
  same trigger, same readout, the manipulated step omitted. Without that arm a
  positive is not attributable, however many other controls it has.
- **A clean zero gets the same scepticism as a negative.** Read it again after
  the hardware has had time to disagree.

## Maintenance and CI

PRs must pass `tests/host/run.sh`. The same workflow (`.github/workflows/ci.yml`)
runs the simulator fault cases, and maintainers run the hardware matrix before a
release (see `docs/status.md`). A silicon finding the simulator misses is filed as a
model gap, not dismissed.

### Fixing a bug the simulator shows

The open simulator bugs are listed in `KNOWN` in `tools/sim_faults.py` and
described in E173. They are reported on every run without failing it; anything
else fails it. To fix one:

1. Change the firmware.
2. Delete that bug's line from `KNOWN` in the same pull request. Its symptom now
   fails the run, so a green check means no case or seed showed it.
3. Check the result summary on the pull request, which counts the runs showing
   each bug still listed.

A green check is a simulator result, not proof on silicon, and a bug that stops
appearing without its cause being understood is not fixed: say what the cause
was. Matching is by log symptom, so two different bugs with one symptom look alike.

To run it locally (ESP-IDF v5.4.4 activated, `sim` 0.11.3 installed and logged in):

    tools/sim_images.sh build/sim
    SEEDS=3 tools/sim_faults.py build/sim/periph/nimble-peripheral.elf build/sim/cent/sim_central_exerciser.elf

The simulator needs an account. GitHub gives no secrets to pull requests from
forks, so on those only the host tests run until a maintainer has reviewed the
change and pushed it to a `sim/<name>` branch.
