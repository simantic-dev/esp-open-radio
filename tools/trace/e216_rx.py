#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e216_rx.py PORT [bits OFFSET] -- C5 Bluetooth MAC block: what the +0x004 start needs before an event follows +0x100. PHY on, the
address shortened to one byte (+0x518[18:16] = 0, so that noise alone should match it), +0x200[0] set, the firmware's RAM buffer
given through +0x844 and +0x830. For each writable word of docs/reference/e213-c5-bt-mac-table.txt, its writable bits inverted:
+0x004[0] is written and the firmware waits up to 100 ms for +0x104; a word is printed when +0x104 sets or the event words
+0x100..+0x13c end up different from the untouched run. With "bits OFFSET": the same for each writable bit of that word alone.
First of all, which of +0x004[0], +0x000[0] and +0x008[0] sets +0x13c. Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
table = {}
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e213-c5-bt-mac-table.txt"):
    if l.startswith("MACW"): t = l.split(); table[int(t[1], 16)] = (int(t[2], 16), int(t[4], 16))
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
def reset(): f.w(RST, rst | 3 << 15); f.w(RST, rst)
def ev(): return " ".join(f"+{0x100 + 4 * i:#05x}={v:x}" for i, v in enumerate(f.r(M + 0x100, 0x10)) if v) or "all zero"
def rx(pre=()):
    reset(); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff); f.w(M + 0x518, 0xff); f.w(M + 0x200, 1)
    for o, v in pre: f.w(M + o, v)
    c, _, per = f.cmd(f"u {M + 4:x} 1 {M + 0x104:x} 1").split()[1:]
    return (f"+0x104 after {int(c) / int(per):.1f} us" if int(c) else "+0x104 never"), ev()
if len(sys.argv) < 3:
    for chain in (0, 1):
        for seq in ((8,), (4,), (4, 0), (4, 8), (0, 0), (0, 4), (0, 8, 8)):
            reset(); f.w(M + 0x200, chain)
            for c in seq: f.w(M + c, 1); f.cmd(f"d {TICK:x} 1 2")
            print(f"+0x200[0] = {chain}, commands " + ", ".join(f"+{c:#05x}[0]" for c in seq) + ": events " + ev(), flush=True)
base = rx(); print("BASELINE " + "; events ".join(base), flush=True)
if len(sys.argv) < 3:
    for off, (dflt, mask) in sorted(table.items()):
        if not mask or off in (0x304, 0x518, 0x830, 0x844): continue
        r = rx(((off, dflt ^ mask),))
        if r != base: print(f"WORD +{off:#05x} <- {dflt ^ mask:08x}: " + "; events ".join(r), flush=True)
else:
    off = int(sys.argv[3], 16); dflt, mask = table[off]
    for b in range(32):
        if not mask >> b & 1: continue
        r = rx(((off, dflt ^ 1 << b),))
        if r != base: print(f"BIT +{off:#05x}[{b}] <- {~dflt >> b & 1}: " + "; events ".join(r), flush=True)
reset(); print("DONE")
