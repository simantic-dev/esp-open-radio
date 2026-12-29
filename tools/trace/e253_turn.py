#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e253_turn.py PORT arms | words FROM TO | try SETTING ... -- C6: does the block receive right after it has sent, and send right after it has
received? Firmware command a (E219): scannable advertising on 37, 38, 39, a receive 150 us after each, the response if a request to us came.
An active scanner has to run next to the board (tools/ble_scan or any bleak scan).
  arms    E253's three writes, then esp_btbb_enable() on top; 60 events each
  words   on top of the three writes, each writable baseband word alone written ones, zeros and inverted, 12 events each; prints requests > 0
  try     each SETTING (OFFSET=VALUE[+...], hex) on top of the three writes, 40 events, twice
Own firmware fw/poke, own writes only; what the vendor calls left in the block is put back unprinted."""
import os, re, sys, time
os.environ["POKE_CHIP"] = "esp32c6"
sys.path.insert(0, __file__.rsplit("/", 2)[0])
from fw_poke import Fw, MAC_SETUP, RST_CONF as RST
M, B = 0x600a1000, 0x600a2000
f = Fw(sys.argv[1]); mode = sys.argv[2]
def reset(bits): r = f.r(RST)[0] & ~(0xf << 15); f.w(RST, r | bits << 15); f.w(RST, r)
f.cmd("m b"); reset(0xc); f.cmd("p b", 20); buf = int(f.cmd("b").split()[1], 16)
A = bytes.fromhex("53e2c5eeffc0")   # c0:ff:ee:c5:e2:53
def load(at, b):
    b += bytes(-len(b) % 4)
    for i in range(0, len(b), 4): f.w(at + i, int.from_bytes(b[i:i + 4], "little"))
load(buf, bytes([0x46, 9]) + A + bytes.fromhex("020106")); load(buf + 0x100, bytes([0x44, 12]) + A + bytes.fromhex("050945323533"))   # ADV_SCAN_IND; SCAN_RSP with the name E253
def mac():
    reset(3)
    for o, v in ((0x844, buf & 0xfff00000), (0x830, buf & 0xfffff), (0x834, (buf + 0x400) & 0xfffff), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff), (0x50c, 0xf), (0x530, 1)) + MAC_SETUP: f.w(M + o, v)
mac(); f.w(B + 8, f.r(B + 8)[0] & ~(1 << 19)); f.w(B + 0xc, f.r(B + 0xc)[0] & ~(0x3f << 24) | 0x3e << 24); f.w(B + 0x8c8, 0)
def adv(n): return f.cmd(f"a {n:x} 14", 5 + n * 0.1)[2:]
if mode == "arms":
    print("three writes:          ", adv(60), flush=True); f.cmd("e", 20); mac(); print("after esp_btbb_enable():", adv(60), flush=True)
if mode == "words":
    T = []
    for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e253-c6-bt-baseband-table.txt"):
        x = l.split()
        if x and x[0] == "MACW" and int(x[4], 16):
            o = int(x[1], 16)
            if o < 0x200 or 0x800 <= o < 0x900 or 0xc00 <= o < 0xd00: T.append((o, int(x[2], 16), int(x[4], 16)))
    a, b = int(sys.argv[3]), int(sys.argv[4]); print("base:", adv(12), flush=True)
    for o, d, m in T[a:b]:
        for v in dict.fromkeys((d | m, d & ~m, d ^ m)):
            old = f.r(B + o)[0]; f.w(B + o, v); r = adv(12); f.w(B + o, old)
            if not re.search(r"requests 0 .* other 0 ", r): print(f"+{o:#05x} <- {v:08x} (default {d:08x}): {r}", flush=True)
    print(f"base: {adv(12)}; words {a} to {min(b, len(T))} of {len(T)}")
if mode == "try":
    for _ in range(2):
        for s in ["", *sys.argv[3:]]:
            ws = [tuple(int(x, 16) for x in y.split("=")) for y in s.split("+")] if s else []; old = [(o, f.r(B + o)[0]) for o, _ in ws]
            for o, v in ws: f.w(B + o, v)
            print(f"{s or 'three writes'}: {adv(40)}", flush=True)
            for o, v in old: f.w(B + o, v)
