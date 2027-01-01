#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""python tools/trace/c5_trigger.py PORT [reverse]. Idle C5 only. Resets into ROM."""
import sys
import time

import esptool

from analog_alias import Probe


def measure(c, reverse):
    def read():
        row = [c.rd(0x68, reg, 5) for reg in range(8)]
        if None in row:
            raise TimeoutError("68 read")
        return bytes(row)

    def put(reg, value):
        if c.ana(0x68, reg, 5, value) is None:
            raise TimeoutError("68 write")

    p = c.p
    saved = {}
    try:
        for addr, bits in p["clk"]:
            saved[addr] = c.r(addr)
            c.w(addr, saved[addr] | bits)
        saved[p["conf"]] = c.r(p["conf"])
        power = c.r(p["pwc"])
        print(c.esp.get_chip_description(), "esptool", esptool.__version__,
              f"{power:08x}", "reverse" if reverse else "forward")
        first = read()
        print("entry", first.hex())
        if power != 0xff800000 or first[:2] != b"\x30\x00" or first[3:].hex() != "60001f1f08":
            raise RuntimeError("unexpected entry")

        def trigger():
            put(0, 0x20)
            low = read()
            put(0, 0x30)
            high = read()
            time.sleep(.01)
            return low, high, read()

        print("control", *(row.hex() for row in trigger()))
        tests = [(r, b) for r in range(4, 8) for b in range(8)]
        for reg, bit in reversed(tests) if reverse else tests:
            value = first[reg] ^ (1 << bit)
            try:
                put(reg, value)
                before = read()
                rows = trigger()
            finally:
                put(reg, first[reg])
                put(0, first[0])
            after = read()
            reset = trigger()
            print(f"{reg}.{bit}", f"{value:02x}", before.hex(),
                  *(row.hex() for row in rows), after.hex(),
                  *(row.hex() for row in reset), flush=True)
            if before[reg] != value or reset[-1][4:] != first[4:]:
                raise RuntimeError("target readback")

        def sweep(kind, values):
            for a, b, d in reversed(values) if reverse else values:
                try:
                    put(5, a)
                    put(6, b)
                    put(7, d)
                    before = read()
                    rows = trigger()
                finally:
                    for reg in (6, 5, 7, 0):
                        put(reg, first[reg])
                after = read()
                reset = trigger()
                print(kind, before.hex(), *(row.hex() for row in rows),
                      after.hex(), reset[-1].hex(), flush=True)
                if before[5:] != bytes((a, b, d)) or reset[-1][4:] != first[4:]:
                    raise RuntimeError("sweep readback")

        sweep("reg7", [(31, 31, v) for v in range(16)])
        codes = (0, 1, 2, 4, 8, 16, 21, 31)
        sweep("pair", [(v, 0x40 | (31 - v), 8) for v in codes]
              + [(31, 0x40 | v, 8) for v in codes])
    finally:
        for addr, value in reversed(saved.items()):
            c.w(addr, value)
            if c.r(addr) != value:
                raise RuntimeError("control restore")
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
