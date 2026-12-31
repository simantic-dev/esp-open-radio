#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E248: compares two passes of the single-bit carrier sweep of tools/trace/e247_freq.py (part bits).
usage: e248_pass2.py PASS1.txt PASS2.txt
A row is one bit. Its kind: "quiet" (carrier within 1 kHz, level within 2 dB), "lost" (no tone in the passband), or "moved" with
the settled shift in kHz. Two passes agree when the kind is the same; rows that moved in both are then listed when their shifts
differ by more than 1 kHz."""
import re, sys

def rows(path):
    out = {}
    for l in open(path):
        m = re.match(r"\s+(\w\w\.\d+\[\d\]) inverted.*?settled\s+(tone lost|[\d.]+ kHz).*?tone level\s+([+-][\d.]+) dB", l)
        if not m: continue
        lost = m.group(2) == "tone lost"; sh = None if lost else float(m.group(2).split()[0]); lv = float(m.group(3))
        out[m.group(1)] = ("lost", None, lv) if lost else ("quiet", sh, lv) if sh < 1 and abs(lv) < 2 else ("moved", sh, lv)
    return out

def agree(a, b):
    if {a[0], b[0]} == {"quiet", "moved"}: return abs(a[1] - b[1]) < 0.5 and abs(a[2] - b[2]) < 1   # either side of the 1 kHz line
    return a[0] == b[0]

if __name__ == "__main__":
    if len(sys.argv) != 3: sys.exit(__doc__)
    a, b = rows(sys.argv[1]), rows(sys.argv[2]); both = [k for k in a if k in b]; same = [k for k in both if agree(a[k], b[k])]
    f = lambda r: r[0] if r[0] != "moved" else f"moved {r[1]:.1f} kHz, level {r[2]:+.1f} dB"
    print(f"## {sys.argv[1]} against {sys.argv[2]}: {len(a)} and {len(b)} rows, {len(both)} in both, {len(same)} agree")
    for kind in ("quiet", "moved", "lost"): print(f"## {kind}: {sum(a[k][0] == kind for k in both)} in the first pass, {sum(a[k][0] == kind and agree(a[k], b[k]) for k in both)} of them the same in the second")
    for k in both:
        if not agree(a[k], b[k]): print(f"  {k}: first pass {f(a[k])}; second pass {f(b[k])}")
    far = [k for k in same if a[k][0] == "moved" and b[k][0] == "moved" and abs(a[k][1] - b[k][1]) > 1]
    print(f"## moved in both passes: {sum(a[k][0] == 'moved' and b[k][0] == 'moved' for k in same)}, of which {len(far)} with shifts more than 1 kHz apart")
    for k in far: print(f"  {k}: {a[k][1]:.1f} kHz and {b[k][1]:.1f} kHz")
    for k in a:
        if k not in b: print(f"  {k}: first pass {f(a[k])}; not in the second pass")
    assert agree(("moved", 117.1, 0.0), ("moved", 117.3, 0.1)) and agree(("moved", 1.0, 0.0), ("quiet", 0.9, 0.0)) and not agree(("quiet", 0.1, 0.0), ("lost", None, -50.0))
