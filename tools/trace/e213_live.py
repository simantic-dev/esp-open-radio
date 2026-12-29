#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e213_live.py PORT -- with the PHY on: which words of each modem block change by themselves in 100 ms, idle and after each start command
(addresses only). Own firmware fw/poke."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, RST = 0x600a1000, RST_CONF
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True)
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
BLOCKS = [0x600a0000, 0x600a1000, 0x600a2000, 0x600a8000, 0x600a9000, 0x600ad000, 0x600af000]
def live_all():
    out = {}
    for b in BLOCKS:
        seen = set()
        for _ in range(3):
            t = f.cmd(f"d {b:x} 400 100").split()[1:]
            seen |= {int(t[i], 16) for i in range(0, len(t), 3)}
        out[b] = seen
    return out
pulse(15, 16); idle = live_all()
print("IDLE: " + " | ".join(f"{b:08x}: " + " ".join(f"+{a - b:#05x}" for a in sorted(s)) for b, s in idle.items() if s), flush=True)
for name, off in (("+0x004[0]", 0x004), ("+0x000[0]", 0x000)):
    pulse(15, 16); f.w(BASE + off, 1); x = live_all()
    print(f"AFTER {name}: " + (" | ".join(f"{b:08x}: " + " ".join(f"+{a - b:#05x}" for a in sorted(s - idle[b])) for b, s in x.items() if s - idle[b]) or "no new live word"), flush=True)
pulse(15, 16)
