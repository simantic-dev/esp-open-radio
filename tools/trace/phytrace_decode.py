#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Summarise a `sim --trace-memory` log of experiments/phytrace (issue #52). EMULATED: every line is a hypothesis, not a claim.

usage: phytrace_decode.py LOG [pages|addrs|i2c]   (default: all three)
       phytrace_decode.py LOG timeline [BIN_MS]    (inside esp_phy_enable: per time bin, radio-page accesses and analog commands)
       phytrace_decode.py LOG phase LO_MS HI_MS    (the pages / addrs / i2c tables for one stretch of the call)
       phytrace_decode.py silicon CAPTURE          (a PHYTRACE_SILICON console capture: MEASURED, the trigger tracer's TAB and I2C lines)
The log is cut at phytrace_mark: 1..2 = inside esp_phy_enable, 2..3 = the two idle seconds after it.
Analog-I2C command word (public: ESP-IDF esp_rom_hp_regi2c_esp32c6.c; data position measured on the C3 in E75):
block [7:0], register [15:8], data [23:16], write bit 24, busy bit 25."""
import re, sys
from collections import defaultdict

REC = re.compile(r"\[([0-9.]+)s\] \(MEM\) (\S+) (read|write) addr=0x([0-9a-f]+) width=\d value=0x([0-9a-f]+)")
I2C_CMD = 0x6000e004   # ESP32-C3 analog-I2C master command register (E75)

def phases(path):
    out, phase = defaultdict(list), 0
    for line in open(path, errors="replace"):
        m = REC.search(line)
        if not m: continue
        t, watch, rw, addr, val = float(m.group(1)), m.group(2), m.group(3)[0], int(m.group(4), 16), int(m.group(5), 16)
        if watch == "phytrace_mark":
            if rw == "w": phase = val; t0 = t
            continue
        out[phase].append((rw, addr, val, (t - t0) * 1e3 if phase else 0.0))
    return out

def pages(acc):
    n = defaultdict(lambda: [0, 0])
    for rw, a, *_ in acc: n[a & ~0xfff][rw == "w"] += 1
    for p in sorted(n): print(f"  0x{p:08x}  reads {n[p][0]:6d}  writes {n[p][1]:6d}")

def addrs(acc):
    t = defaultdict(lambda: [0, 0, None, set()])
    for rw, a, v, *_ in acc:
        e = t[a]; e[rw == "w"] += 1
        if rw == "w": e[2] = v; e[3].add(v)
    for a in sorted(t):
        r, w, last, vals = t[a]
        print(f"  0x{a:08x}  R {r:5d}  W {w:5d}  " + (f"distinct {len(vals)}" if w else ""))

def i2c(acc):
    t = defaultdict(lambda: [0, 0, set()])
    for rw, a, v, *_ in acc:
        if a != I2C_CMD or rw != "w": continue
        e = t[(v & 0xff, (v >> 8) & 0xff)]
        if v & (1 << 24): e[1] += 1; e[2].add((v >> 16) & 0xff)
        else: e[0] += 1
    for (blk, reg) in sorted(t):
        r, w, vals = t[(blk, reg)]
        print(f"  block 0x{blk:02x} reg {reg:3d}  reads {r:4d}  writes {w:4d}")   # counts only: values the vendor writes are not printed (CONTRIBUTING.md)

def timeline(acc, bin_ms):
    bins = defaultdict(lambda: (defaultdict(int), defaultdict(int)))
    for rw, a, v, t in acc:
        mm, an = bins[int(t / bin_ms)]
        if a == I2C_CMD:
            if rw == "w": an[("W" if v & (1 << 24) else "R") + f"{v & 0xff:02x}.{(v >> 8) & 0xff}"] += 1
        elif a >> 12 not in (0x6000e, 0x60020, 0x60023, 0x60043, 0x600c2, 0x600ce): mm[f"{a >> 12:05x}"] += 1
    for b in sorted(bins):
        mm, an = bins[b]
        print(f"{b * bin_ms:6.2f} ms | " + " ".join(f"{k}:{n}" for k, n in sorted(mm.items())) + " | " + " ".join(f"{k}x{n}" for k, n in sorted(an.items())))

def silicon(path):
    tab, cmds = [], []
    for line in open(path, errors="replace"):
        m = re.search(r"TAB ([0-9a-f]{8}) (\d+) (\d+) (\d+) ([0-9a-f]{8}) ([0-9a-f]{8})", line)
        if m: tab.append((int(m[1], 16), int(m[2]), int(m[3]), int(m[4]), m[5], m[6]))
        m = re.search(r"I2C ([0-9a-f]{8})\s*$", line)
        if m: cmds.append(("w", I2C_CMD, int(m[1], 16)))
    print(f"== across esp_phy_enable: addresses ({len(tab)}): addr loads stores changes")
    for a, ld, st, ch, vf, vl in sorted(tab): print(f"  0x{a:08x}  R {ld:5d}  W {st:5d}  changes {ch:5d}")
    print(f"== across esp_phy_enable, a second boot: analog-I2C commands ({len(cmds)})"); i2c(cmds)

if __name__ == "__main__":
    if sys.argv[1] == "silicon": silicon(sys.argv[2]); sys.exit()
    ph = phases(sys.argv[1]); what = sys.argv[2:] or ["pages", "addrs", "i2c"]
    if what[0] == "timeline": timeline(ph[1], float(what[1]) if len(what) > 1 else 0.25); sys.exit()
    if what[0] == "phase":
        lo, hi = float(what[1]), float(what[2]); acc = [x for x in ph[1] if lo <= x[3] < hi]
        for w in ("pages", "addrs", "i2c"): print(f"== {lo}..{hi} ms: {w} ({len(acc)} accesses)"); {"pages": pages, "addrs": addrs, "i2c": i2c}[w](acc)
        sys.exit()
    for p, name in ((1, "inside esp_phy_enable"), (2, "2 s idle after it")):
        for w in what:
            print(f"== {name}: {w} ({len(ph[p])} accesses)"); {"pages": pages, "addrs": addrs, "i2c": i2c}[w](ph[p])
