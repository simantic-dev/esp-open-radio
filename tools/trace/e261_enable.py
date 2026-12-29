#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e261_enable.py bb|mac FROM TO | call -- C5: which word makes the signal level command (+0x200[4]) end with +0x11c and a value in +0x548 instead of +0x13c = 2.
Each writable word of the block all ones, all zeros, inverted, on a working receive; what was there is put back. `call`: the vendor baseband call as a control, only the event and +0x548 are looked at."""
import sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
d, far = Node("esp32c5"), Node("esp32c6"); far.load(bytes([2, 30]) + bytes(range(30))); X = ((0x854, 10600), (0x200, 0x11))
def look():
    for e in (0x11c, 0x13c): d.m(e, 0)
    g = d.rx(); return g, d.f.r(M + 0x11c)[0], d.f.r(M + 0x13c)[0], d.f.r(M + 0x548)[0]
def keep(n=60000): far.f.s.write(f"s {n:x} {M + 0x10:x} 1 14 {M:x} 1 3e8\n".encode())
d.mac(extra=X); keep(); print("base", [look() for _ in range(4)], flush=True)
if sys.argv[1] == "call": d.f.cmd("e", 20); d.mac(extra=X); print("after the call", [look() for _ in range(4)]); sys.exit()
block, table = (B, "docs/reference/e199-c5-bt-block.txt") if sys.argv[1] == "bb" else (M, "docs/reference/e213-c5-bt-mac-table.txt"); W = []
for t in map(str.split, open(table)):
    if block == M and t[:1] == ["MACW"] and int(t[4], 16): W.append((int(t[1], 16), int(t[4], 16)))
    if block == B and t[:1] == ["MASK"] and int(t[7], 16): W.append((int(t[1], 16) - B, int(t[7], 16)))
W = [(o, m) for o, m in W if (block == M or o < 0x200 or 0x800 <= o < 0xa00 or 0xc00 <= o < 0xd00) and not (block == M and o in (0x200, 0x11c, 0x13c, 0x548))]; lo, hi = int(sys.argv[2]), int(sys.argv[3]); print(len(W), "words", flush=True)
for o, m in W[lo:hi]:
    for name in ("ones", "zeros", "inverted"):
        d.mac(extra=X); v = d.f.r(block + o)[0]; d.f.w(block + o, {"ones": v | m, "zeros": v & ~m, "inverted": v ^ m}[name]); r = look()
        if r[1] or r[3]: r2 = look(); print(f"+{o:#05x} {name}: {r} {r2}", flush=True)
        d.f.w(block + o, v)
print("base again", [look() for _ in range(3)])
