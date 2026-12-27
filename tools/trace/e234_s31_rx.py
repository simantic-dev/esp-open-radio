#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e234_s31_rx.py PORT [N] -- S31 Bluetooth MAC (0x20101000): receive the room's advertisements through our own writes (E217's sequence with
the S31's words), and find by comparison which words say the CRC was good and hold the received CRC. The CRC is computed here from the
bytes in RAM. Runs: as set up, then controls. No byte of a received packet is printed. Own firmware fw/poke, own writes only."""
import sys, collections
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw
B, RST = 0x20101000, 0x20109c10
EV = (0x430, 0x434, 0x438, 0x43c, 0x440, 0x444, 0x448, 0x44c, 0x450, 0x454, 0x458, 0x45c, 0x460, 0x464, 0x468, 0x46c, 0x470, 0x474, 0x478, 0x47c)
def crc24(data, reg=None):   # as e217_rx.py; returned with the first bit on air in bit 23
    reg = [(0x555555 >> i) & 1 for i in range(24)]
    for byte in data:
        for bit in range(8):
            fb = ((byte >> bit) & 1) ^ reg[23]; reg = [fb] + reg[:23]
            for t in (1, 3, 4, 6, 9, 10): reg[t] ^= fb
    return sum(reg[23 - i] << (23 - i) for i in range(24))
N = int(sys.argv[2]) if len(sys.argv) > 2 else 60
f = Fw(sys.argv[1]); f.cmd("m b"); f.w(RST, 3 << 17); f.w(RST, 0); f.cmd("p b", 20)
buf = int(f.cmd("b").split()[1], 16); W = lambda o, v: f.w(B + o, v)
rd = lambda: [w for o in range(0, 0x1000, 0x100) for w in f.r(B + o, 64)]
def setup(ch=37, mhz=0, extra=()):
    f.w(RST, 3 << 15); f.w(RST, 0); W(0x074, buf & 0xffc00000); W(0x834, (buf & 0x3fffff) >> 2)
    for o, v in ((0x4b0, 1), (0x508, mhz), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff), (0x554, 0x40 | ch), (0x530, 1), *extra): W(o, v)
def one():
    """one start: None after 100 ms without an end event, else the PDU in RAM"""
    for o in EV: W(o, 0)
    W(0x410, 1); W(0x450, 0); f.w(buf, 0); u = f.cmd(f"u {B + 0x404:x} 1 {B + 0x43c:x} 1").split()
    if u[1] == "0" or not f.r(B + 0x434)[0]: return None
    n = 2 + (f.r(buf)[0] >> 8 & 0xff); return b"".join(v.to_bytes(4, "little") for v in f.r(buf, (n + 3) // 4))[:n]
def run(name, n, words=(), **k):
    setup(**k); rows = []
    for _ in range(n):
        p = one()
        if p: rows.append((p, crc24(p), f.r(B + 0x400, 64) if words is None else {o: f.r(B + o)[0] for o in words}))
        elif len(rows) == 0 and _ == 9: n = 10; break
    print(f"{name}: {len(rows)} of {n} starts ended with a packet", flush=True); return rows
print("no baseband call yet:"); run("  channel 37", 10); f.cmd("e", 20)
setup(); d0 = rd(); p = one(); d1 = rd(); print("words changed by one receive:", " ".join(f"+{4 * i:03x}" for i in range(1024) if d0[i] != d1[i] and 4 * i not in EV))
cand = [4 * i for i in range(1024) if d0[i] != d1[i] and 4 * i not in EV]
rows = run("channel 37", N, words=tuple(cand) + EV)
if rows:
    for o in cand:
        eq = sum(r[2][o] & 0xffffff == r[1] for r in rows)
        if eq > len(rows) // 4: print(f"  +{o:03x} equals the specification's CRC of the bytes in RAM in {eq} of {len(rows)}"); crcw = o
    good = [r[2][crcw] & 0xffffff == r[1] for r in rows]
    for o in cand + list(EV):
        g, b = {r[2][o] for r, ok in zip(rows, good) if ok}, {r[2][o] for r, ok in zip(rows, good) if not ok}
        if len(g) < 4 and o != crcw: print(f"  +{o:03x}: CRC good {sum(good)}x {sorted(map(hex, g))}  bad {len(good) - sum(good)}x {sorted(map(hex, b))[:4]}")
    T = {0: "ADV_IND", 1: "DIRECT", 2: "NONCONN", 3: "SCAN_REQ", 4: "SCAN_RSP", 5: "CONNECT_IND", 6: "SCAN_IND", 7: "EXT"}
    print("  PDU types, CRC good:", dict(collections.Counter(T.get(r[0][0] & 15, "?") for r, ok in zip(rows, good) if ok)))
    for name, k in (("channel 38", dict(ch=38, mhz=24)), ("channel 39", dict(ch=39, mhz=78)), ("+0x508 = 12 (no advertising channel)", dict(mhz=12)),
                    ("+0x530 = 0", dict(extra=((0x530, 0),))), ("address inverted", dict(extra=((0x51c, 0x76412900),)))):
        r = run(name, 30, words=(crcw,), **k)
        if r: print("   CRC good:", sum(x[2][crcw] & 0xffffff == x[1] for x in r))
