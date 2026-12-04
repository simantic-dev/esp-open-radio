#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""e214_tx.py PORT [N] [off] -- C5 Bluetooth MAC block: N (default 150) transmit attempts on channel 37 with our own writes, for a
sniffer to hear. Per attempt: both MAC reset bits, frequency +0x508 = 2, advertising access address split over +0x51c and +0x524,
whitening +0x518[25] with seed 37 in +0x554, shortcut +0x200[0], transmit enable +0x000[0], start +0x008[0], 3 ms, disable
+0x010[0]. Prints how often the address (+0x104) and end (+0x10c) event words were set. With "off" the same register traffic
without the transmit enable and start, as the control. PHY on. Own firmware fw/poke, own writes only. No packet buffer is given:
where one is given is not known yet, so what the payload would be is part of the question."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw

M, RST, TICK = 0x600a1000, 0x600a9c10, 0x600ad800
N = int(sys.argv[2]) if len(sys.argv) > 2 else 150
off = "off" in sys.argv
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]
aa, addr, end = 0x8e89bed6, 0, 0
for _ in range(N):
    f.w(RST, rst | 3 << 15); f.w(RST, rst)
    f.w(M + 0x508, 2); f.w(M + 0x51c, aa << 8 & 0xffffffff); f.w(M + 0x524, aa >> 24); f.w(M + 0x554, 37)
    f.w(M + 0x518, f.r(M + 0x518)[0] | 1 << 25); f.w(M + 0x200, 1)
    if not off: f.w(M, 1); f.w(M + 8, 1)
    f.cmd(f"d {TICK:x} 1 3"); ev = f.r(M + 0x100, 4); addr += ev[1]; end += ev[3]; f.w(M + 0x10, 1)
print(f"{'CONTROL' if off else 'TX'} {N} attempts: address event {addr}, end event {end}")
