#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E246, ESP32-S3: every analog register and every front-end word, bit by bit (docs/open-phy-register-map.md, Section 5.6).
usage: e246_s3.py PORT PART [ARG...]
  host, chip in download mode straight after a reset through the UART bridge, no firmware (tools/phy_poke.py):
    classify [BLOCK...]   every register of every analog block: power-on value, bits that hold a write, registers that move alone
  fw/poke on the chip, nothing of the vendor's called (m, and the four analog power bits set by us):
    bus                   which of the two bus masters reaches which block, and the routing bits of ANA_CONFIG2
    words BASE N          memory-mapped words: bits that hold, words that move alone
    couple [BLOCK...]     each analog bit inverted alone: which other analog register, front-end word or RF word reads differently
    fecouple              each front-end word inverted (then each bit of a word that had an effect): the same observers
  fw/poke with the vendor receive test live (m, x i, x r CHAN 0; CHAN from E246_CHAN, default 14), samples by command g:
    rx                    read 0x62.12 [3:2] twice, then check one capture regardless of the readings
    live ana [BLOCK...] | live fe [OFFSET...] | live rf [OFFSET...]    each bit inverted alone against the received samples
    bits TARGET...        fe:OFFSET, rf:OFFSET or BLOCK.REG: every holding bit, the change printed whatever its size
    recheck FILE [OFFSET BIT]   the HIT lines of an earlier output again (another channel; or with one front-end bit held inverted)
    chans CH...           which bits differ between receive channels (positions only)
    states                which analog and front-end bits differ between idle, receive and a transmitted tone (positions only)
Every value written is ours. Only rx prints the read-only status field. Settings are kept in memory for restoration:
a bit test prints "inverted", not the direction, and the states part prints bit positions only."""
import sys, os, time, math, statistics
sys.path.insert(0, __file__.rsplit("/", 2)[0]); sys.path.insert(0, __file__.rsplit("/", 1)[0])
import fw_poke; fw_poke.CHIP = "esp32s3"
import e244_cal

FE, RF, BB = 0x60006000, 0x6001c000, 0x6001d000
BLOCKS = (0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x69, 0x6a, 0x6b, 0x6d)
NREG = {b: 64 if b == 0x67 else 16 for b in BLOCKS}   # as firmware command j prints them
CHAN = int(os.environ.get("E246_CHAN", "14"))
HOLD = os.environ.get("E246_HOLD", "").split()   # front-end bits held inverted through a live part: "OFFSET:BIT ..."
ERR = (TimeoutError, OSError, ValueError, IndexError)

class Rig(e244_cal.Rig):
    """fw/poke. live=False: nothing of the vendor's called, the four analog power bits set by us."""
    def __init__(self, port, live=True): self.live = live; self.port = port; self.up()
    def up(self):
        self.f = f = fw_poke.Fw(self.port); f.cmd("m")
        if self.live:
            for c in ("x i", f"x r {CHAN} 0"): f.cmd(c, 20)
            time.sleep(1.0); f.w(0x60033d90, 0x000c2040)
            for h in HOLD: x = FE + int(h.split(":")[0], 16); f.w(x, f.r(x)[0] ^ 1 << int(h.split(":")[1]))
        else: f.w(0x60008034, f.r(0x60008034)[0] | 0xd8000000)
    def ana(self, block, reg, data=None):
        if block == 0x61: c = self.f.r(0x6000e044)[0]; self.f.w(0x6000e044, c & ~(1 << 22))   # block 0x61 is selected by ANA_CONFIG bit 22, which the firmware command leaves as it finds it
        v = int(self.f.cmd(f"i {block:x} {reg:x}" + ("" if data is None else f" {data:x}")).split()[1], 16)
        if block == 0x61: self.f.w(0x6000e044, c)
        return v
    def snap(self, rf=True):
        """Every analog register, the 128 front-end words, and (rf) the first 64 words of the RF block and 16 of 0x6001d000."""
        s = {}
        for t in self.f.cmd("j").split()[1:]:
            b, h = t.split(":"); s.update({f"{b}.{r}": int(h[2 * r:2 * r + 2], 16) for r in range(len(h) // 2)})
        s.update({f"fe+{4 * i:#05x}": v for i, v in enumerate(self.f.r(FE, 0x80))})
        if rf:
            s.update({f"rf+{4 * i:#05x}": v for i, v in enumerate(self.f.r(RF, 0x40))}); s.update({f"bb+{4 * i:#05x}": v for i, v in enumerate(self.f.r(BB, 0x10))})
        return s

def bits(x): return ",".join(str(k) for k in range(32) if x >> k & 1)

# ---- host, download mode ----
def part_classify(port, a):
    import phy_poke
    c = phy_poke.Chip(port); phy_poke.cmd_pu(c, ["pll", "ckgen", "rfrx", "txrf"]); S = phy_poke.SEL
    for b in [int(x, 16) for x in a] or BLOCKS:
        n = 64; v = [c.rd(b, r, S[b]) for r in range(n)]; rep = next((p for p in (8, 16, 32) if v[:n - p] == v[p:]), None)
        print(f"## block {b:02x}: registers 0..63 read at power-on, repeat every {rep}", flush=True)
        for r in range(rep or n):
            try:
                k = -1; rd = [c.rd(b, r, S[b]) for _ in range(4)]; was = rd[0]; hold = 0
                for k in range(8):
                    c.ana(b, r, S[b], data=was ^ 1 << k); got = c.rd(b, r, S[b]); c.ana(b, r, S[b], data=was)
                    if got == was ^ 1 << k: hold |= 1 << k
                back = c.rd(b, r, S[b])
                if was or hold or len(set(rd)) > 1 or r < 16:
                    print(f"  {b:02x}.{r:<2d} power-on {was:02x}  holds {hold:02x}  " + ("moves alone: " + "/".join(f"{x:02x}" for x in sorted(set(rd))) if len(set(rd)) > 1 else "steady") + ("" if back == was else f"  reads {back:02x} after the restore"), flush=True)
            except Exception as e:
                print(f"  {b:02x}.{r:<2d} NO ANSWER after bit {k} was inverted, bits below it hold {hold:02x} ({type(e).__name__}); reconnected, power bits set again", flush=True)
                try: c.esp._port.close()
                except Exception: pass
                c.__init__(port); phy_poke.cmd_pu(c, ["pll", "ckgen", "rfrx", "txrf"])

# ---- firmware, at rest ----
def part_bus(port, a):
    rig = Rig(port, False); f = rig.f; CONF, CONF2 = 0x6000e044, 0x6000e048; c0, c20 = f.r(CONF)[0], f.r(CONF2)[0]
    sel = dict(zip(BLOCKS, (8, 11, 9, 8, 16, 17, 10, 18, 13, 12, 14)))
    def rd(cmd, b, conf2):
        f.w(CONF2, conf2); f.w(CONF, (c0 | 0x7ff << 8) & ~(1 << sel[b])); f.w(cmd, b | 1 << 8 | 0x04000000); v = f.r(cmd)[0]; f.w(CONF, c0); f.w(CONF2, c20); return v >> 16 & 0xff
    route = 0x1ff40
    print("## register 1 of each block read through each command word, routing bits of ANA_CONFIG2 (0x1ff40) all clear, then all set (ff = no answer)")
    for b in BLOCKS:
        print(f"  block {b:02x}: 0x6000e004 clear {rd(0x6000e004, b, c20 & ~route):02x} set {rd(0x6000e004, b, c20 | route):02x}   0x6000e000 clear {rd(0x6000e000, b, c20 & ~route):02x} set {rd(0x6000e000, b, c20 | route):02x}", flush=True)
    print("## ANA_CONFIG2: one bit set alone (the other routing bits clear): blocks that stop answering on 0x6000e004 / start answering on 0x6000e000")
    ref4 = {b: rd(0x6000e004, b, c20 & ~route) for b in BLOCKS}
    for k in range(32):
        v = (c20 & ~route) | 1 << k; f.w(CONF2, v); held = f.r(CONF2)[0] >> k & 1; f.w(CONF2, c20)
        lost = [b for b in BLOCKS if rd(0x6000e004, b, v) != ref4[b]]; got = [b for b in BLOCKS if rd(0x6000e000, b, v) == ref4[b] and ref4[b] != 0xff]
        if lost or got or not held: print(f"  bit {k:2d} ({'holds' if held else 'does not hold'}): leaves 0x6000e004: {' '.join(f'{b:02x}' for b in lost) or 'none'}; answers on 0x6000e000: {' '.join(f'{b:02x}' for b in got) or 'none'}", flush=True)

def part_words(port, a):
    rig = Rig(port, False); f = rig.f; base, n = int(a[0], 16), int(a[1], 0)
    a1 = f.r(base, n); time.sleep(0.2); a2 = f.r(base, n); a3 = f.r(base, n)
    print(f"## {base:08x}, {n} words, fw/poke at rest: bits that hold a write (all ones, all zeros, restored), words that move alone", flush=True)
    for i in range(n):
        x = base + 4 * i
        try:
            was = f.r(x)[0]; hi = f.w(x, 0xffffffff); lo = f.w(x, 0); f.w(x, was); live = len({a1[i], a2[i], a3[i]}) > 1
            if hi ^ lo or live or a1[i]: print(f"  +{4 * i:#05x} holds {hi ^ lo:08x}" + ("  reads ones where not held: " + f"{hi & lo:08x}" if hi & lo else "") + ("  MOVES ALONE" if live else ""), flush=True)
        except ERR as e:
            print(f"  +{4 * i:#05x} NO ANSWER ({type(e).__name__}); chip reset", flush=True); rig.up(); f = rig.f

def diff(s0, s1, skip): return {k: (s0[k], s1[k]) for k in s0 if k not in skip and s0[k] != s1[k]}

def movers(rig, n=6):
    s = [rig.snap() for _ in range(n)]; return {k for k in s[0] if len({x[k] for x in s}) > 1}

def hit(rig, write, restore, live, me):
    """Observers that read differently with our value written, three times out of three, and not in the set that moves alone."""
    seen = None
    for _ in range(3):
        b = rig.snap(); write(); d = rig.snap(); restore()
        now = {k for k in diff(b, d, live | {me})}; seen = now if seen is None else seen & now
        if not seen: return {}
    return {k: (b[k], d[k]) for k in seen}

def part_couple(port, a):
    rig = Rig(port, False); live = movers(rig)
    print("## fw/poke at rest. Observers: every analog register, 128 front-end words, 64 RF words, 16 words of 0x6001d000", flush=True)
    print("## observers that move alone (left out as effects): " + " ".join(sorted(live)), flush=True)
    for b in [int(x, 16) for x in a] or BLOCKS:
        tested = quiet = 0
        for r in range(NREG[b]):
            try: was = rig.ana(b, r)
            except ERR: rig.up(); continue
            for k in range(8):
                try:
                    if rig.ana(b, r, was ^ 1 << k) != was ^ 1 << k: rig.ana(b, r, was); continue   # the bit does not hold
                    rig.ana(b, r, was); tested += 1
                    h = hit(rig, lambda: rig.ana(b, r, was ^ 1 << k), lambda: rig.ana(b, r, was), live, f"{b:02x}.{r}")
                    if h: print(f"  {b:02x}.{r}[{k}] inverted: " + "  ".join(f"{o} changes in bits {bits(x ^ y)}" for o, (x, y) in sorted(h.items())) + "  (3 of 3)", flush=True)
                    else: quiet += 1
                except ERR as e:
                    print(f"  {b:02x}.{r}[{k}] inverted: FIRMWARE STOPS ANSWERING ({type(e).__name__}); chip reset", flush=True); rig.up()
        print(f"## block {b:02x}: {tested} bits that hold tested, {quiet} with no effect on any observer", flush=True)

def part_fecouple(port, a):
    rig = Rig(port, False); live = movers(rig); f = rig.f
    print("## fw/poke at rest: each front-end word inverted whole, then each holding bit of a word that had an effect. Observers as for couple", flush=True)
    print("## observers that move alone: " + " ".join(sorted(live)), flush=True)
    for i in range(0x80):
        x = FE + 4 * i; me = f"fe+{4 * i:#05x}"
        try:
            was = rig.f.r(x)[0]; h = hit(rig, lambda: rig.f.w(x, was ^ 0xffffffff), lambda: rig.f.w(x, was), live, me)
            if not h: continue
            print(f"  +{4 * i:#05x} inverted whole: " + "  ".join(f"{o} bits {bits(p ^ q)}" for o, (p, q) in sorted(h.items())), flush=True)
            for k in range(32):
                hb = hit(rig, lambda: rig.f.w(x, was ^ 1 << k), lambda: rig.f.w(x, was), live, me)
                if hb: print(f"    +{4 * i:#05x}[{k}] inverted: " + "  ".join(f"{o} bits {bits(p ^ q)}" for o, (p, q) in sorted(hb.items())) + "  (3 of 3)", flush=True)
        except ERR as e:
            print(f"  +{4 * i:#05x}: FIRMWARE STOPS ANSWERING ({type(e).__name__}); chip reset", flush=True); rig.up()

# ---- firmware, receiver live ----
KEYS = e244_cal.KEYS
def delta(b, m):
    """What changed, in words. dB is the change of the noise power (I and Q together)."""
    pw = lambda x: x["sI"] ** 2 + x["sQ"] ** 2
    if not m["done"]: return "NO SAMPLES (capture never finishes)"
    db = 10 * math.log10(pw(m) / pw(b)) if pw(m) > 0 and pw(b) > 0 else float("-inf")
    return (f"mean I {m['mI'] - b['mI']:+.0f} Q {m['mQ'] - b['mQ']:+.0f}  noise power {db:+.1f} dB  I/Q sd ratio {m['sI'] / max(m['sQ'], 1e-9):.2f} (before {b['sI'] / max(b['sQ'], 1e-9):.2f})  "
            f"I-Q correlation {m['corr'] - b['corr']:+.3f}  gain index {m['gain'] - b['gain']:+.0f}  lag-1 correlation {m['rho1'] - b['rho1']:+.3f}  railed {m['rail'] - b['rail']:+.0f}")

def trial(rig, sp, name, write, restore):
    """One bit: 3 shots with it inverted. Outside the baseline range -> three more rounds of (5 shots before, 5 inverted); a HIT is
    the same key outside its range in all four. Returns 'hit', 'once' or 'none'."""
    write(); m = rig.med(3); restore(); mk = set(e244_cal.mark(m, sp).split()[1:])
    if not m["done"]: mk.add("done")
    if not mk: return "none"
    b = m2 = None
    for _ in range(3):
        b = rig.med(5); write(); m2 = rig.med(5); restore()
        sp2 = {k: (b[k], b[k]) for k in KEYS}; mk &= set(e244_cal.mark(m2, sp2).split()[1:]) | ({"done"} if not m2["done"] else set())
        if not mk: return "once"
    print(f"  HIT {name} inverted: {delta(b, m2)}  [{' '.join(sorted(mk))}; 4 of 4]", flush=True); return "hit"

def sweep(rig, label, targets):
    """targets: (name, read, write) per register or word; every bit that holds is inverted alone."""
    n = dict(hit=0, once=0, none=0, stuck=0, crash=0); sp = e244_cal.spread(rig, 6); since = 0
    for name, width, rd, wr in targets:
        try:
            was = rd()
            for k in range(width):
                if since >= 64: sp = e244_cal.spread(rig, 6); since = 0
                try:
                    if wr(was ^ 1 << k) != was ^ 1 << k: wr(was); n["stuck"] += 1; continue
                    wr(was); since += 1; n[trial(rig, sp, f"{name}[{k}]", lambda: wr(was ^ 1 << k), lambda: wr(was))] += 1
                except ERR as e:
                    print(f"  HIT {name}[{k}] inverted: FIRMWARE STOPS ANSWERING ({type(e).__name__}); chip reset, receive test restarted", flush=True); n["crash"] += 1; rig.up(); sp = e244_cal.spread(rig, 6); since = 0
                    was = rd()   # after the restart the register holds what the vendor code put there again
            m = rig.med(3)
            if e244_cal.mark(m, sp) or not m["done"]:   # the receiver did not come back by itself: start again
                m = rig.med(5); sp1 = e244_cal.spread(rig, 4)
                if not m["done"] or e244_cal.mark(m, sp): print(f"  after {name}: the receiver stays changed with every bit restored; chip reset, receive test restarted", flush=True); rig.up(); sp = e244_cal.spread(rig, 6); since = 0
                else: sp = sp1
        except ERR as e:
            print(f"  {name}: NO ANSWER ({type(e).__name__}); chip reset, receive test restarted", flush=True); rig.up(); sp = e244_cal.spread(rig, 6)
    print(f"## {label}: {n['hit']} bits change the received samples (4 of 4), {n['once']} left the range once and did not repeat, {n['none']} no change, {n['crash']} stop the firmware, {n['stuck']} do not hold", flush=True)

def ana_t(rig, b, r): return (f"ana {b:02x}.{r}", 8, lambda: rig.ana(b, r), lambda v: rig.ana(b, r, v))
def word_t(rig, tag, base, o):
    def wr(v): rig.f.w(base + o, v); return rig.f.r(base + o)[0]
    return (f"{tag} +{o:#05x}", 32, lambda: rig.f.r(base + o)[0], wr)

def part_live(port, a):
    rig = Rig(port); kind, a = a[0], a[1:]
    print(f"## vendor receive test live on Wi-Fi channel {CHAN}; one bit inverted alone, restored after; 16380 samples at 80 MS/s per shot", flush=True)
    if kind == "ana":
        for b in [int(x, 16) for x in a] or BLOCKS: sweep(rig, f"block {b:02x}", [ana_t(rig, b, r) for r in range(NREG[b])])
    else:
        base, n = (FE, 0x80) if kind == "fe" else (RF, 0x100)
        offs = [int(x, 16) for x in a] or [4 * i for i in range(n)]
        for lo in range(0, len(offs), 16): sweep(rig, f"{kind} +{offs[lo]:#05x}..+{offs[min(lo + 15, len(offs) - 1)]:#05x}", [word_t(rig, kind, base, o) for o in offs[lo:lo + 16]])

def part_bits(port, a):
    """bits TARGET...: TARGET is fe:OFFSET, rf:OFFSET or BLOCK.REG. Every holding bit inverted alone, 7 shots before and 7 with it, the change printed whatever its size."""
    rig = Rig(port); print(f"## channel {CHAN}{'; front-end bits held inverted: ' + ' '.join(HOLD) if HOLD else ''}; each holding bit inverted alone: change of the medians of 7 shots (before -> inverted)", flush=True)
    for x in a:
        t = word_t(rig, x[:2], FE if x[0] == "f" else RF, int(x[3:], 16)) if ":" in x else ana_t(rig, int(x.split(".")[0], 16), int(x.split(".")[1]))
        try:
            was = t[2]()
            for k in range(t[1]):
                if t[3](was ^ 1 << k) != was ^ 1 << k: t[3](was); continue
                t[3](was); b = rig.med(7); t[3](was ^ 1 << k); m = rig.med(7); t[3](was); print(f"  {t[0]}[{k}] inverted: {delta(b, m)}", flush=True)
                if not rig.med(3)["done"]: rig.up()
        except ERR as e: print(f"  {t[0]}: NO ANSWER ({type(e).__name__}); restarted", flush=True); rig.up()

def part_recheck(port, a):
    import re
    rig = Rig(port); hold = None
    if len(a) > 2:
        x = FE + int(a[1], 16); was = rig.f.r(x)[0]; rig.f.w(x, was ^ 1 << int(a[2])); hold = f"front end +{int(a[1], 16):#05x} bit {a[2]} held inverted"
    print(f"## the hits of {os.path.basename(a[0])} again: channel {CHAN}" + (", " + hold if hold else "") + f"; baseline gain index {rig.med(5)['gain']:.0f}", flush=True)
    for l in open(a[0]):
        m = re.match(r"\s+HIT (ana|fe|rf) (\S+)\[(\d+)\] inverted: (?!FIRMWARE)", l)
        if not m: continue
        kind, where, k = m[1], m[2], int(m[3])
        if hold and kind == "fe" and int(where, 16) == int(a[1], 16) and k == int(a[2]): continue
        t = ana_t(rig, int(where.split(".")[0], 16), int(where.split(".")[1])) if kind == "ana" else word_t(rig, kind, FE if kind == "fe" else RF, int(where, 16))
        try:
            was = t[2](); b = rig.med(5); t[3](was ^ 1 << k); mm = rig.med(5); t[3](was)
            print(f"  {t[0]}[{k}] inverted: {delta(b, mm)}", flush=True)
            if not rig.med(3)["done"]: rig.up()
        except ERR as e:
            print(f"  {t[0]}[{k}] inverted: FIRMWARE STOPS ANSWERING ({type(e).__name__}); restarted", flush=True); rig.up()

def part_states(port, a):
    """Idle after the init call, receive, idle again after the stop call, and a transmitted tone, in one boot (so that what the init
    call leaves, which differs from boot to boot, cancels); six snapshots per state. Positions only."""
    ch = int(a[0]) if a else 6; snaps = {}
    f = fw_poke.Fw(port); rig = Rig.__new__(Rig); rig.f = f; rig.port = port
    for name, cmds in (("idle", ("m", "x i")), ("receive", (f"x r {ch} 0",)), ("stopped", ("x s",)), ("tone", (f"x o {ch}",))):
        for c in cmds: f.cmd(c, 20)
        time.sleep(1.0); snaps[name] = [rig.snap() for _ in range(6)]
    fw_poke.Fw(port)   # stop the tone
    keys = list(snaps["idle"][0]); mv = {n: {k: 0 for k in keys} for n in snaps}
    for n, s in snaps.items():
        for k in keys:
            for x in s[1:]: mv[n][k] |= x[k] ^ s[0][k]
    print(f"## bits that read differently between states (Wi-Fi channel {ch}); bits that move within a state are listed apart. Positions only, no values.")
    for x, y in (("idle", "receive"), ("receive", "stopped"), ("idle", "stopped"), ("stopped", "tone"), ("receive", "tone")):
        print(f"## {x} against {y}")
        for k in keys:
            d = (snaps[x][0][k] ^ snaps[y][0][k]) & ~(mv[x][k] | mv[y][k])
            if d: print(f"  {k}: bits {bits(d)}")
    for n in snaps:
        print(f"## moves by itself in {n}: " + "  ".join(f"{k}[{bits(v)}]" for k, v in mv[n].items() if v))

def part_rx(port, a):
    """The two status reads are observations, not a lock test. Only the capture engine can report completion."""
    if a or HOLD: sys.exit("usage: E246_CHAN=6 e246_s3.py PORT rx (unset E246_HOLD)")
    rig = Rig(port)
    try:
        first, second = [(rig.ana(0x62, 12) >> 2) & 3 for _ in range(2)]
        print(f"channel {CHAN}  0x62.12 [3:2] {first} {second}", flush=True)
        m = rig.shot()
        if not m["done"]: sys.exit("capture incomplete (g done=0)")
        print("capture complete  " + e244_cal.fmt(m))
    finally:
        rig.f.cmd("x s", 20)

def part_chans(port, a):
    """chans CH...: the receive test on each channel in turn in one boot (stopped in between); which bits read differently between
    channels and do not move within one. Positions only."""
    chs = [int(x) for x in a] or [1, 6, 11, 14]; f = fw_poke.Fw(port); rig = Rig.__new__(Rig); rig.f = f; rig.port = port; snaps = {}
    for c in ("m", "x i"): f.cmd(c, 20)
    for ch in chs + chs[:1]:
        f.cmd(f"x r {ch} 0", 20); time.sleep(1.0); snaps.setdefault(ch, []).extend(rig.snap() for _ in range(5)); f.cmd("x s", 20); time.sleep(0.3)
    keys = list(snaps[chs[0]][0]); mv = {k: 0 for k in keys}
    for s in snaps.values():
        for k in keys:
            for x in s[1:]: mv[k] |= x[k] ^ s[0][k]
    print(f"## receive test on channels {chs}, the first one visited twice: bits that differ between channels and never within one")
    for k in keys:
        d = 0
        for ch in chs[1:]: d |= snaps[ch][0][k] ^ snaps[chs[0]][0][k]
        if d & ~mv[k]: print(f"  {k}: bits {bits(d & ~mv[k])}; distinct readings over the {len(chs)} channels: {len({snaps[ch][0][k] & ~mv[k] for ch in chs})}")

if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    globals()["part_" + sys.argv[2]](sys.argv[1], sys.argv[3:])
