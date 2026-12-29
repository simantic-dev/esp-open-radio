#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_timer.py PORT -- the two counting words of the C5 modem window (E213): rate against the chip's own tick, what each published
reset bit does to them, and the Bluetooth bits of the published interrupt status word at rest. Own firmware fw/poke, PHY off."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

RST, INT = RST_CONF, INT_STATUS   # MODEM_SYSCON_MODEM_RST_CONF, INTERRUPT_CORE0_INT_STATUS_REG_0
SRC = {4: "BT_MAC", 5: "BT_BB", 6: "BT_BB_NMI", 7: "LP_TIMER", 8: "COEX", 9: "BLE_TIMER", 10: "BLE_SEC"}
f = Fw(sys.argv[1])
def ints(): v = f.r(INT)[0]; return " ".join(n for b, n in SRC.items() if v >> b & 1) or "none"
print("INT before the module clock: " + ints(), flush=True)
f.cmd("m b"); print("INT after the module clock: " + ints(), flush=True)
for a in (TICK_ADDR, 0x600af480):
    for ms in (100, 1000, 1000):
        t = f.cmd(f"d {a:x} 1 {ms}", 5).split()[1:]
        print(f"COUNT {a:08x} over {ms} ms: " + (f"{t[1]} -> {t[2]} = {(int(t[2], 16) - int(t[1], 16)) & 0xffffffff} counts" if t else "no change"), flush=True)
for bit, name in ((30, "RST_BLE_TIMER"), (16, "RST_BTMAC"), (15, "RST_BTMAC_APB"), (22, "RST_ETM")):
    v = f.r(RST)[0]; before = [f.r(a)[0] for a in (TICK_ADDR, 0x600af480)]
    f.w(RST, v | 1 << bit); held = [f.r(a)[0] for a in (TICK_ADDR, 0x600af480)]; held2 = [f.r(a)[0] for a in (TICK_ADDR, 0x600af480)]
    f.w(RST, v & ~(1 << bit)); after = [f.r(a)[0] for a in (TICK_ADDR, 0x600af480)]
    print(f"{name}({bit}): " + "; ".join(f"{a:08x} {b:08x} -> held {h:08x}, {h2:08x} -> released {x:08x}"
          for a, b, h, h2, x in zip((TICK_ADDR, 0x600af480), before, held, held2, after)) + "; INT " + ints(), flush=True)
