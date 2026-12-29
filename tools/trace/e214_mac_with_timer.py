#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_mac_with_timer.py PORT [phy] -- C5 Bluetooth MAC block: the two start commands (+0x004[0], +0x000[0]) and then +0x008[0],
with the three Bluetooth timer units stopped and running, and with the six words at +0x9a0 clear and set. Prints the MAC words
that change at once and 800 ms later, and the published interrupt status word. Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
M, T, RST, INT, TICK = 0x600a1000, 0x600a8400, RST_CONF, INT_STATUS, TICK_ADDR
f = Fw(sys.argv[1]); f.cmd("m b")
if "phy" in sys.argv: print(f.cmd("p b", 20), flush=True)
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
def mac(): return [x for i in range(16) for x in f.r(M + 0x100 * i, 0x40)]
def wait(ms): f.cmd(f"d {TICK:x} 1 {ms}")
def diff(a, b): return " ".join(f"+{4*j:#05x} {a[j]:08x}->{b[j]:08x}" for j in range(1024) if a[j] != b[j]) or "none"
def timers(on):
    for u in range(3): f.w(T + 0x70 * u + (0 if on else 4), 1)
pulse(15, 16, 30); d = mac()
for tim in (False, True):
    for name, off in (("+0x004[0]", 4), ("+0x000[0]", 0)):
        for entries in (False, True):
            pulse(15, 16, 30); timers(tim)
            if entries:
                for k in range(6): f.w(M + 0x9a0 + 8 * k, 0x08000 * (k + 1)); f.w(M + 0x9a4 + 8 * k, 0x80000000)
            a = mac(); ia = f.r(INT)[0]; f.w(M + off, 1); b = mac(); wait(800); c = mac(); ic = f.r(INT)[0]
            print(f"timers {'running' if tim else 'stopped'}, entries {'set' if entries else 'clear'}, {name}: at once {diff(a, b)} | 800 ms later {diff(b, c)} | INT {ia:x}->{ic:x}", flush=True)
            f.w(M + 8, 1); e = mac(); print(f"    then +0x008[0]: {diff(c, e)} INT {f.r(INT)[0]:x}", flush=True)
pulse(15, 16, 30); print("DONE")
