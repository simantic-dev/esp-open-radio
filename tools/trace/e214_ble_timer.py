#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_ble_timer.py PORT [table|bits] -- the C5 Bluetooth timer block at 0x600a8400 (found by toggling CLK_BLE_TIMER_EN, e214_clocks.py).
table: value after RST_BLE_TIMER, writable bits, words that count, and whether the reset bit restores it (TIMW offset value mask).
bits:  after the reset bit, each writable bit set alone: words of the block that change or start counting, and the Bluetooth bits of
       the published interrupt status word. Own firmware fw/poke, PHY off, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, N, RST, INT = 0x600a8400, 0x80, RST_CONF, INT_STATUS
SRC = {4: "BT_MAC", 5: "BT_BB", 6: "BT_BB_NMI", 7: "LP_TIMER", 8: "COEX", 9: "BLE_TIMER", 10: "BLE_SEC"}
f = Fw(sys.argv[1]); f.cmd("m b")
def pulse(bit=30): v = f.r(RST)[0]; f.w(RST, v | 1 << bit); f.w(RST, v & ~(1 << bit))
def block(): return f.r(BASE, 0x40) + f.r(BASE + 0x100, 0x40)
def counting(ms=50): t = f.cmd(f"d {BASE:x} {N:x} {ms}").split()[1:]; return {int(t[i], 16) - BASE for i in range(0, len(t), 3)}
def ints(): v = f.r(INT)[0]; return " ".join(n for b, n in SRC.items() if v >> b & 1) or "none"
pulse(); default = block(); live = counting()
if (sys.argv[2:] or ["table"])[0] == "table":
    print(f"# DEFAULT non-zero words {sum(1 for v in default if v)}, counting: " + (" ".join(f"+{o:#05x}" for o in sorted(live)) or "none") + f"; INT {ints()}")
    mask = []
    for i in range(N):
        a = BASE + 4 * i; hi = f.w(a, 0xffffffff); lo = f.w(a, 0); f.w(a, default[i]); mask.append(hi ^ lo)
    print(f"# WRITABLE words {sum(1 for m in mask if m)}, bits {sum(bin(m).count('1') for m in mask)}")
    left = block(); print(f"# AFTER the mask pass, before the reset bit: {sum(1 for a, b in zip(left, default) if a != b)} words differ from the default; counting: " + (" ".join(f"+{o:#05x}" for o in sorted(counting())) or "none") + f"; INT {ints()}")
    for bit, name in ((30, "RST_BLE_TIMER"),):
        for i, m in enumerate(mask):
            if m: f.w(BASE + 4 * i, ~default[i] & 0xffffffff)
        dirty = [i for i, v in enumerate(block()) if v != default[i]]
        pulse(bit); now = block()
        print(f"# RST {name}({bit}): changed {len(dirty)}, back at default {sum(1 for i in dirty if now[i] == default[i])}; counting after: " + (" ".join(f"+{o:#05x}" for o in sorted(counting())) or "none"))
    for i in range(N):
        if default[i] or mask[i]: print(f"TIMW +{4 * i:#05x} {default[i]:08x} writable {mask[i]:08x}")
    sys.exit()
table = {}
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e214-c5-ble-timer-table.txt"):
    if l.startswith("TIMW"): t = l.split(); table[int(t[1], 16)] = int(t[4], 16)
print(f"BASELINE (no write): counting {sorted(live)} INT {ints()}", flush=True); n = 0
for off, m in sorted(table.items()):
    for b in range(32):
        if not m >> b & 1: continue
        pulse(); n += 1
        f.w(BASE + off, default[off // 4] ^ 1 << b); now = block(); cnt = counting(20); i = ints()
        ch = [f"+{4 * k:#05x} {default[k]:08x}->{now[k]:08x}" for k in range(N) if now[k] != default[k] and 4 * k != off and 4 * k not in cnt]
        if ch or cnt or i != "none":
            print(f"BIT +{off:#05x}[{b}] {'set' if not default[off // 4] >> b & 1 else 'cleared'}: " + " ".join(ch) + (" counting " + " ".join(f"+{o:#05x}" for o in sorted(cnt)) if cnt else "") + (f" INT {i}" if i != "none" else ""), flush=True)
pulse(); print(f"DONE {n} bits")
