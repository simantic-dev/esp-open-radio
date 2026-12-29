#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e220_conn.py PORT SCAN_PYTHON [EVENTS [RUNS]] -- C5 Bluetooth MAC block: a connection's radio side. The central is the
Bluetooth of the Mac the bench hangs on (the bleak package; SCAN_PYTHON is a Python that has it): it finds the advertiser by
the name "E220" and connects.
The host sets up the MAC block as E216 and E217 and puts an ADV_IND of ours (AdvA c0:ff:ee:c5:e2:20, flags, name) in the
firmware's buffer. Firmware command c advertises on channels 37, 38 and 39 until a CONNECT_IND with our AdvA and a good CRC
arrives, then runs up to EVENTS connection events (default 200, hex on the wire): the access address of the CONNECT_IND into
+0x51c and +0x524, its CRC start value into +0x53c, per event the channel of channel selection algorithm #1 into +0x508 and
+0x554, a receive opened 400 us before the central's packet is due (the first one from the transmit window of the
CONNECT_IND, the later ones from the time of the last address event plus the interval), and an empty PDU of ours armed after it
with the acknowledgement bits the Core specification asks for. It answers no control PDU, so the central gives up when its
own procedures time out; this run ends before that.
Printed per run: the firmware's lines (the CONNECT_IND's interval, latency, timeout, window, hop and channel count; new packets
by LLID and the opcodes of the first control PDUs; per channel the events with an address event out of those run; then events
run, with an address event, with a good CRC, replies sent) and what the Mac says of the connection. No address, access address or payload leaves the chip. Own firmware fw/poke, own writes only."""
import sys, time, subprocess
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, MAC_SETUP, RST_CONF, CLK_CONF, INT_STATUS, TICK as TICK_ADDR

CENTRAL = '''import asyncio, sys, time
from bleak import BleakScanner, BleakClient
async def main():
    d = await BleakScanner.find_device_by_name("E220", timeout=float(sys.argv[1]))
    if not d: print("   the Mac: advertiser not found"); return
    t0 = time.time(); ev = []
    c = BleakClient(d, disconnected_callback=lambda _: ev.append(f"disconnected after {time.time() - t0:.1f} s"), timeout=float(sys.argv[2]))
    try: await c.connect(); ev.append(f"connect returned after {time.time() - t0:.1f} s"); await asyncio.sleep(float(sys.argv[2]))
    except Exception as e: ev.append(f"{type(e).__name__} after {time.time() - t0:.1f} s")
    try: await c.disconnect()
    except Exception: pass
    print("   the Mac:", "; ".join(ev))
asyncio.run(main())'''
S31 = sys.argv[5:] == ["s31"]   # the S31's block: other places for the address words, the packet address in 4-byte words (E234)
M, RST, TOPW = (0x20101000, 0x20109c10, 0x074) if S31 else (0x600a1000, RST_CONF, 0x844)
top, low = (lambda a: a & 0xffc00000, lambda a: (a & 0x3fffff) >> 2) if S31 else (lambda a: a & 0xfff00000, lambda a: a & 0xfffff)
ADVA = bytes.fromhex("20e2c5eeffc0")
EVENTS = int(sys.argv[3]) if len(sys.argv) > 3 else 200; RUNS = int(sys.argv[4]) if len(sys.argv) > 4 else 3
f = Fw(sys.argv[1]); f.cmd("m b"); rst = f.r(RST)[0]; f.w(RST, rst | 3 << 17); f.w(RST, rst)   # baseband block back to its default (E217)
print(f.cmd("p b", 20), f.cmd("e", 20), flush=True); buf = int(f.cmd("b").split()[1], 16)
pdu = bytes([0x40, 15]) + ADVA + bytes.fromhex("020106" "0509") + b"E220"
for i in range(0, len(pdu), 4): f.w(buf + i, int.from_bytes(pdu[i:i + 4].ljust(4, b"\0"), "little"))
for run in range(RUNS):
    f.w(RST, rst | 3 << 15); f.w(RST, rst)
    for o, v in ((TOPW, top(buf)), (0x834, low(buf + 0x400)), (0x51c, 0x89bed600), (0x524, 0x8e), (0x518, 0x020300ff),
                 (0x50c, 0xf), (0x530, 1)) + (() if S31 else tuple(MAC_SETUP)): f.w(M + o, v)
    p = subprocess.Popen([sys.argv[2], "-c", CENTRAL, "15", "12"]); time.sleep(1.0)
    last = f.cmd(f"c c8 32 {EVENTS:x}", 60)
    print(f"run {run + 1}:\n   " + "\n   ".join([x for x in f.log if x.startswith("c ")] + [last]), flush=True); p.wait()
f.w(RST, rst | 3 << 15); f.w(RST, rst); print("DONE")
