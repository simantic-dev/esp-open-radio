#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""python tools/trace/c5_window.py PORT [reverse]. Idle C5 only. Resets into ROM."""
import sys
import time

import esptool

from analog_alias import Probe


def measure(c, reverse):
    def read(base=0):
        row = [c.rd(0x68, base + reg, 5) for reg in range(8)]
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
        tests = [(r, b) for r in range(8) for b in range(8)]
        for reg, bit in reversed(tests) if reverse else tests:
            old = read()
            if reg != 2 and old[reg] != first[reg]:
                raise RuntimeError("unstable target")
            value = old[reg] ^ (1 << bit)
            try:
                put(reg, value)
                now = read()
                mirror = read(32)
                time.sleep(.01)
                late = read()
            finally:
                put(reg, old[reg])
            restored = read()
            print(f"{reg}.{bit}", old.hex(), f"{value:02x}", now.hex(),
                  mirror.hex(), late.hex(), restored.hex(), flush=True)
            if restored[reg] != old[reg]:
                raise RuntimeError("restore failed")
        for stage in ("powered", "cycled"):
            if stage == "cycled":
                saved[p["pwc"]] = power
                for word in (power & ~(1 << 31), power):
                    c.w(p["pwc"], word)
                    time.sleep(.002)
                    if c.r(p["pwc"]) != word:
                        raise RuntimeError("power readback")
            base = read()
            print(stage, base.hex())
            try:
                for value in (0x30, 0x20, 0x30, 0x20, 0x30):
                    put(0, value)
                    time.sleep(.002)
                    print(stage, f"{value:02x}", read().hex(), read(32).hex())
            finally:
                put(0, base[0])
            if read()[0] != base[0]:
                raise RuntimeError("restore 68.0")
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
