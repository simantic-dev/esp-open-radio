#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e261_levels.py -- C5: +0x548 against the sender's level for receive settings of the baseband, and the edge of +0x82c[11:0].
SETTING: value of +0x82c, value of +0x8a0[21:16]; `call` runs last as the control."""
import sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
d, far = Node("esp32c5"), Node("esp32c6"); far.load(bytes([2, 30]) + bytes(range(30))); R = 0x59038045; s8 = lambda v: v - 256 if v > 127 else v
A0 = d.f.r(B + 0x8a0)[0]; assert A0 == 0x249c2001, hex(A0)   # the reset value; the vendor call has not run
def sett(v82, t): d.f.w(B + 0x82c, v82); d.f.w(B + 0x8a0, A0 & ~(0x3f << 16) | t << 16)
def sweep(name, n=8):
    out = []
    for lv in (5, 6, 7, 9, 0xb, 0xd):
        d.mac(extra=((0x854, 10600), (0x200, 0x11))); far.m(0x50c, lv); far.send(500, 1000); v = []
        for _ in range(n):
            for e in (0x11c, 0x13c): d.m(e, 0)
            if d.rx() == "good": v.append(s8(d.f.r(M + 0x548)[0] & 0xff) if d.f.r(M + 0x11c)[0] else None)
        far.done(); w = sorted(x for x in v if x is not None); out.append(f"{lv:#x}: {len(v)}/{n} {w[len(w) // 2] if w else '-'}")
    print(f"{name:26s} good, median +0x548 at level " + " | ".join(out), flush=True)
for name, v, t in (("82c reset, thr 0c", R, 0xc), ("82c reset, thr 0e", R, 0xe), ("82c = 0", 0, 0x1c), ("82c[11:0] = 1c", R & ~0xfff | 0x1c, 0x1c), ("82c[11:0] = 20", R & ~0xfff | 0x20, 0x1c), ("82c[11:0] = 20, thr 0c", R & ~0xfff | 0x20, 0xc)): sett(v, t); sweep(name)
d.f.cmd("e", 20); sweep("vendor call")
