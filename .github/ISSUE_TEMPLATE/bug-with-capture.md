---
name: Bug report
about: Something misbehaves on air or on a board. A sniffer capture helps but is not needed
labels: bug
---
Thanks for reporting this. If you do not know an answer, write "not sure". That is useful too.

**What happened** (one paragraph, and what you expected)

**Serial log**: the output from the board around the problem. To keep it, run `idf.py monitor | tee run.log` and attach `run.log`, or paste the part that matters.

**Phone or computer on the other side**: model and OS version, and the app or script you used (for example nRF Connect or LightBlue on a phone, or bleak on a Mac).

**Host stack on the board**: the example you flashed (for example `examples/nimble-peripheral` or `blehr`), or your own code and what it uses.

**Hardware**: chip and its silicon revision, for example ESP32-C3 `v0.4` (the chips are ESP32-C3, ESP32-S3, ESP32-C5 and ESP32-C6; `esptool.py chip_id` prints the revision).
**Firmware**: commit (`git rev-parse --short HEAD`), example, any `OPENBLE_*` flags you set (or "none"), connection interval, encryption on or off.

**Sniffer capture (optional)**: only if you have a sniffer. Attach the `tools/sniff_follow.py` JSONL (or a link), and the `tools/spec_check.py` output:
```
```
**How often**: runs failed / runs total (if you tried more than once; interleave with a control if you can).
