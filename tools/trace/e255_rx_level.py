#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e255_rx_level.py ROUNDS LEVELS SETTING ... -- (with DUT=esp32c6 in the environment the two boards change places) C5 receive against a sender of known strength (the C6, +0x50c = each of LEVELS, hex, comma separated).
SETTING: BTBB writes on top of the reset default, OFFSET=VALUE[+...] in hex, or "default", or "call" (esp_btbb_enable(), always run last).
Per level and setting ROUNDS turns of 25 receives of 10 ms while the C6 sends a 37-byte packet every ms: packets with a good CRC, with a bad one, none."""
import collections, os, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
rounds, levels, arms = int(sys.argv[1]), [int(x, 16) for x in sys.argv[2].split(",")], sys.argv[3:]
dut = os.environ.get("DUT", "esp32c5"); a, b = Node("esp32c5" if dut == "esp32c6" else "esp32c6"), Node(dut); a.load(bytes([2, 37]) + bytes(range(37))); b.m(0x854, 10600); dut == "esp32c5" and b.f.w(B + 0x82c, 0x59038045)   # C5: the reset value back, the arms start from the default; C6: from E253's four writes
got = collections.defaultdict(collections.Counter)
def arm(name):
    ws = [] if name in ("default", "call") else [tuple(int(x, 16) for x in y.split("=")) for y in name.split("+")]
    old = [(o, b.f.r(B + o)[0]) for o, _ in ws]
    for o, v in ws: b.f.w(B + o, v)
    a.send(700 if dut == "esp32c5" else 1500)
    for _ in range(25): got[name, lv][b.rx()] += 1
    a.done()
    for o, v in old: b.f.w(B + o, v)
def turn(names):
    global lv
    for lv in levels:
        a.m(0x50c, lv)
        for x in names: arm(x)
for _ in range(rounds): turn([x for x in arms if x != "call"])
if "call" in arms:
    b.f.cmd("e", 20)
    for _ in range(rounds): turn(["call"])
for x in arms: print(f"{x:34s} " + " | ".join(f"{lv:x}: {got[x, lv]['good']:3d} good {got[x, lv]['bad']:2d} bad {got[x, lv][None]:2d} none" for lv in levels), flush=True)
