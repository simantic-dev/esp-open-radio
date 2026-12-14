#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Classify experiments/phytrace SNAP lines over several boots (issue #52).  usage: phytrace_snap.py [-v] CAPTURE...
same     = reads the same before and after esp_phy_enable in every boot
config   = changed by the call, to the same value in every boot
perboot  = value after the call differs between boots (a calibration result or a live status)
-v lists every config and perboot register (where the call leaves state). Values are never printed: what a register holds
after the vendor's call is not kept in this repository (CONTRIBUTING.md), and the captures stay local."""
import re, sys
from collections import Counter, defaultdict

REC = re.compile(r"SNAP ([MA]) (\S+) +(\S+) (\S+)(?: (\S+))?\s*$")

def load(path):
    d = {}
    for line in open(path, errors="replace"):
        m = REC.search(line)
        if not m: continue
        k, a, b, c, e = m.groups()
        key, before, after = ((k, a), b, c) if k == "M" else ((k, a, int(b)), c, e)
        d.setdefault(key, (before, after))          # first pass only: the firmware repeats the same snapshot
        if "PHYTRACE_DONE" in line: break
    return d

if __name__ == "__main__":
    args = sys.argv[1:]; verbose = "-v" in args; boots = [load(p) for p in args if p != "-v"]
    cls, tally = {}, defaultdict(Counter)
    for key in boots[0]:
        if any(key not in b for b in boots): continue   # a line lost on the console in one boot
        befores, afters = {b[key][0] for b in boots}, {b[key][1] for b in boots}
        c = "perboot" if len(afters) > 1 else "same" if befores == afters else "config"
        cls[key] = c; tally[key[1][:5] if key[0] == "M" else "blk " + key[1]][c] += 1
    for g in sorted(tally): print(f"{g:9s} same {tally[g]['same']:3d}  config {tally[g]['config']:3d}  perboot {tally[g]['perboot']:3d}")
    if verbose:
        for key, c in cls.items():
            if c != "same": print(c, *key[1:])
