#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e234_s31_restart.py PORT -- S31 Bluetooth MAC: after one packet, what has to be written before the next start runs a packet.
Own firmware fw/poke, own writes only. Each line: the writes between packet 1 and the second start, events after each, words that differ from after reset."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw
B, RST = 0x20101000, 0x20109c10
f = Fw(sys.argv[1]); buf = int(f.cmd("b").split()[1], 16); f.cmd("m b"); f.cmd("p b", 20); f.cmd("e"); f.w(buf, 0x0440)
W = lambda o, v: f.w(B + o, v)
EV = list(range(0x430, 0x454, 4))
ev = lambda: " ".join(f"{o:03x}" for o, v in zip(EV, f.r(B + 0x430, 9)) if v) or "-"
rd = lambda: [w for o in range(0, 0x1000, 0x100) for w in f.r(B + o, 64)]
def setup(): f.w(RST, 3 << 15); f.w(RST, 0); W(0x074, buf & 0xffc00000); W(0x830, (buf & 0x3fffff) >> 2); W(0x4b0, 1)
clr = [(o, 0) for o in (0x430, 0x434, 0x438, 0x43c, 0x444, 0x450)]
stop = [(0x424, 1)]
setup(); d0 = rd(); W(0x400, 1); e1 = ev(); d1 = rd(); W(0x424, 1); d2 = rd()
show = lambda a, b: "; ".join(f"+{4*i:03x} {x:08x}->{y:08x}" for i, (x, y) in enumerate(zip(a, b)) if x != y)
print("packet 1:", e1); print("packet changes:", show(d0, d1)); print("stop changes:", show(d1, d2), flush=True)
cases = {"nothing": [], "clear": clr, "stop": stop, "stop, clear": stop + clr, "clear, stop": clr + stop, "clear, stop, clear": clr + stop + clr,
         "stop, clear, stop": stop + clr + stop, "stop, clear, stop, clear": stop + clr + stop + clr}
for o in range(0x408, 0x430, 4):
    if o != 0x424: cases[f"stop, clear, +{o:03x}"] = stop + clr + [(o, 1)]
for name, ws in cases.items():
    setup(); W(0x400, 1); r = []
    for k in range(2):
        for o, v in ws: W(o, v)
        b = ev(); W(0x400, 1); r.append(f"[{b}] => {ev()}")
    print(f"{name:28} " + "   ".join(r), flush=True)
