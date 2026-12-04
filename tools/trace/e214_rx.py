#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""e214_rx.py PORT -- C5 Bluetooth MAC block driven as the register layout of Nordic's public nRF52840 product specification
(RADIO chapter) describes, as a hypothesis under test: frequency in +0x508, access address split over +0x51c (upper bytes) and
+0x524 (first byte), receive address enable +0x530, whitening enable +0x518[25] with seed +0x554, shortcut +0x200[0], then the
receive enable +0x004[0] and the start +0x008[0]. Prints which event words +0x100..+0x13c are set 300 ms later, over 6 tries per setting, for the
advertising channels of the room and for controls that must stay silent. PHY on. Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw

M, RST, TICK = 0x600a1000, 0x600a9c10, 0x600ad800
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]
def reset(): f.w(RST, rst | 3 << 15); f.w(RST, rst)
def wait(ms): f.cmd(f"d {TICK:x} 1 {ms}")
def rx(freq, aa, iv, white=True, shorts=1, tries=6, start=True, ms=300, place="split"):
    seen = {}
    for _ in range(tries):
        reset()
        f.w(M + 0x508, freq); f.w(M + 0x530, 1)
        if place == "split": f.w(M + 0x51c, aa << 8 & 0xffffffff); f.w(M + 0x524, aa >> 24)
        elif place == "whole": f.w(M + 0x51c, aa)
        else: [f.w(M + o, aa) for o in (0x51c, 0x520, 0x524, 0x528)]
        f.w(M + 0x554, iv); f.w(M + 0x518, f.r(M + 0x518)[0] | (1 << 25 if white else 0)); f.w(M + 0x200, shorts)
        f.w(M + 4, 1); wait(2)
        if start: f.w(M + 8, 1)
        wait(ms)
        for i, v in enumerate(f.r(M + 0x100, 0x10)):
            if v: seen.setdefault(f"+{0x100 + 4 * i:#05x}={v:x}", 0); seen[f"+{0x100 + 4 * i:#05x}={v:x}"] += 1
    return " ".join(f"{k} x{n}" for k, n in sorted(seen.items())) or "no event"
ADV = 0x8e89bed6
for name, freq, ch in (("channel 37", 2, 37), ("channel 38", 26, 38), ("channel 39", 80, 39)):
    print(f"{name}, advertising access address, whitening seed {ch}: " + rx(freq, ADV, ch), flush=True)
print("channel 37, seed with bit 6 set (0x65): " + rx(2, ADV, 0x65), flush=True)
print("channel 37, whitening off: " + rx(2, ADV, 37, white=False), flush=True)
print("channel 37, wrong seed (38): " + rx(2, ADV, 38), flush=True)
print("channel 37, another access address (0x12345678): " + rx(2, 0x12345678, 37), flush=True)
print("channel 37, no shortcut: " + rx(2, ADV, 37, shorts=0), flush=True)
print("channel 37, no start task: " + rx(2, ADV, 37, start=False), flush=True)
print("channel 37, access address whole in +0x51c: " + rx(2, ADV, 37, place="whole"), flush=True)
print("channel 37, access address in all four words: " + rx(2, ADV, 37, place="all"), flush=True)
print("2450 MHz (frequency 50), advertising access address: " + rx(50, ADV, 37), flush=True)
reset(); print("DONE")
