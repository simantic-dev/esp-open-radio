#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e253_weak.py PORT SNIFFER_PORT FROM TO [N] -- C6, no esp_btbb_enable(): with bits 29:24 of baseband +0x00c = 3e (e253_c6.py) every other writable
word alone written ones, zeros and inverted, N starts each (default 20) on channel 37; how many packets are from senders whose median level at the sniffer
is -70 dBm or weaker. The base setting is read every 10 words. Prints values with 35 % or more from weak senders. Counts only."""
import os; os.environ["POKE_CHIP"] = "esp32c6"
import collections, statistics as st, sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])
from fw_poke import Fw, MAC_SETUP, RST_CONF as RST
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU
M, B = 0x600a1000, 0x600a2000
f = Fw(sys.argv[1]); N = int(sys.argv[5]) if len(sys.argv) > 5 else 20
def reset(bits): r = f.r(RST)[0] & ~(0xf << 15); f.w(RST, r | bits << 15); f.w(RST, r)
f.cmd("m b"); reset(0xc); f.cmd("p b", 20); buf = int(f.cmd("b").split()[1], 16); reset(3)
for o, v in ((0x844, buf & 0xfff00000), (0x834, buf & 0xfffff), (0x200, 1), (0x508, 0), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff), (0x554, 0x65), (0x530, 1)) + MAC_SETUP: f.w(M + o, v)
sn = Sniffer(sys.argv[2]); sn.s.timeout = 0; time.sleep(0.2); sn.send(GO_IDLE); time.sleep(0.1); sn.send(0x17, bytes([1, 37])); time.sleep(0.1); sn.send(REQ_SCAN_CONT)
lev, got, spent = collections.defaultdict(list), collections.defaultdict(collections.Counter), collections.Counter()
def pump():
    if sn.s.in_waiting:
        for x in sn.read_packets():
            if len(x) >= 24 and x[5] == EVENT_PACKET_ADV_PDU and x[7] & 1: lev[bytes(x[6 + x[6]:])[7:13]].append(-x[9])
def arm(name, ws):
    old = [(o, f.r(B + o)[0]) for o, _ in ws]
    for o, v in ws: f.w(B + o, v)
    t = time.time()
    for _ in range(N):
        for x in (0x130, 0x10c, 0x104, 0x100): f.w(M + x, 0)
        f.cmd(f"u {M + 4:x} 1 {M + 0x10c:x} 1")
        if f.r(M + 0x130)[0]: w = f.r(buf, 2); got[name][(w[0] >> 16).to_bytes(2, "little") + w[1].to_bytes(4, "little")] += 1
        f.w(M + 0x10, 1); pump()
    spent[name] += time.time() - t
    for o, v in old: f.w(B + o, v)
T = []
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e253-c6-bt-baseband-table.txt"):
    x = l.split()
    if x and x[0] == "MACW" and int(x[4], 16) and x[1] != "+0x00c":
        o = int(x[1], 16)
        if o < 0x200 or 0x800 <= o < 0x900 or 0xc00 <= o < 0xd00: T.append((o, int(x[2], 16), int(x[4], 16)))
f.w(B + 0xc, f.r(B + 0xc)[0] & ~(0x3f << 24) | 0x3e << 24)
for _ in range(20): pump(); time.sleep(0.1)
for i, (o, d, m) in enumerate(T[int(sys.argv[3]):int(sys.argv[4])]):
    if i % 10 == 0: arm(f"base {i // 10}", ())
    for v in dict.fromkeys((d | m, d & ~m, d ^ m)): arm(f"+{o:#05x} <- {v:08x} (default {d:08x})", ((o, v),))
sn.send(GO_IDLE); med = {a: st.median(v) for a, v in lev.items()}; bw = bp = 0
for k in spent:
    p = sum(got[k].values()); w = sum(n for a, n in got[k].items() if med.get(a, -99) <= -70)
    if k.startswith("base"): bw += w; bp += p
    elif p >= N // 2 and w >= 0.35 * p: print(f"{k}: {w} weak of {p}")
print(f"base: {bw} weak of {bp}; words {sys.argv[3]} to {min(int(sys.argv[4]), len(T))} of {len(T)}")
