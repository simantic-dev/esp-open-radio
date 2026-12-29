#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e213_strobe.py PORT [phy] [WATCHBASE] [VALUE] -- write VALUE (default all ones) to every word of the C5 Bluetooth MAC block in turn, including
the words that hold no value (candidates for write-only command bits), and print which words of the watched block change. The old value is
written back after each; after any change both MAC reset bits are pulsed. Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, RST = 0x600a1000, RST_CONF
args = sys.argv[2:]; phy = "phy" in args; rest = [a for a in args if a != "phy"]
watch = int(rest[0], 16) if rest else BASE; val = rest[1] if len(rest) > 1 else "ffffffff"
f = Fw(sys.argv[1]); print(f.cmd("m b"), flush=True)
if phy: print(f.cmd("p b", 20), flush=True)
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
pulse(15, 16)
for i in range(1024):
    try: t = f.cmd(f"t {BASE + 4 * i:x} {val} {watch:x} 400 1").split()[1:]
    except TimeoutError as e: print(f"WORD +{4 * i:#05x}: NO REPLY; board reset", flush=True); f.open(); f.cmd("m b"); phy and f.cmd("p b", 20); pulse(15, 16); continue
    if t:
        print(f"WORD +{4 * i:#05x} <- {val}: " + "; ".join(f"+{int(t[k], 16) - watch:#05x} {t[k + 1]}->{t[k + 2]}" for k in range(0, len(t), 3)), flush=True)
        pulse(15, 16)
print("DONE")
