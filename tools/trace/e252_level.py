#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e252_level.py PORT SNIFFER_PORT phy|c6|c6words|c6try|power|words [FROM TO] -- C5: what changes the level of our own packets at an nRF Sniffer locked to
channel 37. The packet is E216's ADV_NONCONN_IND (AdvA c0:ff:ee:c5:e2:15), sent by our own writes every 400 us for about 0.2 s per reading.
  phy     the PHY enabled for Bluetooth; then for Wi-Fi too; then esp_btbb_enable() (public calls; what they write is not recorded)
  c6      ESP32-C6 (POKE_CHIP=esp32c6): no call; bits 29:24 of baseband +0x00c = 3e and +0x8c8 = 0 (E253); after esp_btbb_enable()
  c6words FROM TO: ESP32-C6, no call, the two writes made: each writable word alone written ones, zeros, inverted; prints what is heard at all
  c6try VALUE ...: ESP32-C6, as c6words, +0x008 at each value (hex)
  power   +0x50c from 0 to 31, or to FROM - 1 when given (the bench C6 drops its USB hub at 0xf)
  words   each writable word of the baseband block (default and mask from e199) alone written ones, zeros, inverted; prints the readings 4 dB
          or more from the default's, which is read again every 8 words
Readings: frames of ours with a good CRC, median level. Own firmware fw/poke, own writes only."""
import statistics as st, sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])
from fw_poke import CHIP, Fw, MAC_SETUP, RST_CONF as RST
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU
M, B = 0x600a1000, 0x600a2000
PDU = bytes.fromhex("4206" "15e2c5eeffc0")
f = Fw(sys.argv[1]); mode = sys.argv[3]
def reset(bits): r = f.r(RST)[0] & ~(0xf << 15); f.w(RST, r | bits << 15); f.w(RST, r)
f.cmd("m b"); reset(0xc); f.cmd("p b", 20); buf = int(f.cmd("b").split()[1], 16)
for i in range(0, 8, 4): f.w(buf + i, int.from_bytes(PDU[i:i + 4], "little"))
def mac(level=0xf):
    reset(3)
    for o, v in ((0x844, buf & 0xfff00000), (0x830, buf & 0xfffff), (0x200, 1), (0x508, 0), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff), (0x554, 0x65), (0x50c, level)) + MAC_SETUP: f.w(M + o, v)
mac()
sn = Sniffer(sys.argv[2]); time.sleep(0.2); sn.send(GO_IDLE); time.sleep(0.1); sn.send(0x17, bytes([1, 37])); time.sleep(0.1); sn.send(REQ_SCAN_CONT); time.sleep(0.3)   # 0x17: advertising channel hop sequence
def heard():
    out = []
    while sn.s.in_waiting:
        for x in sn.read_packets():
            if len(x) >= 24 and x[5] == EVENT_PACKET_ADV_PDU and x[7] & 1 and bytes(x[6 + x[6]:])[7:13] == PDU[2:]: out.append(-x[9])
    return out
def level(n=2):
    heard()
    for _ in range(n): f.cmd(f"s ff {M + 0x10:x} 1 14 {M:x} 1 17c")
    time.sleep(0.03); v = heard(); return (len(v), st.median(v) if v else None)
show = lambda r: f"{r[0]:4d} good" + (f", {r[1]:.0f} dBm" if r[0] else "")
if mode == "phy":
    for k in range(3): print("PHY for Bluetooth:       ", show(level(4)), flush=True)
    f.cmd("p", 20); mac(); print("and for Wi-Fi:           ", show(level(4)), flush=True)
    f.cmd("e", 20); mac(); print("and esp_btbb_enable():   ", show(level(4)), flush=True)
    f.w(M + 0x50c, 0); print("null, +0x50c = 0:        ", show(level(4)), flush=True)
if mode == "c6":
    print("no call:               ", show(level(4)), flush=True)
    f.w(B + 0xc, f.r(B + 0xc)[0] & ~(0x3f << 24) | 0x3e << 24); f.w(B + 0x8c8, 0); print("our two writes:        ", show(level(4)), flush=True)
    f.cmd("e", 20); mac(); print("after esp_btbb_enable():", show(level(4)), flush=True)
if mode == "c6words":
    T = []
    for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e253-c6-bt-baseband-table.txt"):
        x = l.split()
        if x and x[0] == "MACW" and int(x[4], 16):
            o = int(x[1], 16)
            if o < 0x200 or 0x800 <= o < 0x900 or 0xc00 <= o < 0xd00: T.append((o, int(x[2], 16), int(x[4], 16)))
    f.w(B + 0xc, f.r(B + 0xc)[0] & ~(0x3f << 24) | 0x3e << 24); f.w(B + 0x8c8, 0); a, b = int(sys.argv[4]), int(sys.argv[5]); print("base:", show(level()), flush=True)
    for o, d, m in T[a:b]:
        for v in dict.fromkeys((d | m, d & ~m, d ^ m)):
            old = f.r(B + o)[0]; f.w(B + o, v); r = level(1); f.w(B + o, old)
            if r[0]: print(f"+{o:#05x} <- {v:08x} (default {d:08x}): {show(r)} of 255", flush=True)
    print(f"base: {show(level())}; words {a} to {min(b, len(T))} of {len(T)}")
if mode == "c6try":
    f.w(B + 0xc, f.r(B + 0xc)[0] & ~(0x3f << 24) | 0x3e << 24); f.w(B + 0x8c8, 0)
    for v in sys.argv[4:]: f.w(B + 8, int(v, 16)); print(f"+0x008 = {int(v, 16):08x}: {show(level())} of 510", flush=True)
if mode == "power":
    if CHIP == "esp32c6": f.w(B + 8, f.r(B + 8)[0] & ~(1 << 19))   # bit 19 clear: the block transmits (E253)
    for v in range(int(sys.argv[4], 0) if len(sys.argv) > 4 else 32): f.w(M + 0x50c, v); print(f"+0x50c = {v:#04x}: {show(level())}", flush=True)
if mode == "words":
    T = []
    for l in open(__file__.rsplit("/", 3)[0] + "/docs/reference/e199-c5-bt-block.txt"):
        x = l.split()
        if x and x[0] == "MASK":
            o, m = int(x[1], 16) - B, int(x[x.index("writable") + 1], 16)
            if m and (o < 0x200 or 0x800 <= o < 0xa00 or 0xc00 <= o < 0xd00): T.append((o, int(x[3], 16), m))
    a, b = int(sys.argv[4]), int(sys.argv[5])
    for i, (o, d, m) in enumerate(T[a:b]):
        if i % 8 == 0: base = level(); print(f"default: {show(base)}", flush=True)
        for v in dict.fromkeys((d | m, d & ~m, d ^ m)):
            if v == d: continue
            f.w(B + o, v); r = level(1); f.w(B + o, d)
            if not r[0] or abs(r[1] - base[1]) >= 4: print(f"+{o:#05x} <- {v:08x} (default {d:08x}): {show(r)}", flush=True)
    print(f"default: {show(level())}; words {a} to {min(b, len(T))} of {len(T)}")
sn.send(GO_IDLE)
