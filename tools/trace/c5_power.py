#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""python tools/trace/c5_power.py PORT [reverse]. Idle C5 only. Resets into ROM."""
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
        print(tag, f"{c.r(power):08x}", read(0x63, 4, 8), read(0x68, 5, 8),
              read(0x62, 5, 3), read(0x68, 12, 3), read(0x6b, 3, 4),
              read(0x6e, 11, 4), read(0x62, 12, 3), read(0x60, 5, 1), flush=True)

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
        bits = [23, 24, 25, 27, 28, 29, 30]
        if reverse:
            bits.reverse()
        for bit in bits + [31]:
            write(power, start & ~(1 << bit))
            sample(f"clear{bit}")
            write(power, start)
            sample(f"set{bit}")
        def cycle():
            write(power, start & ~(1 << 31))
            time.sleep(.002)
            write(power, start)
            time.sleep(.002)

        def put(reg, value):
            if c.ana(0x63, reg, 4, value) is None:
                raise TimeoutError("write 63")

        tests = [(r, b) for r in range(8) for b in range(8)]
        for reg, bit in reversed(tests) if reverse else tests:
            cycle()
            initial = c.rd(0x63, reg, 4)
            if initial != (0x1b, 0xab, 1, 0x96, 0x66, 0x67, 0, 0)[reg]:
                raise RuntimeError("unexpected 63 baseline")
            try:
                put(reg, initial ^ (1 << bit))
                sample(f"{reg}.{bit}")
            finally:
                put(reg, initial)
            sample(f"restore{reg}.{bit}")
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
