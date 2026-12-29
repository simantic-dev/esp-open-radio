#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e261_rssi.py CHIP -- does +0x548 give the received signal level: the other board sends at each +0x50c level, CHIP receives with chain bit 4 of +0x200 set.
Null arms: bit 4 clear, and nobody sending. Per good packet: +0x548 as a signed byte, +0xad4[31:24], events +0x11c and +0x13c."""
import collections, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
chip = sys.argv[1]; d, far = Node(chip), Node("esp32c5" if chip == "esp32c6" else "esp32c6"); far.load(bytes([2, 30]) + bytes(range(30)))
s8 = lambda v: v - 256 if v > 127 else v
def arm(name, chain, lv, n=12):
    d.mac(extra=((0x854, 10600), (0x200, chain), (0x548, 0)))
    if lv is not None: far.m(0x50c, lv); far.send(900, 1000)
    r = []; ev = collections.Counter(); got = 0
    for _ in range(n):
        for e in (0x11c, 0x13c): d.m(e, 0)
        g = d.rx(); got += g == "good"
        if g == "good" or lv is None:
            r.append((s8(d.f.r(M + 0x548)[0] & 0xff), s8(d.f.r(M + 0xad4)[0] >> 24))); ev[tuple(d.f.r(M + e)[0] for e in (0x11c, 0x13c))] += 1
    if lv is not None: far.done()
    a, b = ([x[i] for x in r] for i in (0, 1)); med = lambda v: sorted(v)[len(v) // 2] if v else None
    print(f"{chip} {name:26s} good {got:2d} of {n}: +0x548 median {med(a)} range {min(a, default=None)}..{max(a, default=None)}; +0xad4[31:24] median {med(b)}; (+0x11c, +0x13c) {dict(ev)}", flush=True)
for lv in ((7, 8, 9, 0xb, 0xd) if chip == "esp32c5" else (9, 0xa, 0xb, 0xc, 0xd, 0xf)): arm(f"level {lv:#x}, bit 4 set", 0x11, lv)
arm("level 0xd, bit 4 clear", 1, 0xd); arm("nobody sends, bit 4 set", 0x11, None, 6)
