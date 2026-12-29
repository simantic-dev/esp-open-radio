#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e256_mac_words.py rx|tx FROM TO -- C5 Bluetooth MAC block: each writable word set to ones, zeros and inverted (from its working value) on a link
that works, the C6 at the other end. rx: the C5 receives 12 times; tx: the C5 sends and the C6 receives 12 times. The C5 MAC block is reset and set up
before every try. A line when fewer than 11 packets are good or the received bytes differ. The words of the set-up are included."""
import collections, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
way, lo, hi = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
T = [(int(t[1], 16), int(t[2], 16), int(t[4], 16)) for t in map(str.split, open(__file__.rsplit("/", 3)[0] + "/docs/reference/e213-c5-bt-mac-table.txt")) if t[:1] == ["MACW"] and int(t[4], 16)]
six, five = Node("esp32c6"), Node("esp32c5"); PDU = bytes([2, 20]) + bytes(range(0xa0, 0xb4))
tx, rx = (six, five) if way == "rx" else (five, six); tx.load(PDU); rx.m(0x854, 10600)
five.f.w(B + 0x82c, 0x59038045); five.f.w(B + 0x8a0, 0x248f2001)
def one(o=None, v=0):
    five.mac(extra=((0x854, 10600),) if way == "rx" else ())
    if o is not None: five.m(o, v)
    rx.f.w(rx.buf + 0x400, 0); rx.f.w(rx.buf + 0x404, 0)
    tx.send(300 if way == "rx" else 1200, 500); c = collections.Counter(rx.rx() for _ in range(12)); got = rx.read(22)
    try: tx.done()
    except TimeoutError: c["the sender stopped answering"] += 1
    return c, got
print("base", *one(), flush=True)
for o, d, m in T[lo:hi]:
    five.mac(extra=((0x854, 10600),) if way == "rx" else ()); w = five.f.r(M + o)[0]
    for n, v in (("ones", w | m), ("zeros", w & ~m), ("inverted", w ^ m)):
        if v == w: continue
        c, got = one(o, v)
        if c["good"] < 11 or got != PDU: print(f"+{o:#05x} {n} {v:08x} (works with {w:08x}): good {c['good']} bad {c['bad']} none {c[None]}" + ("" if got == PDU or not c["good"] else f"; bytes {got.hex()}"), flush=True)
print("base", *one(), f"words {lo} to {min(hi, len(T))} of {len(T)}", flush=True)
