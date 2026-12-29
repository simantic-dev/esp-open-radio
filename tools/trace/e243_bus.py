#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E243: does the C6's analog bus answer on a fresh connection? usage: e243_bus.py PORT N
N connections for each of four treatments of MODEM_LPCON_I2C_MST_CLK_CONF bit 0 (the 160 MHz clock select) before the first
transaction: not written, written 0, written 1 then 0, written 1 (what tools/phy_poke.py now does). One read of 0x61.0 each;
after a failure, bit 0 set and the master reset (MODEM_LPCON_RST_CONF bit 2), read again."""
import sys, io, contextlib, pathlib
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
import phy_poke as pp
RST, SEL160, I2C1 = 0x600af024, 0x600af010, 0x600af804
pp.PROFILE["ESP32-C6"]["clk"] = pp.PROFILE["ESP32-C6"]["clk"][:2]   # without the clock select that phy_poke.py sets since this experiment
rd = lambda c: c.rd(0x61, 0, pp.SEL[0x61])
for name, writes in (("not written", ()), ("written 0", (0,)), ("written 1 then 0", (1, 0)), ("written 1", (1,))):
    ok = fixed = 0; n = int(sys.argv[2])
    for i in range(n):
        with contextlib.redirect_stdout(io.StringIO()): c = pp.Chip(sys.argv[1])
        for v in writes: c.w(SEL160, v)
        a = rd(c); b = None; ok += a is not None
        if a is None: c.w(SEL160, 1); c.w(RST, c.r(RST) | 4); c.w(RST, c.r(RST) & ~4); b = rd(c); fixed += b is not None
        print(f"clock select {name}, connection {i}: first read {'%02x' % a if a is not None else 'no answer'}" + ("" if a is not None else f"; after select = 1 and a master reset: {'%02x' % b if b is not None else 'no answer'}") + f"  I2C1_CTRL={c.r(I2C1):08x}", flush=True)
        c.esp._port.close()
    print(f"SUMMARY clock select {name}: first read answered on {ok} of {n} connections; recovered {fixed} of {n - ok}", flush=True)
