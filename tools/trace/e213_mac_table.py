#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e213_mac_table.py PORT OUT [BASE BIT...] -- the block the Bluetooth MAC reset bits act on (C5, 0x600a1000..0x600a1fff), own firmware fw/poke, own writes only.
1. default: both MAC reset bits pulsed, block read twice (words that differ = live).
2. writable bits per word (all ones, all zeros, default back).
3. each reset bit alone after every writable word was inverted: words back at the default.
4. repeat period of the writable masks.
OUT gets the table: MACW offset default writable-mask."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, N, RST = 0x600a1000, 1024, RST_CONF
BITS = (15, 16)
if len(sys.argv) > 3: BASE, BITS = int(sys.argv[3], 16), tuple(int(b) for b in sys.argv[4:])   # another block and its reset bits (baseband: 600a2000 17 18)
f = Fw(sys.argv[1]); print(f.cmd("m b"), flush=True)
def rd(): return [w for o in range(0, N, 64) for w in f.r(BASE + 4 * o, 64)]
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
pulse(*BITS)
d0 = rd(); d1 = rd(); assert len(d0) == N == len(d1), (len(d0), len(d1))
live = [i for i in range(N) if d0[i] != d1[i]]
print(f"DEFAULT non-zero words {sum(1 for v in d0 if v)}, live {len(live)}: " + " ".join(f"+{4 * i:#05x}" for i in live), flush=True)
mask = [0] * N
for i in range(N):
    a = BASE + 4 * i; hi = f.w(a, 0xffffffff); lo = f.w(a, 0); f.w(a, d0[i]); mask[i] = hi ^ lo
wr = [i for i in range(N) if mask[i]]
print(f"WRITABLE words {len(wr)}, bits {sum(bin(m).count('1') for m in mask)}; per 0x100: " + " ".join(f"+{r:#05x}:{sum(1 for i in wr if r <= 4 * i < r + 0x100)}" for r in range(0, 0x1000, 0x100)), flush=True)
pulse(*BITS); d2 = rd()
print(f"AFTER the mask pass and both reset bits: {sum(1 for i in range(N) if d2[i] != d0[i] and i not in live)} words differ from the default", flush=True)
for name, bits in (("none", ()), ("RST_BTMAC_APB(15)", (15,)), ("RST_BTMAC(16)", (16,)), ("RST_BTBB_APB(17)", (17,)), ("RST_BTBB(18)", (18,)), ("RST_BLE_TIMER(30)", (30,)), ("RST_ETM(22)", (22,)), ("RST_MODEM_SEC(29)", (29,))):
    for i in wr: f.w(BASE + 4 * i, ~d0[i] & 0xffffffff)
    x = rd(); dirty = [i for i in wr if x[i] != d0[i]]
    pulse(*bits); y = rd(); back = [i for i in dirty if y[i] == d0[i]]
    print(f"RST {name}: changed {len(dirty)}, back at default {len(back)}; per 0x100: " + " ".join(f"+{r:#05x}:{sum(1 for i in back if r <= 4 * i < r + 0x100)}/{sum(1 for i in dirty if r <= 4 * i < r + 0x100)}" for r in range(0, 0x1000, 0x100) if any(r <= 4 * i < r + 0x100 for i in dirty)), flush=True)
    pulse(*BITS)
for lo, hi in ((0, 0x400), (0x400, 0x800), (0x800, 0xc00), (0xc00, 0x1000), (0x400, 0x1000)):
    per = next((p for p in (0x40, 0x80, 0x100, 0x200) if all(mask[i] == mask[i + p // 4] for i in range(lo // 4, (hi - p) // 4))), None)
    print(f"PERIOD +{lo:#05x}..+{hi - 1:#05x}: {per and hex(per)}")
with open(sys.argv[2], "w") as o:
    for i in range(N):
        if d0[i] or mask[i]: o.write(f"MACW +{4 * i:#05x} {d0[i]:08x} writable {mask[i]:08x}{' live' if i in live else ''}\n")
