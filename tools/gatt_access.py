#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""BSAM EN-02 / SE-03 example: compare one protected GATT read with its public control.

  python3 tools/gatt_access.py IMAGE_DIR OUTPUT_DIR
  python3 tools/gatt_access.py --uart {public,protected} CENTRAL.txt PERIPHERAL.txt

See docs/gatt-access.md for what a pass establishes.
"""
import hashlib
from pathlib import Path
import re
import sys

from sim_central_link import run_pair


def judge(central, peripheral, protected):
    """Check complete, ordered cycles on each UART independently (no shared board clock)."""
    if re.search(r"Guru Meditation|abort\(\)|assert failed|stack overflow|Rebooting|EX: host reset", central + peripheral):
        return "reset or crash"
    peer = [s for s in central.splitlines() if s.startswith((
        "EX: cycle=", "EX: hello ", "EX: secure ", "EX: event enc_change", "EX: done"))]
    server = [s for s in peripheral.splitlines() if s.startswith((
        "gap: connect status", "hci ev 08:", "gap: enc change", "gap: disconnect"))]
    for cycle in range(1, 4):
        # NimBLE ATT errors 0x05 (authentication) and 0x0f (encryption) have base 0x100.
        before = r"rc=(261|271) len=0 match=0" if protected else "rc=0 len=30 match=1"
        expected = [
            f"EX: cycle={cycle} connect rc=0",
            f"EX: hello plain {before}",
            "EX: event enc_change status=0 encrypted=1 bonded=[01]",
            "EX: secure rc=0",
            "EX: hello enc rc=0 len=30 match=1",
            f"EX: cycle={cycle} alive_at_end=1",
            f"EX: cycle={cycle} disconnect rc=0",
        ]
        for pattern in expected:
            line = peer.pop(0) if peer else "<missing>"
            if not re.fullmatch(pattern, line):
                return f"cycle {cycle}: expected {pattern}, got {line}"
        # HCI Encryption Change must enable encryption on this connection's handle.
        connected = re.fullmatch(r"gap: connect status 0 handle (\d+)", server.pop(0) if server else "")
        if not connected:
            return f"cycle {cycle}: missing peripheral connection"
        handle = int(connected[1])
        hci = f"hci ev 08: 00 {handle & 255:02x} {handle >> 8:02x} 01"
        if server[:2] != [hci, "gap: enc change status 0"] or len(server) < 3 or not server[2].startswith("gap: disconnect reason "):
            return f"cycle {cycle}: expected {hci}, GAP encryption success and disconnect, got {server[:3]}"
        del server[:3]
    if peer != ["EX: done"] or server:
        return "extra events or missing completion"


def uart(log, name):
    return "\n".join(re.findall(rf"(?m)^\[{name}\] \[[\d.]+s\] \(uart0\) (.*)$", log))


def report(central, peripheral, mode):
    error = judge(central, peripheral, mode == "protected")
    repeats = peripheral.count("gap: repeat pairing")
    print(f"{mode}: repeat pairing events={repeats}")
    for line in central.splitlines():
        if line.startswith("EX: hello "):
            print(" ", line)
    print(f"{mode}: FAIL {error}" if error else f"{mode}: PASS (3 connections)")
    return bool(error)


def main():
    if len(sys.argv) == 5 and sys.argv[1] == "--uart" and sys.argv[2] in ("public", "protected"):
        central, peripheral = (Path(p).read_text(errors="replace") for p in sys.argv[3:])
        return report(central, peripheral, sys.argv[2])
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    images, out = (Path(p).resolve() for p in sys.argv[1:])
    reader = images / "reader/sim_central_exerciser.elf"
    failed = False
    for mode, directory in (("public", "periph"), ("protected", "protected")):
        image = images / directory / "nimble-peripheral.elf"
        for path in (reader, image):
            print(f"{mode}: {path.name} sha256={hashlib.sha256(path.read_bytes()).hexdigest()}")
        rc, log = run_pair(reader, image, out / mode, 25, capture=False)
        if rc:
            failed = True
            continue
        failed |= report(uart(log, "cent"), uart(log, "periph"), mode)
    return failed


if __name__ == "__main__":
    sys.exit(main())
