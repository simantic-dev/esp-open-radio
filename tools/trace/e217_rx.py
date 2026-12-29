#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e217_rx.py PORT SNIFFER_PORT [N [nobb] [OFFSET=VALUE,...] ...] -- C5 Bluetooth MAC block: receiving the room's advertisements through our
own writes. The baseband block reset to its default, PHY on (firmware command p b), then ESP-IDF's public esp_btbb_enable()
(command e; vendor library, what it writes is not recorded), as ESP-IDF's bt.c does after esp_phy_enable. The words of E216 for channel 37 (frequency +0x508, access address +0x51c and
+0x524, whitening +0x518[25] and +0x554), the receive enable of that address +0x530 = 1, the receive pointer +0x834 (low 20 bits;
top 12 bits in +0x844) at the firmware's RAM buffer, +0x200[0] set. N times (default 100): the event words cleared, +0x004[0]
written, the end event +0x10c awaited for at most 100 ms on the chip, +0x010[0] written.
Per run of N starts, counts only: starts that ended with a packet (the address event +0x104 set) and starts that ended without one
(+0x860 is printed for those); for the packets, the event words that were set, the value of +0x400,
whether +0x40c equals the CRC the Core specification gives for the bytes in RAM (start value 555555), PDU types and the range of
the length byte; and how many of the packets are ones the nRF Sniffer next to the board heard with a good CRC during the run
(same header, length and first six payload bytes). Each further argument is one more run with those writes added. With nobb
among them esp_btbb_enable() is not called: nothing is received then (E217).
No byte of a received packet is printed. Own firmware fw/poke, own writes only."""
import sys, time, collections
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke and sniff
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU, PDU_TYPE

M, RST = 0x600a1000, RST_CONF
SETUP = ((0x200, 1), (0x508, 0), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff), (0x554, 0x65), (0x530, 1))
EVENTS = (0x100, 0x104, 0x108, 0x10c, 0x110, 0x130, 0x13c)
def crc24(data, init=0x555555):   # Core specification Vol 6 Part B 3.1.1, bits of each byte LSB first; returned as the three bytes on air
    reg = [(init >> i) & 1 for i in range(24)]
    for byte in data:
        for bit in range(8):
            fb = ((byte >> bit) & 1) ^ reg[23]; reg = [fb] + reg[:23]
            for t in (1, 3, 4, 6, 9, 10): reg[t] ^= fb
    return sum(reg[23 - i] << i for i in range(24)).to_bytes(3, "little")
assert crc24(bytes.fromhex("420f15e2c5eeffc0020106050945323135")).hex() == "97f5b9"   # the CRC our own packet had on air in E216
def rev24(v): return int(f"{v:024b}"[::-1], 2)
FORMS = {"on-air bytes, first in bits 7:0": lambda c: int.from_bytes(c, "little"), "on-air bytes, first in bits 23:16": lambda c: int.from_bytes(c, "big"),
         "on-air bits, first in bit 0": lambda c: rev24(int.from_bytes(bytes(int(f"{b:08b}"[::-1], 2) for b in c), "big")),
         "on-air bits, first in bit 23": lambda c: int.from_bytes(bytes(int(f"{b:08b}"[::-1], 2) for b in c), "big")}
N = int(sys.argv[3]) if len(sys.argv) > 3 else 100
f = Fw(sys.argv[1]); f.cmd("m b"); rst = f.r(RST)[0]; f.w(RST, rst | 3 << 17); f.w(RST, rst)   # baseband block back to its default: a chip reset does not do that (E212)
print(f.cmd("p b", 20), flush=True); print("no baseband call" if "nobb" in sys.argv[4:] else f.cmd("e", 20), flush=True); buf = int(f.cmd("b").split()[1], 16)
sn = Sniffer(sys.argv[2]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(REQ_SCAN_CONT)
def sniffed(seen):
    while sn.s.in_waiting:   # only what has arrived: the room never stops sending
        for x in sn.read_packets():
            if len(x) >= 16 and x[5] == EVENT_PACKET_ADV_PDU and x[7] & 1:
                b = bytes(x[6 + x[6]:]); seen[b[4:6] + b[7:13]] = x[9]   # one byte follows the length in the sniffer's frame
for arg in [""] + [a for a in sys.argv[4:] if a != "nobb"]:
    pre = tuple((int(a, 16), int(b, 16)) for a, b in (x.split("=") for x in arg.split(","))) if arg else ()
    f.w(RST, rst | 3 << 15); f.w(RST, rst); f.w(M + 0x844, buf & 0xfff00000); f.w(M + 0x834, buf & 0xfffff)
    for o, v in SETUP + pre: f.w(M + o, v)
    seen, got, none, t0 = {}, [], collections.Counter(), time.time(); sniffed(seen); seen.clear()
    for _ in range(N):
        for o in EVENTS: f.w(M + o, 0)
        f.w(buf, 0); u = f.cmd(f"u {M + 4:x} 1 {M + 0x10c:x} 1").split(); ev = [o for o in EVENTS if f.r(M + o)[0]]
        if 0x104 not in ev: none["no event but +0x100" if 0x10c not in ev else f"+0x10c alone, +0x860 = {f.r(M + 0x860)[0]:x}"] += 1
        else:
            st = f.r(M + 0x400)[0], f.r(M + 0x40c)[0], f.r(M + 0x860)[0]; n = 2 + (f.r(buf)[0] >> 8 & 0xff)
            got.append((tuple(ev), st, b"".join(v.to_bytes(4, "little") for v in f.r(buf, min((n + 3) // 4, 0x40)))[:n], int(u[1]) / int(u[3])))
        f.w(M + 0x10, 1); sniffed(seen)
    time.sleep(1.0); sniffed(seen); dt = time.time() - t0
    print(f"== {' '.join(f'+{o:#05x} <- {v:08x}' for o, v in pre) or 'as set up'}: {len(got)} of {N} starts ended with a packet within 100 ms" + "".join(f"; {n} x [{k}]" for k, n in none.items()) + f" ({dt:.0f} s; the sniffer heard {len(seen)} distinct good PDUs)", flush=True)
    if not got: continue
    good = lambda g: g[1][1] == FORMS["on-air bits, first in bit 23"](crc24(g[2])) if len(g[2]) < 256 else None
    for name, form in FORMS.items(): print(f"   +0x40c equals the specification's CRC of the bytes in RAM ({name}): {sum(len(b) < 256 and st[1] == form(crc24(b)) for _, st, b, _ in got)} of {len(got)}")
    for k, title in ((lambda g: " ".join(f"+{o:#05x}" for o in g[0]), "events set"), (lambda g: f"+0x400 = {g[1][0]:x}, +0x860 = {g[1][2]:x}, CRC as in +0x40c: {good(g)}", "status"),
                     (lambda g: f"{PDU_TYPE.get(g[2][0] & 0xf, g[2][0] & 0xf)}, CRC as in +0x40c: {good(g)}", "PDU type")):
        print(f"   {title}: " + "; ".join(f"{n} x [{v}]" for v, n in collections.Counter(k(g) for g in got).most_common()))
    ok = [g for g in got if good(g)]; inroom = [g for g in ok if g[2][:8] in seen]
    print(f"   with the CRC as in +0x40c: {len(ok)}; length byte {min(g[2][1] for g in ok) if ok else '-'} to {max(g[2][1] for g in ok) if ok else '-'}; "
          f"heard by the sniffer too: {len(inroom)}, at {min((seen[g[2][:8]] for g in inroom), default='-')} to {max((seen[g[2][:8]] for g in inroom), default='-')} dB below 0 dBm there; "
          f"time from the start to the end event: {min(g[3] for g in got) / 1000:.1f} to {max(g[3] for g in got) / 1000:.1f} ms", flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); sn.send(GO_IDLE); print("DONE")
