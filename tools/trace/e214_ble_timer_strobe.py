#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_ble_timer_strobe.py PORT [VALUE] -- C5 Bluetooth timer block 0x600a8400: after RST_BLE_TIMER, VALUE (default ffffffff) written
to each of the 128 words in turn, also the ones that hold nothing; words of the block that differ 20 ms later, words that count,
and the Bluetooth bits of the published interrupt status word. Own firmware fw/poke, PHY off."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, N, RST, INT = 0x600a8400, 0x80, RST_CONF, INT_STATUS
SRC = {4: "BT_MAC", 5: "BT_BB", 6: "BT_BB_NMI", 7: "LP_TIMER", 8: "COEX", 9: "BLE_TIMER", 10: "BLE_SEC"}
VAL = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0xffffffff
f = Fw(sys.argv[1]); f.cmd("m b")
def pulse(bit=30): v = f.r(RST)[0]; f.w(RST, v | 1 << bit); f.w(RST, v & ~(1 << bit))
def block(): return f.r(BASE, 0x40) + f.r(BASE + 0x100, 0x40)
def ints(): v = f.r(INT)[0]; return " ".join(n for b, n in SRC.items() if v >> b & 1) or "none"
pulse(); default = block()
for i in range(N):
    pulse(); f.w(BASE + 4 * i, VAL); now = block()
    t = f.cmd(f"d {BASE:x} {N:x} 20").split()[1:]; cnt = {int(t[k], 16) - BASE for k in range(0, len(t), 3)}; irq = ints()
    ch = [f"+{4 * k:#05x} {default[k]:08x}->{now[k]:08x}" for k in range(N) if now[k] != default[k] and k != i and 4 * k not in cnt]
    if ch or cnt or irq != "none":
        print(f"WORD +{4 * i:#05x} <- {VAL:08x}: " + " ".join(ch) + (" counting " + " ".join(f"+{o:#05x}" for o in sorted(cnt)) if cnt else "") + (f" INT {irq}" if irq != "none" else ""), flush=True)
pulse(); print("DONE")
