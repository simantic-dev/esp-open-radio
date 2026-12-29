#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e213_follow.py PORT TABLE [phy] [WATCHBASE] -- toggle every writable bit of the C5 Bluetooth MAC block alone (others at the reset default) and
print which other words of the watched 4 KB block change within one tick. Own firmware fw/poke, own writes only.
With `phy`: after esp_phy_enable(PHY_MODEM_BT) (vendor PHY library on; what it writes is not recorded)."""
import sys, re
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, RST = 0x600a1000, RST_CONF
args = sys.argv[3:]; phy = "phy" in args; watch = next((int(a, 16) for a in args if a != "phy"), BASE)
tab = {}
for l in open(sys.argv[2]):
    m = re.match(r"MACW \+(0x[0-9a-f]+) ([0-9a-f]{8}) writable ([0-9a-f]{8})", l)
    if m: tab[int(m[1], 16)] = (int(m[2], 16), int(m[3], 16))
f = Fw(sys.argv[1]); print(f.cmd("m b"), flush=True)
if phy: print(f.cmd("p b", 20), flush=True)
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
pulse(15, 16)
quiet = f.cmd(f"t {BASE + 0xffc:x} {tab[0xffc][0]:x} {watch:x} 400 1").split()[1:]
print("BASELINE (no write) changes: " + (" ".join(f"+{int(quiet[i], 16) - watch:#05x}" for i in range(0, len(quiet), 3)) or "none"), flush=True)
noisy = {int(quiet[i], 16) for i in range(0, len(quiet), 3)}
n = 0
for off, (dflt, mask) in sorted(tab.items()):
    for b in range(32):
        if not mask >> b & 1: continue
        n += 1
        try: t = f.cmd(f"t {BASE + off:x} {dflt ^ 1 << b:x} {watch:x} 400 1").split()[1:]
        except TimeoutError as e: print(f"BIT +{off:#05x}[{b}]: NO REPLY ({e}); board reset", flush=True); f.open(); f.cmd("m b"); phy and f.cmd("p b", 20); continue
        ch = [(int(t[i], 16), t[i + 1], t[i + 2]) for i in range(0, len(t), 3) if int(t[i], 16) not in noisy]
        if ch: print(f"BIT +{off:#05x}[{b}] {'set' if not dflt >> b & 1 else 'cleared'}: " + "; ".join(f"+{a - watch:#05x} {x}->{y}" for a, x, y in ch), flush=True)
    back = f.r(BASE + off)[0]
    if back != dflt: print(f"STUCK +{off:#05x}: reads {back:08x} after the old value was written back (default {dflt:08x})", flush=True); pulse(15, 16)
print(f"DONE {n} bits")
