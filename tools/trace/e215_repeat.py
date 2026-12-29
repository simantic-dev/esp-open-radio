#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e215_repeat.py PORT -- C5 Bluetooth MAC block: what a second packet needs. PHY on, +0x200[0] set, a packet of 4 payload bytes in
the firmware's RAM buffer. A start, a second start at once, the event words written 0, +0x010[0], and a start after it: each
with the time to its event word (timed on the chip) and the event words +0x100..+0x13c that are non-zero.
Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
f = Fw(sys.argv[1]); f.cmd("m b"); f.cmd("p b", 20); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
def ev(): return " ".join(f"+{0x100 + 4 * i:#05x}={v:x}" for i, v in enumerate(f.r(M + 0x100, 0x10)) if v) or "all zero"
def lat(cmd, e):
    c, v, per = f.cmd(f"u {M + cmd:x} 1 {M + e:x} 1").split()[1:]; return f"{int(c) / int(per):.1f} us" if int(c) else "never"
f.w(RST, rst | 3 << 15); f.w(RST, rst)
f.w(buf, 0x0400); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff); f.w(M + 0x200, 1)
print("first +0x000 to +0x10c:", lat(0, 0x10c), "; events", ev())
print("second +0x000 at once: to +0x10c", lat(0, 0x10c), "; events", ev())
for o in (0x100, 0x104, 0x10c):
    f.w(M + o, 0)
print("after writing 0 to +0x100, +0x104, +0x10c: events", ev())
print("+0x000 again to +0x10c:", lat(0, 0x10c), "; events", ev())
for o in (0x100, 0x104, 0x10c): f.w(M + o, 0)
print("+0x010[0] to +0x110:", lat(0x10, 0x110), "; events", ev())
for o in (0x100, 0x104, 0x10c, 0x110): f.w(M + o, 0)
print("after +0x010 and clearing: +0x000 to +0x100", lat(0, 0x100), "; events", ev())
for o in (0x100, 0x104, 0x10c, 0x110): f.w(M + o, 0)
f.w(M + 0x10, 1); f.cmd(f"d {TICK:x} 1 2"); f.w(M + 0x110, 0)
print("after +0x010, cleared: +0x000 to +0x10c", lat(0, 0x10c), "; events", ev())
