#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e213_rx_hunt.py PORT -- look for receive activity on the C5 Bluetooth MAC with the PHY on. The room's advertising (access address 8e89bed6
on 2402/2426/2480 MHz) is the signal source. For each start command and each candidate channel word and value: both MAC reset bits, the
advertising access address in the four 32-bit words +0x51c..+0x528, the value, the start bit; then the MAC and baseband words that
changed in 60 ms and the MAC words that differ from the default. Prints a trial only when it differs from the trial with no channel write.
Own firmware fw/poke, own writes only."""
import sys
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

BASE, BB, RST, AA = 0x600a1000, 0x600a2000, RST_CONF, 0x8e89bed6
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True)
def pulse(*bits):
    v = f.r(RST)[0]
    for b in bits: f.w(RST, v | 1 << b); f.w(RST, v & ~(1 << b))
def rd(base=BASE): return [w for o in range(0, 1024, 64) for w in f.r(base + 4 * o, 64)]
def live(base, ms=60):
    t = f.cmd(f"d {base:x} 400 {ms}").split()[1:]
    return tuple(int(t[i], 16) - base for i in range(0, len(t), 3))
pulse(15, 16); d0 = rd()
def trial(start, word=None, val=0, aa=True):
    pulse(15, 16)
    if aa:
        for o in (0x51c, 0x520, 0x524, 0x528): f.w(BASE + o, AA)
    if word is not None: f.w(BASE + word, val)
    f.w(BASE + start, 1)
    lm, lb = live(BASE), live(BB)
    x = rd(); st = tuple((4 * i, x[i]) for i in range(1024) if x[i] != d0[i] and 4 * i not in (0x51c, 0x520, 0x524, 0x528, word))
    return lm, lb, st
def show(r): return f"live mac {[hex(v) for v in r[0]]} live bb {[hex(v) for v in r[1]]} mac state " + " ".join(f"+{o:#05x}={v:08x}" for o, v in r[2])
for start in (0x004, 0x000):
    ref0 = trial(start, aa=False); print(f"START +{start:#05x}[0], no access address: {show(ref0)}", flush=True)
    ref = trial(start); print(f"START +{start:#05x}[0], access address set: {show(ref)}", flush=True)
    for word, mask in ((0x554, 0x7f), (0x508, 0x7f), (0x50c, 0xff), (0x530, 0xff), (0x560, 0x7f)):
        hits = 0
        for val in range(0, mask + 1):
            if val > 100: break
            r = trial(start, word, val)
            if r != ref:
                hits += 1
                if hits <= 12: print(f"  +{word:#05x}={val:#04x}: {show(r)}", flush=True)
        print(f"  word +{word:#05x}: {hits} values differ from the reference", flush=True)
pulse(15, 16)
