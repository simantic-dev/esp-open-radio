#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E182 follow-up. python3 tools/trace/c5_analog.py PORT (esptool 4.12).
Resets the C5 into the ROM loader. Only the bus controls and power bits are
written. Each analog transaction is a read. Reset to normal boot on exit.
"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import phy_poke

BLOCKS = (0x63, 0x6b, 0x6e)


def read(c, block, reg, select):
    value = c.rd(block, reg, select)
    if value is None:
        raise TimeoutError(f"busy at {block:02x}.{reg} select {select}")
    return value


def measure(c):
    power, conf = c.p["pwc"], c.p["conf"]
    saved, mux = c.r(power), c.r(conf)
    mask = sum(c.p["pu"].values())  # preserve PERIF_I2C_RSTB (26)
    try:
        print(f"PMU_RF_PWC before {saved:08x}")
        for name in ("off", "pll", "txrf", "tc5g", "all", "off"):
            bits = mask if name == "all" else c.p["pu"].get(name, 0)
            c.w(power, (saved & ~mask) | bits)
            print(f"{name} {c.r(power):08x}")
            for block in BLOCKS:
                sel = phy_poke.MODEM_SEL[block]
                c.master = 1
                n = 256 if name == "all" else 32
                row = bytes(read(c, block, reg, sel) for reg in range(n))
                wrong = read(c, 0x60, 1, sel)
                c.master = 0
                ctrl = bytes(read(c, block, reg, sel) for reg in range(32))
                print(f"  {block:02x} sel={sel} ctrl1={row[:32].hex()} id60.1={wrong:02x} ctrl0={ctrl.hex()}")
                for offset in range(32, n, 32):
                    page = row[offset:offset + 32]
                    print(f"    +{offset:03d} " + ("same" if page == row[:32] else page.hex()))
            if name == "all":
                c.master = 1
                for sel in (5, 12, 13):
                    ids = bytes(read(c, b, 1, sel) for b in range(0x60, 0x70))
                    print(f"  sel={sel} ctrl1 ids 60..6f reg 1={ids.hex()}")
    finally:
        c.w(conf, mux)
        c.w(power, saved)
        print(f"PMU_RF_PWC restored {c.r(power):08x}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    chip = phy_poke.Chip(sys.argv[1])
    try:
        if chip.esp.CHIP_NAME != "ESP32-C5":
            sys.exit("expected ESP32-C5")
        measure(chip)
    finally:
        chip.esp.hard_reset()
