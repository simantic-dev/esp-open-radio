#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e258_mode.py CHIP OFFSET FROM TO [OFFSET=VALUE ...] -- time from the start command to the end of a 100-byte packet for each value FROM..TO (hex) of the writable
bits of a Bluetooth MAC word: a word that selects another PHY changes the time on air. Prints each time (us, rounded) with the values that give it."""
import collections, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
d = Node(sys.argv[1]); off, lo, hi = (int(x, 16) for x in sys.argv[2:5]); d.load(bytes([2, 100]) + bytes(100)); d.m(0x50c, 0)
for a in sys.argv[5:]: o, v = a.split("="); d.m(int(o, 16), int(v, 16))
t = collections.defaultdict(list)
for v in range(lo, hi):
    d.m(off, v); d.m(0x10, 1); d.m(0x10c, 0); c = d.f.cmd(f"u {M:x} 1 {M + 0x10c:x} 1").split(); t[round(int(c[1]) / int(c[3], 16 if not c[3].isdigit() else 10))].append(v)
def runs(v):
    out = []
    for x in v:
        if out and out[-1][1] == x - 1: out[-1][1] = x
        else: out.append([x, x])
    return " ".join(f"{a:x}-{b:x}" if a != b else f"{a:x}" for a, b in out[:24]) + (f" ... ({len(out)} runs)" if len(out) > 24 else "")
for k in sorted(t): print(f"{k:6d} us: {len(t[k]):5d} values: {runs(t[k])}")
