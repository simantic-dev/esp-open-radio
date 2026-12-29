#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e215_length.py PORT -- C5 Bluetooth MAC block: which byte of the packet in RAM is its length. PHY on, the firmware's RAM buffer
given through +0x844 (top 12 bits of its address) and +0x830 (low 20 bits). For each buffer content and setting: the time from
+0x008[0], written 2 ms after +0x000[0], to the end event +0x10c, timed on the chip (smallest of 3). 8 us is one byte.
Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
f = Fw(sys.argv[1]); f.cmd("m b"); f.cmd("p b", 20); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
def end(words, pre=()):
    best = None
    for _ in range(3):
        f.w(RST, rst | 3 << 15); f.w(RST, rst)
        for i, w in enumerate(words): f.w(buf + 4 * i, w)
        f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff)
        for o, v in pre: f.w(M + o, v)
        f.w(M, 1); f.cmd(f"d {TICK:x} 1 2")
        c, _, per = f.cmd(f"u {M + 8:x} 1 {M + 0x10c:x} 1").split()[1:]
        if int(c): best = min(best or 1e9, int(c) / int(per))
    return "never" if best is None else f"{best:.1f}"
for name, w in (("all zero", [0, 0]), ("byte 0 = 10", [0x10, 0]), ("byte 1 = 10", [0x1000, 0]), ("byte 2 = 10", [0x100000, 0]), ("byte 3 = 10", [0x10000000, 0]),
                ("byte 1 = 25", [0x2500, 0]), ("byte 1 = ff", [0xff00, 0]), ("byte 1 = 01", [0x0100, 0])):
    print(f"{name}: end event {end(w)} us", flush=True)
print("byte 1 = 25, +0x518[7:0] = 20:", end([0x2500, 0], ((0x518, 0x00030020),)), "us")
print("byte 1 = 10, +0x518[15:8] = 4:", end([0x1000, 0], ((0x518, 0x000304ff),)), "us")
print("byte 1 = ff, +0x514[3:0] = 6:", end([0xff00, 0], ((0x514, 0x60800106),)), "us")
print("byte 0 = 10, +0x514[8] = 0:", end([0x10, 0], ((0x514, 0x60800008),)), "us")
