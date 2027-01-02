# Contributing

## Where the code comes from

No vendor code is copied into this project, and contributions must not copy any
either: no vendor source that is not published under a licence permitting its
use, and no decompiler or disassembler output, in files, issues or pull requests.

What was done, plainly:

- The link layer is written from the Bluetooth Core Specification, public
  documentation and our own measurements on the chips.
- The hardware set-up writes in `components/blecore/core.c`, and a few in
  `conn.c` and `scan.c`, were found by running Espressif's controller and
  recording its register accesses: which registers, the values and the order
  (E45 to E99 in `docs/measured-behaviour.md`). Replacing them with our own
  measurements is tracked in issue #3.
- A few static facts about the stock ESP32-C5 controller in
  `docs/chips/esp32c5-ble-controller-requirements.md` come from its symbol table,
  and are marked as such there. A list of address ranges read from its
  disassembly was in that file until 2026-12-28 and has been removed
  (`docs/provenance-gen2.md`).

Other projects' reverse-engineering work is listed under "Related work" in
`docs/status.md`. If you build on one in a PR, say so, and back the claim with
your own measurement.

### Sources we work from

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

### Observing the vendor stack

Running Espressif's controller and watching what the hardware does is how we
establish which hardware is real: which memory regions become live, what a
register reads back, what appears on air, how long something takes. Say in the
entry that the vendor controller was running. Where the question is what the
silicon does by itself, measure defaults after a power-on reset or a power-bit
reset, and say in the capture's header which one it was.

## The simulator firewall

The simulator this project's CI runs on has its own model of this core. That
model was written outside this project, so it is **off limits as a reference**.
Taking a register name, offset, bit meaning or sequencing detail from it would
bring in knowledge whose origin this project cannot vouch for.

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

### What each kind of change has to show

| Change | Evidence |
|---|---|
| Bluetooth or Wi-Fi firmware: `components/`, `examples/`, `fw/openwifi/` | The `Pyrite` check passes: every simulator suite, for forks too. Link-layer changes also need a scenario or a board test that [covers them](#verifying-link-layer-changes) |
| Captures and experiments: `docs/reference/`, `experiments/`, `fw/poke/` | A real board. Name the chip, its silicon revision and the ESP-IDF or esptool version in the first 10 lines of a log; for `.jsonl` and `.pcap`, in the `docs/measured-behaviour.md` entry |
| Tools and tests | `tests/host/run.sh` passes |

For a pull request from a fork, CI builds the images without secrets, then
[`fork-simulator.yml`](.github/workflows/fork-simulator.yml) runs `main`'s tests on them. It uses the pull request's
`docs/simulator.md` but not its changes to the tests or to `fw/poke`: for those a maintainer reviews the commit and pushes
it to a `sim/<name>` branch, and the result shows on the pull request. The simulator checks that firmware has not
regressed. It is never evidence of what silicon does.

GitHub applies labels from [changed paths](.github/labeler.yml). Labels describe
the PR. Editing a label never changes which checks run.

- Ordinary Markdown and documentation images or PDFs skip firmware builds and simulation.
- Board logs directly under `docs/reference/` (`.txt`, `.jsonl`), `experiments/` and standalone
  `tools/trace/*.py` probes get a [measurement check](.github/workflows/measurements.yml)
  for Python syntax, personal paths and the hardware named in new logs. It does not run the probes on hardware.
- [Full CI](.github/workflows/ci.yml) includes `tests/host/run.sh` and simulator
  cases. It runs if **any** changed file needs it, including firmware, tests,
  `docs/simulator.md`, chip requirements tables and simulator fixtures.
  When adding a simulator input under a skipped path, include it in `ci_paths`.

Maintainers run the hardware matrix before a release (see `docs/status.md`).
File a model gap when the simulator misses a silicon finding.

### What the simulator can run

[`docs/simulator.md`](docs/simulator.md) lists every simulator row that does not run yet and what is missing. Any row
not listed there must pass. If your change makes a listed row pass, delete its line in the same pull request.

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

To run it locally (ESP-IDF v5.4.4 activated, the latest `sim` installed and logged in):

    tools/sim_images.sh build/sim
    SEEDS=3 tools/sim_faults.py build/sim/periph/nimble-peripheral.elf build/sim/cent/sim_central_exerciser.elf

### Verifying link-layer changes

**Host tests alone are insufficient for link-layer changes.** Before merge,
the PR must also show either a passing Pyrite scenario that exercises the
changed behavior or a test on physical hardware. Include the expected and
observed behavior and link the CI run or attach the local result or hardware
capture. For hardware, identify the chip and revision. A skipped scenario
does not count. If no existing scenario covers the change, add one or provide
hardware evidence.

### Adding a Pyrite scenario

For example, a host test can check when the controller writes a
new BLE channel map. Pyrite can run the compiled firmware against a scripted
peer and check which channels the peripheral transmits on after the update.

**You can run the same BLE scenarios as CI locally for free.**
Start with `LL/chmap/9ch` in [`tools/ll_brute.py`](tools/ll_brute.py).
The [scripted peer](tools/conformance_peer.py) requests channels 0–8.
The test checks the link and the transmitted packets. To list the case without
a simulator account or a firmware build, run:

    python3 tools/ll_brute.py --quick --only chmap/9ch --list

With ESP-IDF v5.4.4 activated and [Pyrite](https://simantic.com) installed,
run `sim login` once if you haven't signed in. From the repository root, build
just the ESP32-C3 peripheral and run that case:

    idf.py -C examples/nimble-peripheral -B "$PWD/build/sim/periph" -DSDKCONFIG="$PWD/build/sim/periph.sdkconfig" set-target esp32c3
    idf.py -C examples/nimble-peripheral -B "$PWD/build/sim/periph" -DSDKCONFIG="$PWD/build/sim/periph.sdkconfig" build
    python3 tools/ll_brute.py --quick --only chmap/9ch build/sim/periph/nimble-peripheral.elf

Remove `--only chmap/9ch` to run the quick tier. Include the case ID and result
in your PR.

**No Pyrite account?** You don't need one: see the `Pyrite` check above. To contribute a scenario, include the case ID and
expected behavior in your PR and ask a maintainer to run it, because a fork's changes to the tests need a `sim/<name>`
branch. The open Wi-Fi rows are in
[`fw/openwifi/README.md`](fw/openwifi/README.md#goalposts-what-a-pull-request-is-judged-by).
