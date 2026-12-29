#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e263_c6_rest.py resets|address|gap|status|format -- C6, five short checks.
resets   PHY off. Every writable word of the baseband block (138, without mirrors) and of the MAC block (126) inverted, then one published reset bit pulsed:
         how many words of each part are back at the reset value. Bits 15 to 18, and no bit as the null arm.
address  the C5 sends on the access address of pair.py with 0 to 6 bits changed, the C6 receives on the unchanged one: good packets of 20.
gap      +0x650 at each value: the state words after each start command, then packets of 10 to and from the C5.
status   +0x400, +0x40c, +0x860 after a good packet, a wrong CRC start value, an empty window; the CRC against the Core specification's; +0x518[24] against a packet
         whose bytes the C5 sends with their bits reversed.
format   time from start to end of a packet (100 payload bytes, 100 us to Ready included) against the header and coding fields of +0x514.
Own firmware fw/poke, own writes only."""
import collections, os, sys
os.environ["POKE_CHIP"] = "esp32c6"
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
ref = __file__.rsplit("/", 3)[0] + "/docs/reference/"
def table(n): return [(int(t[1], 16), int(t[2], 16), int(t[4], 16)) for t in map(str.split, open(ref + n)) if t[:1] == ["MACW"] and int(t[4], 16)]
if sys.argv[1] == "resets":
    f = fw_poke.Fw(PORT["esp32c6"]); f.cmd("m b"); R = RSTC["esp32c6"]; r0 = f.r(R)[0] & ~(0xf << 15)
    bb = [t for t in table("e253-c6-bt-baseband-table.txt") if t[0] < 0x200 or 0x800 <= t[0] < 0x900 or 0xc00 <= t[0] < 0xcfc]
    parts = {"BTBB A": [(B + o, d, m) for o, d, m in bb if o < 0x800], "BTBB B": [(B + o, d, m) for o, d, m in bb if 0x800 <= o < 0xc00], "BTBB C": [(B + o, d, m) for o, d, m in bb if o >= 0xc00],
             "BTMAC": [(M + o, d, m) for o, d, m in table("e262-c6-bt-mac-table.txt") if o >= 0x200]}   # event words below +0x200 left out
    def pulse(bits): f.w(R, r0 | bits); f.w(R, r0)
    for bit in (None, 15, 16, 17, 18):
        pulse(0xf << 15); out = []
        for p, ws in parts.items():
            for a, d, m in ws: f.w(a, d ^ m)
        dirty = {p: [(a, d) for a, d, m in ws if f.r(a)[0] != d] for p, ws in parts.items()}
        if bit: pulse(1 << bit)
        print(f"bit {bit}: " + ", ".join(f"{p} {sum(f.r(a)[0] == d for a, d in ws)} of {len(ws)} back" for p, ws in dirty.items()), flush=True)
    pulse(0xf << 15)
elif sys.argv[1] == "gap":
    five, six = Node("esp32c5"), Node("esp32c6"); W = ((0x854, 10600),); P = bytes([2, 20]) + bytes(range(20)); five.f.w(B + 0x82c, 0x59038045); five.f.w(B + 0x8a0, 0x248f2001)
    for v in (0x00280064, 0x0028008e, 0x00280001, 0x00280000, 0x00000064, 0x00010064, 0x0000008e, 0x00000001, 0x00000000, 0x01ff0000, 0x01ff03ff):
        X = W + ((0x650, v),); out = []
        for start in (0, 4):
            six.mac(extra=X); six.m(0x854, 0); six.m(start, 1); six.f.cmd("d 600ad000 1 5"); s = six.f.r(M + 0x100, 0x10); out.append(f"+{start:#05x}: " + " ".join(f"+{0x100 + 4 * i:#05x}" for i, x in enumerate(s) if x)); six.m(0x10, 1)
        five.mac(extra=W); six.mac(extra=X); six.load(P); six.send(400, 500); t = collections.Counter(five.rx() for _ in range(10)); six.done()
        five.mac(); six.mac(extra=X); five.load(P); five.send(900, 500); r = collections.Counter(six.rx() for _ in range(10)); five.done()
        print(f"+0x650 = {v:08x}: events after {out[0]}; {out[1]}; sent {t['good']} of 10, received {r['good']} of 10", flush=True)
elif sys.argv[1] == "status":
    five, six = Node("esp32c5"), Node("esp32c6"); W = ((0x854, 10600),); rev = lambda v, n=8: int(f"{v:0{n}b}"[::-1], 2); P = bytes([2, 0x18]) + bytes(range(0x31, 0x49))
    def crc(p, c):   # Core specification Vol 6 Part B 3.1.1; bit 23 is sent first
        for x in p:
            for i in range(8): fb = (c >> 23 ^ x >> i) & 1; c = c << 1 & 0xffffff ^ (0x65b if fb else 0)
        return c
    def show(t, n=5):
        c = collections.Counter()
        for _ in range(n): g = six.rx(); c[g, *(f"{x:x}" for x in (six.f.r(M + 0x400)[0], six.f.r(M + 0x40c)[0], six.f.r(M + 0x860)[0]))] += 1
        print(f"{t}: (result, +0x400, +0x40c, +0x860) {dict(c)}; buffer {'as sent' if six.read(26) == P else 'differs'}", flush=True)
    six.mac(extra=W); five.load(P); five.send(800, 500); show(f"good packet, CRC of the specification {crc(P, CRCI):06x}"); five.done()
    five.crci = CRCI ^ 1; five.mac(); five.send(800, 500); show("the C5 sends with another CRC start value"); five.done(); five.crci = CRCI; five.mac()
    show("nobody sends")
    five.load(bytes(rev(x) for x in P)); five.send(800, 500); show("bits of each byte reversed, +0x518[24] = 0"); five.done()
    six.mac(extra=W + ((0x518, 0x030300ff),)); five.send(800, 500); show("bits of each byte reversed, +0x518[24] = 1"); five.done()
elif sys.argv[1] == "format":
    d = Node("esp32c6"); d.load(bytes([2, 100]) + bytes(100)); d.m(0x50c, 0)
    def t(phy, v):
        d.m(0x510, 0x330 | phy); d.m(0x514, v); d.m(0x10, 1); d.m(0x10c, 0); c = d.f.cmd(f"u {M:x} 1 {M + 0x10c:x} 1").split(); return f"{int(c[1]) / int(c[3]):.1f}"
    for n in (0, 1, 2, 4, 8, 15): print(f"1M, [20] = 0 / 1, [19:16] = {n}: {t(3, 0x60800108 | n << 16)} / {t(3, 0x60900108 | n << 16)} us", flush=True)
    for phy, name in ((5, "S = 8"), (6, "S = 2")):
        for n in range(4): print(f"coded {name}, [23:22] = {n}: {t(phy, 0x63000108 | n << 22)} us; [30:29] = {n}: {t(phy, 0x03800108 | n << 29)} us", flush=True)
else:
    five, six = Node("esp32c5"), Node("esp32c6"); five.load(bytes([2, 20]) + bytes(20)); six.mac(extra=((0x854, 10600),))
    for flips in ((), (0,), (12,), (31,), (0, 1), (5, 20), (0, 12, 31), (3, 9, 17, 26), (1, 6, 11, 16, 21, 26)):
        aa = AA
        for b in flips: aa ^= 1 << b
        five.aa = aa; five.mac(); five.send(1500, 500); c = collections.Counter(six.rx() for _ in range(20)); five.done()
        print(f"{len(flips)} bits changed {list(flips)}: {c['good']} good, {c['bad']} bad, {c[None]} none of 20", flush=True)
