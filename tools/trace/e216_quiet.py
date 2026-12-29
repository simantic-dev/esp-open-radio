#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e216_quiet.py PORT SNIFFER_PORT LEVEL VALUES ROUNDS -- C5 Bluetooth MAC block: is the board on air, by which advertisements of the room
it blocks. As tools/trace/e215_air.py (255-byte packets back to back, 0.93 s per window), but a few values of +0x508 (hex,
commas) are each repeated ROUNDS times in turn with windows in which nothing is sent, at +0x50c = LEVEL (hex). Per value and
advertising channel, mean per window: frames with a good CRC, those of them weaker than -80 dBm at the sniffer, frames with a
bad CRC. Counts only. Own firmware fw/poke, own writes only."""
import sys, time, statistics as st
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU
M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
level = int(sys.argv[3], 16); vals = [None] + [int(x, 16) for x in sys.argv[4].split(",")]; rounds = int(sys.argv[5])
f = Fw(sys.argv[1]); f.cmd("m b"); f.cmd("p b", 20); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
sn = Sniffer(sys.argv[2]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(REQ_SCAN_CONT)
def frames():
    n = {}
    while sn.s.in_waiting:
        for x in sn.read_packets():
            if len(x) < 16 or x[5] != EVENT_PACKET_ADV_PDU: continue
            c = n.setdefault(x[8], [0, 0, 0]); good = x[7] & 1; c[0] += good; c[1] += good and x[9] > 80; c[2] += not good
    return n
f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(buf, 0); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff)
f.w(M + 0x200, 1); f.w(M + 0x518, 0x0003ffff); f.w(M + 0x50c, level); time.sleep(1); frames()
acc = {v: [] for v in vals}
for r in range(rounds):
    for v in vals:
        if v is None: f.cmd(f"d {TICK:x} 1 930", 5)
        else: f.w(M + 0x508, v); f.cmd(f"s 190 {M + 0x10:x} 1 14 {M:x} 1 8fc", 5)
        acc[v].append(frames())
for v in vals:
    out = []
    for ch in (37, 38, 39):
        g = [n.get(ch, [0, 0, 0])[0] for n in acc[v]]; w = [n.get(ch, [0, 0, 0])[1] for n in acc[v]]; b = [n.get(ch, [0, 0, 0])[2] for n in acc[v]]
        out.append(f"ch{ch} good {st.mean(g):5.1f} weak {st.mean(w):4.1f} (sd {st.pstdev(w):.1f}) bad {st.mean(b):4.1f}")
    print(("nothing sent" if v is None else f"+0x508 = {v:#04x}") + f", {rounds} windows, +0x50c = {level:#x}: " + "  ".join(out), flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); sn.send(GO_IDLE); print("DONE")
