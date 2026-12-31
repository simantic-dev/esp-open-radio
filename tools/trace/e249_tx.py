#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E249: a carrier on air from our own cold start, with no vendor PHY call on the board that sends.
The board under test is reset through its enable pin, gets its clocks from ESP-IDF's open-source calls (fw/poke command m)
and then only our own writes. The other board is the instrument and runs the vendor's receive test.
usage: e249_tx.py S3PORT C6PORT PART [ARG...]
  c6 [WRITE...]             the C6 sends: cold start of Section 6.6.6.3, our writes; the S3 looks for a narrow signal on Wi-Fi channels 1 to 14
  c6at CHAN MHZ [WRITE...]  the same, then the bin at MHZ (absolute) watched while the last WRITE group is undone and redone four times
  c6word CHAN [WRITE...]    our frequency words in 0x63.4 / 0x63.5 on top of the writes: where the signal is found for each
WRITE, applied in order (hex addresses, blocks and values; decimal registers and bits):
  ADDR=VALUE  ADDR|BIT  ADDR-BIT  ADDR^BIT  BLOCK.REG=VALUE  BLOCK.REG|BIT  BLOCK.REG-BIT  BLOCK.REG^BIT  search (0x62.0 = 10, then e0)
  "/" separates groups: c6at undoes and redoes the last group (a group that is one register write is undone by its old value).
Every value written is ours. The instrument board's registers are never read."""
import sys, os, time, math, statistics
sys.path.insert(0, __file__.rsplit("/", 1)[0]); sys.path.insert(0, __file__.rsplit("/", 2)[0])
import fw_poke, e247_freq as e7, e248_cold as e8

FS, BIN = 80e6, 80e6 / 1024      # the narrow-band sum of command g is over 1024 samples: one bin is 78.125 kHz
SPAN = float(os.environ.get("E249_SPAN", "11"))   # MHz either side of the S3's channel centre
PWC = 0x600b0154                 # PMU_RF_PWC, published

def c6_cold(port, writes=()):
    """Reset, modem clocks by ESP-IDF's open-source call, the power bits in the order of Section 6.6.6.3, then our writes."""
    c = e7.fw(port, "esp32c6"); c.cmd("m"); v = c.r(PWC)[0] & ~0xfc000000
    c.w(PWC, v); c.w(PWC, v | 0xf8000000); c.w(PWC, v | 0xfc000000); wr(c, writes); return c

def wr(c, writes):
    for w in writes:
        if w == "search": e8.ana(c, 0x62, 0, 0x10); e8.ana(c, 0x62, 0, 0xe0)
        elif w != "/": e8.apply(c, [w])

def tone(s, hz, n=3):
    """Level of a narrow signal hz from the S3's carrier (dB re 1 LSB^2): the lowest of n captures of 16380 samples (205 us each),
    so that a packet of somebody's Wi-Fi or Bluetooth in one capture does not count; a carrier is in all of them."""
    step = round(hz / FS * 2 ** 32) & 0xffffffff or 1; out = []
    for _ in range(n):
        pw = float(s.cmd(f"g 3ffc 0 {step:x}").split()[25]) / 1024 / (16380 // 1024 * 1024); out.append(10 * math.log10(pw) if pw > 0 else -99.0)
    return min(out)

def spectrum(s):
    k = int(SPAN * 1e6 / BIN); return {i: tone(s, i * BIN) for i in range(-k, k + 1)}

def peaks(sp, over=8):
    """Bins more than `over` dB above the median bin and not below a neighbour; the bins at the S3's own DC are left out."""
    floor = statistics.median(sp.values())
    return floor, [(i, v) for i, v in sorted(sp.items()) if abs(i) > 2 and v > floor + over and v >= sp.get(i - 1, -99) and v >= sp.get(i + 1, -99)]

def part_c6(s3p, c6p, a):
    """A bin counts when it stands out with our writes, is back at the floor with the C6 reset, and stands out again after a second cold start."""
    print(f"## C6: cold start, then our writes: {' '.join(a) or 'none'}. S3: vendor receive test; a bin is {BIN / 1e3:.3f} kHz, the lowest of 3 captures; {SPAN:g} MHz either side of each channel", flush=True)
    for ch in [int(x) for x in os.environ.get("E249_CHANS", "1 4 7 10 13 14").split()]:
        s = e7.s3_rx(s3p, ch); c6_cold(c6p, a); time.sleep(0.2); on = spectrum(s); floor, pk = peaks(on)
        e7.fw(c6p, "esp32c6"); off = {i: tone(s, i * BIN) for i, _ in pk}; c6_cold(c6p, a); time.sleep(0.2); again = {i: tone(s, i * BIN) for i, _ in pk}
        new = [(i, v) for i, v in pk if v > off[i] + 6 and again[i] > off[i] + 6]
        print(f"  channel {ch:2d} ({e7.mhz(ch)} MHz): floor {floor:5.1f} dB, {len(pk)} bins stand out, {len(new)} of them only with our writes" +
              "".join(f"; {e7.mhz(ch) - i * BIN / 1e6:9.3f} MHz {v:5.1f} dB (C6 reset {off[i]:5.1f}, second start {again[i]:5.1f})" for i, v in new), flush=True)
    e7.fw(c6p, "esp32c6")

def part_c6at(s3p, c6p, a):
    """The S3's offset is its carrier minus the signal, so a signal at MHZ is in the bin at (channel centre - MHZ)."""
    ch, mhz, w = int(a[0]), float(a[1]), a[2:]; cut = len(w) - 1 - w[::-1].index("/") if "/" in w else 0
    head, last = [x for x in w[:cut] if x != "/"], w[cut:][1 if "/" in w else 0:]
    s = e7.s3_rx(s3p, ch); hz = (e7.mhz(ch) - mhz) * 1e6
    print(f"## S3 on channel {ch}; the bin at {mhz:.3f} MHz, lowest of 5 captures; C6 cold start, then: {' '.join(head) or 'none'}; switched: {' '.join(last)}")
    e7.fw(c6p, "esp32c6"); print(f"  C6 reset:                 {tone(s, hz, 5):5.1f} dB", flush=True)
    for k in range(4):
        c = c6_cold(c6p, head); print(f"  pass {k + 1}: without the group: {tone(s, hz, 5):5.1f} dB", end="")
        wr(c, last); time.sleep(0.05); print(f"   with it: {tone(s, hz, 5):5.1f} dB", flush=True)
    e7.fw(c6p, "esp32c6"); print(f"  C6 reset:                 {tone(s, hz, 5):5.1f} dB", flush=True)

def part_c6word(s3p, c6p, a):
    """c6word CHAN [WRITE...] -- WORD...: after the writes, each 16-bit word (hex) into 0x63.4 / 0x63.5; the strongest new bin and its frequency."""
    ch, w, words = int(a[0]), a[1:a.index("--")], a[a.index("--") + 1:]; s = e7.s3_rx(s3p, ch)
    e7.fw(c6p, "esp32c6"); off = spectrum(s); c = c6_cold(c6p, w)
    print(f"## S3 on channel {ch} ({e7.mhz(ch)} MHz); C6 cold start, then: {' '.join(w) or 'none'}; then our word in 0x63.4 (high byte) and 0x63.5")
    for x in words:
        v = int(x, 16); e8.ana(c, 0x63, 4, v >> 8); e8.ana(c, 0x63, 5, v & 0xff); time.sleep(0.05); on = spectrum(s)
        new = sorted(((val - off[i], i, val) for i, val in on.items() if abs(i) > 2), reverse=True)[0]
        fine = e7.med(s, 3) if new[0] > 20 else None   # a strong signal: the lag correlations give its offset to a fraction of a kHz
        print(f"  word {v:04x}: strongest new bin {e7.mhz(ch) - new[1] * BIN / 1e6:9.3f} MHz, {new[2]:5.1f} dB ({new[0]:+5.1f} over the reset C6)" +
              (f"; by the lag correlations {e7.mhz(ch) - fine['f'] / 1e6:10.4f} MHz (spread {fine['fspread'] / 1e3:.1f} kHz, rho1 {fine['rho']:.2f})" if fine else ""), flush=True)
    e7.fw(c6p, "esp32c6")

# ---- the S3 sends, the C6 measures energy on IEEE 802.15.4 channels (fw/poke command h, built with sdkconfig.ed) ----
ZB = range(11, 27)
def zmhz(ch): return 2405 + 5 * (ch - 11)

def ed(c, ch, n=16):
    """Energy on one 802.15.4 channel, dBm as ESP-IDF's driver reports it: the lowest of n readings of 128 us a millisecond apart, so that a packet
    of somebody's Wi-Fi does not count; a carrier is in all of them. The channel is about 2 MHz wide."""
    return min(int(x) for x in c.cmd(f"h {ch:x} {n:x} 8", 10).split()[2:])

def s3_cold(port, writes=()):
    s = e8.cold(port, [w for w in writes if w != "/"]); time.sleep(0.05); return s

def part_s3(s3p, c6p, a):
    """s3 [WRITE...]: all sixteen channels with the S3 reset, then after its cold start and our writes; three rounds."""
    c = e7.fw(c6p, "esp32c6"); print(f"## S3: cold start, then our writes: {' '.join(a) or 'none'}. C6: energy per 802.15.4 channel, dBm, lowest of 16 readings")
    print("##            " + " ".join(f"{zmhz(ch):5d}" for ch in ZB))
    for k in range(3):
        e7.fw(s3p, "esp32s3"); time.sleep(0.3); print(f"  S3 reset:   " + " ".join(f"{ed(c, ch):5d}" for ch in ZB), flush=True)
        s3_cold(s3p, a); print(f"  our writes: " + " ".join(f"{ed(c, ch):5d}" for ch in ZB), flush=True)
    e7.fw(s3p, "esp32s3")

def part_s3code(s3p, c6p, a):
    """s3code BLOCK.REG START STOP STEP [WRITE...]: after the cold start and our writes, our codes in one analog register; the channels
    that read 6 dB or more above what they read with the S3 reset."""
    b, r = (int(x, 0 if i else 16) for i, x in enumerate(a[0].split("."))); lo, hi, st = (int(x, 16) for x in a[1:4]); w = a[4:]
    c = e7.fw(c6p, "esp32c6"); e7.fw(s3p, "esp32s3"); time.sleep(0.3); base = {ch: max(ed(c, ch) for _ in range(3)) for ch in ZB}; s = s3_cold(s3p, w); hits = 0
    print(f"## S3: cold start, then our writes: {' '.join(w) or 'none'}; then our codes in {a[0]}. C6: energy per 802.15.4 channel; with the S3 reset: " + " ".join(str(base[ch]) for ch in ZB))
    for v in range(lo, hi + 1, st):
        try:
            e8.ana(s, b, r, v); time.sleep(0.01); got = {ch: ed(c, ch) for ch in ZB}; up = [(ch, got[ch]) for ch in ZB if got[ch] >= base[ch] + 6]; hits += bool(up)
            if up: print(f"  {a[0]} = {v:02x}: " + ", ".join(f"{zmhz(ch)} MHz {p} dBm" for ch, p in up), flush=True)
        except e8.ERR as x: print(f"  {a[0]} = {v:02x}: the S3 stops answering ({type(x).__name__}); cold start again", flush=True); s = s3_cold(s3p, w)
    print(f"## {hits} of {len(range(lo, hi + 1, st))} codes raise a channel by 6 dB or more"); e7.fw(s3p, "esp32s3")

def part_s3kill(s3p, c6p, a):
    """s3kill TARGET...: the control. The S3 sends the vendor's test tone (x o 6 50) with our frequency word 8000, which puts it on
    2445 MHz; each holding bit of the targets (as e248_cold.py: fe, rf, bb, ana, a block, ADDR:N) is inverted alone and put back.
    Printed: the bits that move the level on 2445 MHz by 6 dB or more, three times of three, without sign of the bit. What the
    words held is kept in memory to put it back and never printed."""
    c = e7.fw(c6p, "esp32c6"); CH = 19
    def up():
        s = e7.fw(s3p, "esp32s3")
        for x in ("m", "x i", "x o 6 50"): s.cmd(x, 20)
        time.sleep(0.5); e8.ana(s, 0x63, 4, 0x80); e8.ana(s, 0x63, 5, 0); time.sleep(0.1); return s
    s = up(); base = statistics.median(ed(c, CH, 4) for _ in range(9)); n = hits = 0
    print(f"## S3: vendor test tone, our word 8000; C6 on 2445 MHz reads {base:.0f} dBm; targets: {' '.join(a)}", flush=True)
    for t in e8.targets(a):
        w = (t[1], t[2]) if t[0] == "ana" else t[1]
        if w in ((0x6a, 7), 0x60033d5c, 0x60033d90, 0x6002600c): continue
        try:
            was = rdw(s, w)
            for k in range(8 if t[0] == "ana" else 32):
                wrw(s, w, was ^ 1 << k); held = rdw(s, w) == was ^ 1 << k; d = [ed(c, CH, 4) - base]; wrw(s, w, was)
                if not held: continue
                n += 1
                if abs(d[0]) >= 6:
                    for _ in range(2): time.sleep(0.02); b0 = ed(c, CH, 4); wrw(s, w, was ^ 1 << k); d.append(ed(c, CH, 4) - b0); wrw(s, w, was)
                    if all(x <= -6 for x in d) or all(x >= 6 for x in d): hits += 1; print(f"  {nm(w)}[{k}] inverted: " + ", ".join(f"{x:+.0f}" for x in d) + " dB", flush=True)
                    time.sleep(0.02)
                    if abs(ed(c, CH, 4) - base) > 4 and abs(ed(c, CH, 8) - base) > 4: print(f"  {nm(w)}[{k}]: the level does not return with the bit put back; tone started again", flush=True); s = up()
        except e8.ERR as x: print(f"  {nm(w)}: the S3 stops answering ({type(x).__name__}); tone started again", flush=True); s = up()
    print(f"## {n} holding bits tested, {hits} move the level by 6 dB or more"); e7.fw(s3p, "esp32s3")

def part_s3climb(s3p, c6p, a):
    """s3climb ZBCHAN ROUNDS TARGET... [-- WRITE...]: from the cold start and our writes, each holding bit of the targets inverted alone and
    put back, the C6 on one 802.15.4 channel. A bit that moves the level by 4 dB or more, three times of three, is printed; the one
    that raises it most is then kept inverted and the sweep run again, ROUNDS times: groups of bits found one at a time, each on
    top of the last. Every value is ours: the words start from what a reset leaves."""
    ch, rounds = int(a[0]), int(a[1]); tg, w = (a[2:a.index("--")], a[a.index("--") + 1:]) if "--" in a else (a[2:], [])
    c = e7.fw(c6p, "esp32c6"); e7.fw(s3p, "esp32s3"); time.sleep(0.3); quiet = statistics.median(ed(c, ch, 4) for _ in range(9)); kept = []
    print(f"## S3: cold start, then our writes: {' '.join(w) or 'none'}; targets: {' '.join(tg)}; C6 on {zmhz(ch)} MHz reads {quiet:.0f} dBm with the S3 reset", flush=True)
    for rnd in range(rounds):
        s = s3_cold(s3p, w + kept); base = statistics.median(ed(c, ch, 4) for _ in range(9)); best = (3.9, None); n = 0
        print(f"## round {rnd + 1}: kept {' '.join(kept) or 'nothing'}; level {base:.0f} dBm", flush=True)
        for t in e8.targets(tg):
            x = (t[1], t[2]) if t[0] == "ana" else t[1]
            if x in ((0x6a, 7), 0x60033d5c, 0x60033d90, 0x6002600c): continue
            try:
                was = rdw(s, x)
                for k in range(8 if t[0] == "ana" else 32):
                    wrw(s, x, was ^ 1 << k); held = rdw(s, x) == was ^ 1 << k; d = [ed(c, ch, 4) - base]; wrw(s, x, was)
                    if not held: continue
                    n += 1
                    if abs(d[0]) >= 4:
                        for _ in range(2): time.sleep(0.02); b0 = ed(c, ch, 4); wrw(s, x, was ^ 1 << k); d.append(ed(c, ch, 4) - b0); wrw(s, x, was)
                        if all(v <= -4 for v in d) or all(v >= 4 for v in d):
                            print(f"  {nm(x)}[{k}] inverted: " + ", ".join(f"{v:+.0f}" for v in d) + " dB", flush=True)
                            if min(d) > best[0]: best = (min(d), f"{nm(x)}^{k}")
                        time.sleep(0.02)
                        if abs(ed(c, ch, 4) - base) > 3 and abs(ed(c, ch, 8) - base) > 3: print(f"  {nm(x)}[{k}]: the level does not return with the bit put back; cold start again", flush=True); s = s3_cold(s3p, w + kept)
            except e8.ERR as e: print(f"  {nm(x)}: the S3 stops answering ({type(e).__name__}); cold start again", flush=True); s = s3_cold(s3p, w + kept)
        print(f"## round {rnd + 1}: {n} holding bits tested; " + (f"kept from here: {best[1]} ({best[0]:+.0f} dB)" if best[1] else "none raises the level"), flush=True)
        if not best[1]: break
        kept.append(best[1])
    e7.fw(s3p, "esp32s3")

def part_s3grid(s3p, c6p, a):
    """s3grid ZBCHAN[,ZBCHAN...] AXIS... [-- WRITE...]: every combination of our values on a few words at once. AXIS is WORD~MASK (hex): each
    combination of the mask's bits inverted on what the word holds after the cold start and our writes; the last axis is the inner loop.
    If the first WRITE is a step name of steps() (idle, rx, tone: controls with the vendor's bring-up) the state is made by steps instead.
    A combination that raises one of the channels by 8 dB or more over the S3 reset is undone and redone twice, and printed when the channel follows both times,
    as the masks inverted: what a word held is never printed, so that a control state shows nothing the vendor's code wrote."""
    import itertools
    chs = [int(x) for x in a[0].split(",")]; ax = [field(t.replace("~", ":")) for t in (a[1:a.index("--")] if "--" in a else a[1:])]; w = a[a.index("--") + 1:] if "--" in a else []
    def combos(m):
        bits = [1 << k for k in range(32) if m >> k & 1]; return [sum(b for b, on in zip(bits, c) if on) for c in itertools.product((0, 1), repeat=len(bits))]
    c = e7.fw(c6p, "esp32c6"); e7.fw(s3p, "esp32s3"); time.sleep(0.3); base = {ch: max(ed(c, ch, 4) for _ in range(5)) for ch in chs}
    make = (lambda: steps(s3p, w)) if w and w[0] in ("tone", "idle", "rx", "cold") else (lambda: s3_cold(s3p, w))   # a control state by steps, or our cold start
    s = make(); was = {x: rdw(s, x) for x, _ in ax}; cur = dict(was); n = hits = 0
    print(f"## S3: {'' if w and w[0] in ('tone', 'idle', 'rx', 'cold') else 'cold start, then our writes: '}{' '.join(w) or 'none'}; axes: {' '.join(nm(x) + '~' + format(m, 'x') for x, m in ax)}; C6 on " + ", ".join(f"{zmhz(ch)} MHz ({base[ch]} dBm with the S3 reset)" for ch in chs), flush=True)
    def read(): return [(ch, p) for ch in chs for p in [ed(c, ch, 4)] if p >= base[ch] + 8]
    for inv in itertools.product(*(combos(m) for _, m in ax)):
        try:
            for (x, _), i in zip(ax, inv):
                if cur[x] != was[x] ^ i: wrw(s, x, was[x] ^ i); cur[x] = was[x] ^ i
            n += 1; up = read()
            def again():   # put everything back, read, apply again, read: a packet of somebody's Wi-Fi does not follow our writes
                for x, _ in ax: wrw(s, x, was[x])
                off = {ch: ed(c, ch, 4) for ch, _ in up}
                for x, _ in ax: wrw(s, x, cur[x])
                return all(ed(c, ch, 4) >= off[ch] + 8 for ch, _ in up)
            if up and again() and again():
                hits += 1; print("  inverted: " + (" ".join(f"{nm(x)}^{i:x}" for (x, _), i in zip(ax, inv) if i) or "nothing") + ": " + ", ".join(f"{zmhz(ch)} MHz {p} dBm" for ch, p in up), flush=True)
        except e8.ERR as e:
            print("  " + " ".join(f"{nm(x)}^{i:x}" for (x, _), i in zip(ax, inv)) + f": the S3 stops answering ({type(e).__name__}); state made again", flush=True); s = make(); cur = dict(was)
    print(f"## {n} combinations, {hits} raise a channel by 8 dB or more and follow our writes twice more"); e7.fw(s3p, "esp32s3")

def steps(s3p, st):
    """A state by steps: "tone" (the control: the vendor's test tone, then our word 8000: 2445 MHz), "cold" (our cold start), or a WRITE."""
    s = None
    for x in st:
        if x == "tone":
            s = e7.fw(s3p, "esp32s3"); [s.cmd(q, 20) for q in ("m", "x i", "x o 6 50")]; time.sleep(0.5); wr(s, ["63.4=80", "63.5=00"]); time.sleep(0.1)
        elif x in ("idle", "rx"):   # controls: the vendor's bring-up alone (x i), or its receive test on Wi-Fi channel 6 with our word 8000
            s = e7.fw(s3p, "esp32s3"); [s.cmd(q, 20) for q in ("m", "x i") + (("x r 6 0",) if x == "rx" else ())]; time.sleep(0.5)
            if x == "rx": wr(s, ["63.4=80", "63.5=00"]); time.sleep(0.1)
        elif x == "cold": s = s3_cold(s3p)
        else: wr(s, [x])
    time.sleep(0.05); return s

def part_s3pulse(s3p, c6p, a):
    """s3pulse ZBCHAN TARGET... -- STEP...: the state is made by the steps; then each holding bit of the targets is inverted and put back.
    Printed: a bit that moves the channel by 6 dB or more while inverted or after it is put back (the state is then made again)."""
    ch, tg, st = int(a[0]), a[1:a.index("--")], a[a.index("--") + 1:]; c = e7.fw(c6p, "esp32c6"); s = steps(s3p, st); n = hits = 0
    base = statistics.median(ed(c, ch, 4) for _ in range(9)); print(f"## S3: {' '.join(st)}; C6 on {zmhz(ch)} MHz reads {base:.0f} dBm; targets: {' '.join(tg)}", flush=True)
    for t in e8.targets(tg):
        x = (t[1], t[2]) if t[0] == "ana" else t[1]
        if x in ((0x6a, 7), 0x60033d5c, 0x60033d90, 0x6002600c): continue
        try:
            was = rdw(s, x)
            for k in range(8 if t[0] == "ana" else 32):
                wrw(s, x, was ^ 1 << k); held = rdw(s, x) == was ^ 1 << k; d = ed(c, ch, 4) - base; wrw(s, x, was); n += held
                if not held: continue
                after = ed(c, ch, 4) - base
                if abs(d) >= 6 or abs(after) >= 6:
                    d2 = ed(c, ch, 8) - base   # read again: a packet of somebody's does not last
                    if abs(after) >= 6 and abs(d2) >= 6 or abs(d) >= 6 and abs(after) < 6:
                        wrw(s, x, was ^ 1 << k); d3 = ed(c, ch, 8) - base; wrw(s, x, was)
                        if abs(d2) >= 6 or abs(d3) >= 6: hits += 1; print(f"  {nm(x)}[{k}]: inverted {d:+.0f} dB, put back {after:+.0f} dB, read again {d2:+.0f} dB, inverted again {d3:+.0f} dB", flush=True)
                    if abs(ed(c, ch, 8) - base) >= 4: s = steps(s3p, st)
        except e8.ERR as e: print(f"  {nm(x)}: the S3 stops answering ({type(e).__name__}); state made again", flush=True); s = steps(s3p, st)
    print(f"## {n} holding bits tested, {hits} listed"); e7.fw(s3p, "esp32s3")

def part_s3synth(s3p, c6p, a):
    """s3synth [WRITE...]: the synthesiser from our cold start, by its own status registers. For each of our values of 0x63.3 [1:0] and
    of the frequency word's high byte: 24 reads of the code in use (0x62.5) and how often each value came, then the same with the
    code held by 0x62.0 [7]. No instrument: this is what the chip reports."""
    import collections
    s = s3_cold(s3p, a); print(f"## S3: cold start, then our writes: {' '.join(a) or 'none'}; 0x63.5 = 00; 24 reads of 0x62.5 each, as value x count")
    def reads(): return " ".join(f"{v:02x}x{n}" for v, n in sorted(collections.Counter(e8.ana(s, 0x62, 5) for _ in range(24)).items(), key=lambda t: -t[1]))
    e8.ana(s, 0x63, 5, 0); r0 = e8.ana(s, 0x62, 0)
    for n in range(4):
        for hi in (0x00, 0x40, 0x80, 0xc0, 0xff):
            e8.ana(s, 0x62, 0, r0); e8.ana(s, 0x63, 3, 0x28 | n); e8.ana(s, 0x63, 4, hi); time.sleep(0.05); free = reads()
            e8.ana(s, 0x62, 0, r0 | 0x80); time.sleep(0.02); held = reads()
            print(f"  0x63.3 = {0x28 | n:02x}, 0x63.4 = {hi:02x} (30 MHz x {80 + n + hi / 256:.3f} = {30 * (80 + n + hi / 256):7.1f} MHz if the word means here what it means under the vendor's bring-up): {free}; held: {held}", flush=True)
    e7.fw(s3p, "esp32s3")

def field(t):
    """ADDR:MASK (a memory-mapped word, hex) or BLOCK.REG:MASK (an analog register): the bits a group search may invert."""
    w, m = t.split(":"); return ((int(w.split(".")[0], 16), int(w.split(".")[1])) if "." in w else int(w, 16)), int(m, 16)

def rdw(s, w): return e8.ana(s, *w) if isinstance(w, tuple) else s.r(w)[0]
def wrw(s, w, v): e8.ana(s, w[0], w[1], v) if isinstance(w, tuple) else s.w(w, v)
def nm(w): return f"{w[0]:02x}.{w[1]}" if isinstance(w, tuple) else f"{w:08x}"

def part_s3rand(s3p, c6p, a):
    """s3rand TRIALS SEED FIELD... [-- WRITE...]: groups of bits at once. After the cold start and our writes, each trial inverts a random
    half of the bits of the fields (trial 1: all of them; trial 2: none), reads the sixteen channels, and puts the words back.
    A trial that raises a channel by 8 dB or more over the S3 reset is done twice more, and counted when all three agree."""
    import random
    n, seed = int(a[0]), int(a[1]); f = [field(t) for t in (a[2:a.index("--")] if "--" in a else a[2:])]; w = a[a.index("--") + 1:] if "--" in a else []
    rnd = random.Random(seed); c = e7.fw(c6p, "esp32c6"); e7.fw(s3p, "esp32s3"); time.sleep(0.3); base = {ch: max(ed(c, ch) for _ in range(3)) for ch in ZB}
    s = s3_cold(s3p, w); was = {x: rdw(s, x) for x, _ in f}; hits = 0
    print(f"## S3: cold start, then our writes: {' '.join(w) or 'none'}; fields: {' '.join(a[2:a.index('--')] if '--' in a else a[2:])}; {sum(bin(m).count('1') for _, m in f)} bits; seed {seed}")
    print("## C6 with the S3 reset: " + " ".join(str(base[ch]) for ch in ZB), flush=True)
    def trial(val):
        for x, _ in f: wrw(s, x, val[x])
        time.sleep(0.01); got = {ch: ed(c, ch) for ch in ZB}
        for x, _ in reversed(f): wrw(s, x, was[x])
        return [(ch, got[ch]) for ch in ZB if got[ch] >= base[ch] + 8]
    for k in range(n):
        val = {x: was[x] ^ (m if k == 0 else 0 if k == 1 else rnd.getrandbits(32) & m) for x, m in f}
        try:
            up = trial(val)
            if up and trial(val) and trial(val):
                hits += 1; print(f"  trial {k + 1}: " + ", ".join(f"{zmhz(ch)} MHz {p} dBm" for ch, p in up) + "; inverted: " + " ".join(f"{nm(x)}^{val[x] ^ was[x]:x}" for x, _ in f if val[x] != was[x]), flush=True)
            if any(ed(c, ch) >= base[ch] + 8 for ch in ZB): print(f"  trial {k + 1}: a channel stays up with the words put back; cold start again", flush=True); s = s3_cold(s3p, w)
        except e8.ERR as x: print(f"  trial {k + 1}: the S3 stops answering ({type(x).__name__}); cold start again", flush=True); s = s3_cold(s3p, w)
    print(f"## {hits} of {n} trials raise a channel by 8 dB or more, three times of three"); e7.fw(s3p, "esp32s3")

if __name__ == "__main__":
    if len(sys.argv) < 4: sys.exit(__doc__)
    globals()["part_" + sys.argv[3]](sys.argv[1], sys.argv[2], sys.argv[4:])
