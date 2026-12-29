#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e214_clocks.py PORT -- which words of the C5 modem window change when one published clock bit is toggled by us:
MODEM_SYSCON_CLK_CONF (CLK_CONF) bits 30 CLK_BLE_TIMER_EN and 22 CLK_ETM_EN, MODEM_LPCON_CLK_CONF (0x600af018) bit 3
CLK_LP_TIMER_EN. Addresses only for words outside the Bluetooth MAC block. Own firmware fw/poke, PHY off."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

PORT = sys.argv[1]
BLOCKS = [0x600a0000 + 0x1000 * i for i in range(16)]
def boot():   # a read that hangs can leave the chip in the loader after the reset; a second reset starts the firmware
    for _ in range(3):
        try: f = Fw(PORT); f.cmd("m b"); return f
        except Exception: pass
    sys.exit("no answer from fw/poke")
f = boot()
print(f"CLK_CONF 600a9c04 after the module clock: bit30 {f.r(CLK_CONF)[0] >> 30 & 1} bit22 {f.r(CLK_CONF)[0] >> 22 & 1}; "
      f"LPCON CLK_CONF 600af018 bit3 {f.r(0x600af018)[0] >> 3 & 1}", flush=True)
def words(line): t = line.split()[1:]; return {int(t[i], 16) for i in range(0, len(t), 3)}
idle = {}
for b in BLOCKS:
    try: idle[b] = words(f.cmd(f"d {b:x} 400 50", 8)) | words(f.cmd(f"d {b:x} 400 50", 8))
    except Exception as e: print(f"BLOCK {b:08x}: no answer ({type(e).__name__}), skipped", flush=True); f = boot()
print("IDLE counting: " + " ".join(f"{a:08x}" for b in idle for a in sorted(idle[b])), flush=True)
for name, reg, bit in (("CLK_BLE_TIMER_EN", CLK_CONF, 30), ("CLK_ETM_EN", CLK_CONF, 22), ("CLK_LP_TIMER_EN", 0x600af018, 3)):
    v = f.r(reg)[0] ^ 1 << bit; new = {}   # toggled: a bit the module clock call already set is cleared
    for b in idle:
        x = words(f.cmd(f"t {reg:x} {v:x} {b:x} 400 50", 8)) - idle[b]   # the firmware writes the old value back after the compare
        if x: new[b] = x
    print(f"{name} {'set' if v >> bit & 1 else 'cleared'}: " + (" | ".join(f"{b:08x}: {len(s)} words, first " + " ".join(f"+{a - b:#05x}" for a in sorted(s)[:12]) for b, s in new.items()) or "no word changes"), flush=True)
