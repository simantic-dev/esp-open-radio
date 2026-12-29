#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e263_c6_words.py bb|mac rx|tx FROM TO -- C6: each writable word FROM..TO (index in the table) of the baseband or MAC block alone set to ones, zeros and
inverted (from its reset value; the MAC block from its working value) on a link that works, the C5 at the other end. rx: the C6 receives; tx: the C6 sends and the
C5 receives. 12 receive windows of 10 ms. A line when fewer than 10 packets are good or the received bytes differ. A baseband word gets back what was there,
unprinted (the PHY call writes in this block too); if the link does not come back, both baseband resets, the PHY call and the four writes of E253 are repeated.
Tables: docs/reference/e253-c6-bt-baseband-table.txt, e262-c6-bt-mac-table.txt. Own firmware fw/poke, own writes only."""
import collections, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
block, way, lo, hi = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
name = {"bb": "e253-c6-bt-baseband-table.txt", "mac": "e262-c6-bt-mac-table.txt"}[block]
T = [(int(t[1], 16), int(t[2], 16), int(t[4], 16)) for t in map(str.split, open(__file__.rsplit("/", 3)[0] + "/docs/reference/" + name)) if t[:1] == ["MACW"] and int(t[4], 16)]
if block == "bb": T = [t for t in T if t[0] < 0x200 or 0x800 <= t[0] < 0x900 or 0xc00 <= t[0] < 0xcfc]   # without the mirrors
base = B if block == "bb" else M
five, six = Node("esp32c5"), Node("esp32c6"); PDU = bytes([2, 20]) + bytes(range(0xa0, 0xb4)); W = ((0x854, 10600),)
five.f.w(B + 0x82c, 0x59038045); five.f.w(B + 0x8a0, 0x248f2001)
tx, rx = (five, six) if way == "rx" else (six, five); tx.load(PDU); five.mac(extra=W); six.mac(extra=W)
def one(o=None, v=0):
    if block == "mac": six.mac(extra=W)
    if o is not None: six.f.w(base + o, v)
    rx.f.w(rx.buf + 0x400, 0); rx.f.w(rx.buf + 0x404, 0)
    tx.send(1000 if way == "rx" else 400, 500); c = collections.Counter(rx.rx() for _ in range(12)); got = rx.read(22)
    try: tx.done()
    except TimeoutError: c["the sender stopped answering"] += 1
    return c, got
print("base", *one(), flush=True)
for o, d, m in T[lo:hi]:
    if block == "mac": six.mac(extra=W); w = old = six.f.r(M + o)[0]
    else: w, old = d, six.f.r(B + o)[0]
    for n, v in (("ones", w | m), ("zeros", w & ~m), ("inverted", w ^ m)):
        if v == w or block == 'mac' and way == 'rx' and o in (0x834, 0x844): continue   # a receive buffer elsewhere overwrites the firmware's RAM (it hung)
        c, got = one(o, v)
        if block == "bb": six.f.w(B + o, old)
        if c["good"] < 10 or got != PDU:
            print(f"+{o:#05x} {n} {v:08x} ({'reset' if block == 'bb' else 'works with'} {w:08x}): good {c['good']} bad {c['bad']} none {c[None]}" + (" " + str(dict(c)) if any(isinstance(k, str) and "stopped" in k for k in c) else "") + ("" if got == PDU or not c["good"] else f"; bytes {got.hex()}"), flush=True)
            if block == "bb" and one()[0]["good"] < 10:
                print("   link not back after the word was restored: set up again", flush=True); six = Node("esp32c6"); tx, rx = (five, six) if way == "rx" else (six, five); tx.load(PDU); six.mac(extra=W)
print("base", *one(), f"words {lo} to {min(hi, len(T))} of {len(T)}", flush=True)
