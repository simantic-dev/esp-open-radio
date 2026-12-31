#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E270, ESP32-S3: the synthesiser's held code against every value of a register, from our own cold start
(docs/open-phy-register-map.md, Section 5.6.6.10). A single bit shows a field's slope at one point; this shows its range.
usage: e270_fields.py S3PORT [REG...]
  REG is BLOCK.REG (hex block, decimal register); default: the twelve registers that hold a bit which moves the held code (E269).
  Target 2475 MHz. Each value the register reads back is written alone, the search let go and held again (e269_ladder.held),
  the register put back. Printed: held code against value, and the values after which the code does not return.
  Then the three registers that lower the code most off the rails, together: one value for each code a register reaches;
  for the lowest results the code at three targets, to see whether the search still follows the target.
Every value written is ours; the chip makes no vendor PHY call."""
import sys, statistics, itertools, collections
sys.path.insert(0, __file__.rsplit("/", 1)[0])
import e247_freq as e7, e248_cold as e8
from e249_tx import rdw, wrw, nm
from e269_ladder import held, cold_up, RAIL

REGS = [(0x61, 6), (0x62, 2), (0x62, 3), (0x62, 4), (0x62, 8), (0x62, 9), (0x62, 11), (0x63, 0), (0x63, 1), (0x63, 2), (0x63, 3), (0x6a, 1)]

def target(s, n3=2, hi=0x80):
    """Ours: 30 MHz x (80 + n3 + hi / 256). 0x63.3 keeps its other bits."""
    e8.ana(s, 0x63, 3, e8.ana(s, 0x63, 3) & ~3 | n3); e8.ana(s, 0x63, 4, hi); e8.ana(s, 0x63, 5, 0)

def runs(vals):
    """Values as ranges: 00-0f 20 22-23."""
    out, vals = [], sorted(vals)
    for v in vals:
        if out and v == out[-1][1] + 1: out[-1][1] = v
        else: out.append([v, v])
    return " ".join(f"{a:02x}" if a == b else f"{a:02x}-{b:02x}" for a, b in out)

def follows(s, r0):
    """The held code at three of our targets, 2467.5, 2475 and 2490 MHz: a search that is alive gives a lower code for a higher target."""
    out = []
    for n3, hi in ((2, 0x40), (2, 0x80), (3, 0x00)): target(s, n3, hi); out.append(held(s, r0)[0])
    target(s); return out

def main(s3p, a):
    regs = [(int(x.split(".")[0], 16), int(x.split(".")[1])) for x in a] or REGS
    s, r0 = cold_up(s3p); ref = statistics.mode(held(s, r0)[0] for _ in range(8)); maps = {}
    print(f"## S3: cold start, target 2475 MHz; held code {ref:02x}; every value of {len(regs)} registers, each alone; a value is counted when the register reads it back", flush=True)
    for x in regs:
        m = collections.defaultdict(list); stuck = []; was = rdw(s, x); n = 0
        for v in range(256):
            if x == (0x63, 3) and v & 3 != 2: continue   # [1:0] is the target itself
            try:
                wrw(s, x, v)
                if rdw(s, x) != v: wrw(s, x, was); continue
                c = held(s, r0)[0]; wrw(s, x, was); n += 1; m[c].append(v)
                if abs(c - ref) >= 2:
                    back = held(s, r0)[0]
                    if abs(back - ref) >= 4: stuck.append(v); s, r0 = cold_up(s3p); was = rdw(s, x)
                    else: ref = back
            except e8.ERR: m["stops"].append(v); s, r0 = cold_up(s3p); was = rdw(s, x)
        maps[x] = m
        print(f"  {nm(x)} (cold value {was:02x}), {n} values held: " + "; ".join(f"code {'stops answering' if c == 'stops' else format(c, '02x')}: {runs(v)}" for c, v in sorted(m.items(), key=lambda t: str(t[0])))
              + (f"; the code does not return after: {runs(stuck)}" if stuck else ""), flush=True)
    # together: per register one value for each code it reaches that is off the rails, for the three registers that reach lowest
    live = {x: {c: v[0] for c, v in m.items() if c != "stops" and c not in RAIL} for x, m in maps.items()}
    top = sorted((x for x in live if live[x] and min(live[x]) < ref - 1), key=lambda x: min(live[x]))[:3]
    print(f"## together: {', '.join(nm(x) for x in top) or 'no register lowers the code off the rails'}; one value for each code a register reaches off the rails", flush=True)
    s, r0 = cold_up(s3p); was = {x: rdw(s, x) for x in top}; res = []
    for combo in itertools.product(*[sorted(live[x].items())[:12] for x in top]) if top else []:
        try:
            for x, (_, v) in zip(top, combo): wrw(s, x, v)
            res.append((held(s, r0)[0], [v for _, v in combo]))
            for x in top: wrw(s, x, was[x])
        except e8.ERR: s, r0 = cold_up(s3p)
    res.sort(); codes = collections.Counter(c for c, _ in res)
    print(f"  {len(res)} combinations; held codes reached: " + " ".join(f"{c:02x}x{n}" for c, n in sorted(codes.items())), flush=True)
    for c, vals in [r for r in res if r[0] not in RAIL][:8] + [r for r in res if r[0] == 0][:3]:
        for x, v in zip(top, vals): wrw(s, x, v)
        f = follows(s, r0)
        for x in top: wrw(s, x, was[x])
        print(f"  {', '.join(f'{nm(x)} = {v:02x}' for x, v in zip(top, vals))}: held code {c:02x}; at 2467.5, 2475, 2490 MHz: {' '.join(f'{q:02x}' for q in f)}"
              + ("  (follows the target)" if f[0] > f[1] > f[2] else "  (does not follow the target)"), flush=True)
    f = follows(s, r0); print(f"  nothing written: at 2467.5, 2475, 2490 MHz: {' '.join(f'{q:02x}' for q in f)}"); e7.fw(s3p, "esp32s3")

if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2:])
