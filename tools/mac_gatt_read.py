#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Mac side of M6: scan for OPENBLE-NIMBLE, connect, discover, read the characteristic.
usage: mac_gatt_read.py [attempts=10] [hold_s=0]   (needs: pip install bleak)"""
import asyncio, sys
from bleak import BleakClient, BleakScanner

NAME = "OPENBLE-NIMBLE"; VAL = b"hello from the open controller"
CHR = "6f70656e-626c-6500-0000-000000000002"  # ...0002 in examples/nimble-peripheral/main/main.c

async def once(hold):
    dev = await BleakScanner.find_device_by_name(NAME, timeout=10)
    if not dev:
        return "no-adv"
    async with BleakClient(dev, timeout=20) as c:
        svcs = [s.uuid for s in c.services]
        v = bytes(await c.read_gatt_char(CHR))
        if hold:
            await asyncio.sleep(hold)
            if not c.is_connected:
                return "dropped-in-hold"
        return "ok" if v == VAL else f"bad-value {v!r} svcs={svcs}"

async def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 10
    hold = float(sys.argv[2]) if len(sys.argv) > 2 else 0
    ok = 0
    for i in range(n):
        try:
            r = await once(hold)
        except Exception as e:
            r = f"{type(e).__name__}: {e}"
        ok += r == "ok"
        print(i + 1, r, flush=True)
        await asyncio.sleep(2)
    print(f"{ok}/{n} reads OK")

asyncio.run(main())
