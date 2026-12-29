#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e216_window.py PORT -- C5 Bluetooth MAC block: +0x854 ends the +0x004 start after a time. PHY on, +0x200[0] set. The time from
+0x004[0] to the end event +0x10c, timed on the chip, for each bit of +0x854 alone and for four byte patterns, then the same word
against the +0x000 start. Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
def ev(): return " ".join(f"+{0x100 + 4 * i:#05x}={v:x}" for i, v in enumerate(f.r(M + 0x100, 0x10)) if v) or "all zero"
def t(start, evt, pre):
    f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff); f.w(M + 0x200, 1)
    for o, v in pre: f.w(M + o, v)
    c, _, per = f.cmd(f"u {M + start:x} 1 {M + evt:x} 1").split()[1:]
    return (f"{int(c) / int(per):.1f} us" if int(c) else "never") + "; events " + ev()
for b in list(range(0, 32)):
    r = t(4, 0x10c, ((0x854, 1 << b),))
    if "never" not in r: print(f"+0x004, +0x854 = 1<<{b}: +0x10c after", r, flush=True)
for v in (0xffffffff, 0xff, 0xff00, 0xff0000, 0xff000000):
    print(f"+0x004, +0x854 = {v:08x}: +0x10c after", t(4, 0x10c, ((0x854, v),)), flush=True)
print("+0x000, +0x854 = ffffffff: +0x10c after", t(0, 0x10c, ((0x854, 0xffffffff),)), flush=True)
print("+0x000, +0x854 = 0: +0x10c after", t(0, 0x10c, ()), flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); print("DONE")
