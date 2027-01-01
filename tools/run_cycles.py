#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""usage: run_cycles.py PORT N LOG OUT  -- serial log (bounded, timestamped) + N Mac cycles + adv check."""
import asyncio, sys, time, threading
if len(sys.argv) > 1 and sys.argv[1] in ("-h", "--help"):
    print(__doc__.strip())
    sys.exit(0)
if len(sys.argv) < 5:
    sys.exit(__doc__.strip())
import serial
from bleak import BleakClient, BleakScanner
NAME = "OPENBLE-NIMBLE"; VAL = b"hello from the open controller"
CHR = "6f70656e-626c-6500-0000-000000000002"  # ...0002 in examples/nimble-peripheral/main/main.c
port, N, log, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
t0 = time.time(); stop = threading.Event()
f = open(log, "w", buffering=1)
def rd():
    s = serial.Serial(port, 115200, timeout=0.2)
    s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False   # reset
    buf = b""
    while not stop.is_set():
        buf += s.read(512)
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            f.write(f"{time.time()-t0:9.3f} {l.decode(errors='replace').rstrip()}\n")
    s.close()
th = threading.Thread(target=rd); th.start()
o = open(out, "w", buffering=1)
def mark(m): f.write(f"{time.time()-t0:9.3f} ##MARK {m}\n"); o.write(f"{time.time()-t0:9.3f} {m}\n")

async def once():
    dev = await BleakScanner.find_device_by_name(NAME, timeout=10)
    if not dev: return "no-adv"
    async with BleakClient(dev, timeout=20) as c:
        [s.uuid for s in c.services]
        v = bytes(await c.read_gatt_char(CHR))
        return "ok" if v == VAL else f"bad {v!r}"

async def main():
    await asyncio.sleep(4)
    for i in range(1, N + 1):
        mark(f"cycle {i} start")
        try: r = await asyncio.wait_for(once(), 60)
        except Exception as e: r = f"{type(e).__name__}: {e}"
        mark(f"cycle {i} result {r}")
        await asyncio.sleep(1)
        d = await BleakScanner.find_device_by_name(NAME, timeout=5)
        mark(f"cycle {i} readv {'ADV' if d else 'NOT-ADVERTISING'}")
        if not d:
            d = await BleakScanner.find_device_by_name(NAME, timeout=10)
            mark(f"cycle {i} readv2 {'ADV' if d else 'NOT-ADVERTISING-15s'}")
            if not d: break
        await asyncio.sleep(1)
asyncio.run(main())
stop.set(); th.join(); f.close(); o.close()
