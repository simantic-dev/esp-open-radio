## What and why

## Evidence
- Bluetooth or Wi-Fi firmware: the `Pyrite` check runs the simulator by itself, for forks too. Name the scenario that covers the change.
- Captures and experiments: a real board. Fill this in:
  - Chip and silicon revision (`esptool chip_id`):
  - ESP-IDF and esptool versions, commit, build flags:
  - Peer and sniffer:
- Tools: `tests/host/run.sh` output.

Attach a capture or `tools/spec_check.py` output for any behaviour change, with the silicon revision and counts (failed/total, with a control arm if you can). For host-only changes, `tests/host/run.sh` output.

```
```

## Checklist
- [ ] `tests/host/run.sh` passes
- [ ] No vendor code and no decompiler or disassembler output (CONTRIBUTING.md)
- [ ] Measurements recorded in `docs/measured-behaviour.md` with the silicon/core revision, inferences labelled
- [ ] Captures hold only the boards in `docs/reference/pcap/devices.txt`, and no file names a personal path (`tests/host/run.sh` checks both)
