#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e215_reach.py PORT START_OFFSET [WORD_OFFSET] -- C5 Bluetooth MAC block: which MAC words reach the radio. PHY on. For each
writable word of docs/reference/e213-c5-bt-mac-table.txt: both MAC reset bits, the word's writable bits inverted, then bit 0 of
START_OFFSET (0 or 4) written while the front-end (0x600a0000), baseband (0x600a2000) and analog-control (0x600af000) blocks are
watched for 5 ms. A word is reported when the start then leaves a different set of words changed, or the same words with
different contents, than it does with the table untouched. With WORD_OFFSET: every value of that word's writable bits (up to 256
values) instead, and how many different outcomes there are. Addresses only: no value of a word outside the MAC block is printed.
Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

M, RST = 0x600a1000, RST_CONF
BLOCKS = {"fe": 0x600a0000, "bb": 0x600a2000, "ana": 0x600af000}
START = int(sys.argv[2], 16)
table = {}
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e213-c5-bt-mac-table.txt"):
    if l.startswith("MACW"): t = l.split(); table[int(t[1], 16)] = (int(t[2], 16), int(t[4], 16))
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]
def outcome(off=None, val=0):
    """What the start changes in each block: {(block, offset): value after}. Counting words are left out by the caller."""
    out = {}
    for name, base in BLOCKS.items():
        f.w(RST, rst | 3 << 15); f.w(RST, rst)
        if off is not None: f.w(M + off, val)
        t = f.cmd(f"t {M + START:x} 1 {base:x} 400 5", 8).split()[1:]
        for i in range(0, len(t), 3): out[(name, int(t[i], 16) - base)] = t[i + 2]
    return out
def fold(o): return o
def names(ks, most=10): ks = list(ks); return " ".join(f"{n}+{a:#05x}" for n, a in ks[:most]) + (f" and {len(ks) - most} more" if len(ks) > most else "")
base1, base2 = fold(outcome()), fold(outcome())
noisy = {k for k in set(base1) | set(base2) if base1.get(k) != base2.get(k)}   # counters and words that differ run to run
base = {k: v for k, v in base1.items() if k not in noisy}
print(f"BASELINE start +{START:#05x}[0]: {len(base)} words change; left out as unstable: " + (names(sorted(noisy)) or "none"), flush=True)
def differs(o):
    o = {k: v for k, v in fold(o).items() if k not in noisy}
    return sorted(k for k in set(o) | set(base) if o.get(k) != base.get(k))
if len(sys.argv) > 3:
    off = int(sys.argv[3], 16); dflt, mask = table[off]; bits = [b for b in range(32) if mask >> b & 1][:8]; seen = {}
    for n in range(1 << len(bits)):
        val = dflt & ~mask | sum(1 << b for i, b in enumerate(bits) if n >> i & 1)
        o = {k: v for k, v in fold(outcome(off, val)).items() if k not in noisy}
        seen.setdefault(tuple(sorted(o.items())), []).append(val)
    vary = sorted({k for o in seen for k, _ in o} - {k for k in base if all(dict(o).get(k) == base[k] for o in seen)})
    print(f"WORD +{off:#05x}, bits {bits}: {1 << len(bits)} values give {len(seen)} different outcomes; words that vary: " + names(vary, 16), flush=True)
    for o, vals in sorted(seen.items(), key=lambda x: x[1][0])[:40]: print("   values " + " ".join(f"{v:x}" for v in vals[:24]) + (" ..." if len(vals) > 24 else ""), flush=True)
    sys.exit()
for off, (dflt, mask) in sorted(table.items()):
    if not mask: continue
    d = differs(outcome(off, dflt ^ mask))
    if d: print(f"WORD +{off:#05x} <- {dflt ^ mask:08x}: {len(d)} words differ: " + names(d), flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); print("DONE")
