#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e213_cmd_bits.py PORT [phy] -- the command words of the C5 Bluetooth MAC block (+0x000..+0x03c), one bit at a time: which state words change,
and, with that state left set, which words of the MAC block, the baseband block and the two timer blocks change by themselves in 100 ms.
Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, RST = 0x600a1000, RST_CONF
phy = "phy" in sys.argv
f = Fw(sys.argv[1]); print(f.cmd("m b"), flush=True)
if phy: print(f.cmd("p b", 20), flush=True)
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
def rd(base=BASE): return [w for o in range(0, 1024, 64) for w in f.r(base + 4 * o, 64)]
def live(base, n=0x400):
    t = f.cmd(f"d {base:x} {n:x} 100").split()[1:]
    return [int(t[i], 16) - base for i in range(0, len(t), 3)]
pulse(15, 16); d0 = rd()
print("IDLE live: mac", [hex(x) for x in live(BASE)], "bb", [hex(x) for x in live(0x600a2000)], "t1", [hex(x) for x in live(TICK_ADDR, 0x100)], "t2", [hex(x) for x in live(0x600af400, 0x100)], flush=True)
for w in range(0, 0x40, 4):
    for b in range(32):
        f.w(BASE + w, 1 << b); x = rd()
        ch = [(4 * i, d0[i], x[i]) for i in range(1024) if x[i] != d0[i]]
        if not ch: continue
        lm, lb = live(BASE), live(0x600a2000)
        y = rd(); later = [(4 * i, x[i], y[i]) for i in range(1024) if y[i] != x[i]]
        print(f"CMD +{w:#05x}[{b}]: " + "; ".join(f"+{o:#05x} {p:08x}->{q:08x}" for o, p, q in ch)
              + (f" | live mac {[hex(v) for v in lm]}" if lm else "") + (f" | live bb {[hex(v) for v in lb]}" if lb else "")
              + (" | 200 ms later: " + "; ".join(f"+{o:#05x} {p:08x}->{q:08x}" for o, p, q in later) if later else ""), flush=True)
        pulse(15, 16)
        z = rd()
        if z != d0: print("   not back at default after both reset bits: " + " ".join(f"+{4 * i:#05x}" for i in range(1024) if z[i] != d0[i]), flush=True)
print("DONE")
