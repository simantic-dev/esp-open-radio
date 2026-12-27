#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e234_s31_mac_table.py PORT OUT -- e213_mac_table.py's default and writable-bit passes on the S31's Bluetooth MAC block (0x20101000),
own firmware fw/poke, own writes only; then, with the PHY on, bit 0 (and all ones) written to every word that holds nothing, to find
the command words by the words of the block that change. OUT gets the table (MACW) and the effects (CMD)."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw

BASE, N, RST = 0x20101000, 1024, 0x20109c10
f = Fw(sys.argv[1]); print(f.cmd("m b"), flush=True)
def rd(): return [w for o in range(0, N, 64) for w in f.r(BASE + 4 * o, 64)]
def pulse(bits):
    v = f.r(RST)[0]; f.w(RST, v | bits); f.w(RST, v)
pulse(3 << 15); d0 = rd(); d1 = rd(); live = [i for i in range(N) if d0[i] != d1[i]]
mask = [0] * N
for i in range(N):
    a = BASE + 4 * i; hi = f.w(a, 0xffffffff); lo = f.w(a, 0); f.w(a, d0[i]); mask[i] = hi ^ lo
x = rd(); pulse(1 << 15); y = rd(); pulse(1 << 16); z = rd()
out = [f"# after the mask pass {sum(a != b for a, b in zip(x, d0))} words off default; after RST bit 15 {sum(a != b for a, b in zip(y, d0))}; after bit 16 {sum(a != b for a, b in zip(z, d0))}; live {len(live)}"]
out += [f"MACW +{4 * i:#05x} {d0[i]:08x} writable {mask[i]:08x}" for i in range(N) if d0[i] or mask[i]]
out.append(f"# writable words {sum(1 for m in mask if m)}, bits {sum(bin(m).count('1') for m in mask)}")
f.cmd("p b", 20); f.cmd("e")
for i in range(N):
    if mask[i]: continue
    for v in (1, 0xffffffff):
        t = f.cmd(f"t {BASE + 4 * i:x} {v:x} {BASE:x} {N:x} 1").split()[1:]
        if t:
            out.append(f"CMD +{4 * i:#05x} <- {v:x}: " + "; ".join(f"{t[k]} {t[k + 1]}->{t[k + 2]}" for k in range(0, len(t), 3)))
            pulse(3 << 15)
open(sys.argv[2], "w").write("\n".join(out) + "\n")
