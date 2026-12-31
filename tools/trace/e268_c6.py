#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E268: every writable analog bit of the ESP32-C6 against a running receiver and against a transmitted tone
(docs/open-phy-register-map.md, Section 6.6.12).
usage: e268_c6.py S3PORT C6PORT rx [BLOCK...]    the C6 receives: its energy reading on 2445 MHz (fw/poke command h, build sdkconfig.ed;
                                                 ESP-IDF's open-source IEEE 802.15.4 driver on top of the vendor PHY), the channel set once (h 13) and then left alone (h 0), first with the
                                                 S3 sending the vendor's test tone there, then with the S3 silent
       e268_c6.py S3PORT C6PORT tx [BLOCK...]    the C6 sends the vendor's test tone (default build of fw/poke) and the S3 measures it
                                                 with the vendor receive test and its capture (as E247): level and frequency
Each holding bit (the 807 of E245; the 30 regulator bits and the 3 that end the connection are not written) is inverted alone and
put back. A change is done twice more and counted when all three agree. Printed: the bit and the change. What a register held is
kept in memory to put it back and never printed: the starting values are the vendor's."""
import sys, os, time, statistics
sys.path.insert(0, __file__.rsplit("/", 1)[0]); sys.path.insert(0, __file__.rsplit("/", 2)[0])
import e247_freq as e7, e248_cold as e8, e249_tx as x
from e245_survey import HOLDS

CH = 19   # 2445 MHz
def bits(blocks):
    for b in blocks:
        for r, m in sorted(HOLDS[b].items()):
            for k in range(8):
                if m >> k & 1: yield b, r, k

def part_rx(s3p, c6p, a):
    blocks = [int(t, 16) for t in a] or sorted(HOLDS)
    for tone in (True, False):
        s = x.steps(s3p, ["tone"]) if tone else e7.fw(s3p, "esp32s3")
        def up(): c = e7.fw(c6p, "esp32c6"); x.ed(c, CH, 4); time.sleep(0.2); return c
        c = up(); base = statistics.median(x.ed(c, 0, 4) for _ in range(9)); cnt = {b: [0, 0, 0] for b in blocks}
        print(f"## C6 receiving on 2445 MHz; S3 {'sends the tone' if tone else 'silent'}: the C6 reads {base:.0f} dBm; a change of 4 dB or more, three times of three", flush=True)
        for b, r, k in bits(blocks):
            try:
                was = e8.ana(c, b, r); d = []
                for n in range(3):
                    b0 = x.ed(c, 0, 4); held = e8.ana(c, b, r, was ^ 1 << k) == was ^ 1 << k; d.append(x.ed(c, 0, 4) - b0); e8.ana(c, b, r, was)
                    if abs(d[-1]) < 4: break
                    time.sleep(0.02)
                hit = len(d) == 3 and (all(v >= 4 for v in d) or all(v <= -4 for v in d)); cnt[b][0 if hit else 1] += 1
                if hit: print(f"  {b:02x}.{r}[{k}] inverted{'' if held else ' (does not read back)'}: " + ", ".join(f"{v:+d}" for v in d) + " dB", flush=True)
                if abs(x.ed(c, 0, 4) - base) > 3 and abs(x.ed(c, 0, 8) - base) > 3:
                    print(f"  {b:02x}.{r}[{k}]: the reading does not return with the bit put back; C6 started again", flush=True); c = up()
            except e8.ERR as e:
                cnt[b][2] += 1; print(f"  {b:02x}.{r}[{k}] inverted: the C6 stops answering ({type(e).__name__}); started again", flush=True); c = up()
        for b in blocks: print(f"## block {b:02x}, {'tone' if tone else 'silent'}: {cnt[b][0]} bits change the reading, {cnt[b][1]} do not, {cnt[b][2]} stop the firmware", flush=True)
    e7.fw(s3p, "esp32s3")

def part_tx(s3p, c6p, a):
    """As the single-bit sweep of E247 (e247_freq.py bits c6), on the holding bits of the blocks given: the tone's offset from the S3's
    carrier, its level and the S3's gain index, before, with the bit inverted (median of 5 captures) and after."""
    blocks = [int(t, 16) for t in a] or [0x61, 0x66, 0x69, 0x6a, 0x6d]; rig = e7.Rig(s3p, c6p, "c6"); base = e7.med(rig.s, 9); cnt = {b: [0, 0, 0] for b in blocks}
    print(f"## C6 sends the vendor's test tone on Wi-Fi channel {e7.TCH}, backoff {e7.BACKOFF}; S3 receive test on channel {e7.CH}; baseline {e7.fmt(base)}", flush=True)
    for b, r, k in bits(blocks):
        try:
            b0 = e7.med(rig.s, 3)
            if e7.lost(b0, base): rig.up(); b0 = e7.med(rig.s, 3)
            was = rig.ana(b, r); rig.ana(b, r, was ^ 1 << k); m = e7.med(rig.s, 5); rig.ana(b, r, was); time.sleep(0.05); back = e7.med(rig.s, 3)
            gone = e7.lost(m, b0); hit = gone or abs(m["f"] - b0["f"]) >= 1e3 or abs(m["tone"] - b0["tone"]) >= 2 or abs(m["gain"] - b0["gain"]) >= 2; cnt[b][0 if hit else 1] += 1
            if hit: print(f"  {b:02x}.{r}[{k}] inverted: " + ("tone lost" if gone else f"shift {abs(m['f'] - b0['f']) / 1e3:.1f} kHz, tone level {m['tone'] - b0['tone']:+.1f} dB, gain index {m['gain'] - b0['gain']:+.1f}"), flush=True)
            if e7.lost(back, b0) or abs(back["f"] - b0["f"]) > 3e3: print("    does not return with the bit put back; boards started again", flush=True); rig.up()
        except e8.ERR as e:
            cnt[b][2] += 1; print(f"  {b:02x}.{r}[{k}] inverted: the firmware stops answering ({type(e).__name__}); boards started again", flush=True); rig.up()
    for b in blocks: print(f"## block {b:02x}: {cnt[b][0]} bits change the tone, {cnt[b][1]} do not, {cnt[b][2]} stop the firmware", flush=True)
    e7.fw(c6p, "esp32c6")

def part_txcheck(s3p, c6p, a):
    """txcheck FILE: every bit the tx part listed, twice more. Confirmed: the tone lost each time, or its level moving by 2 dB or more
    with the same sign each time, or its frequency by 1 kHz or more each time. One pass alone also catches other people's traffic."""
    import re
    todo = [(int(m[1], 16), int(m[2]), int(m[3]), l.strip()) for l in open(a[0]) for m in [re.match(r"\s+(\w\w)\.(\d+)\[(\d)\] inverted: (.*)", l)] if m]
    rig = e7.Rig(s3p, c6p, "c6"); base = e7.med(rig.s, 9); ok = 0
    print(f"## {len(todo)} bits of {a[0].rsplit('/', 1)[-1]}, two more trials each; baseline {e7.fmt(base)}", flush=True)
    for b, r, k, first in todo:
        try:
            out = []
            for _ in range(2):
                b0 = e7.med(rig.s, 3)
                if e7.lost(b0, base): rig.up(); b0 = e7.med(rig.s, 3)
                was = rig.ana(b, r); rig.ana(b, r, was ^ 1 << k); m = e7.med(rig.s, 5); rig.ana(b, r, was); time.sleep(0.05); back = e7.med(rig.s, 3)
                out.append(("lost", 0, 0) if e7.lost(m, b0) else ("", m["tone"] - b0["tone"], abs(m["f"] - b0["f"]) / 1e3))
                if e7.lost(back, b0): rig.up()
            f1 = "tone lost" in first; l1 = 0.0 if f1 else float(re.search(r"tone level ([+-][\d.]+)", first)[1]); s1 = 0.0 if f1 else float(re.search(r"shift ([\d.]+)", first)[1])
            lv = [l1] + [o[1] for o in out]; conf = (f1 and all(o[0] for o in out)) or (not f1 and not any(o[0] for o in out) and (all(v >= 2 for v in lv) or all(v <= -2 for v in lv) or (s1 >= 1 and all(o[2] >= 1 for o in out))))
            ok += conf; print(f"  {b:02x}.{r}[{k}] inverted: " + ("tone lost, 3 of 3" if conf and f1 else "tone level " + ", ".join(f"{v:+.1f}" for v in lv) + " dB" + (f"; shift {s1:.1f}, " + ", ".join(f"{o[2]:.1f}" for o in out) + " kHz" if s1 >= 1 else "") if not f1 else "tone lost once, then " + ", ".join(o[0] or f"{o[1]:+.1f} dB" for o in out)) + ("  <-- 3 of 3" if conf else "  (does not repeat)"), flush=True)
        except e8.ERR as e: print(f"  {b:02x}.{r}[{k}] inverted: the firmware stops answering ({type(e).__name__}); boards started again", flush=True); rig.up()
    print(f"## {ok} of {len(todo)} repeat"); e7.fw(c6p, "esp32c6")

if __name__ == "__main__":
    if len(sys.argv) < 4: sys.exit(__doc__)
    globals()["part_" + sys.argv[3]](sys.argv[1], sys.argv[2], sys.argv[4:])
