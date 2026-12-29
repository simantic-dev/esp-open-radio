#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e213_cmd_effects.py PORT -- with the PHY on: each MAC command bit, then which words of the front-end, baseband, MAC and analog-master blocks changed
20 ms later (addresses only for blocks the vendor PHY has written; values shown only for the MAC block, which the vendor PHY call leaves at
its reset default -- checked first). Own firmware fw/poke."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, RST = 0x600a1000, RST_CONF
f = Fw(sys.argv[1]); f.cmd("m b")
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
def rd(base=BASE): return [w for o in range(0, 1024, 64) for w in f.r(base + 4 * o, 64)]
pulse(15, 16); d0 = rd()
print(f.cmd("p b", 20), flush=True)
d1 = rd(); print("MAC words changed by the vendor PHY enable call:", [hex(4 * i) for i in range(1024) if d0[i] != d1[i]] or "none", flush=True)
WATCH = {"fe": 0x600a0000, "bb": 0x600a2000, "mac": BASE, "pwr/timer": 0x600ad000, "lpcon/ana": 0x600af000}
for name, cmds in (("+0x000[0]", [(0x000, 1)]), ("+0x004[0]", [(0x004, 1)]), ("+0x008[0]", [(0x008, 1)]), ("+0x010[0]", [(0x010, 1)]),
                   ("+0x00c[0]", [(0x00c, 1)]), ("+0x000[0] then +0x008[0]", [(0x000, 1), (0x008, 1)]), ("+0x004[0] then +0x008[0]", [(0x004, 1), (0x008, 1)]),
                   ("+0x000[0] then +0x010[0]", [(0x000, 1), (0x010, 1)]), ("+0x008[0] then +0x000[0]", [(0x008, 1), (0x000, 1)]), ("+0x010[0] then +0x000[0]", [(0x010, 1), (0x000, 1)]),
                   ("+0x010[0] then +0x004[0]", [(0x010, 1), (0x004, 1)])):
    out = []
    for wn, wb in WATCH.items():
        pulse(15, 16)
        for off, val in cmds[:-1]: f.w(BASE + off, val)
        off, val = cmds[-1]
        t = f.cmd(f"t {BASE + off:x} {val:x} {wb:x} 400 20").split()[1:]
        ch = [(int(t[i], 16) - wb, t[i + 1], t[i + 2]) for i in range(0, len(t), 3)]
        ch = [c for c in ch if not (wn == "pwr/timer" and c[0] in (0x800, 0xc00)) and not (wn == "lpcon/ana" and c[0] & 0xff == 0x80 and c[0] >= 0x400)]
        if ch: out.append(f"{wn}: " + (" ".join(f"+{o:#05x} {a}->{b}" for o, a, b in ch) if wn == "mac" else " ".join(f"+{o:#05x}" for o, a, b in ch)))
    print(f"CMD {name}: " + (" | ".join(out) or "nothing else changes"), flush=True)
pulse(15, 16)
