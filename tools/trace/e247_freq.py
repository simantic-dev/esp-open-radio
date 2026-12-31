#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E247: frequencies for the synthesiser registers of the ESP32-S3 and the ESP32-C6, with two boards on one desk.
One board sends a tone by ESP-IDF's public RF test call; the S3 receives it with the vendor receive test and its capture
engine (firmware command g). The tone's offset from the S3's own carrier comes from the lag correlations g prints.
usage: e247_freq.py S3PORT C6PORT PART [ARG...]
  method [CHAN...]                      the instrument's check: the tone on the channels around the S3's must read 5 MHz apart
  level [BACKOFF...]                    the tone at a row of backoff values: what one step of the S3's gain index is worth
  bits s3|c6 BLOCK[.REG]...             each bit of the board's analog registers inverted alone against the carrier
  map s3|c6 BLOCK.REG START STOP STEP [BLOCK.REG=VALUE | BLOCK.REG^BIT ...]    our own codes in one register
  abs s3|c6 BLOCK.REG=VALUE...          the board on seven channels with our values: where its carrier is, absolute
  txs3 TARGET...                        the S3 sending packets, the C6 reporting their level: S3 bits against transmit level
Environment: E247_CHAN (S3 channel, default 6), E247_TONE_CHAN (default one below), E247_BACKOFF (hex, default 50), E247_SCAN=0.
Both boards run fw/poke; the vendor PHY library is started by ESP-IDF's public RF test calls (x i, x r, x o, x t).
Every value written is ours. What a register held while vendor code ran is kept in memory to restore it and never printed."""
import sys, os, re, time, math, cmath, statistics
sys.path.insert(0, __file__.rsplit("/", 2)[0])
import fw_poke

FS = 80e6   # sample rate of the capture engine at divider 0 (E225)
CH = int(os.environ.get("E247_CHAN", "6"))        # Wi-Fi channel of the S3 receive test: 2412 + 5 (CH - 1) MHz
ERR = (TimeoutError, OSError, ValueError, IndexError)

def fw(port, chip):
    fw_poke.CHIP = chip; return fw_poke.Fw(port)

def shot(f):
    """Three captures. The first gives a rough offset frequency from the lag correlations (off by tens of kHz when the samples
    clip: the harmonics pull it). The second and third are turned back by the frequency known so far on the chip and summed over segments of 64 and
    1024 samples; the phase from one segment to the next gives what is left, and harmonics fall outside the sums.
    Returns the offset (Hz), how much of the power is one narrow signal (rho), the power of the samples with the mean taken
    out and the power of the narrow signal (dB re 1 LSB^2), the mean gain index."""
    t = f.cmd("g 3ffc 0").split(); n = int(t[2]); v = [int(x) for x in t[3:]]; mI, mQ = v[0] / n, v[1] / n
    var = v[2] / n + v[3] / n - mI * mI - mQ * mQ; r = v[10:]
    rho = [(complex(r[2 * k], r[2 * k + 1]) / n - (mI * mI + mQ * mQ)) / var for k in range(4)] if var > 0 else [0j] * 4
    fq = cmath.phase(rho[0]) / (2 * math.pi) * FS if rho[0] else 0.0
    for k in (1, 2, 3):   # each longer lag refines the estimate of the shorter one: the phase is unwrapped to the turn nearest to it
        lag = 1 << k; turns = round(fq * lag / FS - cmath.phase(rho[k]) / (2 * math.pi)) if rho[k] else 0
        fq = (cmath.phase(rho[k]) / (2 * math.pi) + turns) * FS / lag
    for _ in range(2):   # the second pass starts within a kHz, so its sums hold the whole tone and give its level
        step = round(fq / FS * 2 ** 32) & 0xffffffff or 1; fq = (step if step < 2 ** 31 else step - 2 ** 32) / 2 ** 32 * FS
        t = f.cmd(f"g 3ffc 0 {step:x}").split(); n = int(t[2]); v = [int(x) for x in t[3:]]; R = [float(x) for x in t[21:26]]
        c = cmath.phase(complex(R[0], R[1])) / (2 * math.pi) * FS / 64 if R[0] or R[1] else 0.0
        turns = round(c * 1024 / FS - cmath.phase(complex(R[2], R[3])) / (2 * math.pi)) if R[2] or R[3] else 0
        fine = (cmath.phase(complex(R[2], R[3])) / (2 * math.pi) + turns) * FS / 1024 if R[2] or R[3] else 0.0
        fq += fine
    fine = 0.0; tone = R[4] / 1024 / (n // 1024 * 1024)   # mean square of the narrow signal
    return dict(f=fq + fine, rho=abs(rho[0]), rho8=abs(rho[3]), p=10 * math.log10(var) if var > 0 else -99, tone=10 * math.log10(tone) if tone > 0 else -99,
                gain=v[7] / n, rail=v[9], done=int(t[1]))

def med(f, n=5):
    s = [shot(f) for _ in range(n)]; m = {k: statistics.median(x[k] for x in s) for k in s[0]}
    m["fspread"] = max(x["f"] for x in s) - min(x["f"] for x in s); return m

def fmt(m): return f"offset {m['f'] / 1e3:+9.1f} kHz (spread {m['fspread'] / 1e3:6.1f})  rho1 {m['rho']:.3f}  tone {m['tone']:5.1f} dB  power {m['p']:5.1f} dB  gain {m['gain']:5.1f}  railed {m['rail']:.0f}"

def s3_rx(port, ch=None):
    f = fw(port, "esp32s3")
    for c in ("m", "x i", f"x r {CH if ch is None else ch} 0"): f.cmd(c, 20)
    time.sleep(1.0); f.w(0x60033d90, 0x000c2040); return f   # the capture engine's source select, as E244

def part_method(s3p, c6p, a):
    """The method: noise alone, then the C6 Wi-Fi test tone on the channels around the S3's, then the C6 reset; 10 captures each."""
    s = s3_rx(s3p); c = fw(c6p, "esp32c6")
    print(f"## S3 receive test on Wi-Fi channel {CH} ({mhz(CH)} MHz); C6 Wi-Fi test tone (x o CHAN {BACKOFF}); 10 captures of 16380 samples at 80 MS/s each; offset = S3 carrier - C6 tone")
    def ten(label):
        x = [shot(s) for _ in range(10)]; fs_ = [y["f"] for y in x]
        print(f"  {label}: offset median {statistics.median(fs_) / 1e3:+10.2f} kHz, min {min(fs_) / 1e3:+10.2f}, max {max(fs_) / 1e3:+10.2f}; rho1 {statistics.median(y['rho'] for y in x):.3f}; "
              f"tone {statistics.median(y['tone'] for y in x):5.1f} dB; power {statistics.median(y['p'] for y in x):5.1f} dB; gain index {statistics.median(y['gain'] for y in x):.1f}; railed {statistics.median(y['rail'] for y in x):.0f}", flush=True)
    ten("no tone (C6 idle)")
    for c_ in ("m", "x i"): c.cmd(c_, 20)
    for ch in [int(x) for x in a] or (CH - 2, CH - 1, CH, CH + 1, CH + 2, CH - 1):
        c.cmd(f"x o {ch} {BACKOFF}", 20); time.sleep(0.5); ten(f"C6 tone on channel {ch} ({mhz(ch)} MHz, expected {mhz(CH) - mhz(ch):+d} MHz)")
    fw(c6p, "esp32c6"); ten("no tone (C6 reset)")

BACKOFF = os.environ.get("E247_BACKOFF", "50")   # of the C6 Wi-Fi test tone, in the call's own units (hex)
TCH = int(os.environ.get("E247_TONE_CHAN", str(CH - 1)))   # C6 tone: Wi-Fi test tone one channel (5 MHz) below the S3's
def mhz(ch): return 2484 if ch == 14 else 2407 + 5 * ch

class Rig:
    """S3 receiving, C6 sending the tone. dut is the board whose analog registers are written: "s3" or "c6"."""
    def __init__(self, s3p, c6p, dut): self.s3p, self.c6p, self.dut = s3p, c6p, dut; self.up()
    def up(self):
        self.s = s3_rx(self.s3p); self.c = fw(self.c6p, "esp32c6")
        for c in ("m", "x i", f"x o {TCH} {BACKOFF}"): self.c.cmd(c, 20)
        time.sleep(0.5); self.d = self.s if self.dut == "s3" else self.c
    def ana(self, b, r, v=None):
        self.d.s.write((f"i {b:x} {r:x}" + ("" if v is None else f" {v:x}") + "\n").encode()); end = time.time() + 5
        while time.time() < end:   # the vendor library's log lines start with "I (" too
            m = re.fullmatch(r"I ([0-9a-f]{2})", self.d.s.readline().decode(errors="replace").strip())
            if m: return int(m.group(1), 16)
        raise TimeoutError("no reply to i")
    def scan(self):
        """Where the written board's carrier is, when it left the passband: the other board goes through Wi-Fi channels 1 to 14
        (the C6 its tone, or the S3 its receive channel). Returns the carrier's distance in MHz from where it is unwritten, or None.
        The test calls put their own values back in the registers of the board they retune, so that board is not the written one."""
        seen = []
        for ch in range(1, 15):
            if self.dut == "s3": self.c.cmd(f"x o {ch} {BACKOFF}", 20); time.sleep(0.3)
            else: self.s.cmd("x s", 20); self.s.cmd(f"x r {ch} 0", 20); time.sleep(0.5); self.s.w(0x60033d90, 0x000c2040)
            m = med(self.s, 3)
            if m["rho"] > 0.8 and m["gain"] < 70 and m["fspread"] < 50e3 and abs(m["f"]) > 5e3:   # at zero offset it is the receiver's own DC
                # offset = S3 carrier - C6 tone. S3 written: its carrier = this tone channel + offset, against mhz(CH). C6 written: its tone = this receive channel - offset, against mhz(TCH).
                seen.append((mhz(ch) + m["f"] / 1e6 - mhz(CH)) if self.dut == "s3" else (mhz(ch) - m["f"] / 1e6 - mhz(TCH)))
        if self.dut == "s3": self.c.cmd(f"x o {TCH} {BACKOFF}", 20); time.sleep(0.3)
        else: self.s.cmd("x s", 20); self.s.cmd(f"x r {CH} 0", 20); time.sleep(0.5); self.s.w(0x60033d90, 0x000c2040)
        return seen if len(seen) > 1 and max(seen) - min(seen) < 0.2 else []   # a steady carrier is seen from two channels or more, and they agree within 200 kHz

def nreg(dut, b): return 16 if dut == "s3" else 32

def part_bits(s3p, c6p, a):
    """bits s3|c6 BLOCK[.REG]...: each bit of each register of the board's block inverted alone with the tone on: how far the tone's
    offset moves (first capture after the write, then the median of 5), the change of level and of the S3's gain index, and the
    same after the restore. A tone that leaves the passband is looked for on the other channels. Shifts are printed without sign."""
    rig = Rig(s3p, c6p, a[0]); base = med(rig.s, 9); x0 = statistics.median(rig.scan())   # where the unwritten carrier is, as the scan sees it
    print(f"## {a[0]} written; S3 receive on Wi-Fi channel {CH}, C6 Wi-Fi test tone on channel {TCH}, backoff {BACKOFF}; baseline {fmt(base)}; a shift under 1 kHz is not marked", flush=True)
    for t in a[1:]:
        b = int(t.split(".")[0], 16)
        for r in ([int(t.split(".")[1])] if "." in t else range(nreg(a[0], b))):
            try: was = rig.ana(b, r)
            except ERR: rig.up(); continue
            for k in range(8):
                try:
                    b0 = med(rig.s, 3)
                    if lost(b0, base): print(f"  {b:02x}.{r}[{k}]: no tone before the write; boards restarted", flush=True); rig.up(); b0 = med(rig.s, 3)
                    got = rig.ana(b, r, was ^ 1 << k); first = shot(rig.s); m = med(rig.s, 5); held = rig.ana(b, r); far = ""
                    if lost(m, b0) and SCAN:   # E247_SCAN=0: a second pass that only asks whether each row repeats (E248)
                        sc = rig.scan(); far = "; on the other channels: " + (f"carrier {abs(statistics.median(sc) - x0):.3f} MHz from where it was (seen on {len(sc)} channels, which agree within {(max(sc) - min(sc)) * 1e3:.1f} kHz)" if sc else "not found within 2400 to 2496 MHz")
                    rig.ana(b, r, was); time.sleep(0.05); back = med(rig.s, 3)
                    def d(x): return "tone lost" if lost(x, b0) else f"{abs(x['f'] - b0['f']) / 1e3:8.1f} kHz"
                    quiet = not lost(m, b0) and abs(m["f"] - b0["f"]) < 1e3 and abs(m["gain"] - b0["gain"]) < 2 and abs(m["tone"] - b0["tone"]) < 2
                    if got != was ^ 1 << k and held != was ^ 1 << k and quiet: continue   # does not hold, does nothing
                    print(f"  {b:02x}.{r}[{k}] inverted{'' if got == was ^ 1 << k else ' (does not read back)'}: shift first {d(first)}, settled {d(m)} (spread {m['fspread'] / 1e3:5.1f}), tone level {m['tone'] - b0['tone']:+5.1f} dB, "
                          f"gain index {m['gain'] - b0['gain']:+5.1f}{far}; after restore {d(back)}{'' if quiet else '  <--'}", flush=True)
                    if lost(back, b0) or abs(back["f"] - b0["f"]) > 3e3: print("    does not return with the bit restored; boards restarted", flush=True); rig.up()
                except ERR as e:
                    print(f"  {b:02x}.{r}[{k}] inverted: FIRMWARE STOPS ANSWERING ({type(e).__name__}); boards restarted", flush=True); rig.up()
    fw(c6p, "esp32c6")   # a reset stops the tone

SCAN = os.environ.get("E247_SCAN", "1") == "1"   # a tone that left the passband is looked for on the other channels
def lost(m, b0): return not (m["rho"] > 0.8 and m["gain"] < 70 and m["p"] > b0["p"] - 12)

def part_map(s3p, c6p, a):
    """map s3|c6 BLOCK.REG START STOP STEP [BLOCK.REG=VALUE | BLOCK.REG^BIT ...]: our own codes written to one register (others held at our own
    values if given), the tone's offset at each: S3 carrier minus C6 tone, kHz. Everything restored at the end.
    In a scan the distance is that of the written board's carrier from its channel's nominal centre, in the other board's crystal."""
    rig = Rig(s3p, c6p, a[0]); b, r = int(a[1].split(".")[0], 16), int(a[1].split(".")[1]); b0 = med(rig.s, 9)
    held = [(int(x.split("=")[0].split(".")[0], 16), int(x.split("=")[0].split(".")[1]), int(x.split("=")[1], 16)) for x in a[5:] if "=" in x]
    flip = [(int(x.split("^")[0].split(".")[0], 16), int(x.split("^")[0].split(".")[1]), int(x.split("^")[1])) for x in a[5:] if "^" in x]   # BLOCK.REG^BIT: that bit held inverted
    was = [(hb, hr, rig.ana(hb, hr)) for hb, hr, _ in held + flip] + [(b, r, rig.ana(b, r))]
    for hb, hr, hv in held: rig.ana(hb, hr, hv)
    for hb, hr, k in flip: rig.ana(hb, hr, rig.ana(hb, hr) ^ 1 << k)
    print(f"## {a[0]} register {a[1]} written with our codes; held at our values: {' '.join(a[5:]) or 'nothing'}; S3 receive on Wi-Fi channel {CH}, C6 Wi-Fi test tone on channel {TCH}, backoff {BACKOFF}", flush=True)
    for v in range(int(a[2], 16), int(a[3], 16) + 1, int(a[4], 16)):
        rig.ana(b, r, v); time.sleep(0.02); m = med(rig.s, 5)
        if lost(m, b0) and SCAN:
            sc = rig.scan(); print(f"  {a[1]} = {v:02x}: left the passband; " + (f"carrier {statistics.median(sc):+.3f} MHz from the channel's centre (seen on {len(sc)} channels, which agree within {(max(sc) - min(sc)) * 1e3:.1f} kHz)" if sc else "not found within 2400 to 2496 MHz"), flush=True); continue
        print(f"  {a[1]} = {v:02x}: " + ("no tone" if lost(m, b0) else f"offset {m['f'] / 1e3:+9.1f} kHz (spread {m['fspread'] / 1e3:5.1f})  tone level {m['tone'] - b0['tone']:+5.1f} dB  gain index {m['gain']:5.1f}"), flush=True)
    for hb, hr, hv in was: rig.ana(hb, hr, hv)
    m = med(rig.s, 5); print(f"  restored: offset returns within {abs(m['f'] - b0['f']) / 1e3:.1f} kHz of where it was" if not lost(m, b0) else "  restored: NO TONE", flush=True)
    fw(c6p, "esp32c6")

def part_abs(s3p, c6p, a):
    """abs s3|c6 BLOCK.REG=VALUE... : the written board on each Wi-Fi channel in turn (by its test call), our values in the given
    registers, and its carrier found with the other board on channels 1 to 14: absolute frequency, in the other board's crystal."""
    global CH, TCH
    held = [(int(x.split("=")[0].split(".")[0], 16), int(x.split("=")[0].split(".")[1]), int(x.split("=")[1], 16)) for x in a[1:]]
    print(f"## {a[0]} on each channel by its test call, then our values written: {' '.join(a[1:])}; carrier = channel centre of the other board + or - the offset", flush=True)
    for ch in (1, 3, 6, 9, 11, 13, 14):
        if a[0] == "s3": CH = ch; TCH = max(1, ch - 1)
        else: TCH = ch; CH = max(1, ch - 1)
        rig = Rig(s3p, c6p, a[0]); was = [(b, r, rig.ana(b, r)) for b, r, _ in held]
        for b, r, v in held: rig.ana(b, r, v)
        time.sleep(0.05); sc = rig.scan(); own = mhz(ch)
        print(f"  channel {ch:2d} ({own} MHz): " + (f"carrier at {own + statistics.median(sc):9.3f} MHz (seen on {len(sc)} channels, which agree within {(max(sc) - min(sc)) * 1e3:.1f} kHz)" if sc else "no steady carrier within 2400 to 2496 MHz"), flush=True)
        for b, r, v in was: rig.ana(b, r, v)
    fw(c6p, "esp32c6")

def part_level(s3p, c6p, a):
    """level: the C6 tone at a row of backoff values of its test call: tone level in the samples and the S3's gain index at each. With
    the unit of the backoff (published: 0.25 dB) this gives what one step of the gain index is worth."""
    rig = Rig(s3p, c6p, "c6")
    print(f"## S3 receive on Wi-Fi channel {CH}, C6 Wi-Fi test tone on channel {TCH}; backoff argument of the tone call stepped, median of 7", flush=True)
    for bo in [int(x, 16) for x in a] or range(0x20, 0x81, 8):
        rig.c.cmd(f"x o {TCH} {bo:x}", 20); time.sleep(0.5); m = med(rig.s, 7)
        print(f"  backoff {bo:#04x} ({bo / 4:5.1f} dB if 0.25 dB a unit): tone {m['tone']:5.1f} dB  gain index {m['gain']:5.1f}  offset {m['f'] / 1e3:+9.1f} kHz", flush=True)
    fw(c6p, "esp32c6")

def part_txs3(s3p, c6p, a):
    """txs3 TARGET...: the S3 sends 1 Mbit/s packets without pause by its test call; the C6 receives them by its own and reports the
    mean level of the good packets of a 0.6 s window (the call's own figure, in tenths of a dBm). TARGET is an analog BLOCK or
    BLOCK.REG of the S3 (each bit inverted alone) or fe:OFFSET (a front-end word, each byte inverted alone). A change of 1 dB or
    more is tried twice more and counts when all three have the same sign."""
    rig = Rig.__new__(Rig); rig.dut = "s3"
    def up():
        rig.s = rig.d = fw(s3p, "esp32s3"); rig.c = fw(c6p, "esp32c6")
        for c in ("m", "x i"): rig.s.cmd(c, 20); rig.c.cmd(c, 20)
        rig.s.cmd(f"x t {CH} 0 64 0", 20); time.sleep(1.5)
    def win():
        rig.c.cmd(f"x r {CH} 0", 20); time.sleep(0.6); rig.c.cmd("x s", 20); t = rig.c.cmd("x g", 20)
        return int(t.split("rssi=")[1]) / 10, int(t.split("correct=")[1].split()[0])
    up(); base = [win() for _ in range(10)]
    print(f"## S3 sending packets on Wi-Fi channel {CH} (x t {CH} 0 64 0), C6 receiving (x r {CH} 0), windows of 0.6 s; ten windows with nothing written: "
          f"level {min(x[0] for x in base):.1f} to {max(x[0] for x in base):.1f} dBm, good packets {min(x[1] for x in base)} to {max(x[1] for x in base)}", flush=True)
    def trial(label, wr, rs):
        try:
            out = []
            for n in range(3):
                b0 = win(); wr(); m = win(); rs(); out.append((m[0] - b0[0], m[1], b0[1]))
                if abs(out[-1][0]) < 1.0 and m[1] > b0[1] / 2: break
            hit = len(out) == 3 and (all(x[0] >= 1.0 for x in out) or all(x[0] <= -1.0 for x in out) or all(x[1] <= x[2] / 2 for x in out))
            if hit or len(out) > 1: print(f"  {label}: level " + ", ".join(f"{x[0]:+.1f} dB" for x in out) + "; good packets " + ", ".join(f"{x[1]} (before {x[2]})" for x in out) + ("  <-- 3 of 3" if hit else ""), flush=True)
            return hit
        except ERR as e:
            print(f"  {label}: NO ANSWER ({type(e).__name__}); boards restarted", flush=True); up(); return False
    for t in a:
        n = hits = 0
        if t.startswith("fe:"):
            x = 0x60006000 + int(t[3:], 16); was = rig.s.r(x)[0]
            for k in range(4): n += 1; hits += trial(f"front end +{x - 0x60006000:#05x} byte {k} inverted", lambda: rig.s.w(x, was ^ 0xff << 8 * k), lambda: rig.s.w(x, was))
        else:
            b = int(t.split(".")[0], 16)
            for r in ([int(t.split(".")[1])] if "." in t else range(64 if b == 0x67 else 16)):
                try: was = rig.ana(b, r)
                except ERR: up(); continue
                for k in range(8):
                    rig.ana(b, r, was ^ 1 << k); held = rig.ana(b, r) == was ^ 1 << k; rig.ana(b, r, was)
                    if held: n += 1; hits += trial(f"{b:02x}.{r}[{k}] inverted", lambda: rig.ana(b, r, was ^ 1 << k), lambda: rig.ana(b, r, was))
        print(f"## {t}: {n} tested, {hits} change the level by 1 dB or more, or halve the good packets, 3 of 3", flush=True)
    fw(s3p, "esp32s3"); fw(c6p, "esp32c6")

if __name__ == "__main__":
    if len(sys.argv) < 4: sys.exit(__doc__)
    globals()["part_" + sys.argv[3]](sys.argv[1], sys.argv[2], sys.argv[4:])
