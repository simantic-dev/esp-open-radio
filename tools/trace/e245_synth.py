#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E245: the C6's synthesiser search (blocks 0x62 and 0x63) from download mode, beyond E243. usage: e245_synth.py PORT PART...
A "search" here is: cold start (PMU_RF_PWC bits 31:26 cleared, then set), optional register writes, 0x62.0 = 10, then 0x62.0 = e0.
Parts:
  dist     200 searches: the code in 0x62.5 and the status registers after each
  again    one cold start, then 60 searches without a cold start between them
  timing   the first 12 reads of 0x62.5, 0x62.7 and 0x62.12 straight after the trigger, with the host time of each
  wait     a pause between the cold start and the trigger (0, 0.01, 0.1, 1, 3 s), 10 searches each
  clocks   the modem clock words forced on (MODEM_SYSCON_CLK_CONF1 and its force-on word), 30 searches, then restored
  sweep    every value of the registers that moved the result in E243, 2 searches each; the other writable registers in 16 steps
  pairs    two of the registers that move the result changed together
  master   bits 31:24 of the master's ANA_CONF0 word against the power word, 0x62.0, a search, and each bit of 0x62 and 0x63
  enable   0x62.0 bits 7:5, all eight values, reached from a disabled value (10), from the default (70) and from b0, 3 runs each
  low      0x62.0 = e0..e7 and 0x62.0 written e0 from each of the 32 disabled values
Every register is restored by the cold start that follows it."""
import sys, time, pathlib, collections
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import e245_survey as sv
B = sv.Bus(sys.argv[1]); rd, wr = B.rd, B.wr
STATUS = (6, 7, 12, 13, 14, 17)

def search(setup=(), trig=0xe0, cold=True, pause=0):
    if cold: B.cold()
    for b, r, v in setup: wr(b, r, v)
    if pause: time.sleep(pause)
    wr(0x62, 0, 0x10); wr(0x62, 0, trig); a = rd(0x62, 5); b = rd(0x62, 5)
    return a if a == b else rd(0x62, 5)
def tally(v): return " ".join(f"{k:02x}x{n}" for k, n in sorted(collections.Counter(v).items()))

for part in sys.argv[2:]:
    print(f"### {part}", flush=True)
    if part == "dist":
        codes, stat = [], collections.Counter()
        for i in range(200): codes.append(search()); stat[" ".join(f"62.{r}={rd(0x62, r):02x}" for r in STATUS)] += 1
        for i in range(0, 200, 40): print("codes " + " ".join(f"{x:02x}" for x in codes[i:i + 40]))
        print(f"DIST 200 searches from a cold start: {tally(codes)}")
        for k, n in stat.most_common(): print(f"STATUS after the search, {n} of 200: {k}")
    elif part == "again":
        B.cold(); codes = [search(cold=False) for _ in range(60)]; print(f"AGAIN 60 searches after one cold start: {' '.join(f'{x:02x}' for x in codes)}"); print(f"AGAIN tally: {tally(codes)}")
        B.cold(); wr(0x62, 0, 0x10); wr(0x62, 0, 0xe0); held = [rd(0x62, 5) for _ in range(200)]; print(f"AGAIN one search, 200 reads of 0x62.5 after it: {tally(held)}")
    elif part == "timing":
        for run in range(6):
            B.cold(); wr(0x62, 0, 0x10); t0 = time.time(); wr(0x62, 0, 0xe0); row = []
            for i in range(12): r = (5, 7, 12)[i % 3]; v = rd(0x62, r); row.append(f"{(time.time() - t0) * 1000:.0f}ms 62.{r}={v:02x}")
            print(f"TIMING run {run}: " + "  ".join(row), flush=True)
    elif part == "wait":
        for p in (0, 0.01, 0.1, 1, 3): print(f"WAIT {p} s between the cold start and the trigger: {tally(search(pause=p) for _ in range(10))}", flush=True)
    elif part == "clocks":
        was = [(a, B.c.r(a)) for a in (0x600a9814, 0x600a9818)]
        print(f"CLOCKS as found {' '.join(f'{a:08x}={v:08x}' for a, v in was)}: {tally(search() for _ in range(30))}", flush=True)
        for a, _ in was: B.c.w(a, 0x00ffffff)
        print(f"CLOCKS forced on {' '.join(f'{a:08x}={B.c.r(a):08x}' for a, _ in was)}: {tally(search() for _ in range(30))}; at rest after a cold start 0x62.5 = {(B.cold(), rd(0x62, 5))[1]:02x}", flush=True)
        for a, v in was: B.c.w(a, v)
    elif part == "sweep":
        B.cold(); d = {(b, r): rd(b, r) for b in (0x62, 0x63) for r in sv.HOLDS[b]}
        for (b, r), step in [((0x63, 3), 1), ((0x63, 1), 1), ((0x63, 0), 1), ((0x63, 2), 1), ((0x62, 3), 1), ((0x62, 11), 1), ((0x62, 15), 1)] + [((b, r), 17) for b, r in d if (b, r) not in ((0x63, 3), (0x63, 1), (0x63, 0), (0x63, 2), (0x62, 3), (0x62, 11), (0x62, 15), (0x62, 0))]:
            vals = range(0, 256, step); out = [(search(((b, r, v),)), search(((b, r, v),))) for v in vals]
            for i in range(0, len(out), 16): print(f"SWEEP {b:02x}.{r} (default {d[(b, r)]:02x}) = {vals[i]:02x}.. step {step:02x}: " + " ".join(f"{x:02x}" if x == y else f"{x:02x}/{y:02x}" for x, y in out[i:i + 16]), flush=True)
    elif part == "pairs":
        B.cold(); d = {(b, r): rd(b, r) for b, r in ((0x63, 3), (0x63, 1), (0x62, 3), (0x62, 15))}
        one = {"63.3[1]": (0x63, 3, d[(0x63, 3)] | 2), "63.3[2]": (0x63, 3, d[(0x63, 3)] | 4), "63.1[0]=0": (0x63, 1, d[(0x63, 1)] & ~1), "62.3[1]": (0x62, 3, d[(0x62, 3)] | 2), "62.15[5]=0": (0x62, 15, d[(0x62, 15)] & ~0x20)}
        for n, s in one.items(): print(f"PAIRS {n} alone: {tally(search((s,)) for _ in range(4))}", flush=True)
        names = list(one)
        for i, a in enumerate(names):
            for b2 in names[i + 1:]:
                if one[a][:2] == one[b2][:2]: s = ((*one[a][:2], d[one[a][:2]] | 6),)
                else: s = (one[a], one[b2])
                print(f"PAIRS {a} with {b2}: {tally(search(s) for _ in range(4))}", flush=True)
    elif part == "low":
        for t in range(0xe0, 0xe8): print(f"LOW trigger value {t:02x}: {tally(search(trig=t) for _ in range(6))}", flush=True)
        for dis in range(0, 0x100, 8):
            out = []
            for _ in range(3): B.cold(); wr(0x62, 0, dis); wr(0x62, 0, 0xe0); out.append(rd(0x62, 5))
            print(f"LOW 0x62.0 = {dis:02x} then e0: {tally(out)}", flush=True)
    elif part == "master":
        C0 = sv.MST + 0x18; top = lambda: f"{B.c.r(C0) >> 24:02x}"; keep = B.c.r(sv.PWC) & 0x03ffffff
        for v in (0, 1 << 31, 1 << 30, 1 << 29, 1 << 28, 1 << 27, 1 << 26, 0xf8000000, 0xfc000000): B.c.w(sv.PWC, keep); B.c.w(sv.PWC, keep | v); print(f"MASTER PMU_RF_PWC = {keep | v:08x}: ANA_CONF0[31:24] = {top()}", flush=True)
        B.cold()
        for m in range(8): wr(0x62, 0, 0x10 | m << 5); print(f"MASTER 0x62.0 = {0x10 | m << 5:02x}: ANA_CONF0[31:24] = {top()}  62.5={rd(0x62, 5):02x} 62.7={rd(0x62, 7):02x}", flush=True)
        for i in range(6): c = search(); print(f"MASTER after a search (code {c:02x}): ANA_CONF0[31:24] = {top()}  62.7={rd(0x62, 7):02x} 62.12={rd(0x62, 12):02x}", flush=True)
        B.cold(); d = {(b, r): rd(b, r) for b in (0x62, 0x63) for r in sv.HOLDS[b]}; base = top(); print(f"MASTER cold start: ANA_CONF0[31:24] = {base}")
        for (b, r), was in d.items():
            for k in range(8):
                wr(b, r, was ^ 1 << k); t = top(); wr(b, r, was)
                if t != base: print(f"MASTER {b:02x}.{r}[{k}] {was >> k & 1}->{~was >> k & 1}: ANA_CONF0[31:24] = {t}; restored: {top()}", flush=True)
            if top() != base: B.cold()
        print("MASTER bits of 0x62 and 0x63 not listed leave ANA_CONF0[31:24] as it was")
    elif part == "enable":
        st = lambda: " ".join(f"62.{r}={rd(0x62, r):02x}" for r in (5, 6, 7, 12, 17)) + f" ANA_CONF0[27]={B.c.r(sv.MST + 0x18) >> 27 & 1}"
        for frm in (0x10, 0x70, 0xb0):
            for m in range(8):
                for run in range(3): B.cold(); wr(0x62, 0, frm); a = rd(0x62, 5); wr(0x62, 0, 0x10 | m << 5); print(f"ENABLE cold, 0x62.0 = {frm:02x} (0x62.5 = {a:02x}), then {0x10 | m << 5:02x} (run {run}): {st()}", flush=True)
    print(f"### {part} done", flush=True)
B.cold()
