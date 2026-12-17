---
name: Hardware test report
about: You ran the phone test sheet or a release test on a board. Passes and failures are both wanted.
labels: measurement
---
**Board and silicon revision** (`esptool.py chip_id` prints it):
**Commit** (`git rev-parse --short HEAD`):
**Image flashed** (for example `examples/nimble-peripheral`):
**Peer**: phone model and OS version and app, or the other board and what it runs:

Steps from `docs/test-matrix.md`. Tick what passed, write `FAIL` or `not run` beside the rest, with counts where the step has one.

- [ ] P1 seen in scan
- [ ] P2 connect, held 30 s
- [ ] P3 read 20 times: __ of 20
- [ ] P4 notify and write
- [ ] P5 disconnect and reconnect: __ of 10
- [ ] P6 idle 10 minutes, then read
- [ ] P7 phone locked 5 minutes
- [ ] P8 out of range and back
- [ ] P9 phone Bluetooth off and on
- [ ] P10 pair, reconnect encrypted
- [ ] P11 `blehr` Heart Rate for 2 minutes
- [ ] P12 second phone refused, first link unharmed
- [ ] P13 stream of 1000 notifications: __ of 1000

**What happened** on anything that failed: what you did, what the phone showed, and the serial log around it (attach the whole log if you can).

Do not include decompiled or disassembled vendor code. See CONTRIBUTING.md.
