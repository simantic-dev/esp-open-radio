#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_timer_start.py PORT [lp] -- C5 Bluetooth timer block 0x600a8400: which word starts a counter. After RST_BLE_TIMER, 1 and then
all ones written to each word of the block in turn, then two captures of unit 0 (+0x010[0], read +0x040). With "lp" the low-power
timer clock is selected and enabled first (MODEM_LPCON_LP_TIMER_CONF, CLK_CONF bit 3). Own firmware fw/poke, PHY off."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
U, RST, INT = 0x600a8400, RST_CONF, INT_STATUS
f = Fw(sys.argv[1]); f.cmd("m b")
lp = len(sys.argv) > 2
if lp: f.w(0x600af004, (1499 << 4) | 4); f.w(0x600af018, f.r(0x600af018)[0] | 8)
def pulse(bit=30): v = f.r(RST)[0]; f.w(RST, v | 1 << bit); f.w(RST, v & ~(1 << bit))
def cap(): f.w(U + 0x10, 1); a = f.r(U + 0x40)[0]; f.w(U + 0x10, 1); return a, f.r(U + 0x40)[0]
pulse(); print("baseline capture", [hex(x) for x in cap()], "lp" if lp else "no lp", flush=True)
for off in range(0, 0x200, 4):
    if 0x10 <= off % 0x70 + (0 if off < 0x10 else 0) <= 0x20 and off < 0x24: continue   # unit 0 capture strobes themselves
    for val in (1, 0xffffffff):
        pulse(); f.w(U + off, val); a, b = cap(); i = f.r(INT)[0]
        if a or b or i & 0x7f0: print(f"+{off:#05x} <- {val:x}: capture {a:x} then {b:x}" + (f" INT {i:08x}" if i & 0x7f0 else ""), flush=True)
pulse(); print("DONE")
