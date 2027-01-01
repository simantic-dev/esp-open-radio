#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Blocks 63 and 62 on an idle development board. Resets into ROM and cycles analog power.
Usage: python tools/trace/analog_alias.py PORT CHIP [reverse|cycle|latch|latch-reverse|latch-full] (esptool 4.12).
"""
from pathlib import Path
import sys
import time

import esptool

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import phy_poke

WORDS = {"ESP32-C5": "6667", "ESP32-C6": "dddd", "ESP32-S3": "6666", "ESP32-C3": "6666"}


class Probe(phy_poke.Chip):
    def __init__(self, esp):
        # Save clock controls before enabling them, unlike the interactive tool.
        self.esp = esp
        self.p = phy_poke.PROFILE[esp.CHIP_NAME]
        self.master = self.p.get("master", 0)


def measure(c, mode):
    name = c.esp.CHIP_NAME
    p = c.p
    power = p.get("pwc", phy_poke.RTC_ANA_CONF)
    mask = sum(p.get("pu", phy_poke.PU).values())
    if name == "ESP32-C6" and mode != "latch-full":
        mask &= ~(1 << 27)  # leave peripheral power and reset alone
    sel = p.get("sel", {}).get(0x63, 9)
    saved = {addr: c.r(addr) for addr, _ in p["clk"]}

    enabled = mask if mode == "latch-full" else 1 << 31

    def switch(on):
        value = (saved[power] & ~mask) | (enabled if on else 0)
        c.w(power, value)
        time.sleep(.002)
        if c.r(power) != value:
            raise RuntimeError("power readback")

    def byte(reg, data=None, block=0x63):
        result = c.ana(block, reg, sel if block == 0x63 else (11 if sel == 9 else 5), data)
        if result is None:
            raise TimeoutError(f"busy at {reg}")
        return (result >> 16) & 255

    def pair(offset):
        return bytes(byte(offset + i) for i in (4, 5))

    def check(on):
        switch(on)
        result = pair(0)
        if result.hex() != (WORDS[name] if on else "0000"):
            raise RuntimeError(f"power={on} got {result.hex()}")
        return result

    try:
        for addr, bits in p["clk"]:
            c.w(addr, saved[addr] | bits)
        saved[p["conf"]] = c.r(p["conf"])
        if name == "ESP32-S3":
            saved[0x6000e048] = c.r(0x6000e048)
            c.w(0x6000e048, saved[0x6000e048] & ~0xa0)
        saved[power] = c.r(power)
        print(name, c.esp.get_chip_description(), f"power={saved[power]:08x} mask={mask:08x}")
        if mode.startswith("latch"):
            def snapshot():
                return bytes(byte(r, block=0x62) for r in (2, 6, 12)).hex()

            reverse = mode == "latch-reverse"
            for high in ((0, 0x10) if reverse else (0x10, 0)):
                for code in (range(15, -1, -1) if reverse else range(16)):
                    check(False)
                    check(True)
                    before = snapshot()
                    if before[:2] != "18":
                        raise RuntimeError("unexpected 62.2")
                    samples = []
                    for value in (high | code, 0x80 | high | code, high | code, 0x18):
                        byte(2, value, 0x62)
                        samples.append(snapshot())
                        if int(samples[-1][:2], 16) != value:
                            raise RuntimeError("62.2 write failed")
                    time.sleep(.01)
                    print(f"{high | code:02x}", before, *samples, snapshot(), flush=True)
            check(False)
            check(True)
            return
        for page in (range(7, -1, -1) if mode == "reverse" else range(8)):
            for i in (4, 5):
                off = check(False)
                initial = check(True)
                if any(pair(j * 32) != initial for j in range(8)):
                    raise RuntimeError("inconsistent initial pages")
                addr = page * 32 + i
                value = initial[i - 4] ^ (1 << page if mode == "cycle" else 1)
                byte(addr, value)
                rows = [pair(j * 32).hex() for j in range(8)]
                time.sleep(.01)
                late = pair(0)
                if mode == "cycle":
                    check(False)
                    check(True)
                else:
                    byte(addr, initial[i - 4])
                restored = pair(0)
                if restored != initial or pair(page * 32) != initial:
                    raise RuntimeError("restore failed")
                print(f"{addr:02x} {value:02x} {off.hex()} {initial.hex()}", *rows,
                      late.hex(), restored.hex(), flush=True)
        check(False)
        check(True)
    finally:
        for addr, value in reversed(saved.items()):
            c.w(addr, value)
            if c.r(addr) != value:
                raise RuntimeError(f"restore {addr:08x}")


if __name__ == "__main__":
    modes = ("forward", "reverse", "cycle", "latch", "latch-reverse", "latch-full")
    mode = sys.argv[3] if len(sys.argv) == 4 else "forward"
    if len(sys.argv) not in (3, 4) or sys.argv[2] not in WORDS or mode not in modes:
        sys.exit(__doc__)
    if mode == "latch-full" and sys.argv[2] != "ESP32-C6":
        sys.exit("latch-full requires C6")
    if sys.argv[2] == "ESP32-C5" and mode.startswith("latch"):
        sys.exit("block 62 unconfirmed on C5")
    port = sys.argv[1]
    esp = esptool.get_default_connected_device([port], port=port, connect_attempts=2,
                                               initial_baud=115200, chip="auto")
    try:
        if esp.CHIP_NAME != sys.argv[2]:
            sys.exit("wrong chip")
        measure(Probe(esp), mode)
    finally:
        esp.hard_reset()
