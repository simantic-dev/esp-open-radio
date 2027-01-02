#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""python tools/trace/c5_routes.py PORT [reverse]. Idle C5 only. Resets into ROM."""
import sys
import time

import esptool

from analog_alias import Probe


def measure(c, reverse):
    def write(addr, value):
        c.w(addr, value)
        if c.r(addr) != value:
            raise RuntimeError(f"readback {addr:08x}")

    def read(block, sel, count):
        row = [c.rd(block, reg, sel) for reg in range(count)]
        if None in row:
            raise TimeoutError(f"busy {block:02x}/{sel}")
        return bytes(row).hex()

    def gate(value):
        if c.ana(0x63, 19, 4, value) is None:
            raise TimeoutError("write 63")
        time.sleep(.002)
        if c.rd(0x63, 19, 4) != value:
            raise RuntimeError("63.19 readback")

    def scan(value):
        for sel in (5, 12):
            for block in range(0x60, 0x70):
                print(f"{value:02x}", sel, f"{block:02x}", read(block, sel, 8))

    p = c.p
    power = p["pwc"]
    saved = {}
    try:
        for addr, bits in p["clk"]:
            saved[addr] = c.r(addr)
            write(addr, saved[addr] | bits)
        saved[p["conf"]] = c.r(p["conf"])
        start = c.r(power)
        print(c.esp.get_chip_description(), "esptool", esptool.__version__,
              "reverse" if reverse else "forward")
        if start != 0xff800000:
            raise RuntimeError("unexpected power state")
        saved[power] = start
        values = (0x11, 0x12, 0x13)
        for value in reversed(values) if reverse else values:
            write(power, start & ~(1 << 31))
            time.sleep(.002)
            write(power, start)
            time.sleep(.002)
            if c.rd(0x63, 19, 4) != 0x10:
                raise RuntimeError("unexpected baseline")
            scan(0x10)
            try:
                gate(value)
                scan(value)
                if value & 1:
                    row = read(0x68, 5, 8)
                    if row[:4] != "1000" or row[8:] != "001f1f04":
                        raise RuntimeError("unexpected 68")
                    for v in (0, 0x10):
                        if c.ana(0x68, 0, 5, v) is None:
                            raise TimeoutError("write 68")
                        print("test", f"{value:02x}", f"{v:02x}", read(0x68, 5, 8))
            finally:
                gate(0x10)
            print("off", read(0x68, 5, 8), read(0x60, 12, 1), flush=True)
        for value in reversed(values) if reverse else values:
            write(power, 0x04000000)
            time.sleep(.002)
            write(power, 0x84000000)
            time.sleep(.002)
            if c.rd(0x63, 19, 4) != 0x10:
                raise RuntimeError("unexpected baseline")
            for state in (0x10, value, 0x10):
                gate(state)
                print("minimal", f"{state:02x}", read(0x68, 5, 8), read(0x65, 12, 8))
        gate(0x12)
        first = bytes.fromhex(read(0x65, 12, 8))
        if first.hex() != "3020202000000000":
            raise RuntimeError("unexpected 65")
        tests = [(r, b) for r in range(4) for b in range(8)]
        for reg, bit in reversed(tests) if reverse else tests:
            old = first[reg]
            try:
                if c.ana(0x65, reg, 12, old ^ (1 << bit)) is None:
                    raise TimeoutError("write 65")
                now = read(0x65, 12, 8)
                time.sleep(.01)
                late = read(0x65, 12, 8)
            finally:
                if c.ana(0x65, reg, 12, old) is None:
                    raise TimeoutError("restore 65")
            restored = read(0x65, 12, 8)
            print("bit", f"{reg}.{bit}", now, late, restored, flush=True)
            if restored != first.hex():
                raise RuntimeError("restore 65")

        def put(reg, value):
            if c.ana(0x65, reg, 12, value) is None:
                raise TimeoutError("write 65")

        try:
            for code in reversed(range(64)) if reverse else range(64):
                put(1, code)
                enabled = read(0x65, 12, 4)
                put(0, 0x20)
                disabled = read(0x65, 12, 4)
                put(0, 0x30)
                print("code", f"{code:02x}", enabled, disabled, read(0x65, 12, 4))
        finally:
            put(1, 0x20)
            put(0, 0x30)
        if read(0x65, 12, 8) != first.hex():
            raise RuntimeError("restore codes")
        gate(0x10)
        write(power, 0x04000000)
        time.sleep(.002)
    finally:
        for addr, value in reversed(saved.items()):
            write(addr, value)
    print("restored")


if __name__ == "__main__":
    if len(sys.argv) != 2 and not (len(sys.argv) == 3 and sys.argv[2] == "reverse"):
        sys.exit(__doc__)
    port = sys.argv[1]
    esp = esptool.get_default_connected_device([port], port=port, connect_attempts=2,
                                               initial_baud=115200, chip="auto")
    try:
        if esp.CHIP_NAME != "ESP32-C5":
            sys.exit("requires ESP32-C5")
        measure(Probe(esp), len(sys.argv) == 3)
    finally:
        esp.hard_reset()
