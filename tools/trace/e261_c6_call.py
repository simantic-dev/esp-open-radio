#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e261_c6_call.py -- C6: +0x548 against the sender's level with the four baseband writes of E253, then after the vendor call (control)."""
import sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
d, far = Node("esp32c6"), Node("esp32c5"); far.load(bytes([2, 30]) + bytes(range(30))); s8 = lambda v: v - 256 if v > 127 else v
for name in ("four writes", "vendor call"):
    if name == "vendor call": d.f.cmd("e", 20)
    out = []
    for lv in (9, 0xa, 0xb, 0xc, 0xd, 0xf):
        d.mac(extra=((0x854, 10600), (0x200, 0x11))); far.m(0x50c, lv); far.send(700, 1000); v = []
        for _ in range(10):
            d.m(0x11c, 0)
            if d.rx() == "good" and d.f.r(M + 0x11c)[0]: v.append(s8(d.f.r(M + 0x548)[0] & 0xff))
        far.done(); out.append(f"{lv:#x}: {len(v)}/10 {sorted(v)[len(v) // 2] if v else '-'}")
    print(f"{name:12s} good, median +0x548 at level " + " | ".join(out), flush=True)
