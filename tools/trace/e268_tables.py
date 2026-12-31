#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E268: per analog block, how many writable bits have a known effect on air, how many were tested and showed none, and how many
were not tested (Tables 5-11a and 6-12a of docs/open-phy-register-map.md). Counted from the raw files under docs/reference.
usage: e268_tables.py      prints both tables"""
import re, collections
from e245_survey import HOLDS, SKIP, LOST
R = __file__.rsplit("/", 3)[0] + "/docs/reference/"
BIT = re.compile(r"\b([0-9a-f]{2})\.(\d+)\[(\d)\]")
def rows(name, keep=lambda l: True, tested=lambda l: " inverted" in l):
    """(bits tested, bits with an effect) of one raw file: a row names its bit as BLOCK.REG[BIT]."""
    t, e = set(), set()
    for l in open(R + name):
        m = BIT.search(l)
        if not m: continue
        b = (int(m[1], 16), int(m[2]), int(m[3]))
        if tested(l): t.add(b)
        if tested(l) and keep(l): e.add(b)
    return t, e
def table(blocks, hold, tests):
    """One row per block: holding bits; per test "effect of tested"; bits with an effect in any test; tested with none; not tested in any.
    A test is (tested, effect): tested is a set of bits, or a count per block where the raw file lists only the bits with an effect."""
    out = []; tot = collections.Counter()
    for b in blocks:
        H = hold[b]; cells = []; any_e = set(); most = 0
        for t, e in tests:
            n = min(H, t.get(b, 0) if isinstance(t, dict) else len({x for x in t if x[0] == b})); eb = {x for x in e if x[0] == b}
            cells.append(f"{len(eb)} of {n}" if n else "not tested"); any_e |= eb; most = max(most, n)
        out.append(f"| `0x{b:02X}` | {H} | " + " | ".join(cells) + f" | {len(any_e)} | {most - len(any_e)} | {H - most} |")
        tot.update(hold=H, eff=len(any_e), none=most - len(any_e), untested=H - most)
    return out + [f"| all | {tot['hold']} | " + " | ".join("" for _ in tests) + f" | {tot['eff']} | {tot['none']} | {tot['untested']} |"]

if __name__ == "__main__":
    mark = lambda l: "<--" in l
    # ESP32-S3. Holding bits per block: what the live sweep of E246 tested in firmware (its "## block" lines). Which registers a later
    # sweep left out is taken from the holding masks of E246's classification.
    hold, hs = {}, {}
    for l in open(R + "e246-s3-live-analog.txt"):
        m = re.match(r"## block (\w\w): (\d+) bits change.*?, (\d+) left.*?, (\d+) no change, (\d+) stop", l)
        if m and int(m[2]) + int(m[3]) + int(m[4]) + int(m[5]): hold[int(m[1], 16)] = sum(int(m[k]) for k in (2, 3, 4, 5))
    for l in open(R + "e246-s3-classify.txt"):
        m = re.match(r"\s+(\w\w)\.(\d+)\s+power-on \w\w\s+holds (\w\w)", l)
        if m: hs.setdefault((int(m[1], 16), int(m[2])), int(m[3], 16))
    def left_out(regs): return {b: hold[b] - sum(bin(m).count("1") for (bb, r), m in hs.items() if bb == b and (b, r) in regs) for b in hold}
    s3 = sorted(hold); rx = rows("e246-s3-live-analog.txt", lambda l: "HIT" in l and "4 of 4" in l); car = rows("e247-s3-bits.txt", mark)
    pk = rows("e247-s3-tx.txt", lambda l: "3 of 3" in l); tone = rows("e249-s3-control-ana.txt")
    stops = {(0x61, 0), (0x61, 5), (0x61, 8), (0x6a, 4), (0x6d, 6), (0x6a, 7)}   # registers e249_tx.py s3kill leaves out
    print("ESP32-S3: block | holding bits | receiver (E246) | carrier frequency and level (E247) | packet level (E247) | transmitted tone (E249) | effect in any | tested, none | not tested")
    print("\n".join(table(s3, hold, [(dict(hold), rx[1]), (car[0], car[1]), ({0x6b: 88, 0x67: 64}, pk[1]), (left_out(stops), tone[1])])))
    # ESP32-C6. Holding bits: the 807 of E245.
    hc = {b: sum(bin(m).count("1") for m in HOLDS[b].values()) for b in HOLDS}; c6 = sorted(hc)
    rxc = rows("e268-c6-rx.txt", lambda l: "inverted" in l and "dB" in l); a = rows("e247-c6-bits.txt", mark); t = rows("e247-c6-tx.txt", mark); u = rows("e268-c6-tx-check.txt", lambda l: "3 of 3" in l)   # the first pass's rows count only when they repeat
    txc = (a[0] | t[0] | u[0], a[1] | t[1] | u[1])
    # E271: under the vendor's bring-up fw/poke's writes to blocks 0x61, 0x66, 0x69, 0x6A and 0x6D did not land before its bus fix, so
    # for those five blocks only E271's rows count (Section 6.6.13): the receiver three times of three, the tone lost or moved three times.
    any_row = lambda l: l.startswith("  ")
    rx1 = rows("e271-c6-knock-rx.txt", lambda l: re.search(r": tone [+-][1-9]\d* dB", l), any_row)
    tx1 = rows("e271-c6-knock-tx-check.txt", lambda l: "three times" in l or (m := re.search(r"moves ([\d.]+) kHz", l)) and float(m[1]) >= 1, any_row)
    five = (0x61, 0x66, 0x69, 0x6a, 0x6d); old = lambda e: {x for x in e if x[0] not in five}
    rxc = (rxc[0], old(rxc[1]) | rx1[1]); txc = (txc[0], old(txc[1]) | {x for x in tx1[1] if x[0] in five})
    print("ESP32-C6: block | holding bits | receiver (E268, E271) | transmitted tone: frequency and level (E247, E268, E271) | effect in any | tested, none | not tested")
    print("\n".join(table(c6, hc, [(dict(hc), rxc[1]), (dict(hc), txc[1])])))
    print(f"not written on the C6: {sum(bin(m).count('1') for m in SKIP.values())} regulator bits, {sum(bin(m).count('1') for m in LOST.values())} that end the connection")
