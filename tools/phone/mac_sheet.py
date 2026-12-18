#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""The phone test sheet (docs/test-matrix.md, P1-P6 and P13) against a real board, from this Mac's own
Bluetooth: the same steps as host_sheet.py, over the air. It is a Mac, not a phone, so it does not sign G4/G5.
usage: mac_sheet.py    (needs: pip install bleak; env PHONE_IDLE_S, default 120)"""
import asyncio
import os

from bleak import BleakClient, BleakScanner

NAME, CHR2, CHR3 = "OPENBLE-NIMBLE", "6f70656e-626c-6500-0000-000000000002", "6f70656e-626c-6500-0000-000000000003"
HELLO = b"hello from the open controller"


def step(n, ok, detail):
    print(f"STEP {n} {'PASS' if ok else 'FAIL'} {detail}", flush=True)


async def attempt(coro):
    try:
        return await asyncio.wait_for(coro, 30)
    except Exception as e:  # any bleak/CoreBluetooth failure fails the step, not the run
        print("  ", type(e).__name__, e, flush=True)
        return None


async def link():
    dev = await BleakScanner.find_device_by_name(NAME, timeout=10)
    c = BleakClient(dev)
    await c.connect()
    return c


async def read(c):
    return bytes(await c.read_gatt_char(CHR2)) == HELLO


async def main():
    seen = sum([bool(await BleakScanner.find_device_by_name(NAME, timeout=3)) for _ in range(5)])
    step("P1", seen == 5, f"{NAME} seen in {seen} of 5 scans")

    c = await attempt(link())
    if c:
        await asyncio.sleep(30)
    step("P2", bool(c) and c.is_connected, "still connected after 30 s")

    good = sum([bool(c and await attempt(read(c))) for _ in range(20)])
    step("P3", good == 20, f"{good} of 20 reads")

    count = [0]

    def on_notify(_h, _d):
        count[0] += 1

    async def sub_write(data):
        await c.start_notify(CHR3, on_notify)
        await c.write_gatt_char(CHR3, data, response=True)
        return True

    ok = c and await attempt(sub_write(b"\x01\x02\x03"))
    step("P4", bool(ok) and c.is_connected, "subscribed and write acknowledged")

    good = 0
    for _ in range(10):
        if c:
            await attempt(c.disconnect())
        c = await attempt(link())
        good += bool(c and await attempt(read(c)))
    step("P5", good == 10, f"{good} of 10 reconnect and read")

    idle = float(os.environ.get("PHONE_IDLE_S", 120))
    a = c and await attempt(read(c))
    await asyncio.sleep(idle)
    b = c and await attempt(read(c))
    step("P6", bool(a and b), f"read, idle {idle:.0f} s, read: {bool(a)} {bool(b)}")

    count[0] = 0
    if c:
        await attempt(sub_write(bytes([0x4E, 0xE8, 0x03, 0x14, 0x00])))
        for _ in range(300):
            if count[0] >= 1000 or not c.is_connected:
                break
            await asyncio.sleep(1)
    step("P13", count[0] == 1000 and bool(c) and c.is_connected, f"{count[0]} of 1000 notifications")
    if c:
        await attempt(c.disconnect())


asyncio.run(main())
