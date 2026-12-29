#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e218_scan.py PORT SCAN_PYTHON [N] -- C5 Bluetooth MAC block: turnaround through the chain word +0x200, judged by a scanner
that is not ours. The peer is the Bluetooth of the Mac the bench hangs on, scanning actively through the bleak package
(SCAN_PYTHON is a Python that has it); its controller sends a SCAN_REQ 150 us after a scannable advertisement and takes a
SCAN_RSP only 150 us after its request (Core specification Vol 6 Part B 4.1.1). No sniffer is used.
Set up as E216 (send) and E217 (receive) on channel 37, the packet to send at +0x830, the receive buffer at +0x834.
Part 1, send then receive: +0x200 = 0xb, +0x000[0] written (an ADV_SCAN_IND of ours, AdvA c0:ff:ee:c5:e2:18, name "E218"), then
W us later, on the chip, +0x200 = 3 so that one receive is the last thing that happens. Counted per W over N starts (default
60): what is in the receive buffer 2 ms later (nothing, a SCAN_REQ whose AdvA is ours, another PDU type) and +0x400.
Part 2, send, receive, send: as part 1 with W = 450, but the send pointer +0x830 moved to a SCAN_RSP of ours (manufacturer
data, company ffff, one byte) and +0x200 = 7 for 450 us before the 3. Three runs with a different byte each; in the first and
the last +0x200 = 3 is written instead of 7, so no response is sent. Counted: SCAN_REQs to us in the buffer, and what the Mac
reports of ours (reports with the name, reports with the response byte).
Part 3, the gap: +0x200 = 7 and a send start make the block send the same packet again and again; the time from clearing the
end event +0x10c to its next setting is taken 200 times on the chip, the largest is the period. For payloads of 6 and 30 bytes.
No byte of a received packet is printed. Own firmware fw/poke, own writes only."""
import sys, time, subprocess, collections
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

SCAN = '''import asyncio, sys, collections
from bleak import BleakScanner
async def main():
    c = collections.Counter(); rssi = []
    def cb(d, a):
        if a.local_name == "E218" or 0xffff in a.manufacturer_data:
            c["reports of ours"] += 1; rssi.append(a.rssi)
            if 0xffff in a.manufacturer_data: c["with response byte " + a.manufacturer_data[0xffff].hex()] += 1
    async with BleakScanner(cb, scanning_mode="active"): await asyncio.sleep(float(sys.argv[1]))
    print("   the Mac:", dict(c) or "no report of ours", f"at {min(rssi)} to {max(rssi)} dBm" if rssi else "")
asyncio.run(main())'''
M, RST = 0x600a1000, RST_CONF
ADVA = bytes.fromhex("18e2c5eeffc0")
ADV = bytes([0x46, 12]) + ADVA + bytes.fromhex("0509") + b"E218"
N = int(sys.argv[3]) if len(sys.argv) > 3 else 60
f = Fw(sys.argv[1]); f.cmd("m b"); rst = f.r(RST)[0]; f.w(RST, rst | 3 << 17); f.w(RST, rst)   # baseband block back to its default (E217)
print(f.cmd("p b", 20), f.cmd("e", 20), flush=True); buf = int(f.cmd("b").split()[1], 16); rsp, rx = buf + 0x100, buf + 0x400
def load(base, pdu):
    for i in range(0, len(pdu), 4): f.w(base + i, int.from_bytes(pdu[i:i + 4].ljust(4, b"\0"), "little"))
def setup():
    f.w(RST, rst | 3 << 15); f.w(RST, rst)
    for o, v in ((0x844, buf & 0xfff00000), (0x830, buf & 0xfffff), (0x834, rx & 0xfffff), (0x508, 0), (0x51c, 0x89bed600), (0x524, 0x8e),
                 (0x518, 0x020300ff), (0x554, 0x65), (0x50c, 0xf), (0x530, 1)): f.w(M + o, v)
def run(title, w, mid):   # mid: the writes between the wait of w us and the last +0x200 = 3
    p = subprocess.Popen([sys.argv[2], "-c", SCAN, str(N * 0.07 + 3)]); time.sleep(1.5); res = collections.Counter()
    for _ in range(N):
        for o in (0x104, 0x10c, 0x110, 0x130): f.w(M + o, 0)
        f.w(rx, 0); f.w(M + 0x830, buf & 0xfffff); f.w(M + 0x200, 0xb)
        f.cmd(f"s 1 {M:x} 1 {w:x} {mid}{M + 0x200:x} 3 7d0"); st = f.r(M + 0x400)[0]; f.w(M + 0x200, 1); f.w(M + 0x10, 1)
        b = b"".join(v.to_bytes(4, "little") for v in f.r(rx, 4))
        res["nothing" if not any(b[:4]) else (f"a SCAN_REQ to us, +0x400 = {st:x}" if b[0] & 0xf == 3 and b[8:14] == ADVA else f"PDU type {b[0] & 0xf}")] += 1
    print(f"{title}: " + "; ".join(f"{n} x {k}" for k, n in res.most_common()), flush=True); p.wait()
load(buf, ADV); setup()
print(f"== part 1: send, then receive (+0x200 = b, then 3 after W us), {N} starts each")
for w in (250, 350, 450, 600): run(f"W = {w}", w, "")
print(f"== part 2: send, receive, send (+0x830 at the response and +0x200 = 7 or 3 after 450 us, then 3 after 450 us more), {N} starts each")
for byte, chain in ((0xb2, 3), (0xa1, 7), (0xd4, 3)):
    load(rsp, bytes([0x44, 11]) + ADVA + bytes.fromhex("04ffffff") + bytes([byte]))
    run(f"response byte {byte:x}, +0x200 = {chain}", 450, f"{M + 0x830:x} {rsp & 0xfffff:x} 0 {M + 0x200:x} {chain:x} 1c2 ")
print("== part 3: +0x200 = 7 and one send start; time from clearing +0x10c to its next setting, 200 times on the chip")
for n in (6, 30):
    load(buf, bytes([0x42, n]) + ADVA + bytes(range(n - 6))); setup(); f.w(M + 0x200, 7); f.w(M, 1); t = []
    for _ in range(200):
        u = f.cmd(f"u {M + 0x10c:x} 0 {M + 0x10c:x} 1").split(); t.append(int(u[1]) / int(u[3]))
    f.w(M + 0x200, 1); f.w(M + 0x10, 1); air = (1 + 4 + 2 + n + 3) * 8
    print(f"payload {n} bytes ({air} us on air): {sum(x == 0 for x in t)} of 200 without an end event within 100 ms; "
          f"shortest {min(t):.0f} us, longest {max(t):.0f} us; longest minus the time on air {max(t) - air:.0f} us", flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); print("DONE")
