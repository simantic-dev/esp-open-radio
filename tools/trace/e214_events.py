#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_events.py PORT -- C5 Bluetooth MAC block: which bit of the enable words +0x304, +0x314, +0x320 raises the published BT_MAC
interrupt source (bit 4 of INT_STATUS) after which command sequence, and what +0x650 does to a start. PHY on, timer units running.
Sequences: no command; +0x004[0]; +0x000[0]; each followed by +0x008[0]; and the same with +0x650[26] cleared.
Own firmware fw/poke, own writes only; values are printed for MAC words only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

M, T, RST, INT, TICK = 0x600a1000, 0x600a8400, RST_CONF, INT_STATUS, TICK_ADDR
MASK = {0x304: 0xf97fffff, 0x314: 0x7ff, 0x320: 0xf7}   # docs/reference/e213-c5-bt-mac-table.txt
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]
for u in range(3): f.w(T + 0x70 * u, 1)
def reset(): f.w(RST, rst | 3 << 15); f.w(RST, rst)
def wait(ms): f.cmd(f"d {TICK:x} 1 {ms}")
def irq(): return f.r(INT)[0] >> 4 & 1
def state(): return " ".join(f"+{0x100 + 4 * i:#05x}={v:x}" for i, v in enumerate(f.r(M + 0x100, 0x10)) if v) or "all zero"
SEQ = {"no command": (), "+0x004": (4,), "+0x000": (0,), "+0x004 then +0x008": (4, 8), "+0x000 then +0x008": (0, 8)}
def do(seq, short):
    if short: f.w(M + 0x650, f.r(M + 0x650)[0] & ~(1 << 26))
    for c in SEQ[seq]: f.w(M + c, 1); wait(5)
for short in (False, True):
    for seq in SEQ:
        hits = []
        for reg, mask in MASK.items():
            reset(); f.w(M + reg, mask); do(seq, short)
            if not irq(): continue
            for bit in range(32):
                if not mask >> bit & 1: continue
                reset(); f.w(M + reg, 1 << bit); do(seq, short)
                if irq(): hits.append(f"+{reg:#05x}[{bit}]")
        reset(); do(seq, short)
        print(f"{'+0x650[26] clear, ' if short else ''}{seq}: state {state()}; enable bits that raise BT_MAC: " + (" ".join(hits) or "none"), flush=True)
# the interrupt words around the enables, before and after an event that is known to raise the source
reset(); a = f.r(M + 0x300, 0x10); f.w(M + 0x304, 1); f.w(M + 4, 1); wait(5); b = f.r(M + 0x300, 0x10)
print("AFTER +0x004 with +0x304[0]: " + (" ".join(f"+{0x300 + 4 * i:#05x} {x:08x}->{y:08x}" for i, (x, y) in enumerate(zip(a, b)) if x != y) or "no word of +0x300..+0x33c changes") + f"; BT_MAC {irq()}", flush=True)
for off in range(0x300, 0x340, 4):
    if off == 0x304: continue
    f.w(M + off, 0xffffffff)
    if not irq(): print(f"   all ones to +{off:#05x} drops the source; +0x300..+0x33c: " + " ".join(f"{v:x}" for v in f.r(M + 0x300, 0x10)), flush=True); break
else: print("   no word of +0x300..+0x33c drops the source when written all ones", flush=True)
# +0x650: each field value against how a start ends
reset(); d650 = f.r(M + 0x650)[0]; print(f"+0x650 after reset {d650:08x}")
for name, lo, width, vals in (("bits 24..31", 24, 8, (0, 1, 2, 3, 4, 5, 6, 7, 8, 0x10, 0x20, 0x40, 0x80)), ("bits 16..23", 16, 8, (0, 1, 2, 8, 0x28, 0x50, 0xff)), ("bits 0..9", 0, 10, (0, 1, 10, 100, 200, 0x3ff))):
    for cmd, cname in ((4, "+0x004"), (0, "+0x000")):
        out = []
        for v in vals:
            reset(); f.w(M + 0x650, d650 & ~(((1 << width) - 1) << lo) | v << lo); f.w(M + cmd, 1); wait(5)
            s = f.r(M + 0x100, 0x10); out.append(f"{v:#x}:" + ("busy" if s[0] else "ended " + ",".join(f"+{0x100 + 4 * i:#05x}={x:x}" for i, x in enumerate(s) if x)))
        print(f"+0x650 {name}, {cname}: " + "  ".join(out), flush=True)
reset(); print("DONE")
