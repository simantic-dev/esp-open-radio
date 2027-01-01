#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e235_s31_conn.py PORT [SECONDS [RUNS]] -- experiments/s31conn on an S31, this computer's Bluetooth (the bleak package) as the central.
Connects, discovers, then writes and reads characteristic fff1 back to back for SECONDS (default 50), checking that each read
returns the value just written and an event count that has not gone back; then disconnects. Prints the central's counts and the firmware's line."""
import sys, time, asyncio, struct, threading
if len(sys.argv) > 1 and sys.argv[1] in ("-h", "--help"):
    print(__doc__.strip())
    sys.exit(0)
if len(sys.argv) < 2:
    sys.exit(__doc__.strip())
import serial
from bleak import BleakScanner, BleakClient
SECS = float(sys.argv[2]) if len(sys.argv) > 2 else 50; RUNS = int(sys.argv[3]) if len(sys.argv) > 3 else 1
CHR = "0000fff1-0000-1000-8000-00805f9b34fb"
s = serial.Serial(sys.argv[1], 115200, timeout=0.2); s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False
def log():
    while True:
        l = s.readline().decode(errors="replace").strip()
        if l.startswith(("LINK", "S31CONN", "Guru", "rst:")): print("   S31:", l, flush=True)
threading.Thread(target=log, daemon=True).start()
async def one(n):
    d = await BleakScanner.find_device_by_name("S31CONN", timeout=15)
    if not d: print(f"run {n}: not found"); return
    t0 = time.time(); lost = []
    try:
        async with BleakClient(d, disconnected_callback=lambda _: lost.append(time.time() - t0), timeout=20) as c:
            t1 = time.time(); ok = bad = 0; ev = 0
            print(f"run {n}: connected and discovered in {t1 - t0:.1f} s: " + ", ".join(ch.uuid[4:8] for sv in c.services for ch in sv.characteristics), flush=True)
            while time.time() - t1 < SECS and not lost:
                v = struct.pack("<I", ok * 2654435761 & 0xffffffff); await c.write_gatt_char(CHR, v, response=True)
                r = await c.read_gatt_char(CHR); e, w = struct.unpack("<I4s", bytes(r))
                if w == v and e >= ev: ok += 1; ev = e
                else: bad += 1
            print(f"run {n}: {ok} write-and-read pairs right, {bad} wrong, in {time.time() - t1:.1f} s; link lost by itself: {'no' if not lost else f'after {lost[0]:.1f} s'}", flush=True)
    except Exception as x: print(f"run {n}: {type(x).__name__} {x} after {time.time() - t0:.1f} s", flush=True)
    await asyncio.sleep(1.5)
async def main():
    for n in range(1, RUNS + 1): await one(n)
asyncio.run(main())
