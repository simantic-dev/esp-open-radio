#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""usage: cap.py PORT SECS OUT  -- reset the board (RTS), record its console with timestamps for SECS."""
import sys, time
if len(sys.argv) > 1 and sys.argv[1] in ("-h", "--help"):
    print(__doc__.strip())
    sys.exit(0)
if len(sys.argv) != 4:
    sys.exit(__doc__.strip())
import serial
port, secs, out = sys.argv[1], float(sys.argv[2]), sys.argv[3]
s = serial.Serial(port, 115200, timeout=0.2); s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False
t0 = time.time(); buf = b""
with open(out, "w", buffering=1) as f:
    while time.time() - t0 < secs:
        buf += s.read(512)
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            f.write(f"{time.time()-t0:9.3f} {l.decode(errors='replace').rstrip()}\n")
s.close()
