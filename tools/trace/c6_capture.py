#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E272-C6/E273. ESP32-C6 native USB, esptool 4.14. ROM probes overwrite scratch SRAM.
Run c6_capture.py PORT banks or c6_capture.py PORT rx (requires experiments/c6dump built).
Use PORT poke for the fw/poke RAM capture build described in fw/README.md.
"""
import argparse
import time
from pathlib import Path

import esptool.cmds

SYSCON, OWNER = 0x600a9800, 0x60095004
CTRL, INDEX, LANES = 0x600a9004, 0x600a9008, 0x600a9014
ENABLE, TRIGGER, DONE = 1 << 31, 1 << 19, 1 << 18
MARK = 0xa5a0055a


def banks(chip):
    r, w = chip.read_reg, chip.write_reg
    saved = r(OWNER)
    if saved & 0x10f00:
        raise RuntimeError("unexpected SRAM ownership")
    for offset in (4, 8):
        w(SYSCON + offset, r(SYSCON + offset) | ENABLE)
    reset = r(SYSCON + 16)
    w(SYSCON + 16, reset | ENABLE)
    w(SYSCON + 16, reset & ~ENABLE)
    print(f"date={r(0x600a9020):08x}")
    if r(0x600a9020) != 0x02202221 or r(CTRL) & ENABLE:
        raise RuntimeError("unexpected dump block")
    w(LANES, 0x186186)  # repeat byte 6
    print("# selector done_before done_after index")
    for selector in range(16):
        w(INDEX, selector << 15)
        w(CTRL, ENABLE | 16)
        before = int(bool(r(CTRL) & DONE))
        w(CTRL, ENABLE | TRIGGER | 16)
        print(selector, before, int(bool(r(CTRL) & DONE)), r(INDEX) & 0x7fff)
        w(CTRL, 0)

    print("# owner n trigger done index1 index2 | 40800000..40850000 step 10000 hex")
    print("# Each group probes word 0 15 16 16382 16383. W=changed .=marker")
    probes = [[base + 4*i for i in (0, 15, 16, 16382, 16383)]
              for base in range(0x40800000, 0x40860000, 65536)]
    cases = [(0x200, 16, False)]
    cases += [(m, 16, True) for m in (0, 0x100, 0x10100, 0x200, 0x10200, 0x400, 0x10400)]
    cases += [(0x200, n, True) for n in (16383, 16384, 16385, 32767, 0)]
    for mask, n, trigger in cases:
        for group in probes:
            for p in group:
                w(p, MARK)
        w(OWNER, saved | mask)
        try:
            w(INDEX, 15 << 15)
            w(CTRL, ENABLE | n)
            if trigger:
                w(CTRL, ENABLE | TRIGGER | n)
            time.sleep(.005)
            done, i = int(bool(r(CTRL) & DONE)), r(INDEX) & 0x7fff
            time.sleep(.005)
            j = r(INDEX) & 0x7fff
        finally:
            w(CTRL, 0)
            w(INDEX, 0)
            w(OWNER, saved)
        hits = ["".join("." if r(p) == MARK else "W" for p in group) for group in probes]
        print(f"{mask:05x}", n, int(trigger), done, i, j, *hits)


def poke(chip):
    image = Path(__file__).resolve().parents[2] / "build/e273-c6rx/poke.bin"
    esptool.cmds.load_ram(chip, argparse.Namespace(filename=str(image)))
    port = chip._port
    port.timeout = .2

    def wait(prefix):
        end = time.monotonic() + 5
        while time.monotonic() < end:
            line = port.readline().decode(errors="replace").strip()
            if line.startswith(prefix):
                return line
        raise TimeoutError(prefix)

    def cmd(line, expected):
        port.write((line + "\n").encode())
        result = wait(line[0].upper() + " ")
        print(line, "->", result)
        if not result.startswith(expected):
            raise RuntimeError(f"expected {expected}")
        return result.split()

    print(wait("POKE ready esp32c6"))
    for line in ("g 0", "g 3ffd", "g 20 4"):
        cmd(line, "G error range")
    cmd("m", "M ok")
    cmd("g 100 0", "G 1 256 ")
    cmd("x i", "X ok")
    cmd("x r 6 0", "X ok")
    time.sleep(.5)
    for args in ("0", "1", "2", "3", "0 10000000"):
        row = cmd("g 3ffc " + args, "G 1 16380 ")
        if len(row) != (26 if " " in args else 21):
            raise RuntimeError("incomplete statistics")
        n, x, y, xx, yy = map(int, row[2:7])
        if n * xx <= x*x or n * yy <= y*y:
            raise RuntimeError("constant field during receive")
    cmd("x s", "X ok")


def rx(chip):
    image = Path(__file__).resolve().parents[2] / "experiments/c6dump/build/c6dump.bin"
    esptool.cmds.load_ram(chip, argparse.Namespace(filename=str(image)))
    chip._port.timeout = .25
    end = time.monotonic() + 8
    while time.monotonic() < end:
        line = chip._port.readline().decode(errors="replace").strip()
        if line.startswith(("C6 dump", "before PHY", "RX channel", "n=", "run=", "history", "unexpected")):
            print(line)
        if line == "C6 dump end":
            return
    raise TimeoutError("incomplete receiver run")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    modes = {"banks": banks, "rx": rx, "poke": poke}
    parser.add_argument("mode", choices=modes)
    args = parser.parse_args()
    c = esptool.get_default_connected_device([args.port], port=args.port, connect_attempts=3,
                                             initial_baud=115200, chip="auto")
    if c.CHIP_NAME != "ESP32-C6":
        raise ValueError("requires ESP32-C6")
    try:
        modes[args.mode](c)
    finally:
        c.hard_reset(uses_usb=True)
