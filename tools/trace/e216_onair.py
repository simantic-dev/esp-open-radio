#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e216_onair.py PORT SNIFFER_PORT [OFFSET=VALUE,...] ... -- C5 Bluetooth MAC block: the bytes that are on air. PHY on, +0x200[0]
set, +0x50c = f, +0x508 = 0 (2402 MHz), the access address in +0x51c and +0x524, an ADV_NONCONN_IND (AdvA c0:ff:ee:c5:e2:15,
name "E215") in the firmware's RAM buffer. For the block set up like that and then for each further argument (writes added to
it), packets are sent for 6 s. The nRF Sniffer next to the board undoes channel 37's whitening (Core specification) on what it
hears; redoing it gives the bytes that were on air. From the frames that start with the advertising access address and are not
frames of the room (bad CRC here, or our AdvA): how many, the on-air bytes by majority over those frames, bit by bit, beside the
PDU as written with the CRC the Core specification gives for it, and their difference. Our own bytes only; no frame of the room
is printed. Own firmware fw/poke, own writes only."""
import sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU

M, RST, TICK = 0x600a1000, RST_CONF, TICK_ADDR
PDU = bytes.fromhex("420f" "15e2c5eeffc0" "020106" "050945323135")
SETUP = ((0x200, 1), (0x50c, 0xf), (0x508, 0), (0x51c, 0x89bed600), (0x524, 0x8e))
def whitening(ch, n):   # Core specification Vol 6 Part B 3.2: x^7 + x^4 + 1, position 0 = 1, positions 1..6 = channel index, MSB first
    reg = [1] + [(ch >> (5 - i)) & 1 for i in range(6)]; out = bytearray()
    for _ in range(n):
        b = 0
        for bit in range(8): o = reg[6]; b |= o << bit; reg = [o] + reg[:6]; reg[4] ^= o
        out.append(b)
    return bytes(out)
def crc24(data, init=0x555555):   # Core specification Vol 6 Part B 3.1.1, bits of each byte LSB first, CRC sent from position 23
    reg = [(init >> i) & 1 for i in range(24)]
    for byte in data:
        for bit in range(8):
            fb = ((byte >> bit) & 1) ^ reg[23]; reg = [fb] + reg[:23]
            for t in (1, 3, 4, 6, 9, 10): reg[t] ^= fb
    return sum(reg[23 - i] << i for i in range(24)).to_bytes(3, "little")
N = len(PDU) + 3; W = whitening(37, N); WANT = PDU + crc24(PDU)
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
for i in range(0, len(PDU), 4): f.w(buf + i, int.from_bytes(PDU[i:i + 4], "little"))
sn = Sniffer(sys.argv[2]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(REQ_SCAN_CONT)
def heard():
    out = []
    while sn.s.in_waiting:   # only what has arrived: the room never stops sending
        for x in sn.read_packets():
            if len(x) < 16 or x[5] != EVENT_PACKET_ADV_PDU or x[8] != 37: continue
            b = bytes(x[6 + x[6]:])
            if b[:4] == bytes.fromhex("d6be898e") and len(b) >= 5 + N and (not x[7] & 1 or PDU[2:8] in b): out.append(b[4:6] + b[7:5 + N])   # one byte follows the length
    return out
print("PDU as written, then its CRC: " + WANT.hex(), flush=True)
for arg in [""] + sys.argv[3:]:
    pre = tuple((int(a, 16), int(b, 16)) for a, b in (x.split("=") for x in arg.split(","))) if arg else ()
    f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff)
    for o, v in SETUP + pre: f.w(M + o, v)
    heard(); idle = sent = []
    for _ in range(12):
        f.cmd(f"d {TICK:x} 1 250", 5); idle = idle + heard()
        f.cmd(f"s 5dc {M + 0x10:x} 1 14 {M:x} 1 140", 5); sent = sent + heard()   # 1500 packets, one every 340 us
    air = bytes(sum((sum(b[i] ^ W[i] for b in sent if (b[i] ^ W[i]) >> bit & 1) and sum((b[i] ^ W[i]) >> bit & 1 for b in sent) * 2 > len(sent)) << bit for bit in range(8)) for i in range(N)) if sent else b""
    print((" ".join(f"+{o:#05x} <- {v:08x}" for o, v in pre) or "as set up") + f": {len(sent)} such frames while sending, {len(idle)} in the pauses", flush=True)
    if sent:
        print("   on air:        " + air.hex(), flush=True)
        print("   on air xor PDU: " + bytes(a ^ w for a, w in zip(air, WANT)).hex(), flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); sn.send(GO_IDLE); print("DONE")
