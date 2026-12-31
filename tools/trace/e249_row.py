#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E249: rows of the C6's sixteen energy readings (dBm, lowest of 16 readings a millisecond apart) while the S3 is taken through steps.
usage: e249_row.py S3PORT C6PORT STEP...
STEP: "reset" (S3 reset), "cold" (our cold start, no vendor PHY call), a WRITE of e249_tx.py, "." (read again), "wait" (one second),
or a control with the vendor's bring-up: "idle" (x i), "rx" (its receive test on Wi-Fi channel 6, then our frequency word 8000),
"tone" (its test tone, x o 6 50, then our word 8000: 2445 MHz).
Each step is applied and one row printed. Every value written is ours; no register content is printed."""
import sys, time
sys.path.insert(0, __file__.rsplit("/", 1)[0]); sys.path.insert(0, __file__.rsplit("/", 2)[0])
import e247_freq as e7, e248_cold as e8, e249_tx as x

if __name__ == "__main__":
    if len(sys.argv) < 4: sys.exit(__doc__)
    s3p, c6p = sys.argv[1:3]; c = e7.fw(c6p, "esp32c6"); s = None
    print(f"{'':28s}" + " ".join(f"{x.zmhz(ch):5d}" for ch in x.ZB))
    for st in sys.argv[3:]:
        if st == "reset": s = e7.fw(s3p, "esp32s3"); time.sleep(0.3)
        elif st in ("cold", "idle", "rx", "tone"): s = x.steps(s3p, [st])
        elif st == "wait": time.sleep(1)
        elif st != ".": x.wr(s, [st])
        time.sleep(0.02); print(f"{st:28s}" + " ".join(f"{x.ed(c, ch):5d}" for ch in x.ZB), flush=True)
