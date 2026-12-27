#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e234_s31_start.py PORT -- S31 Bluetooth MAC (0x20101000), own firmware fw/poke, PHY on, own writes only.
1. which strobe after a start gives the address and end events. 2. which writable bit makes one start run the whole packet.
3. where the packet is read from: a buffer whose bytes give a length, its address given in bytes or in words, and the time to the end event."""
import sys, re
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw
B, RST = 0x20101000, 0x20109c10
EV = (0x430, 0x434, 0x438, 0x43c, 0x440, 0x444, 0x448, 0x44c, 0x450)
f = Fw(sys.argv[1]); buf = int(f.cmd("b").split()[1], 16); f.cmd("m b"); f.cmd("p b", 20); f.cmd("e")
W = lambda o, v: f.w(B + o, v)
def reset(): f.w(RST, 3 << 15); f.w(RST, 0)
def ev(): return " ".join(f"{o:03x}" for o, v in zip(EV, f.r(B + 0x430, 9)) if v) or "-"
def u(o, v, e): return f.cmd(f"u {B + o:x} {v:x} {B + e:x} ffffffff")
print("buffer %08x" % buf)
for st in (0x400, 0x404):
    for o in range(0x408, 0x430, 4):
        reset(); W(st, 1); W(o, 1); print(f"1 start +{st:03x} then +{o:03x}: {ev()}", flush=True)
masks = {int(a, 16): (int(d, 16), int(m, 16)) for a, d, m in re.findall(r"MACW \+0x(\w+) (\w+) writable (\w+)", open(sys.argv[2]).read())}
base = None
for o, (d, m) in [(None, (0, 0))] + sorted(masks.items()):
    if o is not None and (0x430 <= o <= 0x450 or not m): continue
    reset()
    if o is not None: W(o, ~d & m)
    W(0x400, 1); e = ev()
    if o is None: base = e; print("2 base:", e)
    elif e != base: print(f"2 +{o:03x} inverted ({~d & m:08x}): {e}", flush=True)
for b in range(10):
    reset(); W(0x4b0, 1 << b); W(0x400, 1); e = ev()
    if e != base: print(f"3 +4b0 bit {b}: {e}")
us = lambda s: "%7.1f us" % (int(s.split()[1]) / int(s.split()[3]))
for name, lo in (("bytes", buf & 0xfffff), ("words", (buf & 0x3fffff) >> 2)):
    for ln in (0, 1, 0x10, 0x25, 0xff):
        f.w(buf, 0x40 | ln << 8); reset()
        W(0x074, buf & 0xffc00000); W(0x830, lo); W(0x4b0, 1)
        print(f"4 address in {name}, length byte {ln:02x}: +43c after {us(u(0x400, 1, 0x43c))}, +434 {us(u(0x400, 1, 0x434))}", flush=True)
