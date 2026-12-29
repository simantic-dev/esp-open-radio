#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e216_adv.py PORT SNIFFER_PORT [LEVEL ...] -- C5 Bluetooth MAC block: an advertisement on channel 37 from our own register
writes, and what +0x50c does to its level. PHY on. Written by us and nothing else in the MAC block: the packet's place in RAM
(+0x844, +0x830), +0x200[0], +0x508 = 0 (2402 MHz), the access address 8e89bed6 as +0x51c = 89bed600 and +0x524 = 8e, whitening
on (+0x518[25]) with start value +0x554 = 65 (40 hex plus channel index 37). CRC polynomial and start value are the reset
defaults. The packet is an ADV_NONCONN_IND with AdvA c0:ff:ee:c5:e2:15 and no data (11 bytes with the CRC, so that most copies
arrive whole at the edge of the sniffer's range). For each value of +0x50c (all 32, or those given in hex) the firmware sends for
about 1 s and the nRF Sniffer next to the board reports: frames on channel 37 that are ours (header 42 and at least 4 of the 6
AdvA bytes), how many of them pass the CRC, and their level at the sniffer. Last, the same advertisement with flags and the
name "E215" at +0x50c = f, decoded by the parser of tools/sniff.py; then that one on channels 38 and 39 at three candidate
values of +0x508 each. Counts and our own bytes only.
Own firmware fw/poke, own writes only."""
import sys, time, statistics
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU, PDU_TYPE, parse_adv, decode_ad

M, RST = 0x600a1000, RST_CONF
PDU = bytes.fromhex("4206" "15e2c5eeffc0"); NAMED = bytes.fromhex("420f" "15e2c5eeffc0" "020106" "050945323135")   # flags, name "E215"
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
def load(pdu):
    for i in range(0, len(pdu), 4): f.w(buf + i, int.from_bytes(pdu[i:i + 4], "little"))
load(PDU)
sn = Sniffer(sys.argv[2]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(REQ_SCAN_CONT)
def heard():
    out = []
    while sn.s.in_waiting:   # only what has arrived: the room never stops sending
        for x in sn.read_packets():
            if len(x) < 16 or x[5] != EVENT_PACKET_ADV_PDU or x[8] != chan: continue
            b = bytes(x[6 + x[6]:])
            if len(b) >= 13 and b[4] == PDU[0] and sum(p == q for p, q in zip(b[7:13], PDU[2:8])) >= 4: out.append((x[7] & 1, x[9], b, bytes(x[6:])))
    return out
chan = 37
def send(level, gap, value=0):   # value: +0x508; the whitening start value follows chan
    f.w(RST, rst | 3 << 15); f.w(RST, rst)
    for o, v in ((0x844, buf & 0xfff00000), (0x830, buf & 0xfffff), (0x200, 1), (0x508, value), (0x51c, 0x89bed600), (0x524, 0x8e),
                 (0x518, 0x020300ff), (0x554, 0x40 | chan), (0x50c, level)): f.w(M + o, v)
    heard(); fr = []
    for _ in range(6): f.cmd(f"s 258 {M + 0x10:x} 1 14 {M:x} 1 {gap:x}", 5); fr += heard()   # 600 packets each
    return fr
shown = False
for level in ([int(x, 16) for x in sys.argv[3:]] or range(32)):
    fr = send(level, 240)   # one packet every 260 us
    good = [x for x in fr if x[0]]
    print(f"+0x50c = {level:#04x}: {len(fr)} frames of ours, {len(good)} with a good CRC"
          + (f", level at the sniffer -{statistics.median(x[1] for x in fr):.0f} dBm (median), -{min(x[1] for x in fr)} dBm (best)" if fr else ""), flush=True)
    if good and not shown: shown = True; print("   a frame with a good CRC, access address first, as the sniffer gives it: " + good[0][2].hex(), flush=True)
load(NAMED); good = [x for x in send(0xf, 320) if x[0]]; p = parse_adv(good[0][3]) if good else None
print(f"with flags and the name, +0x50c = 0xf: {len(good)} frames with a good CRC" + (f"; tools/sniff.py reads the first as ch{p['chan']} {p['rssi']} dBm "
      f"AA={p['aa']:08x} {PDU_TYPE.get(p['ptype'])} {p['addr']} {decode_ad(p['data'])}" if p else ""), flush=True)
for chan, values in ((38, (12, 24, 26)), (39, (39, 78, 80))):   # 2426 and 2480 MHz as a step of 2 MHz from 2402, of 1 MHz, and as MHz above 2400
    for v in values: print(f"channel {chan}, +0x554 = {0x40 | chan:#x}, +0x508 = {v}: {sum(x[0] for x in send(0xf, 320, v))} frames with a good CRC", flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); sn.send(GO_IDLE); print("DONE")
