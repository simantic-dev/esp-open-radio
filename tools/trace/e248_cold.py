#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E248, ESP32-S3: the receiver from our own cold start, with no vendor PHY call (docs/open-phy-register-map.md, Section 5.6).
fw/poke after a reset through the enable pin: ESP-IDF's start-up code, then command m (ESP-IDF's open-source clock and power
domain calls), then only our own writes. The instrument is the capture engine (firmware commands n, v, y and g).
usage: e248_cold.py S3PORT PART [ARG...]
  state [WRITE...]                 the cold start, our writes, then ten captures: what the samples look like
  sweep TARGET... [-- WRITE...]    each bit of each target inverted alone on top of our writes; prints the bits that change the capture
                                   TARGET: fe | rf | bb | ana | BLOCK (hex, an analog block) | ADDR (hex, one word) | ADDR:N (N words)
  words TARGET... [-- WRITE...]    each word written all ones and all zeros alone
  tone C6PORT [WRITE...]           the C6 sends its test tone on Wi-Fi channels 1 to 14 in turn; power, lag-1 correlation and mean per channel
  index C6PORT CHAN [WRITE...]     every gain index forced in turn, the tone off, on, off, on
  lo C6PORT CHAN INDEX [WRITE...]  our values of 0x63.3 against our coarse codes in 0x62.1, tone on
  dc STARTS [WRITE...]             the two DC codes of front end +0x078 searched by us until the mean is at zero, over STARTS cold starts
  lanes [WRITE...]                 which of the engine's 64 byte lanes change
WRITE is one of ours, applied in order after the cold start:  ADDR=VALUE  ADDR^BIT  ADDR|BIT  ADDR&~BIT (as ADDR-BIT)  BLOCK.REG=VALUE  BLOCK.REG^BIT
(hex addresses, blocks and values; decimal register numbers and bits). "gate" stands for 6002600c|1, the baseband switch found here.
Every value written is ours. The S3 makes no vendor PHY call; the C6 is only a signal source."""
import sys, os, re, time, math, cmath, statistics, collections
sys.path.insert(0, __file__.rsplit("/", 2)[0])
import fw_poke

FE, RF, BB, ANA_CONF, SRC = 0x60006000, 0x6001c000, 0x6001d000, 0x60008034, 0x60033d90
BLOCKS = {0x61: 9, 0x62: 13, 0x63: 6, 0x64: 11, 0x65: 3, 0x66: 11, 0x67: 57, 0x69: 9, 0x6a: 8, 0x6b: 12, 0x6d: 15}
STOPS = {(0x61, 0), (0x61, 5), (0x61, 8), (0x6a, 4), (0x6d, 6), (0x6d, 4), (0x6d, 5), (0x6d, 7), (0x6d, 13)}   # registers with a bit that stops the chip (Section 5.6.5): not swept; 0x6d 4, 5, 7, 13 are the regulator codes and switches of ESP-IDF's published regi2c_dig_reg.h, left alone
ERR = (TimeoutError, OSError, ValueError, IndexError)
FINE = float(os.environ.get("E248_FINE", "0"))   # also report a mean that moves by more than this many counts
KEYS = ("n", "chg", "small", "minI", "maxI", "minQ", "maxQ", "sumI", "sumQ", "gmin", "gmax")

def ana(f, b, r, v=None):
    f.s.write((f"i {b:x} {r:x}" + ("" if v is None else f" {v:x}") + "\n").encode()); end = time.time() + 5
    while time.time() < end:
        m = re.fullmatch(r"I ([0-9a-f]{2})", f.s.readline().decode(errors="replace").strip())
        if m: return int(m.group(1), 16)
    raise TimeoutError("no reply to i")

def apply(f, writes):
    for w in writes:
        w = "6002600c|1" if w == "gate" else w
        m = re.fullmatch(r"([0-9a-fA-F]+)(?:\.(\d+))?(=|\^|\||-)([0-9a-fA-F]+)", w); assert m, w
        a, r, op, x = int(m.group(1), 16), m.group(2), m.group(3), m.group(4)
        rd = (lambda: ana(f, a, int(r))) if r else (lambda: f.r(a)[0])
        v = int(x, 16) if op == "=" else rd() ^ 1 << int(x) if op == "^" else rd() | 1 << int(x) if op == "|" else rd() & ~(1 << int(x))
        ana(f, a, int(r), v) if r else f.w(a, v)

def cold(port, writes=()):
    """Reset through the enable pin, clocks by ESP-IDF's open-source calls, the four power bits cleared and set, lanes 0..3 to the capture, our writes."""
    fw_poke.CHIP = "esp32s3"; f = fw_poke.Fw(port); f.cmd("m")
    c = f.r(ANA_CONF)[0]; f.w(ANA_CONF, c & ~0xd8000000); f.w(ANA_CONF, c | 0xd8000000); f.w(SRC, 0x000c2040)
    apply(f, writes); time.sleep(0.05); return f

def fig(line): return dict(zip(KEYS, (int(x) for x in line.split()[-11:])))
def show(m): return (f"changed {m['chg']:5d} small {m['small']:5d}  I {m['minI']:+5d}..{m['maxI']:+5d} mean {m['sumI'] / m['n']:+7.1f}  "
                     f"Q {m['minQ']:+5d}..{m['maxQ']:+5d} mean {m['sumQ'] / m['n']:+7.1f}  gain index {m['gmin']}..{m['gmax']}")

def differs(m, base):
    """A capture outside what the baseline captures showed: small steps appear or go, the samples stop or start, or a range moves by more than 8."""
    lo = {k: min(b[k] for b in base) for k in KEYS}; hi = {k: max(b[k] for b in base) for k in KEYS}
    if m["small"] > 2 * hi["small"] + 8 or m["small"] < lo["small"] // 2 - 8: return True
    if (m["chg"] == 0) != (hi["chg"] == 0): return True
    if FINE and any(abs(m[k] / m["n"] - statistics.median(b[k] / b["n"] for b in base)) > FINE for k in ("sumI", "sumQ")): return True
    return any(m[k] < lo[k] - 8 or m[k] > hi[k] + 8 for k in ("minI", "maxI", "minQ", "maxQ", "gmin", "gmax"))

def lines(f, cmd, tag, secs=20):
    f.s.write(cmd.encode() + b"\n"); out, end = [], time.time() + secs
    while time.time() < end:
        l = f.s.readline().decode(errors="replace").strip()
        if l == tag + " done": return out
        if l.startswith(tag + " "): out.append(l)
        if l.startswith("POKE ready"): raise TimeoutError("the chip restarted")
    raise TimeoutError(f"no '{tag} done'")

def part_state(port, a):
    f = cold(port, a); print(f"## cold start, then our writes: {' '.join(a) or 'none'}")
    for _ in range(10): print("  " + show(fig(f.cmd("n"))), flush=True)

def targets(a):
    for t in a:
        if t == "ana": yield from targets([f"{b:x}" for b in BLOCKS])
        elif t in ("fe", "rf", "bb"): yield from (("word", x) for x in range({"fe": FE, "rf": RF, "bb": BB}[t], {"fe": FE + 0x200, "rf": RF + 0x400, "bb": BB + 0x100}[t], 4))
        elif ":" in t: yield from (("word", int(t.split(":")[0], 16) + 4 * i) for i in range(int(t.split(":")[1], 0)))
        elif len(t) <= 2: yield from (("ana", int(t, 16), r) for r in range(BLOCKS[int(t, 16)]) if (int(t, 16), r) not in STOPS)
        else: yield ("word", int(t, 16))

def part_sweep(port, a):
    tg, writes = (a[:a.index("--")], a[a.index("--") + 1:]) if "--" in a else (a, [])
    f = cold(port, writes); base = [fig(f.cmd("n")) for _ in range(12)]; tested = hits = 0
    print(f"## cold start, then our writes: {' '.join(writes) or 'none'}; targets: {' '.join(tg)}")
    print(f"## baseline, 12 captures of 2048 words: small {min(b['small'] for b in base)}..{max(b['small'] for b in base)}, e.g. {show(base[0])}", flush=True)
    for t in targets(tg):
        name = f"{t[1]:02x}.{t[2]}" if t[0] == "ana" else f"{t[1]:08x}"
        try:
            rows = lines(f, f"y {t[1]:x} {t[2]:x}" if t[0] == "ana" else f"v {t[1]:x}", "Y" if t[0] == "ana" else "V")
            for l in rows:
                k, held = int(l.split()[1]), int(l.split()[2]); m = fig(l)
                if not held: continue
                tested += 1
                if differs(m, base): hits += 1; print(f"  {name}[{k}] inverted: {show(m)}", flush=True)
            m = fig(f.cmd("n"))
            if differs(m, base):   # the state did not come back: start again
                print(f"  {name}: the capture does not return after the register is restored ({show(m)}); cold start again", flush=True); f = cold(port, writes)
        except ERR as e:
            print(f"  {name}: FIRMWARE STOPS ANSWERING ({type(e).__name__}); cold start again", flush=True); f = cold(port, writes)
    print(f"## {tested} holding bits tested, {hits} change the capture", flush=True)

def part_words(port, a):
    """words TARGET... [-- WRITE...]: each word written all ones, then all zeros, alone, on top of our writes (a group of bits at once, where the single bits do nothing)."""
    tg, writes = (a[:a.index("--")], a[a.index("--") + 1:]) if "--" in a else (a, [])
    f = cold(port, writes); base = [fig(f.cmd("n")) for _ in range(12)]; n = 0
    print(f"## cold start, then our writes: {' '.join(writes) or 'none'}; targets: {' '.join(tg)}; each word all ones, then all zeros, then restored")
    print(f"## baseline: {show(base[0])}", flush=True)
    for t in targets(tg):
        if t[0] != "word" or t[1] in (0x60033d5c, 0x60033d90, 0x6002600c): continue   # the capture engine's own words and the gate
        try:
            was = f.r(t[1])[0]; n += 1
            for v in (0xffffffff, 0):
                f.w(t[1], v); time.sleep(0.003); m = fig(f.cmd("n"))
                if differs(m, base): print(f"  {t[1]:08x} = {v:08x}: {show(m)}", flush=True)
            f.w(t[1], was); m = fig(f.cmd("n"))
            if differs(m, base): print(f"  {t[1]:08x}: the capture does not return after the word is restored; cold start again", flush=True); f = cold(port, writes)
        except ERR as e:
            print(f"  {t[1]:08x}: FIRMWARE STOPS ANSWERING ({type(e).__name__}); cold start again", flush=True); f = cold(port, writes)
    print(f"## {n} words tested", flush=True)

def part_dc(port, a):
    """dc STARTS [WRITE...]: the two codes of front end +0x078 (Q [10:2], I [21:13]) searched by us until the mean of the capture is
    as near zero as a code step allows; STARTS cold starts. Two points give the slope, then steps along it."""
    starts, writes = int(a[0]), a[1:]; W = FE + 0x078
    print(f"## cold start, then our writes: {' '.join(writes) or 'none'}; then the search. A mean is the median of 5 captures of 2048 words")
    for s in range(starts):
        f = cold(port, writes); w0 = f.r(W)[0]
        def mean(): 
            x = [fig(f.cmd("n")) for _ in range(5)]; return statistics.median(v["sumI"] / v["n"] for v in x), statistics.median(v["sumQ"] / v["n"] for v in x)
        def code(sh): return f.r(W)[0] >> sh & 0x1ff
        def put(sh, c): f.w(W, f.r(W)[0] & ~(0x1ff << sh) | (max(0, min(511, c)) << sh))
        before = mean(); log = []
        for rnd in range(2):
            for name, sh, k in (("I", 13, 0), ("Q", 2, 1)):
                c0 = code(sh); m0 = mean()[k]; put(sh, c0 + 8); m1 = mean()[k]; slope = (m1 - m0) / 8 or -1; c = c0 + 8; steps = 2
                for _ in range(6):
                    nc = max(0, min(511, round(c - m1 / slope)))
                    if nc == c: break
                    put(sh, nc); c = nc; m1 = mean()[k]; steps += 1
                best = min(((abs(mean()[k]), x) for x in (c - 1, c, c + 1) if not put(sh, x)), key=lambda t: t[0]); put(sh, best[1])   # the neighbours: the nearest code wins
                log.append(f"{name} code {c0:03x} -> {best[1]:03x} ({slope:+.2f} counts a step, {steps} captures)")
        after = [mean() for _ in range(5)]
        print(f"  start {s + 1}: before I {before[0]:+7.1f} Q {before[1]:+7.1f}; " + "; ".join(log[:2]) + "; second round: " + "; ".join(x.split(" (")[0] for x in log[2:]) + f"; after, five means: I {min(x[0] for x in after):+.1f}..{max(x[0] for x in after):+.1f}  Q {min(x[1] for x in after):+.1f}..{max(x[1] for x in after):+.1f}", flush=True)

def c6_tone(c6, ch=None):
    """The C6 as a signal source: reset (silent), or its Wi-Fi test tone at full power on a channel (ESP-IDF's public RF test calls)."""
    fw_poke.CHIP = "esp32c6"; c = fw_poke.Fw(c6)
    if ch is not None:
        for x in ("m", "x i", f"x o {ch} {os.environ.get('E248_BACKOFF', '0')}"): c.cmd(x, 20)
        time.sleep(0.3)

def force(f, g):
    """RF+0x02C: [23] set and the index in [30:24], found here to hold the gain index at a value of ours."""
    f.w(RF + 0x02c, f.r(RF + 0x02c)[0] & 0x007fffff | 1 << 23 | g << 24); time.sleep(0.01)

def part_index(port, a):
    """index C6PORT CHAN [WRITE...]: every gain index 0..127 forced in turn, four passes: tone off, on, off, on."""
    c6, ch, writes = a[0], int(a[1]), a[2:]; f = cold(port, writes); passes = []
    for k in range(4):
        c6_tone(c6, ch if k % 2 else None); row = []
        for g in range(128): force(f, g); row.append(fig(f.cmd("n")))
        passes.append(row)
    c6_tone(c6); wd = lambda m: (m["maxI"] - m["minI"]) + (m["maxQ"] - m["minQ"]); s = lambda m: f"I {m['minI']:+4d}..{m['maxI']:+4d} Q {m['minQ']:+4d}..{m['maxQ']:+4d}"
    print(f"## cold start, then our writes: {' '.join(writes) or 'none'}; gain index forced by RF+0x02C; C6 tone on channel {ch}; passes: tone off | on | off | on; ranges over 2048 words")
    still = collections.Counter(); hits = 0
    for g in range(128):
        if all(wd(p[g]) == 0 for p in passes): still[(passes[0][g]["minI"], passes[0][g]["minQ"])] += 1; continue
        hit = min(wd(passes[1][g]), wd(passes[3][g])) > max(wd(passes[0][g]), wd(passes[2][g])) + 6; hits += hit
        print(f"  {g:3d}: " + " | ".join(s(p[g]) for p in passes) + ("  <-- wider with the tone, both times" if hit else ""))
    print("## indices where no word differs from the one before, by the value they sit at (I, Q): " + ", ".join(f"{k}: {v}" for k, v in sorted(still.items(), key=lambda t: -t[1])))
    print(f"## {hits} indices are wider with the tone on in both passes")

def part_lo(port, a):
    """lo C6PORT CHAN INDEX [WRITE...]: tone on; our values in 0x63.3 (the 128 with bit 5 set: it does not hold a zero) against our coarse codes
    in 0x62.1 (bit 7 set and every second 7-bit code). A cell is the I range plus the Q range of 1024 words; a tone would widen it."""
    c6, ch, g, writes = a[0], int(a[1]), int(a[2]), a[3:]; f = cold(port, writes); force(f, g ^ 1); force(f, g); c6_tone(c6, ch); wide = 0
    base = fig(f.cmd("n 400")); b0 = (base["maxI"] - base["minI"]) + (base["maxQ"] - base["minQ"])
    print(f"## cold start, then our writes: {' '.join(writes) or 'none'}; gain index {g} forced; C6 tone on channel {ch}; before any synthesiser write the cell reads {b0}")
    print("## rows: our value of 0x63.3; 64 cells: 0x62.1 = 80, 82, .. FE; a cell under 16 is printed as a dot")
    for v in [x for x in range(256) if x & 0x20]:
        ana(f, 0x63, 3, v); row = []
        for code in range(0, 128, 2):
            ana(f, 0x62, 1, 0x80 | code); m = fig(f.cmd("n 400")); row.append((m["maxI"] - m["minI"]) + (m["maxQ"] - m["minQ"]))
        wide += sum(x >= 16 for x in row); print(f"  {v:02x}: " + " ".join("." if x < 16 else str(x) for x in row), flush=True)
    c6_tone(c6); print(f"## {wide} cells of 16 or more")

def shot(f, step=0):
    """One capture of 16380 words by command g: mean, deviation, power of a narrow signal near STEP, offset frequency from the lag correlation."""
    t = f.cmd(f"g 3ffc 0 {step:x}" if step else "g 3ffc 0").split(); n = int(t[2]); v = [int(x) for x in t[3:21]]
    mI, mQ = v[0] / n, v[1] / n; var = v[2] / n + v[3] / n - mI * mI - mQ * mQ; r1 = complex(v[10], v[11]) / n - (mI * mI + mQ * mQ)
    d = dict(mI=mI, mQ=mQ, p=10 * math.log10(var) if var > 0 else -99.0, rho=abs(r1) / var if var > 0 else 0.0, f=cmath.phase(r1) / (2 * math.pi) * 80e6 if var > 0 else 0.0,
             gain=v[7] / n, rail=v[9])
    if step:
        R = [float(x) for x in t[21:26]]; tone = R[4] / 1024 / (n // 1024 * 1024); d["tone"] = 10 * math.log10(tone) if tone > 0 else -99.0
        d["fine"] = cmath.phase(complex(R[2], R[3])) / (2 * math.pi) * 80e6 / 1024 if R[2] or R[3] else 0.0
    return d

def part_tone(port, a):
    c6, writes = a[0], a[1:]; f = cold(port, writes)
    def row(label):
        s = [shot(f) for _ in range(5)]
        print(f"  {label}: power {statistics.median(x['p'] for x in s):5.1f} dB  lag-1 correlation {statistics.median(x['rho'] for x in s):.3f}  offset {statistics.median(x['f'] for x in s) / 1e3:+9.1f} kHz "
              f"(lowest to highest {(max(x['f'] for x in s) - min(x['f'] for x in s)) / 1e3:7.1f})  mean I {statistics.median(x['mI'] for x in s):+6.1f} Q {statistics.median(x['mQ'] for x in s):+6.1f}  "
              f"gain index {statistics.median(x['gain'] for x in s):4.1f}  railed {statistics.median(x['rail'] for x in s):.0f}", flush=True)
    print(f"## cold start, then our writes: {' '.join(writes) or 'none'}; 5 captures of 16380 words per row; the tone is the C6 Wi-Fi test tone at full power")
    c6_tone(c6); row("C6 silent")
    for ch in range(1, 15): c6_tone(c6, ch); row(f"C6 tone on channel {ch:2d} ({2484 if ch == 14 else 2407 + 5 * ch} MHz)")
    c6_tone(c6); row("C6 silent")

def part_lanes(port, a):
    f = cold(port, a); print(f"## cold start, then our writes: {' '.join(a) or 'none'}; lanes with more than one value in 256 words (lane:values)")
    out = []
    for k in range(16):
        f.w(SRC, 4 * k | (4 * k + 1) << 6 | (4 * k + 2) << 12 | (4 * k + 3) << 18); f.cmd("g 100 0"); w = f.r(0x3fcd0000, 256)
        out += [f"{4 * k + b}:{len(set(x >> 8 * b & 0xff for x in w))}" for b in range(4) if len(set(x >> 8 * b & 0xff for x in w)) > 1]
    print("  " + " ".join(out))

if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    globals()["part_" + sys.argv[2]](sys.argv[1], sys.argv[3:])
