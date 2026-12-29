#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e215_latency.py PORT [words | bits OFFSET | field OFFSET LOW WIDTH | pointer [BYTE]] -- C5 Bluetooth MAC block: how long after a command its event word is set, in microseconds, timed on
the chip by the `u` command of fw/poke (smallest of 5 runs). PHY on. Rows: +0x000[0] and +0x004[0] to +0x100; then, 2 ms after
+0x000[0], +0x008[0] to +0x104 and to +0x10c; and with +0x200[0] set, +0x000[0] to +0x104 and to +0x10c.
With "words": for each writable word of docs/reference/e213-c5-bt-mac-table.txt, its writable bits inverted, the time from
+0x000[0] to +0x100 and from +0x008[0] to +0x104 and to +0x10c again; a word is printed when one moves by more than 2 us.
With "bits OFFSET": the same three times for each writable bit of that word inverted alone. With "field OFFSET LOW WIDTH": for every
value of that field (at most 64, spread evenly when the field is wider). With "pointer": the firmware's RAM buffer is filled with
BYTE (default 10 hex) and its address is written to each word whose low 16 bits are writable, first alone and then with the
top 12 bits of the address in +0x844 (which resets to 3fc00000); a word is printed when a time moves.
Own firmware, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR, MAC_TABLE

M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
table = {}
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/" + MAC_TABLE):
    if l.startswith("MACW"): t = l.split(); table[int(t[1], 16)] = (int(t[2], 16), int(t[4], 16))
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]
def reset(): f.w(RST, rst | 3 << 15); f.w(RST, rst)
def timed(cmd, ev, pre=(), runs=5):
    """pre: (offset, value) writes after the reset; cmd: command offset; ev: event offset. Smallest time in us, or None."""
    best = None
    for _ in range(runs):
        reset()
        for o, v in pre: f.w(M + o, v)
        if cmd == 8 and (0x200, 1) not in pre: f.w(M, 1); f.cmd(f"d {TICK:x} 1 2")
        c, _, per = f.cmd(f"u {M + cmd:x} 1 {M + ev:x} 1").split()[1:]
        if int(c): best = min(best or 1e9, int(c) / int(per))
    return best
def show(x): return "never" if x is None else f"{x:.1f}"
if len(sys.argv) < 3:
    print(f"+0x000[0] to +0x100: {show(timed(0, 0x100))} us;  +0x004[0] to +0x100: {show(timed(4, 0x100))} us", flush=True)
    print(f"+0x000[0], 2 ms, +0x008[0] to +0x104: {show(timed(8, 0x104))} us; to +0x10c: {show(timed(8, 0x10c))} us", flush=True)
    print(f"+0x200[0] set, +0x000[0] to +0x100: {show(timed(0, 0x100, ((0x200, 1),)))} us; to +0x104: {show(timed(0, 0x104, ((0x200, 1),)))} us; to +0x10c: {show(timed(0, 0x10c, ((0x200, 1),)))} us", flush=True)
    print(f"+0x004[0], 2 ms... +0x004[0] then +0x008[0] to +0x13c: {show(timed(8, 0x13c, ((4, 1),)))} us", flush=True)
    sys.exit()
def three(pre=(), runs=3): return timed(0, 0x100, pre, runs), timed(8, 0x104, pre, runs), timed(8, 0x10c, pre, runs)
def line(t): return f"to +0x100 {show(t[0])} us, +0x008[0] to +0x104 {show(t[1])} us, to +0x10c {show(t[2])} us"
def moved(t): return any(x is None or abs(x - y) > 2 for x, y in zip(t, t0))
t0 = three(runs=5); print("BASELINE " + line(t0), flush=True)
if sys.argv[2] == "words":
    for off, (dflt, mask) in sorted(table.items()):
        if not mask or off in (0x200, 0x304): continue
        t = three(((off, dflt ^ mask),))
        if moved(t): print(f"WORD +{off:#05x} <- {dflt ^ mask:08x}: " + line(t), flush=True)
elif sys.argv[2] == "pointer":
    byte = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0x10; buf = int(f.cmd("b").split()[1], 16)
    for i in range(16): f.w(buf + 4 * i, byte * 0x01010101)
    print(f"buffer filled with {byte:02x}", flush=True)
    for base in ((), ((0x844, buf & 0xfff00000),)):   # +0x844: top 12 bits writable, resets to 3fc00000
        t1 = three(base); print(("+0x844 <- %08x: " % base[0][1] if base else "+0x844 as reset: ") + line(t1), flush=True)
        for off, (dflt, mask) in sorted(table.items()):
            if mask & 0xffff != 0xffff or off in (0x304, 0x518, 0x650): continue
            t = three(base + ((off, buf & mask),))
            if any(x is None or y is None or abs(x - y) > 2 for x, y in zip(t, t1)): print(f"WORD +{off:#05x} <- {buf & mask:08x}: " + line(t), flush=True)
elif sys.argv[2] == "bits":
    off = int(sys.argv[3], 16); dflt, mask = table[off]; print(f"WORD +{off:#05x} after reset {dflt:08x}, writable {mask:08x}", flush=True)
    for b in range(32):
        if not mask >> b & 1: continue
        t = three(((off, dflt ^ 1 << b),))
        if moved(t): print(f"BIT +{off:#05x}[{b}] <- {~dflt >> b & 1}: " + line(t), flush=True)
else:
    off, lo, width = int(sys.argv[3], 16), int(sys.argv[4]), int(sys.argv[5]); dflt = table[off][0]; n = 1 << width
    for v in sorted({i * (n - 1) // 63 for i in range(64)} if n > 64 else range(n)):
        print(f"FIELD +{off:#05x}[{lo + width - 1}:{lo}] = {v}: " + line(three(((off, dflt & ~((n - 1) << lo) | v << lo),))), flush=True)
reset(); print("DONE")
