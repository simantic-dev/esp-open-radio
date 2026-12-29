#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_timer_compare.py PORT -- C5 Bluetooth timer unit 0: looking for the effect of a compare match. 64 settings (+0x150, the five
32-bit words written before or after the start, +0x028, +0x034), every bit of +0x02c set; prints a line only if a word of the block
changes within 100 ms, a Bluetooth bit of the published interrupt status word is set, or the counter stops or clears.
Own firmware fw/poke, PHY off."""
import sys, itertools
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
B, RST, INT, TICK = 0x600a8400, RST_CONF, INT_STATUS, TICK_ADDR
f = Fw(sys.argv[1]); f.cmd("m b")
def pulse(bit=30): v = f.r(RST)[0]; f.w(RST, v | 1 << bit); f.w(RST, v & ~(1 << bit))
def blk(): return f.r(B, 0x40) + f.r(B + 0x100, 0x18)
def wait(ms): f.cmd(f"d {TICK:x} 1 {ms}")
CC = {0x40, 0x44, 0x48, 0x4c, 0x50}
for g150, order, w28, w34 in itertools.product((0, 1), ("cc-first", "start-first"), (0, 0xfff, 0x1f, 0x3e0), (0, 1, 2, 3)):
    pulse(); f.w(B + 0x150, g150); f.w(B + 0x68, 0x1f); f.w(B + 0x28, w28); f.w(B + 0x34, w34)
    if order == "cc-first":
        for k in range(5): f.w(B + 0x40 + 4 * k, 30000 + 3000 * k)
        f.w(B, 1)
    else:
        f.w(B, 1)
        for k in range(5): f.w(B + 0x40 + 4 * k, 60000 + 3000 * k)
    a = blk(); ia = f.r(INT)[0]; wait(100); b = blk(); ib = f.r(INT)[0]
    f.w(B + 0x14, 1); c1 = f.r(B + 0x44)[0]; f.w(B + 0x14, 1); c2 = f.r(B + 0x44)[0]
    ch = [f"+{4*j:#05x} {a[j]:x}->{b[j]:x}" for j in range(len(a)) if a[j] != b[j]]
    tag = f"+0x150={g150} {order} +0x28={w28:x} +0x34={w34}:"
    note = "stopped" if c1 == c2 else ("wrapped/cleared" if c1 < 100000 else "")
    if ch or (ib & 0x7f0) or note: print(tag, " ".join(ch), f"INT {ia:x}->{ib:x}", f"count {c1:x},{c2:x} {note}", flush=True)
pulse(); print("DONE")
