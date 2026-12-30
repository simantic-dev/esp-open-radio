#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E272, ESP32-S3: from stage 2 towards a carrier, from our own cold start only (docs/open-phy-register-map.md, Section 5.6.6.11).
Nothing here reads, keeps or compares a register of the S3 after a vendor PHY call. The vendor's library is used in two places only:
as the receiver on the second board, and in part control as a transmitter on the S3 to show that the receiver sees a carrier.
usage: e272_cold.py S3PORT C6PORT PART [ARG...]
  control                    the observing chain: the C6's count with the S3 reset, sending the vendor's tone, and after our cold start.
  sweep [REG...]             every value 00..ff of each register (BLOCK.REG, hex block, decimal register; default: all of blocks 0x61,
                             0x62, 0x63 and 0x6A) written alone on the cold start, every stage read, the register put back.
  words                      which words of the front-end page, the RF page and the page at 0x6001D000 read differently in
                             different states of the cold synthesiser (a reading we do not use yet).
  joint FILE [N]             from a sweep's raw file: the registers that moved something, written together; one value for each
                             distinct result a register gave (at most N a register, default 6); pairs, then triples around the pairs
                             that give a result neither gave alone.
What is read for each state (the stages of Table 5-35f):
  code      the code the search settles on (0x62.5) at our targets 2475, 2490 and 2462 MHz; "follows" when it falls as the target rises
  closed    the code reads one value eight times of eight at each target
  status    blocks 0x61, 0x62, 0x63 and 0x6A as the chip reports them, against the cold start (the registers that read steady there)
  words     front end +0x110 to +0x124, against the cold start (the bits that read steady there)
  carrier   the C6 (default fw/poke build) runs ESP-IDF's public receive test on Wi-Fi channel 11 (2462 MHz) for half a second and
            reports how many packets of other people's Wi-Fi it saw (esp_phy_get_rx_result). A carrier within about 10 MHz takes
            the count to a tenth or less (part control). A state is flagged under half the lowest count at rest, and then
            written and put back three times: it counts when all three are low and all three put back are not.
Every value written to the S3 is ours.
E272 ran control and sweep. The sweep's first run wrote 0x61.5 with bit [4] set; the chip stopped, and after it the synthesiser's code read
00 at every target and after every reset (docs/reference/e272-s3-dead.txt). Those values are now left out (DEAD), and the sweep ends
itself when the cold code does not come back after a stop. Parts words and joint are written and have NOT been run on a chip."""
import sys, time, json, statistics, itertools, collections
sys.path.insert(0, __file__.rsplit("/", 1)[0])
import e247_freq as e7, e248_cold as e8
from e249_tx import rdw, wrw, nm
from e269_ladder import held, cold_up, RAIL
from e270_fields import target, runs

TG = ((2, 0x80), (3, 0x00), (2, 0x11))   # ours: 2475, 2490 and 2462 MHz; the last one stays while the C6 listens on channel 11
WORD = ((0x63, 4), (0x63, 5))            # the target's own word: swept at one target
FEW = (e8.FE + 0x110, 6)
DEAD = {(0x61, 5): 0x10}                 # register: bits that must stay clear. Set once, the synthesiser did not come back with any reset (E272)
SYN = [(b, r) for b in (0x61, 0x62, 0x63, 0x6a) for r in range(e8.BLOCKS[b])]   # read as status: 0x61.3 holds the published done flags

class Meter:
    """The C6 as the receiver. A receive call that is stopped leaves its task behind and the console fails now and then: start again and repeat."""
    def __init__(self, port): self.port, self.c, self.rest = port, None, []
    def start(self):
        for _ in range(5):
            try:
                if self.c is None: self.c = e7.fw(self.port, "esp32c6"); [self.c.cmd(q, 20) for q in ("m", "x i")]
                self.c.cmd("x r 11 0", 20); self.t0 = time.time(); return
            except e8.ERR: self.c = None
        raise TimeoutError("the C6 does not start its receive test")
    def stop(self, secs=0.5):
        try:
            time.sleep(max(0, self.t0 + secs - time.time())); self.c.cmd("x s", 5); t = self.c.cmd("x g", 5).split()
            return int(t[2].split("=")[1]), int(t[4].split("=")[1]) / 10
        except e8.ERR: self.c = None; return self.look(secs)
    def look(self, secs=0.5): self.start(); return self.stop(secs)
    def low(self, n): return n < min(self.rest[-12:]) / 2

def observe(s, r0, m, x=None):
    codes = [held(s, r0)] if x in WORD else [(target(s, *t), held(s, r0))[1] for t in TG]
    m.start(); st = [e8.ana(s, *w) for w in SYN]; fe = s.r(*FEW); air = m.stop()
    return dict(code=[c for c, _ in codes], closed=all(n == 1 for _, n in codes), st=st, fe=fe, air=air)

class Cold:
    """The cold start with what it reads, taken six times: only registers and bits that read steady are compared."""
    def __init__(self, s3p, m):
        self.s3p, self.m = s3p, m; self.up(); o = [observe(self.s, self.r0, m) for _ in range(6)]; m.rest += [q["air"][0] for q in o]
        self.code = [statistics.mode(q["code"][i] for q in o) for i in range(3)]; self.st = o[0]["st"]; self.fe = o[0]["fe"]
        self.st_ok = [len({q["st"][i] for q in o}) == 1 for i in range(len(SYN))]
        self.fe_ok = [0] * FEW[1]
        for _ in range(24):   # a reading that jitters once in ten searches (0x62.7) is not steady either
            held(self.s, self.r0); self.st_ok = [ok and e8.ana(self.s, *w) == v for ok, w, v in zip(self.st_ok, SYN, self.st)]
        self.fails = collections.Counter()
        for i in range(FEW[1]):   # a bit is steady when it reads the same in all six
            self.fe_ok[i] = 0xffffffff & ~sum(1 << k for k in range(32) if len({q["fe"][i] >> k & 1 for q in o}) > 1)
    def up(self):
        """Some status registers settle on another value at each start (0x61.4): what is compared is read again after each cold start."""
        self.s, self.r0 = cold_up(self.s3p)
        if hasattr(self, "st_ok"): target(self.s, *TG[2]); held(self.s, self.r0); self.st = [e8.ana(self.s, *w) for w in SYN]; self.fe = self.s.r(*FEW)
    def sig(self, o, skip=()):
        """One state against the cold start: codes, closed, the status registers that differ, the word bits that differ, C6 count low."""
        st = tuple(f"{nm(w)} {a:02x}->{b:02x}" for w, a, b, ok in zip(SYN, self.st, o["st"], self.st_ok) if ok and a != b and w not in skip and w != (0x62, 5))
        fe = tuple(f"+{0x110 + 4 * i:#05x} [{','.join(str(k) for k in range(32) if ((a ^ b) & ok) >> k & 1)}]" for i, (a, b, ok) in enumerate(zip(self.fe, o["fe"], self.fe_ok)) if (a ^ b) & ok)
        return tuple(o["code"]), o["closed"], st, fe, self.m.low(o["air"][0])
    def text(self, o, x=None):
        c, closed, st, fe, low = self.sig(o, (x,)); t = "code " + " ".join(f"{q:02x}" for q in c)
        if len(c) == 3: t += " (follows)" if c[2] > c[0] > c[1] else " (does not follow)"
        if len(c) == 3 and all(abs(a - b) < 2 for a, b in zip(c, self.code)): t = "code as cold"
        return t + ("" if closed else "; search NOT closed") + "; status " + (", ".join(st) or "same") + "; words " + (", ".join(fe) or "same") + ("; C6 count LOW" if low else "")
    def back(self, x=None):
        """Is the chip as before, with everything put back? If not: cold start again."""
        target(self.s, *TG[2]); c = held(self.s, self.r0)[0]; st = [e8.ana(self.s, *w) for w in SYN]
        ok = abs(c - self.code[2]) < 4 and all(a == b for w, a, b, k in zip(SYN, self.st, st, self.st_ok) if k and w not in ((0x62, 5), x))
        if not ok and abs(c - self.code[2]) < 4:   # a register that fails this check eight times with the code in place is a reading, not a latch
            for w, a, b, k in zip(SYN, self.st, st, self.st_ok):
                if k and a != b and w not in ((0x62, 5), x): self.fails[w] += 1
            for i, w in enumerate(SYN):
                if self.fails[w] == 8 and self.st_ok[i]: self.st_ok[i] = False; print(f"    ({nm(w)} does not read steady with nothing written: left out of the status from here)", flush=True)
        if not ok: self.up()
        return ok

def confirm(cold, put, undo, label):
    """Rule for a carrier: low three times of three with the writes, not low three times of three without."""
    on, off = [], []
    for _ in range(3):
        put(); on.append(cold.m.look()); undo(); off.append(cold.m.look())
    hit = all(cold.m.low(n) for n, _ in on) and not any(cold.m.low(n) for n, _ in off); cold.m.rest += [n for n, _ in off]   # other people's traffic thins out at night
    print(f"    {label}: written {' '.join(str(n) for n, _ in on)}, put back {' '.join(str(n) for n, _ in off)} packets: " + ("LOW THREE TIMES OF THREE" if hit else "does not repeat"), flush=True)
    return hit

def part_control(s3p, c6p, a):
    m = Meter(c6p); row = lambda n=8: " ".join(f"{t}/{r:.0f}" for t, r in (m.look() for _ in range(n)))
    print("## C6: ESP-IDF's public receive test on Wi-Fi channel 11 (2462 MHz), half a second a reading: packets seen / their mean level, dBm")
    for rep in range(3):
        e7.fw(s3p, "esp32s3"); print(f"  round {rep + 1}, S3 reset:                                 {row()}", flush=True)
        for ch in (11, 13, 9):
            s = e7.fw(s3p, "esp32s3"); [s.cmd(q, 20) for q in ("m", "x i", f"x o {ch} 50")]; time.sleep(0.5)
            print(f"  round {rep + 1}, S3 sends the vendor's tone on channel {ch:2d}:  {row(4)}", flush=True)
        s, r0 = cold_up(s3p); target(s, *TG[2]); c = held(s, r0)[0]
        print(f"  round {rep + 1}, S3 our cold start, target 2462 MHz (code {c:02x}): {row()}", flush=True)
    e7.fw(s3p, "esp32s3")

def part_sweep(s3p, c6p, a):
    regs = [(int(x.split(".")[0], 16), int(x.split(".")[1])) for x in a] or SYN
    m = Meter(c6p); cold = Cold(s3p, m); hits = 0
    print(f"## S3: cold start; codes at 2475, 2490, 2462 MHz: {' '.join(f'{c:02x}' for c in cold.code)}; C6 at rest {min(m.rest)}..{max(m.rest)} packets in half a second; every value of {len(regs)} registers, each alone", flush=True)
    for x in regs:
        was = rdw(cold.s, x); grp = collections.defaultdict(list); stops, latch, nohold = [], [], []
        for v in range(256):
            if v & DEAD.get(x, 0): continue
            try:
                if v % 16 == 0: m.rest.append(m.look()[0])
                wrw(cold.s, x, v); rb = rdw(cold.s, x); o = observe(cold.s, v if x == (0x62, 0) else cold.r0, m, x)
                if rb != v: nohold.append(v)
                if m.low(o["air"][0]):
                    def put(): wrw(cold.s, x, v); observe(cold.s, v if x == (0x62, 0) else cold.r0, m, x)
                    def undo(): wrw(cold.s, x, was); cold.back(x)
                    if confirm(cold, put, undo, f"{nm(x)} = {v:02x}"): hits += 1; grp["CARRIER? " + cold.text(o, x)].append(v); continue
                    o["air"] = (max(m.rest), 0)
                grp[cold.text(o, x)].append(v); wrw(cold.s, x, was)
                if not cold.back(x): latch.append(v); was = rdw(cold.s, x)
            except e8.ERR:
                stops.append(v); cold.up(); was = rdw(cold.s, x)
                if abs(held(cold.s, cold.r0)[0] - cold.code[2]) >= 8: sys.exit(f"## {nm(x)} = {v:02x} stopped the chip and the cold code does not come back after a reset: the sweep ends here")
        if x in DEAD: print(f"  {nm(x)}: values with any bit of {DEAD[x]:02x} set are not written (docs/reference/e272-s3-dead.txt)")
        print(f"  {nm(x)} (cold value {was:02x}); reads back {256 - len(nohold) - len(stops)} of 256 values"
              + (f"; the chip stops answering at: {runs(stops)}" if stops else "") + (f"; not as before when put back, cold start again, after: {runs(latch)}" if latch else ""), flush=True)
        for k, vals in sorted(grp.items(), key=lambda t: -len(t[1])): print(f"    {len(vals):3d} values {runs(vals)}: {k}", flush=True)
    print(f"## {len(regs) * 256} values; {hits} with the C6's count low three times of three; C6 at rest over the run {min(m.rest)}..{max(m.rest)}"); e7.fw(s3p, "esp32s3")

STATES = [("target 2475 MHz, held", []), ("target 2512.5 MHz, held", ["T3c0"]), ("target 2462 MHz, held", ["T211"]), ("search let go", ["free"]),
          ("0x62.8 = 0f", ["62.8=0f"]), ("0x61.6 = 00", ["61.6=00"]), ("0x6A.1 [3:0] = 5", ["6a.1=75"]),
          ("baseband switch, target 2475 MHz", ["gate"]), ("baseband switch, target 2512.5 MHz", ["gate", "T3c0"]), ("baseband switch, search let go", ["gate", "free"])]
AREAS = [("fe", e8.FE, 0x80), ("rf", e8.RF, 0x100), ("bb", e8.BB, 0x40)]

def part_words(s3p, c6p, a):
    """words [WRITE,WRITE...]...: extra states, each a comma list of our writes. Each state is made from a new cold start (target 2475 MHz,
    held), read twice, in each of two cycles. A bit is listed when it reads steady in every state and differs between states the same way
    in both cycles. Txyy sets the target (0x63.3 [1:0] = x, 0x63.4 = yy), free lets the search go, gate is the baseband switch."""
    states = STATES + [(x, x.split(",")) for x in a]; cyc = []
    def make(ws):
        s, r0 = cold_up(s3p)
        for w in ws:
            if w[0] == "T": target(s, int(w[1], 16), int(w[2:], 16)); held(s, r0)
            elif w == "free": e8.ana(s, 0x62, 0, r0 & 0x7f)
            else: e8.apply(s, [w]); held(s, r0)
        time.sleep(0.05); return s
    def read(s): return {base + 4 * (o + i): v for _, base, n in AREAS for o in range(0, n, 16) for i, v in enumerate(s.r(base + 4 * o, 16))}
    for _ in range(2):
        row = []
        for label, ws in states:
            try: s = make(ws); row.append((read(s), read(s)))
            except e8.ERR: row.append(None); print(f"## {label}: the S3 stops answering", flush=True)
        cyc.append(row)
    ok = [i for i in range(len(states)) if cyc[0][i] and cyc[1][i]]
    print(f"## S3, our cold start: {sum(n for _, _, n in AREAS)} words (front-end page, RF page to +0x3FC, page 0x6001D000 to +0xFC) in {len(ok)} states, two cycles, each read twice")
    for i in ok: print(f"##   state {i}: {states[i][0]}")
    n = 0
    for w in sorted(cyc[0][ok[0]][0]):
        steady = 0xffffffff
        for c in cyc:
            for i in ok: steady &= ~(c[i][0][w] ^ c[i][1][w])
        d0 = [(cyc[0][i][0][w] ^ cyc[0][ok[0]][0][w]) & steady for i in ok]; d1 = [(cyc[1][i][0][w] ^ cyc[1][ok[0]][0][w]) & steady for i in ok]
        same = [a & b for a, b in zip(d0, d1)]
        if not any(same): continue
        n += 1; name = next(f"{t} +{w - base:#05x}" for t, base, k in AREAS if base <= w < base + 4 * k)
        print(f"  {name}: " + "; ".join(f"state {i} {cyc[0][i][0][w]:08x}" + ("" if not m else " [" + ",".join(str(k) for k in range(32) if m >> k & 1) + "]") for i, m in zip(ok, same))
              + (f"; not steady: {0xffffffff & ~steady:08x}" if steady != 0xffffffff else ""), flush=True)
    print(f"## {n} words read differently in some state than in state {ok[0]}, both cycles"); e7.fw(s3p, "esp32s3")

def parse(path):
    """A sweep's raw file: {register: [(count, first value, text)]} of the results that are not the cold start's."""
    out = {}; x = None
    for l in open(path):
        h = l.split(" (cold value")[0].strip() if " (cold value" in l else None
        if h: x = (int(h.split(".")[0], 16), int(h.split(".")[1])); out[x] = []; continue
        if x and " values " in l and ": " in l and not l.startswith("#"):
            head, text = l.strip().split(": ", 1); n, _, rest = head.split(" ", 2)
            if not text.startswith("code as cold; status same; words same"): out[x].append((int(n), int(rest.split()[0].split("-")[0], 16), text))
    return {x: sorted(v, reverse=True) for x, v in out.items() if v and x not in WORD + ((0x62, 5),)}

def part_joint(s3p, c6p, a):
    """New is: the C6's count low; a status register or a word bit that neither value moved alone; or the code at 2475 MHz further from the
    cold one than the two alone together and 2, off the ends of its range. Triples: each pair that gave something new with one value of every other register."""
    reps = {x: [v for _, v, _ in g[:int(a[1]) if len(a) > 1 else 6]] for x, g in parse(a[0]).items()}
    m = Meter(c6p); cold = Cold(s3p, m); one = {}; n = new = hits = 0; found = []
    def state(vals):
        """Write the values, read everything, put back. Returns the signature, or None when the chip stops."""
        try:
            was = {x: rdw(cold.s, x) for x in vals}
            for x, v in vals.items(): wrw(cold.s, x, v)
            o = observe(cold.s, vals.get((0x62, 0), cold.r0), m); sg = cold.sig(o, tuple(vals))
            if sg[4]:
                def put(): [wrw(cold.s, x, v) for x, v in vals.items()]; observe(cold.s, vals.get((0x62, 0), cold.r0), m)
                def undo(): [wrw(cold.s, x, v) for x, v in was.items()]; cold.back()
                if not confirm(cold, put, undo, ", ".join(f"{nm(x)} = {v:02x}" for x, v in vals.items())): sg = sg[:4] + (False,)
            for x, v in was.items(): wrw(cold.s, x, v)
            cold.back(); return sg
        except e8.ERR: cold.up(); return None
    def show(sg): return ("code " + " ".join(f"{q:02x}" for q in sg[0]) + (" (follows)" if sg[0][2] > sg[0][0] > sg[0][1] else " (does not follow)") + ("" if sg[1] else "; search NOT closed")
                          + "; status " + (", ".join(sg[2]) or "same") + "; words " + (", ".join(sg[3]) or "same") + ("; C6 COUNT LOW THREE TIMES OF THREE" if sg[4] else ""))
    def is_new(sg, parts):
        if sg is None or any(p is None for p in parts): return False
        far = lambda q: abs(q[0][0] - cold.code[0])
        return (sg[4] or bool(set(sg[2]) - set().union(*(p[2] for p in parts))) or bool(set(sg[3]) - set().union(*(p[3] for p in parts)))
                or sg[0][0] not in RAIL and far(sg) > sum(far(p) for p in parts) + 2)
    print(f"## S3: cold start, codes {' '.join(f'{c:02x}' for c in cold.code)}; {len(reps)} registers gave a result other than the cold start's in {a[0].rsplit('/', 1)[-1]}; values taken: "
          + "; ".join(f"{nm(x)}: {' '.join(f'{v:02x}' for v in vs)}" for x, vs in reps.items()), flush=True)
    for x, vs in reps.items():
        for v in vs: one[x, v] = state({x: v})
    low = min((sg[0][0], k) for k, sg in one.items() if sg and sg[0][2] > sg[0][0] > sg[0][1])
    for (x, vx), (y, vy) in itertools.combinations(one, 2):
        if x == y: continue
        sg = state({x: vx, y: vy}); n += 1
        if sg and sg[0][2] > sg[0][0] > sg[0][1]: low = min(low, (sg[0][0], (x, vx, y, vy)))
        if is_new(sg, [one[x, vx], one[y, vy]]):
            new += 1; hits += sg[4]; found.append(({x: vx, y: vy}, sg)); print(f"  {nm(x)} = {vx:02x}, {nm(y)} = {vy:02x}: {show(sg)}", flush=True)
    print(f"## {n} pairs of values, {new} give something neither value gave alone, {hits} with the C6's count low; lowest code at 2475 MHz that follows the target: {low[0]:02x}", flush=True)
    n3 = new3 = 0
    for vals, psg in found[:int(a[2]) if len(a) > 2 else 40]:
        for (z, vz), zsg in one.items():
            if z in vals: continue
            sg = state({**vals, z: vz}); n3 += 1
            if is_new(sg, [psg, zsg]): new3 += 1; hits += sg[4]; print(f"  {', '.join(f'{nm(x)} = {v:02x}' for x, v in vals.items())}, {nm(z)} = {vz:02x}: {show(sg)}", flush=True)
    print(f"## {n3} triples around the {min(len(found), int(a[2]) if len(a) > 2 else 40)} first pairs, {new3} give something the pair and the third value did not; C6 count low three times of three: {hits}"); e7.fw(s3p, "esp32s3")

if __name__ == "__main__":
    if len(sys.argv) < 4: sys.exit(__doc__)
    globals()["part_" + sys.argv[3]](sys.argv[1], sys.argv[2], sys.argv[4:])
