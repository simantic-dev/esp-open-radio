#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E244, ESP32-S3: what the registers that hold calibration results do to the received samples (docs/open-phy-calibration.md,
calibrations 2 to 4). fw/poke with the vendor receive test live on Wi-Fi channel 6; the instrument is the capture engine of
E225 through the firmware command g (statistics computed on the chip over 16380 words at 80 MS/s).
usage: e244_cal.py PORT PART...    parts: base | ana | fe | fefield OFFSET LO HI | port | raw
Every value written is ours. What a register held before (left by the vendor init) is kept in memory to restore it and is not
printed; a bit test prints "inverted", not the direction."""
import sys, os, time, statistics, cmath, math
sys.path.insert(0, __file__.rsplit("/", 2)[0])
import fw_poke; fw_poke.CHIP = "esp32s3"   # fw_poke has no S3 table; only its banner check needs the name
from fw_poke import Fw

FE, CONF, CMD, SEL = 0x60006000, 0x6000e044, 0x6000e004, {0x6b: 12, 0x67: 10}   # analog bus as tools/phy_poke.py (E178)
CHAN = int(os.environ.get("E244_CHAN", "6"))   # Wi-Fi channel of the vendor receive test
KEYS = ("mI", "mQ", "sI", "sQ", "corr", "gain", "rho1", "ph1", "rho4", "rail")

class Rig:
    def __init__(self, port): self.port = port; self.up()
    def up(self):
        self.f = Fw(self.port); f = self.f
        for c in ("m", "x i", f"x r {CHAN} 0"): f.cmd(c, 20)
        time.sleep(1.0); f.w(0x60033d90, 0x000c2040)
    def shot(self):
        t = self.f.cmd("g 3ffc 0").split(); done, n = int(t[1]), int(t[2]); v = [int(x) for x in t[3:]]
        sI, sQ, sII, sQQ, sIQ, gmin, gmax, gsum, top, rail = v[:10]; r = v[10:]
        mI, mQ = sI / n, sQ / n; vI, vQ = sII / n - mI * mI, sQQ / n - mQ * mQ; var = vI + vQ
        rho = [(complex(r[2 * k], r[2 * k + 1]) / n - (mI * mI + mQ * mQ)) / var if var > 0 else 0 for k in range(4)]
        return dict(done=done, mI=mI, mQ=mQ, sI=math.sqrt(max(vI, 0)), sQ=math.sqrt(max(vQ, 0)), corr=(sIQ / n - mI * mQ) / math.sqrt(vI * vQ) if vI > 0 and vQ > 0 else 0,
                    gain=gsum / n, gmin=gmin, gmax=gmax, flag=top, rail=rail, rho1=abs(rho[0]), ph1=math.degrees(cmath.phase(rho[0])) if rho[0] else 0, rho4=rho[2].real if rho[2] else 0)
    def med(self, n=5):
        """Median of n shots per key. Shots that caught a burst on the channel (flag bits set, or a level far above the rest) pull the mean, not the median."""
        s = [self.shot() for _ in range(n)]
        m = {k: statistics.median(x[k] for x in s) for k in KEYS}; m["gmin"] = min(x["gmin"] for x in s); m["gmax"] = max(x["gmax"] for x in s); m["done"] = min(x["done"] for x in s)
        return m
    def ana(self, block, reg, data=None):
        f = self.f; conf = f.r(CONF)[0]; f.w(CONF, (conf | 0x7ff << 8) & ~(1 << SEL[block]))
        f.w(CMD, block | reg << 8 | (data or 0) << 16 | (0x04000000 if data is None else 0x01000000))
        for _ in range(20):
            v = f.r(CMD)[0]
            if not v & 1 << 25: break
        f.w(CONF, conf); return v >> 16 & 0xff

def fmt(m): return (f"I {m['mI']:+7.1f} sd {m['sI']:6.1f}  Q {m['mQ']:+7.1f} sd {m['sQ']:6.1f}  corr {m['corr']:+.3f}  gain {m['gain']:5.1f} ({m['gmin']}..{m['gmax']})  "
                    f"rho1 {m['rho1']:.3f} at {m['ph1']:+6.1f} deg  rho4 {m['rho4']:+.3f}  railed {m['rail']:.0f}" + ("" if m["done"] else "  NOT DONE"))

def spread(rig, n=12):
    b = [rig.med(3) for _ in range(n)]
    return {k: (min(x[k] for x in b), max(x[k] for x in b)) for k in KEYS}

def mark(m, sp):
    """The keys that left the baseline range by more than the range itself (at least a small floor)."""
    floor = dict(mI=3, mQ=3, sI=3, sQ=3, corr=0.05, gain=2, rho1=0.03, ph1=8, rho4=0.05, rail=20); out = []
    for k in KEYS:
        lo, hi = sp[k]; w = max(hi - lo, floor[k])
        if m[k] < lo - w or m[k] > hi + w: out.append(k)
    return ("  <-- " + " ".join(out)) if out else ""

def trial(rig, sp, label, write, restore):
    """write() our value, median of 5 shots, restore(). A chip that stops answering is reset and the receive test started again."""
    try:
        write(); m = rig.med(); restore(); print(f"  {label}: {fmt(m)}{mark(m, sp)}", flush=True)
    except (TimeoutError, OSError, ValueError, IndexError) as e:
        print(f"  {label}: NO ANSWER ({type(e).__name__}); chip reset, receive test restarted", flush=True); rig.up()

def part_base(rig, a):
    print("## baseline: 12 medians of 3 shots, nothing written", flush=True)
    for _ in range(12): print("  " + fmt(rig.med(3)), flush=True)

def part_ana(rig, a):
    sp = spread(rig); print("## baseline range of the medians: " + "  ".join(f"{k} {lo:.3g}..{hi:.3g}" for k, (lo, hi) in sp.items()), flush=True)
    regs = ((0x6b, 1), (0x6b, 2), (0x67, 28), (0x67, 29), (0x67, 30), (0x67, 31))
    if a and "." in a[0]: regs = ((int(a[0].split(".")[0], 16), int(a[0].split(".")[1])),); a = a[1:]   # ana BLOCK.REG VALUE...: one register, these values, no bit tests
    else: a = []
    for block, reg in regs:
        was = rig.ana(block, reg); print(f"## analog {block:02x}.{reg} (was: not recorded), each value written, 5 shots, restored", flush=True)
        vals = [int(x, 16) for x in a] or list(range(0, 256, 16)) + [0xff]
        rig.ana(block, reg, 0x5a); held = rig.ana(block, reg) == 0x5a; rig.ana(block, reg, 0xa5); held &= rig.ana(block, reg) == 0xa5; rig.ana(block, reg, was)
        print(f"  5a and a5 written and read back: {'both held' if held else 'DID NOT HOLD'}", flush=True)
        for v in vals:
            trial(rig, sp, f"{block:02x}.{reg} = {v:02x}", lambda: rig.ana(block, reg, v), lambda: rig.ana(block, reg, was))
        print("  restored: " + fmt(m := rig.med()) + mark(m, sp), flush=True)
    for block, reg, bit in ((0x6b, 9, 7), (0x67, 0, 6)) if len(regs) > 1 else ():
        was = rig.ana(block, reg); print(f"## analog {block:02x}.{reg} bit {bit} (rest of the register as it was, not recorded)", flush=True)
        for b in (0, 1):
            trial(rig, sp, f"{block:02x}.{reg}[{bit}] = {b}", lambda: rig.ana(block, reg, was & ~(1 << bit) | b << bit), lambda: rig.ana(block, reg, was))
        print("  restored: " + fmt(m := rig.med()) + mark(m, sp), flush=True)

def part_fe(rig, a):
    """Each front-end word: all zeros, all ones, then each bit inverted alone. Only trials that leave the baseline range are printed, with a count of the rest."""
    sp = spread(rig); print("## baseline range of the medians: " + "  ".join(f"{k} {lo:.3g}..{hi:.3g}" for k, (lo, hi) in sp.items()), flush=True)
    offs = [int(x, 16) for x in a] or list(range(0x014, 0x024, 4)) + list(range(0x024, 0x034, 4)) + list(range(0x180, 0x1c0, 4))
    for o in offs:
        f = rig.f; x = FE + o; was = f.r(x)[0]; f.w(x, 0xffffffff); hi = f.r(x)[0]; f.w(x, 0); lo = f.r(x)[0]; f.w(x, was); quiet = once = 0
        print(f"## front end +{o:#05x} (was: not recorded), writable bits {hi ^ lo:08x}", flush=True)
        for label, val in [("= 00000000", 0), ("= ffffffff", 0xffffffff)] + [(f"bit {k} inverted", was ^ 1 << k) for k in range(32) if (hi ^ lo) >> k & 1]:
            try:
                rig.f.w(x, val); m = rig.med(3); rig.f.w(x, was); mk = mark(m, sp)
                for _ in range(3 if mk else 0):   # the channel is not empty: a trial counts only if the same key leaves the range three more times
                    rig.f.w(x, val); m2 = rig.med(5); rig.f.w(x, was); mk2 = mark(m2, sp); mk = "  <-- " + " ".join(k for k in mk.split()[1:] if k in mk2.split()) if mk2 else ""
                    if len(mk.split()) < 2: mk = ""; once += 1; break
                    m = m2
                if mk: print(f"  +{o:#05x} {label}: {fmt(m)}{mk}  (4 of 4)", flush=True)
                else: quiet += 1
            except (TimeoutError, OSError, ValueError, IndexError) as e:
                print(f"  +{o:#05x} {label}: NO ANSWER ({type(e).__name__}); chip reset, receive test restarted", flush=True); rig.up(); was = rig.f.r(x)[0]
        m = rig.med(); print(f"  {quiet} trials inside the baseline range, {once} of them after a first shot outside it that did not repeat; restored: " + fmt(m) + mark(m, sp), flush=True)

def part_bits(rig, a):
    """bits OFFSET...: every writable bit of a front-end word inverted alone, and what moved against a baseline taken just before it
    (the DC level wanders by a few counts between shots, so each bit has its own baseline). 7 shots each way."""
    for o in (int(x, 16) for x in a):
        f = rig.f; x = FE + o; was = f.r(x)[0]; f.w(x, 0xffffffff); hi = f.r(x)[0]; f.w(x, 0); lo = f.r(x)[0]; f.w(x, was)
        print(f"## front end +{o:#05x} (was: not recorded), writable bits {hi ^ lo:08x}: change of the medians with one bit inverted", flush=True)
        for k in (k for k in range(32) if (hi ^ lo) >> k & 1):
            try:
                b = rig.med(7); f.w(x, was ^ 1 << k); m = rig.med(7); f.w(x, was)
                print(f"  bit {k:2d}: I {m['mI'] - b['mI']:+7.1f}  Q {m['mQ'] - b['mQ']:+7.1f}  sd I {m['sI']:5.1f} Q {m['sQ']:5.1f} (before {b['sI']:.1f} {b['sQ']:.1f})  corr {m['corr']:+.3f} ({b['corr']:+.3f})  gain {m['gain']:.1f} ({b['gain']:.1f})  rho1 {m['rho1']:.3f} at {m['ph1']:+.1f} deg", flush=True)
            except (TimeoutError, OSError, ValueError, IndexError) as e:
                print(f"  bit {k:2d}: NO ANSWER ({type(e).__name__}); chip reset, receive test restarted", flush=True); rig.up(); was = rig.f.r(x)[0]

def part_fefield(rig, a):
    """fefield OFFSET LO HI [STEP]: bits HI..LO of one front-end word stepped through our own values, the other bits as they were."""
    o, lo, hi = int(a[0], 16), int(a[1]), int(a[2]); n = 1 << (hi - lo + 1); step = int(a[3]) if len(a) > 3 else max(1, n // 16)
    sp = spread(rig, 6); x = FE + o; was = rig.f.r(x)[0]; print(f"## front end +{o:#05x} bits [{hi}:{lo}] stepped, other bits as they were (not recorded)", flush=True)
    for v in list(range(0, n, step)) + [n - 1]:
        trial(rig, sp, f"+{o:#05x}[{hi}:{lo}] = {v:#x}", lambda: rig.f.w(x, was & ~((n - 1) << lo) | v << lo), lambda: rig.f.w(x, was))
    print("  restored: " + fmt(m := rig.med()) + mark(m, sp), flush=True)

def part_raw(rig, a):
    """raw: one capture read off the chip, power per 2 MHz bin (dB relative to the strongest bin), mean removed. Pure Python DFT of 2048 words."""
    rig.f.cmd("g 3ffc 0"); w = []
    for i in range(2): w += rig.f.r(0x3fcd0000 + 0x1000 * i, 0x400)
    sx = lambda v: (v & 0x3ff) - 1024 if v & 0x200 else v & 0x3ff
    z = [complex(sx(v), sx(v >> 10)) for v in w]; mz = sum(z) / len(z); z = [c - mz for c in z]; n = len(z)
    bins = {}
    for k in range(n):
        fq = (k if k < n // 2 else k - n) * 80 / n; p = abs(sum(z[i] * cmath.exp(-2j * math.pi * k * i / n) for i in range(n))) ** 2
        b = math.floor(fq / 2) * 2; bins[b] = bins.get(b, 0) + p
    top = max(bins.values()); print("## spectrum of one capture, 2 MHz bins, dB below the strongest: " + " ".join(f"{b:+d}:{10 * math.log10(p / top):.0f}" for b, p in sorted(bins.items())), flush=True)

def part_port(rig, a):
    """The front-end port of E208 with the receiver live: +0x104 each bit inverted, +0x110 read, samples watched."""
    part_fe(rig, ["104", "110", "0c8", "0cc", "040", "07c"])

if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    rig = Rig(sys.argv[1]); parts = sys.argv[2:]; i = 0
    while i < len(parts):
        j = next((k for k in range(i + 1, len(parts)) if "part_" + parts[k] in globals()), len(parts))
        globals()["part_" + parts[i]](rig, parts[i + 1:j]); i = j
