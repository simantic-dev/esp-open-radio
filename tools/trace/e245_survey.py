#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E245: every analog block of the ESP32-C6 from download mode, bit by bit. usage: e245_survey.py PORT PART...
Parts (one connection, so one bridge reset, per run of the script):
  power    which bit of PMU_RF_PWC (31..26) makes which block answer; the order of bits 27 and 26 for block 0x69; blocks 0x64
           and 0x65 under all 32 values of bits 31:27, both masters, every select bit
  map      per block: the period its registers repeat at; per register 8 reads (bits that move by themselves), then each bit
           inverted alone, read back and restored (holds / does not hold)
  couple   each writable bit inverted alone: every other analog register and the master's own words read; a register that
           leaves what it read in three baseline passes is tried three more times on and off before it is reported
  fresh    three connections: every register as the reset and the power bits leave it
  ulp      block 0x61: its calibration rerun by its published reset bit, 20 times; the forced code
  pll      block 0x66: the published calibration start and stop bits of the master's ANA_CONF0, 10 times; each other bit of that word
  restore  every writable register changed, the chip reset through the bridge (a second connection), everything read again
Bits published as a regulator voltage or a regulator power switch are never written (SKIP). A lost connection is reported
and the run goes on from a new one."""
import sys, io, contextlib, pathlib, time
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
import phy_poke as pp

PWC, MST = 0x600b0154, 0x600af800
ALWAYS, RF = (0x61, 0x66, 0x67, 0x69, 0x6a, 0x6d), (0x62, 0x63, 0x6b)
NREG = {0x61: 16, 0x62: 24, 0x63: 8, 0x66: 16, 0x67: 32, 0x69: 8, 0x6a: 8, 0x6b: 16, 0x6d: 16}
# Published fields that set or switch a supply (regi2c_dig_reg.h, regi2c_bias.h): never written.
SKIP = {(0x6d, 4): 0x9f, (0x6d, 5): 0x9f, (0x6d, 6): 0x9f, (0x6d, 7): 0x9f, (0x6d, 13): 0x0c, (0x6a, 1): 0x0f}
LOST, LAST = {(0x61, 5): 0x11, (0x61, 8): 0x02}, [0, 0, 0]   # bits whose inversion ended the connection (these three found by `map`), and the bit being inverted
# Bits that hold a write, as `map` found them (the bits of SKIP and LOST left out). `couple` and `restore` write only these.
FF = lambda *r: {x: 0xff for x in r}
HOLDS = {0x61: {**FF(0, 1, 2, 6, 7, 10), 5: 0xee, 8: 0xfd}, 0x62: FF(0, 1, 2, 3, 4, 8, 9, 10, 11, 15, 16, 18), 0x63: FF(*range(7)), 0x66: FF(*range(7), 9, 10),
         0x67: FF(*range(32)), 0x69: FF(*range(8)), 0x6a: {**FF(0, 2, 3), 1: 0xf0}, 0x6b: FF(*range(1, 9), 10, 11, 12, 13, 15),
         0x6d: {**FF(0, 1, 2, 3, 8, 9, 14), 4: 0x60, 5: 0x60, 6: 0x60, 7: 0x60, 13: 0xf3}}
MMIO = [MST + 4 * i for i in range(2, 10)] + [PWC]   # ANA_CONF0.. of the master (not the two command words), and the power word

class Bus:
    def __init__(self, port): self.port = port; self.connect()
    def connect(self):
        if getattr(self, "c", None):
            with contextlib.suppress(Exception): self.close()
        with contextlib.redirect_stdout(io.StringIO()): self.c = pp.Chip(self.port)
        self.S = pp.SEL; self.cur = None; self.c.master = 1
    def close(self): self.c.esp._port.close()
    def power(self, v=0xfc000000):   # bits 31:27 first, bit 26 (the reset of block 0x69) after: the order 0x69 needs
        keep = self.c.r(PWC) & 0x03ffffff; self.c.w(PWC, keep | v & 0xf8000000); self.c.w(PWC, keep | v)
    def cold(self): self.power(0); self.power()
    def xfer(self, b, r, data=None, sel=None, master=1):
        s = self.S[b] if sel is None else sel
        if self.cur != s: self.c.w(0x600af81c, 0x00ffffff & ~(1 << s)); self.cur = s
        cmd = MST + 4 * master; self.c.w(cmd, b | r << 8 | ((data << 16 | 1 << 24) if data is not None else 0))
        for _ in range(20):
            v = self.c.r(cmd)
            if not v & 1 << 25: return v >> 16 & 0xff
        return None
    def rd(self, b, r): return self.xfer(b, r)
    def wr(self, b, r, v): self.xfer(b, r, v)

h = lambda x: "--" if x is None else f"{x:02x}"
fmt = lambda v: " ".join(h(x) for x in v)

def answers(B):
    row = []
    for b in sorted(NREG) + [0x64, 0x65]:
        if b not in B.S: row.append(f"{b:02x}:no select bit known"); continue
        got = [B.rd(b, r) for r in range(8)]
        row.append(f"{b:02x}:" + ("answers" if any(x not in (None, 0, 0xff) for x in got) else "no (" + "".join(h(x) for x in got[:4]) + ")"))
    return "  ".join(row)

def part_power(B):
    print(f"PMU_RF_PWC after the reset: {B.c.r(PWC):08x}"); keep = B.c.r(PWC) & 0x03ffffff; w = lambda v: B.c.w(PWC, keep | v)
    for name, seq in [("none", (0,))] + [(f"bit {b}", (0, 1 << b)) for b in range(31, 25, -1)] + [(f"bit {b}, then 26", (0, 1 << b, 1 << b | 1 << 26)) for b in range(31, 26, -1)] + [("31:27, then 26", (0, 0xf8000000, 0xfc000000))]:
        for v in seq: w(v)
        print(f"POWER {name:15s} word {B.c.r(PWC):08x}: {answers(B)}", flush=True)
    for name, seq in (("27, then 26", (0, 1 << 27, 3 << 26)), ("27 and 26 in one write", (0, 3 << 26)), ("26, then 27", (0, 1 << 26, 3 << 26)), ("27, 26, 26 off, 26 on", (0, 1 << 27, 3 << 26, 1 << 27, 3 << 26)),
                      ("both, 26 off, 26 on", (0, 3 << 26, 1 << 27, 3 << 26)), ("27, then 26, then 31:28", (0, 1 << 27, 3 << 26, 0xfc000000)), ("31:27, then 26", (0, 0xf8000000, 0xfc000000)), ("31:26 in one write", (0, 0xfc000000))):
        for i in range(4):
            for v in seq: w(v)
            print(f"ORDER 0x69, {name} (run {i}): {fmt(B.rd(0x69, r) for r in range(8))}", flush=True)
    for blk in (0x64, 0x65):
        hits = 0
        for combo in range(32):
            w(0); w(combo << 27); w(combo << 27 | 1 << 26)
            for master in (0, 1):
                for sel in range(24):
                    got = [B.xfer(blk, r, sel=sel, master=master) for r in (0, 1)]
                    if any(x not in (None, 0, 0xff) for x in got): hits += 1; print(f"PROBE {blk:02x} power {combo << 27 | 1 << 26:08x} master {master} select {sel}: {fmt(got)}", flush=True)
        print(f"PROBE {blk:02x}: 32 values of PMU_RF_PWC bits 31:27 (bit 26 set after) x 2 masters x 24 select bits, registers 0 and 1: {hits} answered with anything but 00 or ff", flush=True)
    w(0x08000000)

def bits_of(B, b, r, was):
    """Each bit inverted alone: returns (holds mask, tested mask). A lost connection propagates."""
    holds = tested = 0
    for k in range(8):
        if (SKIP.get((b, r), 0) | LOST.get((b, r), 0)) >> k & 1: continue
        tested |= 1 << k; LAST[:] = [b, r, k]
        B.wr(b, r, was ^ 1 << k); got = B.rd(b, r); B.wr(b, r, was)
        if got is not None and (got ^ was) >> k & 1: holds |= 1 << k
    return holds, tested

def part_map(B, blocks):
    LOST.clear(); B.cold()   # found again here, not taken from the list above
    for b in blocks:
        B.cold(); full = [B.rd(b, r) for r in range(256)]   # a cold start per block: 0x6b.14 keeps what a bit of 0x61.8 did to it
        rep = next((p for p in (8, 16, 32, 64, 128) if full[:256 - p] == full[p:]), None)
        print(f"PERIOD {b:02x}: registers repeat every {rep}; non-zero up to register {max((i for i, x in enumerate(full[:rep or 256]) if x), default=-1)}", flush=True)
        r = 0
        while r < NREG[b]:
            try:
                reads = [B.rd(b, r) for _ in range(8)]; live = 0
                for x in reads: live |= x ^ reads[0]
                was = reads[-1]; holds, tested = bits_of(B, b, r, was); after = B.rd(b, r)
                print(f"MAP {b:02x}.{r:<2d} reads {'/'.join(sorted({h(x) for x in reads}))}  moves by itself {live:02x}  holds {holds:02x}  not written {0xff & ~tested:02x}  ended the connection {LOST.get((b, r), 0):02x}  after {h(after)}", flush=True); r += 1
            except Exception as e:   # the same register again on a new connection, without that bit
                if LAST[:2] != [b, r]: raise
                LOST[(b, r)] = LOST.get((b, r), 0) | 1 << LAST[2]; print(f"LOST {b:02x}.{r}[{LAST[2]}] inverted: the connection ended ({type(e).__name__})", flush=True)
                time.sleep(1); B.connect(); B.cold()

def part_couple(B, blocks):
    B.cold(); obs = [(b, r) for b in sorted(NREG) for r in range(NREG[b])]
    snap = lambda: [B.rd(b, r) for b, r in obs] + [B.c.r(a) for a in MMIO]
    name = lambda i: f"{obs[i][0]:02x}.{obs[i][1]}" if i < len(obs) else f"{MMIO[i - len(obs)]:08x}"
    one = lambda i: B.rd(*obs[i]) if i < len(obs) else B.c.r(MMIO[i - len(obs)])
    show = lambda i, x: h(x) if i < len(obs) else f"{x:08x}"
    for b in blocks:
        for r, holds in sorted(HOLDS[b].items()):
          try:
            was = B.rd(b, r); base = [snap() for _ in range(3)]; seen = [{p[i] for p in base} for i in range(len(base[0]))]; found = []
            for k in range(8):
                if not holds >> k & 1: continue
                B.wr(b, r, was ^ 1 << k); now = snap(); B.wr(b, r, was)
                for i, v in enumerate(now):
                    if v in seen[i] or (i < len(obs) and obs[i] == (b, r)): continue
                    on, off = [], []
                    for _ in range(3): B.wr(b, r, was ^ 1 << k); on.append(one(i)); B.wr(b, r, was); off.append(one(i))
                    if not set(on) & (seen[i] | set(off)): found.append(f"[{k}] {was >> k & 1}->{~was >> k & 1}: {name(i)} {'/'.join(sorted(show(i, x) for x in seen[i]))} -> {'/'.join(show(i, x) for x in on)}")
            after = snap(); left = [f"{name(i)} {'/'.join(sorted(show(i, x) for x in seen[i]))} -> {show(i, v)}" for i, v in enumerate(after) if v not in seen[i]]
            print(f"COUPLE {b:02x}.{r} (was {was:02x}, bits tried {holds:02x}): " + ("; ".join(found) or "nothing follows") + (f"   LEFT CHANGED after the register was restored: {'; '.join(left)} (cold start)" if left else ""), flush=True)
            if left: B.cold()
          except Exception as e: print(f"COUPLE {b:02x}.{r}: connection lost ({type(e).__name__}); a new connection follows", flush=True); time.sleep(1); B.connect(); B.cold()

def part_restore(B, blocks):
    """Supply, PLL and bias blocks: the lowest holding bit of each register inverted (0x61.0: bit 1, because blocks 0x63 and 0x6a stop
    answering while its bit 0 is clear). The others: every holding bit."""
    def read_all(): return {(b, r): B.rd(b, r) for b in blocks for r in range(NREG[b])}
    print(f"PMU_RF_PWC {B.c.r(PWC):08x}"); B.cold(); first = read_all(); want = {}
    for b in blocks:
        for r, holds in sorted(HOLDS[b].items()): want[(b, r)] = first[(b, r)] ^ (holds if b in (0x62, 0x63, 0x67, 0x69, 0x6b) else 2 if (b, r) == (0x61, 0) else holds & -holds); B.wr(b, r, want[(b, r)])
    held = read_all()
    B.close(); time.sleep(0.5); B.connect(); print(f"second connection (bridge reset): PMU_RF_PWC {B.c.r(PWC):08x}"); B.cold(); second = read_all()
    for b in blocks:
        regs = sorted(HOLDS[b]); took = [r for r in regs if held[(b, r)] == want[(b, r)] != first[(b, r)]]
        ok = [r for r in took if second[(b, r)] == first[(b, r)]]
        bad = [f"{r} (first {h(first[(b, r)])}, written {h(want[(b, r)])}, read back {h(held[(b, r)])}, after the reset {h(second[(b, r)])})" for r in regs if r not in ok]
        other = [f"{r} ({h(first[(b, r)])}, {h(held[(b, r)])} with the others changed, {h(second[(b, r)])} after the reset)" for r in range(NREG[b]) if r not in regs and len({first[(b, r)], held[(b, r)], second[(b, r)]}) > 1]
        print(f"RESTORE {b:02x}: {len(regs)} registers written; read back as written: {len(took)}; of those, read the first value again after the reset: {len(ok)} ({' '.join(map(str, ok))}); "
              f"not: {'; '.join(bad) or 'none'}; registers not written that read differently: {'; '.join(other) or 'none'}", flush=True)

def part_fresh(B, blocks):
    """Three connections (three bridge resets); after each, the power bits set in order and every register read twice, nothing else written."""
    for n in range(3):
        if n: B.connect()
        was = B.c.r(PWC); B.cold()
        for b in blocks:
            a, c2 = [[B.rd(b, r) for r in range(NREG[b])] for _ in range(2)]
            print(f"FRESH connection {n} (PMU_RF_PWC was {was:08x}) {b:02x}: {fmt(a)}" + ("" if a == c2 else f"   second read differs: {' '.join(f'{r}:{h(c2[r])}' for r in range(NREG[b]) if a[r] != c2[r])}"), flush=True)

def part_ulp(B, blocks):
    """Block 0x61 with its published names: IR_RESETB (0x61.0 bit 0), O_DONE_FLAG and BG_O_DONE_FLAG (0x61.3 bits 0 and 3), OCODE (0x61.4),
    IR_FORCE_CODE (0x61.5 bit 6), EXT_CODE (0x61.6)."""
    st = lambda: f"61.3={h(B.rd(0x61, 3))} 61.4={h(B.rd(0x61, 4))} 61.9={h(B.rd(0x61, 9))}"
    rows = [[B.rd(0x61, r) for r in (3, 4, 9)] for _ in range(100)]
    print("ULP at rest, 100 reads: " + "  ".join(f"61.{r}: " + " ".join(f"{h(k)}x{n}" for k, n in sorted(__import__('collections').Counter(x[i] for x in rows).items())) for i, r in enumerate((3, 4, 9))), flush=True)
    was = B.rd(0x61, 0)
    for run in range(20):
        B.wr(0x61, 0, was & ~1); low = st(); t0 = time.time(); B.wr(0x61, 0, was); seq = []
        for _ in range(6): v = st(); seq.append(f"{(time.time() - t0) * 1000:.0f}ms {v}")
        print(f"ULP run {run}: 0x61.0 bit 0 clear: {low};  set again: " + " | ".join(seq), flush=True)
    for r in (0, 1, 2):   # which bit moves OCODE to the 8d..91 that `map` reads after these three registers
        was = B.rd(0x61, r)
        for k in range(8):
            before = st(); B.wr(0x61, r, was ^ 1 << k); during = st(); B.wr(0x61, r, was); after = st()
            if len({before, during, after}) > 1: print(f"ULP 0x61.{r}[{k}] {was >> k & 1}->{~was >> k & 1}: before {before};  inverted {during};  restored {after}", flush=True)
    print("ULP bits of 0x61.0 to 0x61.2 not listed: 0x61.3, 0x61.4 and 0x61.9 read the same before, during and after")
    w5, w6 = B.rd(0x61, 5), B.rd(0x61, 6)
    for code in (0x00, 0x40, 0x80, 0xc0, 0xe0, 0xf0, 0xff):
        try:
            B.wr(0x61, 6, code); a = st(); B.wr(0x61, 5, w5 | 0x40); b = st(); B.wr(0x61, 5, w5); c = st()
            print(f"ULP 0x61.6 = {code:02x}: {a};  with 0x61.5 bit 6 set: {b};  cleared again: {c}", flush=True)
        except Exception as e: print(f"ULP 0x61.6 = {code:02x} with 0x61.5 bit 6 set: the connection ended ({type(e).__name__})", flush=True); time.sleep(1); B.connect(); B.cold()
    B.wr(0x61, 6, w6)

def part_pll(B, blocks):
    """Block 0x66 with its published names and the published start and stop of its calibration (regi2c_ctrl_ll.h): I2C_ANA_MST_ANA_CONF0
    bit 2 (BBPLL_STOP_FORCE_HIGH), bit 3 (BBPLL_STOP_FORCE_LOW), bit 24 (BBPLL_CAL_DONE); 0x66.8 = OR_CAL_CAP [3:0], UDF, OVF, END, OR_LOCK."""
    C0 = MST + 0x18; c = B.c; import collections
    st = lambda: f"CONF0={c.r(C0):08x} 66.8={h(B.rd(0x66, 8))}"
    print(f"PLL PCR_SYSCLK_CONF (0x60096110) = {c.r(0x60096110):08x}; at rest: {st()}")
    print("PLL 0x66.8, 100 reads at rest: " + " ".join(f"{h(k)}x{n}" for k, n in sorted(collections.Counter(B.rd(0x66, 8) for _ in range(100)).items())), flush=True)
    was = c.r(C0)
    for run in range(10):
        c.w(C0, was & ~4 | 8); a = [st() for _ in range(3)]; c.w(C0, was & ~8 | 4); b = [st() for _ in range(3)]
        print(f"PLL run {run}: stop forced low (calibration runs): {' | '.join(a)};  stop forced high: {' | '.join(b)}", flush=True)
    c.w(C0, was & ~12); print(f"PLL neither bit: {' | '.join(st() for _ in range(3))}"); c.w(C0, was | 12); print(f"PLL both bits: {' | '.join(st() for _ in range(3))}")
    c.w(C0, was); print(f"PLL restored: {st()}", flush=True)
    for k in range(32):
        if k in (2, 3): continue
        c.w(C0, was ^ 1 << k); got = c.r(C0); c.w(C0, was)
        print(f"PLL ANA_CONF0 bit {k:2d} inverted: reads {got:08x} ({'holds' if (got ^ was) >> k & 1 else 'does not hold'}); 66.8={h(B.rd(0x66, 8))}", flush=True)
    print(f"PLL master words +0x00..+0x34: {' '.join(f'{c.r(MST + 4 * i):08x}' for i in range(14))}")

if __name__ == "__main__":
    B = Bus(sys.argv[1]); args = sys.argv[2:]
    blocks = [int(x, 16) for x in args if x.startswith("0x")] or sorted(NREG)
    for part in (a for a in args if not a.startswith("0x")):
        print(f"### {part} {' '.join(f'{b:02x}' for b in blocks)}", flush=True); t = time.time()
        globals()["part_" + part](B, *(() if part == "power" else (blocks,)))
        print(f"### {part} done", flush=True); sys.stderr.write(f"{part}: {time.time() - t:.0f} s\n")
