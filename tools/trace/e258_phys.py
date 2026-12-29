#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e258_phys.py ROUNDS -- packets between the C5 and the C6 in the four modes of +0x510[3:0], both ways: 3 = LE 1M, 4 = 2M, 5 = coded S=8, 6 = coded S=2,
with the preamble of the Core specification in +0x514[25:24] (0, 1, 3, 3). Then crossed: the receiver in another mode than the sender (expected: nothing, except
between 5 and 6, where the packet says its own coding)."""
import collections, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
MODE = {3: ("1M", 0), 4: ("2M", 1), 5: ("coded S=8", 3), 6: ("coded S=2", 3)}
six, five = Node("esp32c6"), Node("esp32c5"); PDU = bytes([2, 60]) + bytes(range(60)); n = 10 * int(sys.argv[1])
def go(tx, rx, mt, mr, n):
    for d, m in ((tx, mt), (rx, mr)): d.mac(extra=((0x510, 0x330 | m), (0x514, 0x60800108 | MODE[m][1] << 24), (0x854, 42000)))
    tx.load(PDU); rx.f.w(rx.buf + 0x400, 0); tx.send(200 + n * 8, 6000); c = collections.Counter(); same = 0
    for _ in range(n): x = rx.rx(); c[x] += 1; same += x == "good" and rx.read(62) == PDU
    tx.done(); return f"{c['good']:3d} good ({same} with the right bytes), {c['bad']} bad, {c[None]} none, of {n}"
for tx, rx in ((six, five), (five, six)):
    for m in MODE: print(f"{tx.chip} -> {rx.chip} {MODE[m][0]:10s} {go(tx, rx, m, m, n)}", flush=True)
for a, b in ((3, 4), (4, 3), (5, 6), (6, 5), (3, 5)): print(f"crossed: C6 sends {MODE[a][0]}, C5 listens {MODE[b][0]}: {go(six, five, a, b, 10)}", flush=True)
