#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_start_bits.py PORT START_OFFSET [FROM_OFFSET] -- C5 Bluetooth MAC block: which single writable bit changes what a start command does.
PHY on, the three Bluetooth timer units running. For each writable bit of docs/reference/e213-c5-bt-mac-table.txt: both MAC reset bits,
the bit inverted, bit 0 of START_OFFSET (0 or 4) written, then 5 ms later the state words +0x100..+0x13c, the read-only status
words and the Bluetooth bits of the published interrupt status word are compared with the same start and no bit inverted.
A bit after which the firmware stops answering is reported with the reset reason of the next boot, and the pass goes on.
Own firmware fw/poke, own writes only; values are printed for MAC words only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR, MAC_TABLE

M, T, RST, INT, TICK = 0x600a1000, 0x600a8400, RST_CONF, INT_STATUS, TICK_ADDR
START = int(sys.argv[2], 16)
table = {}
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/" + MAC_TABLE):
    if l.startswith("MACW"): t = l.split(); table[int(t[1], 16)] = (int(t[2], 16), int(t[4], 16))
FROM = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0
def boot():
    global f, rst
    for _ in range(3):
        try: f = Fw(sys.argv[1]); break
        except Exception: pass
    boot_log = [l for l in f.log if l.startswith("rst:")]
    f.cmd("m b"); f.cmd("p b", 20); rst = f.r(RST)[0]
    for u in range(3): f.w(T + 0x70 * u, 1)
    return " ".join(boot_log)
boot()
def see():
    f.cmd(f"d {TICK:x} 1 5")
    return f.r(M + 0x100, 0x10) + f.r(M + 0x960, 2) + f.r(M + 0xa38, 1) + f.r(M + 0xa8c, 2) + f.r(M + 0xaa8, 1) + f.r(M + 0xadc, 1) + [f.r(INT)[0] & 0x7f0]
NAMES = [f"+{0x100 + 4 * i:#05x}" for i in range(16)] + ["+0x960", "+0x964", "+0xa38", "+0xa8c", "+0xa90", "+0xaa8", "+0xadc", "INT"]
def run(off=None, bit=0):
    f.w(RST, rst | 3 << 15); f.w(RST, rst)
    if off is not None: f.w(M + off, table[off][0] ^ 1 << bit)
    f.w(M + START, 1); return see()
base = run(); print(f"BASELINE start +{START:#05x}[0]: " + " ".join(f"{n}={v:x}" for n, v in zip(NAMES, base) if v), flush=True); n = 0
for off, (dflt, mask) in sorted(table.items()):
    for bit in range(32):
        if not mask >> bit & 1: continue
        if off < FROM: continue
        n += 1
        try: got = run(off, bit)
        except Exception: print(f"BIT +{off:#05x}[{bit}] {'cleared' if dflt >> bit & 1 else 'set'}: the firmware stops answering; next boot: {boot()}", flush=True); continue
        ch = [f"{nm} {a:x}->{b:x}" for nm, a, b in zip(NAMES, base, got) if a != b and nm != f"+{off:#05x}"]
        if ch: print(f"BIT +{off:#05x}[{bit}] {'cleared' if dflt >> bit & 1 else 'set'}: " + " ".join(ch), flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); print(f"DONE {n} bits")
