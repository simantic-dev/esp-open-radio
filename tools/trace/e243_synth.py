#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E243: the C6's synthesiser blocks 0x62 and 0x63 from download mode. usage: e243_synth.py PORT PART...
Parts: live (which registers move by themselves), cold (the code after each of 8 cold starts), masks (writable bits of 0x62.16..23, with every
register of the block watched), mode (0x62.0 bits 7:5, all eight values), start (a start value in 0x62.1, with and without the loop bits of
the S3), bits (each bit of 0x63 and of the writable 0x62 registers inverted alone: where the code in 0x62.5 sits, 12 reads), codes (the forced-code
registers, every value, against their read-back), sweeps (each writable register stepped 00..f8 by 8, the read-only registers watched), clocks (not
a part: from there on MODEM_SYSCON_CLK_CONF1 and its force-on word are all ones), search (0x62.0 values that move the code: each of 40 values after
a cold start of its own, a sequence, eight repeats, the start value, and each bit of both blocks inverted before 0x62.0 = e0), enable (0x62.0 taken
from four disabled values to ten enabled ones, three runs each), depends (the search of 0x62.0 = 10 then e0: twelve repeats, the start value, and each
bit of both blocks inverted before it, three runs each). Every register is restored."""
import sys, pathlib, statistics
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
import phy_poke as pp
c = pp.Chip(sys.argv[1]); S = pp.SEL
rd = lambda b, r: c.rd(b, r, S[b]); wr = lambda b, r, v: c.ana(b, r, S[b], data=v)
many = lambda b, r, n=12: [rd(b, r) for _ in range(n)]
fmt = lambda v: " ".join("--" if x is None else f"{x:02x}" for x in v)
OUT = [(0x62, r) for r in (5, 6, 7, 12, 13, 14, 17)]
def cold():
    v = c.r(0x600b0154); c.w(0x600b0154, v & 0x07ffffff); c.w(0x600b0154, v | 0xf8000000)
def outs(n=3): return "  ".join(f"62.{r}:" + "/".join(f"{x:02x}" for x in many(b, r, n)) for b, r in OUT)
cold(); print(f"cold start: PMU_RF_PWC {c.r(0x600b0154):08x}; 62: {fmt(rd(0x62, r) for r in range(24))}; 63: {fmt(rd(0x63, r) for r in range(8))}", flush=True)
for part in sys.argv[2:]:
    print(f"### {part}", flush=True)
    if part == "live":
        for b, n in ((0x62, 24), (0x63, 8)):
            rows = [[rd(b, r) for r in range(n)] for _ in range(30)]
            for r in range(n):
                vals = sorted({row[r] for row in rows})
                if len(vals) > 1: print(f"LIVE {b:02x}.{r}: " + " ".join(f"{x:02x}x{sum(row[r] == x for row in rows)}" for x in vals), flush=True)
        print("30 reads of each register; registers not listed read the same every time")
    elif part == "cold":
        for i in range(8): cold(); print(f"cold start {i}: 62.5 {fmt(many(0x62, 5, 8))}  62.6 {rd(0x62, 6):02x} 62.7 {rd(0x62, 7):02x} 62.12 {rd(0x62, 12):02x} 62.14 {rd(0x62, 14):02x} 62.17 {rd(0x62, 17):02x}", flush=True)
    elif part == "masks":
        for reg in range(16, 24):
            snap = lambda: [rd(0x62, r) for r in range(24)]
            before = snap(); wr(0x62, reg, 0xff); hi = snap(); wr(0x62, reg, 0); lo = snap(); wr(0x62, reg, before[reg]); after = snap()
            side = [f"{r}:{before[r]:02x}>{hi[r]:02x}>{lo[r]:02x}>{after[r]:02x}" for r in range(24) if r != reg and len({before[r], hi[r], lo[r], after[r]}) > 1]
            print(f"62.{reg} was {before[reg]:02x}  ff->{hi[reg]:02x}  00->{lo[reg]:02x}  writable mask {hi[reg] ^ lo[reg]:02x}  restored {after[reg]:02x}  side effects: {' '.join(side) or 'none'}", flush=True)
    elif part == "mode":
        was = rd(0x62, 0)
        for m in range(8): wr(0x62, 0, was & 0x1f | m << 5); print(f"62.0 = {was & 0x1f | m << 5:02x} (bits 7:5 = {m:03b}): {outs(6)}", flush=True)
        wr(0x62, 0, was)
    elif part == "start":
        for setup, name in (((), "defaults"), (((0x63, 3, 0x0a),), "63.3 bit 1 set"), (((0x63, 3, 0x0a), (0x62, 0, 0xf0)), "63.3 bit 1 and 62.0 bit 7 set"), (((0x62, 0, 0xf0),), "62.0 bit 7 set")):
            cold()
            for b, r, v in setup: wr(b, r, v)
            for start in (0x00, 0x40, 0x80, 0xc0, 0xff):
                wr(0x62, 1, start); print(f"{name}, 62.1 = {start:02x}: 62.5 {fmt(many(0x62, 5, 10))}  62.12 {fmt(many(0x62, 12, 4))}", flush=True)
        cold()
    elif part == "clocks":
        for a in (0x600a9814, 0x600a9818): c.w(a, 0x00ffffff); print(f"{a:08x} = {c.r(a):08x}")
        cold(); print(f"cold start again: 62: {fmt(rd(0x62, r) for r in range(24))}; 63: {fmt(rd(0x63, r) for r in range(8))}", flush=True)
    elif part == "codes":
        for reg, obs, rng in ((2, 6, range(0x100)), (15, 14, range(0x100)), (16, 17, range(0x100)), (18, 17, range(0x100))):
            was = rd(0x62, reg); row = []
            for v in rng: wr(0x62, reg, v); row.append(rd(0x62, obs))
            wr(0x62, reg, was)
            for i in range(0, 0x100, 32): print(f"62.{reg} = {i:02x}..{i + 31:02x} -> 62.{obs}: {fmt(row[i:i + 32])}", flush=True)
            print(f"62.{reg} restored to {was:02x}: 62.{obs} reads {rd(0x62, obs):02x}", flush=True)
    elif part == "sweeps":
        base = [many(b, r, 1)[0] for b, r in OUT]; print("baseline " + " ".join(f"62.{r}={v:02x}" for (b, r), v in zip(OUT, base)), flush=True)
        for b, regs in ((0x62, (0, 1, 2, 3, 4, 8, 9, 10, 11, 15, 16, 18)), (0x63, range(7))):
            for r in regs:
                was = rd(b, r); hits = []
                for v in range(0, 0x100, 8):
                    wr(b, r, v); now = [[rd(ob, orr) for ob, orr in OUT] for _ in range(2)]
                    d = [f"62.{OUT[i][1]}={now[0][i]:02x}" + ("" if now[0][i] == now[1][i] else f"/{now[1][i]:02x}") for i in range(len(OUT)) if now[0][i] != base[i] or now[1][i] != base[i]]
                    if d: hits.append(f"{v:02x}: " + " ".join(d))
                wr(b, r, was); print(f"SWEEP {b:02x}.{r} (was {was:02x}): " + ("; ".join(hits) or "no read-only register left its baseline"), flush=True)
                now = [rd(ob, orr) for ob, orr in OUT]
                if now != base: print(f"   after restoring {b:02x}.{r}: " + " ".join(f"62.{OUT[i][1]}={now[i]:02x}" for i in range(len(OUT)) if now[i] != base[i]) + " (kept; cold start)", flush=True); cold()
    elif part == "search":
        st = lambda: f"62.5 {fmt(many(0x62, 5, 6))}  62.6 {rd(0x62, 6):02x} 62.7 {fmt(many(0x62, 7, 3))} 62.12 {fmt(many(0x62, 12, 3))} 62.13 {rd(0x62, 13):02x}"
        for v in list(range(0, 0x100, 8)) + list(range(0xe1, 0xe8)) + [0xe0]:
            cold(); wr(0x62, 0, v); a = st(); wr(0x62, 0, 0x70); print(f"cold, 62.0 = {v:02x}: {a}   back at 70: {st()}", flush=True)
        cold(); print(f"sequence from cold: 70: {st()}", flush=True)
        for v in (0xe0, 0x70, 0xe0, 0xf0, 0xe0, 0x60, 0x70, 0x10, 0x70, 0xe0, 0x70): wr(0x62, 0, v); print(f"   then {v:02x}: {st()}", flush=True)
        for i in range(8): cold(); wr(0x62, 0, 0xe0); print(f"repeat {i}: cold, 62.0 = e0: 62.5 {fmt(many(0x62, 5, 12))}  62.12 {fmt(many(0x62, 12, 3))}", flush=True)
        for start in (0x00, 0x40, 0x80, 0xc0, 0xff):
            cold(); wr(0x62, 1, start); wr(0x62, 0, 0xe0); print(f"cold, 62.1 = {start:02x}, 62.0 = e0: 62.5 {fmt(many(0x62, 5, 12))}  62.12 {fmt(many(0x62, 12, 3))}", flush=True)
        cold(); wr(0x62, 0, 0xe0); ref = int(statistics.median(many(0x62, 5, 12))); ref12 = rd(0x62, 12); print(f"reference: median {ref:02x}, 62.12 {ref12:02x}", flush=True)
        for b, regs in ((0x63, range(7)), (0x62, (1, 2, 3, 4, 8, 9, 10, 11, 15, 16, 18))):
            for r in regs:
                for k in range(8):
                    cold(); was = rd(b, r); wr(b, r, was ^ 1 << k); wr(0x62, 0, 0xe0); v = many(0x62, 5, 8); s12 = many(0x62, 12, 3); med = int(statistics.median(v))
                    if abs(med - ref) > 2 or max(v) - min(v) > 4 or set(s12) != {ref12}: print(f"BIT {b:02x}.{r}[{k}] {was >> k & 1}->{~was >> k & 1} then 62.0 = e0: 62.5 {fmt(v)}  median {med:02x}  62.12 {fmt(s12)}", flush=True)
        cold(); print("bits not listed: median of 62.5 within 2 of the reference, spread within 4, 62.12 as the reference")
    elif part == "enable":
        st = lambda: f"62.5 {fmt(many(0x62, 5, 8))}  62.6 {rd(0x62, 6):02x} 62.7 {fmt(many(0x62, 7, 3))} 62.12 {fmt(many(0x62, 12, 3))}"
        for d in (0x10, 0x00, 0xd8, 0xc0):
            for e in (0x60, 0x68, 0x70, 0x78, 0xa0, 0xb0, 0xe0, 0xe8, 0xf0, 0xf8):
                for i in range(3): cold(); wr(0x62, 0, d); wr(0x62, 0, e); a = st(); wr(0x62, 0, 0x70); print(f"cold, 62.0 = {d:02x} then {e:02x} (run {i}): {a}   then 70: 62.5 {fmt(many(0x62, 5, 4))} 62.12 {rd(0x62, 12):02x}", flush=True)
    elif part == "depends":
        def run(setup=()):
            cold()
            for b, r, v in setup: wr(b, r, v)
            wr(0x62, 0, 0x10); wr(0x62, 0, 0xe0); return int(statistics.median(many(0x62, 5, 3))), rd(0x62, 12)
        ref = [run() for _ in range(12)]; seen = {x for x, _ in ref}; print("twelve repeats, 62.5/62.12: " + " ".join(f"{x:02x}/{y:02x}" for x, y in ref), flush=True)
        for start in (0x00, 0x40, 0x80, 0xc0, 0xff): print(f"62.1 = {start:02x}: " + " ".join(f"{x:02x}/{y:02x}" for x, y in (run(((0x62, 1, start),)) for _ in range(4))), flush=True)
        cold(); d62 = [rd(0x62, r) for r in range(24)]; d63 = [rd(0x63, r) for r in range(8)]
        for b, regs, d in ((0x63, range(7), d63), (0x62, (2, 3, 4, 8, 9, 10, 11, 15, 16, 18), d62)):
            for r in regs:
                for k in range(8):
                    got = [run(((b, r, d[r] ^ 1 << k),)) for _ in range(3)]
                    if not any(x in seen and y == ref[0][1] for x, y in got): print(f"BIT {b:02x}.{r}[{k}] {d[r] >> k & 1}->{~d[r] >> k & 1}: " + " ".join(f"{x:02x}/{y:02x}" for x, y in got), flush=True)
        cold(); print("bits not listed: at least one of three runs gave a code of the twelve repeats with the same 62.12")
    elif part == "bits":
        base = many(0x62, 5, 24); print(f"at rest 62.5: {fmt(base)}  median {int(statistics.median(base)):02x}", flush=True)
        for b, regs in ((0x63, range(7)), (0x62, (0, 1, 2, 3, 4, 8, 9, 10, 11, 15, 16, 18))):
            for r in regs:
                was = rd(b, r)
                for k in range(8):
                    wr(b, r, was ^ 1 << k); v = many(0x62, 5, 12); wr(b, r, was); med = int(statistics.median(v))
                    if abs(med - int(statistics.median(base))) > 2 or max(v) - min(v) > 4: print(f"BIT {b:02x}.{r}[{k}] {was >> k & 1}->{~was >> k & 1}: 62.5 {fmt(v)}  median {med:02x}  62.12 {fmt(many(0x62, 12, 3))}", flush=True)
        print("bits not listed leave the median of 62.5 within 2 of the rest value and its spread within 4")
