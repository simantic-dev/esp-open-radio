#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e215_air.py PORT SNIFFER_PORT [FIRST LAST [LEVEL]] (hex; LEVEL is the value of +0x50c, default 0) -- C5 Bluetooth MAC block: is anything on air, and what +0x508 selects. PHY on,
+0x200[0] set, +0x518 = 0003ffff (255 fixed bytes, the longest packet). For each value of +0x508 the firmware's `s` command sends
400 packets back to back (+0x010[0], 20 us, +0x000[0], 2300 us: on air more than nine tenths of the time if anything is sent)
while an nRF Sniffer next to the board counts the room's advertisements per advertising channel: CRC good, CRC good and weaker
than -80 dBm at the sniffer, and CRC bad. A window with nothing sent comes before every eighth value. A value at which one
channel's count collapses is a value at which the board is on that channel; the weak count is the one a weak board can move
(with the stock controller this board reaches the sniffer at -80 to -86 dBm, E211).
Counts only: no advertisement of the room is printed. Own firmware fw/poke, own writes only."""
import sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU

M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
first, last = (int(sys.argv[3], 16), int(sys.argv[4], 16)) if len(sys.argv) > 4 else (0, 0x7f)
level = int(sys.argv[5], 16) if len(sys.argv) > 5 else 0   # +0x50c
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
sn = Sniffer(sys.argv[2]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(REQ_SCAN_CONT)
def frames():
    """Advertisements heard since the last call: {channel: [CRC good, CRC good and weaker than -80 dBm, CRC bad]}."""
    n = {}
    while sn.s.in_waiting:   # only what has arrived: the room never stops sending
        for x in sn.read_packets():
            if len(x) < 16 or x[5] != EVENT_PACKET_ADV_PDU: continue
            c = n.setdefault(x[8], [0, 0, 0]); good = x[7] & 1; c[0] += good; c[1] += good and x[9] > 80; c[2] += not good
    return n
def show(n): return "  ".join("ch%d %3d weak %3d bad %2d" % (c, *n.get(c, [0, 0, 0])) for c in (37, 38, 39))
f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(buf, 0); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff)
f.w(M + 0x200, 1); f.w(M + 0x518, 0x0003ffff); f.w(M + 0x50c, level); time.sleep(1); frames()
for v in range(first, last + 1):
    if (v - first) % 8 == 0: f.cmd(f"d {TICK:x} 1 930", 5); print("nothing sent:      " + show(frames()), flush=True)
    f.w(M + 0x508, v); f.cmd(f"s 190 {M + 0x10:x} 1 14 {M:x} 1 8fc", 5); print(f"+0x508 = {v:#04x}:     " + show(frames()), flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); sn.send(GO_IDLE); print("DONE")
