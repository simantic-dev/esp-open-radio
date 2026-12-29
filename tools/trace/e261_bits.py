#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e261_bits.py -- C5: which bits of BTBB+0x82c the signal level command needs. Each bit alone on 0, each bit cleared from the reset value 59038045,
then the level sweep with candidates. Prints good packets, events and +0x548 as a signed byte."""
import sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
d, far = Node("esp32c5"), Node("esp32c6"); far.load(bytes([2, 30]) + bytes(range(30))); R = 0x59038045; s8 = lambda v: v - 256 if v > 127 else v
def arm(v, n=2):
    d.mac(extra=((0x854, 10600), (0x200, 0x11))); d.f.w(B + 0x82c, v); r = []
    for _ in range(n):
        for e in (0x11c, 0x13c): d.m(e, 0)
        g = d.rx(); r.append((g, d.f.r(M + 0x11c)[0], d.f.r(M + 0x13c)[0], s8(d.f.r(M + 0x548)[0] & 0xff)))
    return r
far.f.s.write(f"s {60000:x} {M + 0x10:x} 1 14 {M:x} 1 3e8\n".encode())
print("0:", arm(0), " reset value:", arm(R), flush=True)
for b in range(32):
    if 0xffff8fff >> b & 1:
        a, c = arm(1 << b), arm(R & ~(1 << b)); print(f"bit {b:2d}: alone on 0 {a}" + (f"; cleared from the reset value {c}" if R >> b & 1 else ""), flush=True)
