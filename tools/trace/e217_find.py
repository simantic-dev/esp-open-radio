#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e217_find.py PORT -- C5 Bluetooth MAC block: the two words receive needs beyond those of E216. Baseband block reset, PHY on,
esp_btbb_enable() (firmware commands p b, e), the words of E216 for channel 37, +0x200[0] set.
1. Each writable word of docs/reference/e213-c5-bt-mac-table.txt inverted alone, +0x004[0] written and the address event +0x104
   awaited for at most 100 ms on the chip, in a room with several advertisements per 100 ms on channel 37. Printed: words with
   which +0x104 sets, or the event words +0x100..+0x13c end up different from the untouched run.
2. With +0x530 = 1: each 20-bit word +0x830..+0x840 pointed at its own 0x200-byte slot of the firmware's RAM buffer, three starts;
   printed: the slot whose first bytes changed, with the header's PDU type and the length byte only.
Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

M, RST = 0x600a1000, RST_CONF
SET = {0x200: 1, 0x508: 0, 0x51c: 0x89bed600, 0x524: 0x8e, 0x518: 0x020300ff, 0x554: 0x65}
PTR = (0x830, 0x834, 0x838, 0x83c, 0x840)
table = {}
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e213-c5-bt-mac-table.txt"):
    if l.startswith("MACW"): t = l.split(); table[int(t[1], 16)] = (int(t[2], 16), int(t[4], 16))
f = Fw(sys.argv[1]); f.cmd("m b"); rst = f.r(RST)[0]; f.w(RST, rst | 3 << 17); f.w(RST, rst)   # baseband block back to its default (E212)
print(f.cmd("p b", 20), flush=True); print(f.cmd("e", 20), flush=True); buf = int(f.cmd("b").split()[1], 16)
def ev(): return " ".join(f"+{0x100 + 4 * i:#05x}={v:x}" for i, v in enumerate(f.r(M + 0x100, 0x10)) if v) or "all zero"
def rx(pre=(), event=0x104):
    f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(M + 0x844, buf & 0xfff00000)
    for o, v in tuple(SET.items()) + tuple(pre): f.w(M + o, v)
    c, _, per = f.cmd(f"u {M + 4:x} 1 {M + event:x} 1").split()[1:]
    return (f"+{event:#05x} after {int(c) / int(per) / 1000:.1f} ms" if int(c) else f"+{event:#05x} never"), ev()
base = rx(); print("UNTOUCHED " + "; events ".join(base), flush=True)
for off, (dflt, mask) in sorted(table.items()):
    if not mask or off in (0x304, 0x844) or off in PTR: continue
    dflt = SET.get(off, dflt); r = rx(((off, dflt ^ mask),))
    if r[0] != base[0] or r[1] != base[1]: print(f"WORD +{off:#05x} <- {dflt ^ mask:08x}: " + "; events ".join(r), flush=True)
for k in range(3):
    for s in range(len(PTR)):
        for i in range(4): f.w(buf + 0x200 * s + 4 * i, 0xa5a5a5a5)
    r = rx(((0x530, 1),) + tuple((o, (buf & 0xfffff) + 0x200 * s) for s, o in enumerate(PTR)), 0x10c)
    for s, o in enumerate(PTR):
        w = f.r(buf + 0x200 * s, 4)
        if w != [0xa5a5a5a5] * 4: print(f"POINTERS, start {k}: {r[0]}; the slot of +{o:#05x} changed: PDU type {w[0] & 0xf}, length byte {w[0] >> 8 & 0xff}", flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); print("DONE")
