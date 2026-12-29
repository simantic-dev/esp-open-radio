#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e219_adv.py PORT SCAN_PYTHON [COUNT [MS]] -- C5 Bluetooth MAC block: scannable advertising on channels 37, 38 and 39 with
the decision "answer or not" taken by our firmware inside the 150 us, judged by a scanner that is not ours (the Bluetooth of
the Mac the bench hangs on, scanning actively through the bleak package; SCAN_PYTHON is a Python that has it).
The host sets up the MAC block as E216 and E217 (address, whitening, level, receive enable, receive pointer) and puts an
ADV_SCAN_IND of ours (AdvA c0:ff:ee:c5:e2:19, name "E219") and a SCAN_RSP (manufacturer data, company ffff, one byte) in the
firmware's buffer. Firmware command a then runs COUNT advertising events (default 100) MS ms apart (default 100, plus 0 to 9):
per channel the advertisement with +0x200 = 0xb, then +0x830 at the response and +0x200 = 7; at the end event of the receive
the response stays armed only if the packet has a good CRC (+0x130), is a SCAN_REQ and carries our AdvA; otherwise +0x200 = 1
and +0x010[0] take it back.
Three runs, a different response byte each; in the second the receive enable +0x530 is 0, so no request can arrive.
Printed per run: the firmware's counts (advertisements sent, requests to us, responses sent, receives that ended with another
packet, receives that saw none within 600 us, packets that started although taken back) and what the Mac reports of ours.
No byte of a received packet leaves the chip. Own firmware fw/poke, own writes only."""
import sys, time, subprocess
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, MAC_SETUP, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

SCAN = '''import asyncio, sys, collections
from bleak import BleakScanner
async def main():
    c = collections.Counter(); rssi = []
    def cb(d, a):
        if a.local_name == "E219" or 0xffff in a.manufacturer_data:
            c["reports of ours"] += 1; rssi.append(a.rssi)
            if 0xffff in a.manufacturer_data: c["with response byte " + a.manufacturer_data[0xffff].hex()] += 1
    async with BleakScanner(cb, scanning_mode="active"): await asyncio.sleep(float(sys.argv[1]))
    print("   the Mac:", dict(c) or "no report of ours", f"at {min(rssi)} to {max(rssi)} dBm" if rssi else "")
asyncio.run(main())'''
M, RST = 0x600a1000, RST_CONF
ADVA = bytes.fromhex("19e2c5eeffc0")
COUNT = int(sys.argv[3]) if len(sys.argv) > 3 else 100; MS = int(sys.argv[4]) if len(sys.argv) > 4 else 100
f = Fw(sys.argv[1]); f.cmd("m b"); rst = f.r(RST)[0]; f.w(RST, rst | 3 << 17); f.w(RST, rst)   # baseband block back to its default (E217)
print(f.cmd("p b", 20), f.cmd("e", 20), flush=True); buf = int(f.cmd("b").split()[1], 16)
def load(base, pdu):
    for i in range(0, len(pdu), 4): f.w(base + i, int.from_bytes(pdu[i:i + 4].ljust(4, b"\0"), "little"))
load(buf, bytes([0x46, 12]) + ADVA + bytes.fromhex("0509") + b"E219")
for byte, enable in ((0x19, 1), (0x5c, 0), (0xe7, 1)):
    load(buf + 0x100, bytes([0x44, 11]) + ADVA + bytes.fromhex("04ffffff") + bytes([byte]))
    f.w(RST, rst | 3 << 15); f.w(RST, rst)
    for o, v in ((0x844, buf & 0xfff00000), (0x834, (buf + 0x400) & 0xfffff), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff),
                 (0x50c, 0xf), (0x530, enable)) + MAC_SETUP: f.w(M + o, v)
    p = subprocess.Popen([sys.argv[2], "-c", SCAN, str(COUNT * (MS + 15) / 1000 + 3)]); time.sleep(1.5)
    print(f"response byte {byte:x}, +0x530 = {enable}, {COUNT} events: {f.cmd(f'a {COUNT:x} {MS:x}', COUNT * (MS + 15) / 1000 + 10)}", flush=True); p.wait()
f.w(RST, rst | 3 << 15); f.w(RST, rst); print("DONE")
