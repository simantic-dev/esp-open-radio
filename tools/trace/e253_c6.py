#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e253_c6.py PORT base | words FROM TO | try SETTING ... | sweep OFF SHIFT FROM TO -- C6: which baseband words (0x600a2000) receive needs, by our own writes from the
reset default, without esp_btbb_enable(). At the default nothing is received; after the call nearly every start is.
  base    20 starts at the default, after the call, and after the block's reset bits again
  words   each writable word alone written all ones, zeros and inverted, 3 starts on channel 37 each; prints every value that received
  try     each SETTING (OFFSET=VALUE[+OFFSET=VALUE...], hex) in turn with the default, 20 starts each, 2 turns
  sweep   OFF SHIFT FROM TO: the 8 bits at SHIFT of one word through the values FROM..TO, 4 starts each, the other bits as found; with tx at the end +0x008[19] is cleared first
A start counts when a packet with a good CRC came within 100 ms. Table: docs/reference/e253-c6-bt-baseband-table.txt.
Own firmware fw/poke, own writes only; nothing is read from the baseband block after the call."""
import os, sys, time
os.environ["POKE_CHIP"] = "esp32c6"
sys.path.insert(0, __file__.rsplit("/", 2)[0])
from fw_poke import Fw, MAC_SETUP, RST_CONF as RST
M, B = 0x600a1000, 0x600a2000
f = Fw(sys.argv[1]); mode = sys.argv[2]
def reset(bits): r = f.r(RST)[0] & ~(0xf << 15); f.w(RST, r | bits << 15); f.w(RST, r)
f.cmd("m b"); reset(0xc); f.cmd("p b", 20); buf = int(f.cmd("b").split()[1], 16); reset(3)
for o, v in ((0x844, buf & 0xfff00000), (0x834, buf & 0xfffff), (0x200, 1), (0x508, 0), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff), (0x554, 0x65), (0x530, 1)) + MAC_SETUP: f.w(M + o, v)
def rx(n):
    k = 0
    for _ in range(n):
        for x in (0x130, 0x10c, 0x104, 0x100): f.w(M + x, 0)
        f.cmd(f"u {M + 4:x} 1 {M + 0x10c:x} 1"); k += f.r(M + 0x130)[0] != 0; f.w(M + 0x10, 1)
    return k
T = []
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e253-c6-bt-baseband-table.txt"):
    x = l.split()
    if x and x[0] == "MACW" and int(x[4], 16): T.append((int(x[1], 16), int(x[2], 16), int(x[4], 16)))
T = [t for t in T if t[0] < 0x200 or 0x800 <= t[0] < 0x900 or 0xc00 <= t[0] < 0xd00]   # without the mirrors
if mode == "base":
    print(f"default {rx(20)} of 20"); f.cmd("e", 20); print(f"after esp_btbb_enable() {rx(20)} of 20"); reset(0xc); print(f"block reset {rx(20)} of 20")
if mode == "words":
    a, b = int(sys.argv[3]), int(sys.argv[4]); t0 = time.time(); print(f"{len(T)} words; default {rx(6)} of 6", flush=True)
    for o, d, m in T[a:b]:
        for v in dict.fromkeys((d | m, d & ~m, d ^ m)):
            if v == d: continue
            old = f.r(B + o)[0]; f.w(B + o, v); k = rx(3); f.w(B + o, old)   # the PHY call writes in this block too: put back what was there, unprinted
            if k: print(f"+{o:#05x} <- {v:08x} (default {d:08x}): {k} of 3", flush=True)
    print(f"default again {rx(6)} of 6; words {a} to {min(b, len(T))}; {time.time() - t0:.0f} s")
if mode == "try":
    for _ in range(2):
        for s in ["", *sys.argv[3:]]:
            ws = [tuple(int(x, 16) for x in y.split("=")) for y in s.split("+")] if s else []
            old = [(o, f.r(B + o)[0]) for o, _ in ws]
            for o, v in ws: f.w(B + o, v)
            k = rx(20)
            for o, v in old: f.w(B + o, v)
            print(f"{s or 'default'}: {k} of 20", flush=True)
if mode == "sweep":
    if "tx" in sys.argv: f.w(B + 8, f.r(B + 8)[0] & ~(1 << 19))   # bit 19 of +0x008 clear: the block transmits (E253)
    o, sh, a, b = (int(x, 0) for x in sys.argv[3:7]); old = f.r(B + o)[0]; hit = []
    for v in range(a, b):
        f.w(B + o, old & ~(0xff << sh) | v << sh); k = rx(4)
        if k: hit.append(f"{v:#04x}: {k}")
    f.w(B + o, old); print(f"+{o:#05x} bits {sh + 7}:{sh}, values {a:#04x} to {b - 1:#04x}, 4 starts each: received at {', '.join(hit) or 'none'}; default {rx(6)} of 6")
