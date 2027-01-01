#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""python tools/trace/c5_selects.py PORT [reverse] on an idle C5. Resets into ROM."""
import sys
import time

import esptool

from analog_alias import Probe

# ESP-IDF v5.4.4 esp32c5/include/modem/{modem_syscon,modem_lpcon}_reg.h
FIELDS = {
    0x600A9C08: (3, 4),                 # FE and FE APB force on
    0x600A9C14: (11, 12, 13, 14, 15, 19, 20, 21),  # FE clocks
    0x600AF01C: (4,),                   # FE memory
    0x600A9C10: (10, 11, 12, 13, 14),  # FE resets
}


def measure(c, reverse):
    def write(addr, word):
        c.w(addr, word)
        if c.r(addr) != word:
            raise RuntimeError(f"readback {addr:08x} expected {word:08x}")

    def read(block, sel, regs):
        values = [c.rd(block, r, sel) for r in regs]
        if None in values:
            raise TimeoutError(f"busy {block:02x} select {sel}")
        return bytes(values).hex()

    def sample(tag):
        time.sleep(.002)
        before = read(0x63, 4, (4, 5))
        rows = [read(0x62, s, range(16)) for s in (5, 12)]
        after = read(0x63, 4, (4, 5))
        print(tag, before, *rows, after, flush=True)
        if after != before or (tag not in ("entry", "same") and before != "6667"):
            raise RuntimeError("lost 63 control")

    def window(tag):
        for start in range(0, 256, 32):
            print(tag, "68/sel5", start, read(0x68, 5, range(start, start + 32)))
        print(tag, "68/sel4", 0, read(0x68, 4, range(16)))

    def scan(tag):
        sample(tag)
        for sel in (5, 12):
            for block in range(0x60, 0x70):
                print(tag, sel, f"{block:02x}", read(block, sel, range(16)))

    p = c.p
    saved = {}
    try:
        for addr, bits in p["clk"]:
            saved[addr] = c.r(addr)
            write(addr, saved[addr] | bits)
        saved[p["conf"]] = c.r(p["conf"])
        power = c.r(p["pwc"])
        print(c.esp.get_chip_description(), "esptool", esptool.__version__,
              f"PMU_RF_PWC={power:08x}", "reverse" if reverse else "forward")
        if power != 0xff800000:
            raise RuntimeError("unexpected power state")
        scan("entry")
        window("entry")
        saved[p["pwc"]] = power
        write(p["pwc"], power)
        sample("same")
        window("same")
        low = power & ~(1 << 31) if reverse else 0x04000000
        print(f"low={low:08x}")
        write(p["pwc"], low)
        time.sleep(.002)
        write(p["pwc"], power)
        scan("baseline")
        window("baseline")
        tests = [(a, b) for a, bits in FIELDS.items() for b in bits]
        for addr, bit in reversed(tests) if reverse else tests:
            start = c.r(addr)
            tag = f"{addr:08x}[{bit}]={start:08x}"
            try:
                write(addr, start ^ (1 << bit))
                sample(tag + ":toggle")
            finally:
                write(addr, start)
            sample(tag + ":restore")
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
