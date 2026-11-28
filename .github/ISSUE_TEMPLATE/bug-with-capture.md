---
name: Bug report with a capture
about: Something misbehaves on air or on a board, and you have a capture
labels: bug
---
**What happened** (one paragraph, and what you expected)

**Hardware**: C3 board and silicon revision (esptool `chip_id` / `flash_id` prints it), central used, sniffer used.
**Firmware**: commit, example, flags (`OPENBLE_*`), connection interval, encryption on/off.

**Capture**: attach the `tools/sniff_follow.py` JSONL (or a link), and the serial log of both boards.
**`tools/spec_check.py` output**:
```
```
**How often**: runs failed / runs total (interleave with a control if you can).
