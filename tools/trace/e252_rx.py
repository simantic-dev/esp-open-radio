#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e252_rx.py PORT SNIFFER_PORT [ROUNDS [OFFSET=VALUE[+OFFSET=VALUE...] ...]] -- C5 (C6 with POKE_CHIP=esp32c6): how weak a sender is still received with the baseband at its reset default, with each of the four
writes of E250 (or those given), and after esp_btbb_enable(). Channel 37, sniffer locked to it. The first arms take turns, 40 starts each; the call comes last,
the same number of starts. Every packet with a good CRC is put in a 5 dB bin by its sender's median level at the sniffer in this run.
Counts only; no address is printed. Own firmware fw/poke, own writes only; nothing is read from the baseband block after the call."""
import collections, statistics as st, sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])
from fw_poke import Fw, MAC_SETUP, RST_CONF as RST
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU
M, B = 0x600a1000, 0x600a2000
f = Fw(sys.argv[1]); rounds = int(sys.argv[3]) if len(sys.argv) > 3 else 4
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
    for _ in range(40):
        for x in (0x130, 0x10c, 0x104, 0x100): f.w(M + x, 0)
        f.cmd(f"u {M + 4:x} 1 {M + 0x10c:x} 1")
        if f.r(M + 0x130)[0]: w = f.r(buf, 2); got[name][(w[0] >> 16).to_bytes(2, "little") + w[1].to_bytes(4, "little")] += 1
        f.w(M + 0x10, 1); pump()
    spent[name] += time.time() - t
    for o, v in old: f.w(B + o, v)
W = {"default": (), "+0x82c = 0": ((0x82c, 0),), "+0x844 = 1fffffff": ((0x844, 0x1fffffff),), "+0x8a0 = 3fffffff": ((0x8a0, 0x3fffffff),), "+0x8a8 = 1ffff": ((0x8a8, 0x1ffff),)}
if sys.argv[4:]: W = {"default": (), **{a: tuple(tuple(int(x, 16) for x in y.split("=")) for y in a.split("+")) for a in sys.argv[4:]}}
for _ in range(rounds):
    for k, w in W.items(): arm(k, w)
f.cmd("e", 20)
for _ in range(rounds): arm("esp_btbb_enable()", ())
sn.send(GO_IDLE); med = {a: st.median(v) for a, v in lev.items()}; edges = range(-20, -101, -5)
bins = [e for e in edges if any(e - 5 < m <= e for m in med.values())]
print("senders at the sniffer, per 5 dB: " + ", ".join(f"{e}: {sum(e - 5 < m <= e for m in med.values())}" for e in bins))
for k in got: print(f"{k:18s} {sum(got[k].values()):4d} packets, {len(got[k]):2d} senders, {spent[k]:.0f} s | per bin " + " ".join(f"{e}:{sum(n for a, n in got[k].items() if a in med and e - 5 < med[a] <= e)}" for e in bins) + f" | not at the sniffer {sum(n for a, n in got[k].items() if a not in med)} | at -70 dBm or weaker {sum(n for a, n in got[k].items() if med.get(a, -99) <= -70)} | weakest {min((med[a] for a in got[k] if a in med), default=0):.0f} dBm")
