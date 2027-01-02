#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""python tools/trace/c5_recover.py PORT [reverse]. Idle C5 only. Resets into ROM."""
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

    def sample(tag):
        time.sleep(.002)
        print(tag, f"{c.r(power):08x}", read(0x63, 4, 32), read(0x68, 5, 8),
              read(0x60, 5, 1), read(0x62, 5, 3), read(0x62, 12, 3), flush=True)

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
        sample("entry")
        if c.rd(0x68, 0, 5) != 0x30:
            raise RuntimeError("missing entry response")
        c.w(power, start & ~(1 << 31))
        c.w(power, start)
        sample("back-to-back")
        bits = [31, 30, 29, 28, 27, 25, 24, 23]
        for order in (bits, bits[::-1]):
            word = 1 << 26
            write(power, word)
            for bit in order:
                word |= 1 << bit
                write(power, word)
                sample(f"add{bit}")

        def cycle():
            write(power, start & ~(1 << 31))
            time.sleep(.002)
            write(power, start)
            time.sleep(.002)

        def put(reg, value):
            if c.ana(0x63, reg, 4, value) is None:
                raise TimeoutError("write 63")

        cycle()
        baseline = bytes.fromhex(read(0x63, 4, 32))
        sample("baseline")
        tests = [(r, b) for r in range(8, 32) if r not in (9, 10, 11, 12, 13)
                 for b in range(8)]
        for reg, bit in reversed(tests) if reverse else tests:
            cycle()
            old = baseline[reg]
            if c.rd(0x63, reg, 4) != old:
                raise RuntimeError(f"unstable 63 offset {reg}")
            try:
                put(reg, old ^ (1 << bit))
                time.sleep(.002)
                actual = c.rd(0x63, reg, 4)
                print(f"{reg}.{bit}", f"{old:02x}", f"{actual:02x}",
                      read(0x68, 5, 8), read(0x60, 5, 1), read(0x62, 5, 3),
                      read(0x62, 12, 3), flush=True)
            finally:
                put(reg, old)
            if c.rd(0x63, reg, 4) != old:
                raise RuntimeError("restore 63")
        cycle()
        sample("end")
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
