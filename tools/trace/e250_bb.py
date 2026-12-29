#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e250_bb.py PORT MODE ... -- C5: which words of the baseband block 0x600a2000 receive needs, by our own writes from the reset default.
The detector is E217's: the MAC set up to receive advertisements on channel 37, a start, and the address event within 100 ms.
  base [N]        N starts without esp_btbb_enable(), then N with it (the null arm and the control)
  senders [N]     per arm (no call, call, block reset): packets in N starts by sender, on channels 37, 38 and 39. Senders are numbered
                  A, B, ... in this run; no address and no byte of a packet is printed
  words FROM TO   no call; each writable word FROM..TO (index in the table) alone written all ones, zeros and inverted; per
                  value, 16 starts on channel 37: packets from others than the strongest sender (without the call it is nearly
                  the only one heard, with it about 4 in 10 packets are from others)
  confirm SECS OFF=VALUE[+OFF=VALUE...] ...   each setting and the untouched default take turns, 16 starts each, for SECS; then the
                  same number of turns after esp_btbb_enable(). The room changes over minutes, so only turns are compared
Masks and defaults: docs/reference/e199-c5-bt-block.txt.
Own firmware fw/poke, own writes only; no baseband word is read after a vendor call."""
import collections, sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])
from fw_poke import Fw, RST_CONF as RST
M, B = 0x600a1000, 0x600a2000
SETUP = ((0x200, 1), (0x508, 0), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff), (0x554, 0x65), (0x530, 1))
f = Fw(sys.argv[1])
if "cold" in sys.argv:   # radio power domain off and on; a marker in the baseband block shows that it went
    sys.argv.remove("cold"); f.cmd("m b"); f.w(B + 0x2c, 0x12345678); f.s.write(b"z\n"); time.sleep(3); f.s.close(); f = Fw(sys.argv[1], reset=False)
    f.cmd("b"); f.cmd("m b"); print(f"cold: marker gone: {f.r(B + 0x2c)[0] != 0x12345678}", flush=True)
mode = sys.argv[2]
def reset(bits): rst = f.r(RST)[0] & ~(0xf << 15); f.w(RST, rst | bits << 15); f.w(RST, rst)
def mac():
    reset(3); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x834, buf & 0xfffff)
    for o, v in SETUP: f.w(M + o, v)
def rx():
    for o in (0x100, 0x104, 0x10c): f.w(M + o, 0)
    got = f.cmd(f"u {M + 4:x} 1 {M + 0x104:x} 1").split()[1] != "0"; f.w(M + 0x10, 1); return got
def count(n): return sum(rx() for _ in range(n))
f.cmd("m b"); reset(0xc); print(f.cmd("p b", 20)); buf = int(f.cmd("b").split()[1], 16); mac()
if mode == "base":
    n = int(sys.argv[3]) if len(sys.argv) > 3 else 50
    print(f"no baseband call: {count(n)} of {n}", flush=True); print(f.cmd("e", 20)); print(f"after esp_btbb_enable(): {count(n)} of {n}")
    reset(0xc); print(f"baseband block reset again: {count(n)} of {n}")
if mode == "senders":
    n, names = int(sys.argv[3]) if len(sys.argv) > 3 else 100, {}
    def senders(title):
        for ch, freq in ((37, 0), (38, 24), (39, 78)):
            f.w(M + 0x508, freq); f.w(M + 0x554, 0x40 | ch); c = collections.Counter()
            for _ in range(n):
                f.w(M + 0x130, 0); f.w(M + 0x10c, 0); f.w(M + 0x104, 0); f.w(M + 0x100, 0)
                f.cmd(f"u {M + 4:x} 1 {M + 0x10c:x} 1")
                if not f.r(M + 0x104)[0]: c["none"] += 1
                elif not f.r(M + 0x130)[0]: c["bad CRC"] += 1
                else: w = f.r(buf, 2); c[names.setdefault((w[0] >> 16, w[1]), chr(65 + len(names)))] += 1
                f.w(M + 0x10, 1)
            print(f"{title}, channel {ch}: " + ", ".join(f"{k} {v}" for k, v in sorted(c.items())), flush=True)
    senders("no call"); f.cmd("e", 20); senders("call"); reset(0xc); senders("block reset")
def others(n):   # packets from others than the strongest sender, packets in all
    o = t = 0
    for _ in range(n):
        for x in (0x130, 0x10c, 0x104, 0x100): f.w(M + x, 0)
        f.cmd(f"u {M + 4:x} 1 {M + 0x10c:x} 1")
        if f.r(M + 0x130)[0]: t += 1; w = f.r(buf, 2); o += (w[0] >> 16, w[1]) != strong
        f.w(M + 0x10, 1)
    return o, t
def find_strong():
    global strong; c = collections.Counter()
    while sum(c.values()) < 20:
        if rx(): w = f.r(buf, 2); c[(w[0] >> 16, w[1])] += 1
    strong = c.most_common(1)[0][0]
def table():   # (offset, default, mask) of the three parts, without their mirrors
    for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e199-c5-bt-block.txt"):
        x = l.split()
        if x and x[0] == "MASK":
            o, m = int(x[1], 16) - B, int(x[x.index("writable") + 1], 16)
            if m and (o < 0x200 or 0x800 <= o < 0xa00 or 0xc00 <= o < 0xd00): yield o, int(x[3], 16), m
if mode == "words":
    find_strong(); T = list(table()); a, b = int(sys.argv[3]), int(sys.argv[4]); t0 = time.time()
    print(f"{len(T)} words; as reset: {others(40)}", flush=True)
    for o, d, m in T[a:b]:
        for v in dict.fromkeys((d | m, d & ~m, d ^ m)):
            if v == d: continue
            f.w(B + o, v); n, t = others(16); f.w(B + o, d)
            if n >= 3 or t < 12: print(f"+{o:#05x} <- {v:08x} (default {d:08x}): others {n}, packets {t} of 16", flush=True)
    print(f"as reset again: {others(40)}; {time.time() - t0:.0f} s; last index {b}")
if mode == "confirm":
    find_strong(); D = {o: d for o, d, _ in table()}; R = collections.defaultdict(list); t0 = time.time()
    arms = [("default", ())] + [(a, tuple(tuple(int(x, 16) for x in y.split("=")) for y in a.split("+"))) for a in sys.argv[4:]]
    def turn(name, ws):
        for o, v in ws: f.w(B + o, v)
        t = time.time(); x = others(16); R[name].append((*x, time.time() - t))
        for o, _ in ws: f.w(B + o, D[o])
    try:
        while time.time() - t0 < float(sys.argv[3]):
            for a in arms: turn(*a)
        f.cmd("e", 20)
        for _ in R["default"]: turn("after the call", ())
    except TimeoutError as e: print(f"stopped early in turn {len(R['default'])}: {e}")
    for k, v in R.items(): print(f"{k:28s} others {sum(x[0] for x in v):4d} of {sum(x[1] for x in v):4d} packets, {16 * len(v)} starts, {sum(x[0] for x in v) / sum(x[2] for x in v):5.1f} others/s; per turn {' '.join(str(x[0]) for x in v)}")
