#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e216_addr.py PORT SNIFFER_PORT [FIRST [LAST [LEVEL [VALUES]]]] (LEVEL: value of +0x50c, hex, default 0; VALUES: values of
+0x508, hex with commas, default the 11 below) -- C5 Bluetooth MAC block: which words hold the access address. PHY on, +0x200[0]
set, an ADV_NONCONN_IND (AdvA c0:ff:ee:c5:e2:15, name "E215") in the firmware's RAM buffer. The advertising access address
8e89bed6 (Core specification) is written to the four 32-bit words +0x51c..+0x528 and to +0x530 in every way listed below; for each
way the firmware's `s` command sends 430 packets on each of 11 values of +0x508 (the Core specification's advertising
frequencies read as MHz above 2400, as half of that, as RF channel number and as channel index) while an nRF Sniffer next to
the board listens. The sniffer needs only frequency and address to be right to report a frame, and frames of ours are all the
same, so a way is a hit when one frame body repeats (bad CRC counted too) or the AdvA is seen. Per way: frames heard, frames
with bad CRC, how often the most common bad-CRC body repeats, frames with our AdvA. A body is printed only for a hit.
Own firmware fw/poke, own writes only."""
import sys, time, collections
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU

M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
WORDS, FREQS = (0x51c, 0x520, 0x524, 0x528), (2, 26, 80, 1, 13, 40, 0, 12, 39, 37, 38)
PDU = bytes.fromhex("420f" "15e2c5eeffc0" "020106" "050945323135")
AA = bytes.fromhex("d6be898e")   # 8e89bed6 in the order it is sent
def rev(b): return bytes(int(f"{x:08b}"[::-1], 2) for x in b)
def le(b): return int.from_bytes(b, "little")
def be(b): return int.from_bytes(b, "big")
ways = []
for tag, a in (("", AA), ("bits reversed, ", rev(AA))):
    for r in range(4):
        for nm, enc in (("first byte low", le), ("first byte high", be)):
            ways.append((f"{tag}all four words the same, bytes rotated by {r}, {nm}", {w: enc(a[r:] + a[:r]) for w in WORDS}, 0))
    for order, three, one in (("three bytes then one", a[:3], a[3]), ("one byte then three", a[1:], a[0])):
        for nm, val in (("low", le(three)), ("high", le(three) << 8), ("low, reversed", be(three)), ("high, reversed", be(three) << 8)):
            for k in range(15):   # bit i set: word i holds the single byte in all four places
                ways.append((f"{tag}{order}, the three {nm}, single byte in +0x530 and in words {k:04b}",
                             {w: (one * 0x01010101 if k >> i & 1 else val) for i, w in enumerate(WORDS)}, one))
first = int(sys.argv[3]) if len(sys.argv) > 3 else 0; last = int(sys.argv[4]) if len(sys.argv) > 4 else len(ways) - 1
level = int(sys.argv[5], 16) if len(sys.argv) > 5 else 0   # +0x50c, 5 bits, reaches the front end on this start (E215)
if len(sys.argv) > 6: FREQS = tuple(int(x, 16) for x in sys.argv[6].split(","))
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
for i in range(0, len(PDU), 4): f.w(buf + i, le(PDU[i:i + 4]))
sn = Sniffer(sys.argv[2]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(REQ_SCAN_CONT)
def heard():
    """Frames since the last call: all, bad CRC, repeats of the most common bad-CRC body and that body, frames with our AdvA."""
    n = bad = ours = 0; bodies = collections.Counter()
    while sn.s.in_waiting:   # only what has arrived: the room never stops sending
        for x in sn.read_packets():
            if len(x) < 16 or x[5] != EVENT_PACKET_ADV_PDU: continue
            body = bytes(x[6 + x[6]:]); n += 1; ours += PDU[2:8] in body
            if not x[7] & 1: bad += 1; bodies[(x[8], body)] += 1
    top = bodies.most_common(1)
    return n, bad, (top[0][1] if top else 0), (top[0][0] if top else None), ours
def send(words, single, freqs=FREQS):
    f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff); f.w(M + 0x200, 1)
    for w, v in words.items(): f.w(M + w, v)
    f.w(M + 0x530, single); f.w(M + 0x50c, level)
    for v in freqs: f.w(M + 0x508, v); f.cmd(f"s 1ae {M + 0x10:x} 1 14 {M:x} 1 154", 5)
time.sleep(1); heard()
for _ in range(3): f.cmd(f"d {TICK:x} 1 1700", 5); n, bad, rep, _, ours = heard(); print(f"nothing sent: {n} frames, {bad} bad CRC, most common bad body {rep} times, our AdvA {ours}", flush=True)
for i in range(first, last + 1):
    name, words, single = ways[i]; send(words, single); n, bad, rep, body, ours = heard()
    hit = rep >= 4 or ours
    print(f"{'HIT ' if hit else ''}way {i}: {name}: {n} frames, {bad} bad CRC, most common bad body {rep} times, our AdvA {ours}"
          + (f"; channel {body[0]} body {body[1].hex()}" if hit and body else ""), flush=True)
    if not hit: continue
    for v in FREQS:   # which value of +0x508 it was
        send(words, single, (v,) * 4); n, bad, rep, body, ours = heard()
        print(f"   +0x508 = {v}: {n} frames, {bad} bad CRC, most common bad body {rep} times, our AdvA {ours}" + (f"; channel {body[0]}" if body and rep >= 4 else ""), flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); sn.send(GO_IDLE); print("DONE")
