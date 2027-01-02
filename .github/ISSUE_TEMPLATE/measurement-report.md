---
name: Measurement report
about: You ran something on silicon and want to add a result, positive or negative
labels: measurement
---
**Question the run answers**

**Setup**: chip and its silicon revision (for example ESP32-C3 `v0.4`; `esptool.py chip_id` prints the revision), BLE core VERSION where you have it, central, sniffer, commit, flags, interval, encryption.
**Method**: commands, number of runs, how arms were interleaved.
**Result**: counts (failed/total), `tools/spec_check.py` output, anything you could not measure.
**Reading**: what is measured and what you are inferring. Label inferences as such.

Do not include decompiled or disassembled vendor code. See CONTRIBUTING.md.
