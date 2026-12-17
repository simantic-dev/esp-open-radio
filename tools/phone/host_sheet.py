#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""The phone test sheet (docs/test-matrix.md, P1-P6 and P13) from a plain host script: the `host` surface of
tools/phone/run.sh. No phone OS is involved, so it runs anywhere the simulator does (Linux CI included).
usage: host_sheet.py PORT    (PYTHONPATH holds host_central_client.py; env PHONE_IDLE_S, default 120)"""
import os
import sys
import time

from host_central_client import HostCentral, HostCentralError

NAME, CHR2, CHR3 = "OPENBLE-NIMBLE", "6f70656e-626c-6500-0000-000000000002", "6f70656e-626c-6500-0000-000000000003"
HELLO = b"hello from the open controller"
S = 1_000_000  # waits are simulated time, so this surface needs no --real-time


def step(n, ok, detail):
    print(f"STEP {n} {'PASS' if ok else 'FAIL'} {detail}", flush=True)


def attempt(f):
    try:
        return f()
    except (HostCentralError, TimeoutError, KeyError):
        return None


c = HostCentral(port=int(sys.argv[1]), timeout=300)  # an S3 image runs slower than real time


def wait(seconds):  # in short requests, so none outlives the client's reply timeout
    for _ in range(int(seconds / 5)):
        c.wait(5 * S)


seen = sum(any(d["name"] == NAME for d in c.scan(1000)) for _ in range(5))
step("P1", seen == 5, f"{NAME} seen in {seen} of 5 scans")


def link():
    c.connect(name=NAME)
    return True


def read():
    return c.read_gatt_char(CHR2) == HELLO


ok = attempt(link)
if ok:
    wait(30)
step("P2", bool(ok) and not c.disconnected.is_set(), "still connected after 30 s")

good = sum(bool(attempt(read)) for _ in range(20))
step("P3", good == 20, f"{good} of 20 reads")

count = [0]
ok = attempt(lambda: (c.start_notify(CHR3, lambda h, d: count.__setitem__(0, count[0] + 1)),
                      c.write_gatt_char(CHR3, b"\x01\x02\x03")))
step("P4", ok is not None and not c.disconnected.is_set(), "subscribed and write acknowledged")

good = sum(bool(attempt(lambda: (c.disconnect(), link(), read())[2])) for _ in range(10))
step("P5", good == 10, f"{good} of 10 reconnect and read")

idle = float(os.environ.get("PHONE_IDLE_S", 120))
a = attempt(read)
wait(idle)
b = attempt(read)
step("P6", bool(a and b), f"read, idle {idle:.0f} s, read: {bool(a)} {bool(b)}")

count[0] = 0
attempt(lambda: (c.start_notify(CHR3, lambda h, d: count.__setitem__(0, count[0] + 1)),
                 c.write_gatt_char(CHR3, bytes([0x4E, 0xE8, 0x03, 0x14, 0x00]))))
end = time.monotonic() + 300
while count[0] < 1000 and time.monotonic() < end and not c.disconnected.is_set():
    time.sleep(0.2)
step("P13", count[0] == 1000 and not c.disconnected.is_set(), f"{count[0]} of 1000 notifications")
attempt(c.disconnect)
