#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_timer_unit.py PORT [UNIT] -- one unit of the C5 Bluetooth timer block (0x600a8400 + 0x70 * UNIT, default 0): what the
write-only words +0x000..+0x00c do to a started counter, the count rate against the tick counter TICK_ADDR (1.2 MHz on this
board, e214_timer.py), what each configuration word does to the rate, and what a compare match sets. The counter is read by a
capture: bit 0 of +0x010 copies it into +0x040. Own firmware fw/poke, PHY off, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR, TICK_HZ

N = int(sys.argv[2]) if len(sys.argv) > 2 else 0
U, RST, INT, TICK = 0x600a8400 + 0x70 * N, RST_CONF, INT_STATUS, TICK_ADDR
SRC = {4: "BT_MAC", 5: "BT_BB", 6: "BT_BB_NMI", 7: "LP_TIMER", 8: "COEX", 9: "BLE_TIMER", 10: "BLE_SEC"}
f = Fw(sys.argv[1]); f.cmd("m b")
def pulse(bit=30): v = f.r(RST)[0]; f.w(RST, v | 1 << bit); f.w(RST, v & ~(1 << bit))
def cap(k=0): f.w(U + 0x10 + 4 * k, 1); return f.r(U + 0x40 + 4 * k)[0]
def ints(): v = f.r(INT)[0]; return " ".join(n for b, n in SRC.items() if v >> b & 1) or "none"
def unit(): return f.r(U, 0x1c)
def rate(ms=300):
    a, t0 = cap(), f.r(TICK)[0]; f.cmd(f"d {TICK:x} 1 {ms}"); b, t1 = cap(), f.r(TICK)[0]
    return ((b - a) & 0xffffffff) / (((t1 - t0) & 0xffffffff) or 1) * TICK_HZ
pulse(); print(f"UNIT {N} at {U:08x}. After the reset bit: capture {cap():x}, {cap():x}")
f.w(U, 1); print(f"+0x000[0]: captures {cap():x}, {cap():x}; rate {rate():.0f} per second")
for off in (0x004, 0x008, 0x00c):
    pulse(); f.w(U, 1); f.cmd(f"d {TICK:x} 1 20"); before = cap(); f.w(U + off, 1); a = cap(); b = cap()
    print(f"+{off:#05x}[0] after a start: capture before {before:x}, after {a:x}, {b:x}" + ("  (stopped)" if a == b else "") + ("  (restarted from zero)" if a < before and a != b else ""))
    f.w(U, 1); c = cap(); print(f"   then +0x000[0] again: {c:x}, {cap():x}")
for off, vals in ((0x028, (0, 1, 2, 4, 0xfff)), (0x03c, (0, 1, 0xf, 0x1f, 0x2f, 0x3f, 0xff)), (0x034, (0, 1, 2, 3)), (0x038, (0, 1, 2, 3))):
    out = []
    for v in vals:
        pulse(); f.w(U + off, v); f.w(U, 1); out.append(f"{v:#x}: {rate():.0f}")
    print(f"RATE against +{off:#05x}: " + ", ".join(out), flush=True)
for k in range(5):   # compare: channel k set 50 ms ahead (at the default rate), every enable bit set through +0x068
    pulse(); f.w(U + 0x68, 0x1f); f.w(U, 1); base = unit(); now = cap(4 if k == 0 else 0)
    f.w(U + 0x40 + 4 * k, now + 50000); early = (ints(), unit()); f.cmd(f"d {TICK:x} 1 120"); late = (ints(), unit())
    ch = [f"+{4 * j:#05x} {early[1][j]:08x}->{late[1][j]:08x}" for j in range(0x1c) if early[1][j] != late[1][j] and not 0x40 <= 4 * j <= 0x50]
    print(f"COMPARE channel {k}: INT before the match {early[0]}, after {late[0]}; words that changed: " + (" ".join(ch) or "none"), flush=True)
    if k == 0:
        for off in (0x60, 0x64, 0x6c, 0x70, 0x54, 0x58, 0x5c, 0x24, 0x30):
            w0 = unit(); f.w(U + off, 0xffffffff); w1 = unit()
            ch = [f"+{4 * j:#05x} {w0[j]:08x}->{w1[j]:08x}" for j in range(0x1c) if w0[j] != w1[j] and not 0x40 <= 4 * j <= 0x50]
            if ch or ints() != late[0]: print(f"   all ones to +{off:#05x}: " + " ".join(ch) + f"; INT {ints()}")
pulse(); print("DONE")
