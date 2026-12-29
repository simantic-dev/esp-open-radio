#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e216_whiten.py PORT SNIFFER_PORT [OFFSET=VALUE,... | words [OFFSET=VALUE,...] | bits OFFSET [OFFSET=VALUE,...]] -- C5 Bluetooth
MAC block: which word changes the bytes that go on air. PHY on, +0x200[0] set, +0x50c = f, +0x508 = 0 (channel 37, E216), the
access address in +0x51c (upper three bytes) and +0x524 (low byte), an ADV_NONCONN_IND (AdvA c0:ff:ee:c5:e2:15, name "E215")
in the firmware's RAM buffer. The nRF Sniffer next to the board undoes channel 37's whitening (Core specification) on what it
hears; redoing it gives the bytes that were on air. Packets are sent for 0.6 s and three numbers are taken from the frames on
channel 37: frames with a bad CRC, how many of those are our PDU as written (at most 8 wrong bits in its first 8 bytes: not
whitened), and frames with a good CRC that carry our AdvA (whitened as the specification says).
No argument: the block as set up above, twice. OFFSET=VALUE,...: those writes added. words: every writable word of
docs/reference/e213-c5-bt-mac-table.txt inverted alone (the words this set-up needs are left out), printed when fewer than 4
frames are our PDU as written. bits OFFSET: the same for each writable bit of one word. Writes given after words or bits are
added to every try. Counts only. Own firmware fw/poke, own writes only."""
import sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU

M, RST = 0x600a1000, RST_CONF
PDU = bytes.fromhex("420f" "15e2c5eeffc0" "020106" "050945323135")
SETUP = {0x200: 1, 0x50c: 0xf, 0x508: 0, 0x51c: 0x89bed600, 0x524: 0x8e}
KEEP = set(SETUP) | {0x304, 0x52c, 0x514, 0x518, 0x534, 0x830, 0x844, 0x800, 0x650}   # inverting these whole stops or reshapes the packet
def whitening(ch, n):   # Core specification Vol 6 Part B 3.2: x^7 + x^4 + 1, position 0 = 1, positions 1..6 = channel index, MSB first
    reg = [1] + [(ch >> (5 - i)) & 1 for i in range(6)]; out = bytearray()
    for _ in range(n):
        b = 0
        for bit in range(8): o = reg[6]; b |= o << bit; reg = [o] + reg[:6]; reg[4] ^= o
        out.append(b)
    return bytes(out)
W = whitening(37, 8)
assert W.hex() == "8dd257a13da766b0"   # the sequence that turned the sniffer's bytes back into our PDU in E216
table = {}
for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e213-c5-bt-mac-table.txt"):
    if l.startswith("MACW"): t = l.split(); table[int(t[1], 16)] = (int(t[2], 16), int(t[4], 16))
def writes(arg): return tuple((int(a, 16), int(b, 16)) for a, b in (x.split("=") for x in arg.split(",")))
mode = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] in ("words", "bits") else ""
rest = sys.argv[(4 if mode == "words" else 5 if mode == "bits" else 3):]; extra = writes(rest[0]) if rest else ()
f = Fw(sys.argv[1]); f.cmd("m b"); print(f.cmd("p b", 20), flush=True); rst = f.r(RST)[0]; buf = int(f.cmd("b").split()[1], 16)
for i in range(0, len(PDU), 4): f.w(buf + i, int.from_bytes(PDU[i:i + 4], "little"))
sn = Sniffer(sys.argv[2]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(REQ_SCAN_CONT)
def heard():
    out = []
    while sn.s.in_waiting:   # only what has arrived: the room never stops sending
        for x in sn.read_packets():
            if len(x) >= 16 and x[5] == EVENT_PACKET_ADV_PDU and x[8] == 37: out.append((x[7] & 1, bytes(x[6 + x[6]:])))
    return out
def run(pre):
    f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x830, buf & 0xfffff)
    for o, v in tuple(SETUP.items()) + extra + tuple(pre): f.w(M + o, v)
    heard(); fr = []
    for _ in range(4): f.cmd(f"s 1ae {M + 0x10:x} 1 14 {M:x} 1 154", 5); fr += heard()
    bad = [b for ok, b in fr if not ok and len(b) > 13]
    plain = sum(sum(bin(x ^ w ^ p).count("1") for x, w, p in zip(b[4:6] + b[7:13], W, PDU)) <= 8 for b in bad)   # one byte follows the length
    return plain, f"{len(bad)} bad CRC, {plain} of them our PDU not whitened, {sum(ok and PDU[2:8] in b for ok, b in fr)} good CRC with our AdvA"
name = " ".join(f"+{o:#05x} <- {v:08x}" for o, v in extra) or "as set up"
for _ in range(2): print(name + ": " + run(())[1], flush=True)
for off, (dflt, mask) in sorted(table.items()) if mode else ():
    dflt = dict(tuple(SETUP.items()) + extra).get(off, dflt)
    if mode == "words" and mask and off not in KEEP:
        n, r = run(((off, dflt ^ mask),))
        if n < 4: print(f"WORD +{off:#05x} <- {dflt ^ mask:08x}: " + r, flush=True)
    for b in range(32) if mode == "bits" and off == int(sys.argv[4], 16) else ():
        if not mask >> b & 1: continue
        n, r = run(((off, dflt ^ 1 << b),))
        if n < 4: print(f"BIT +{off:#05x}[{b}] <- {~dflt >> b & 1}: " + r, flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); sn.send(GO_IDLE); print("DONE")
