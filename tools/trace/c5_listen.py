#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""python c5_listen.py PORT c5listen.bin. Idle C5 only, reset and run from RAM."""
import argparse
import time
import serial
import esptool.cmds

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port")
parser.add_argument("filename")
entry = parser.add_mutually_exclusive_group()
entry.add_argument("--cold", action="store_true",
                   help="attach to an already powered-up ROM loader, without entry or exit reset")
entry.add_argument("--retained", action="store_true",
                   help="attach without reset after PHY startup and a USB reload into ROM")
args = parser.parse_args()
attach = args.cold or args.retained
chip = esptool.cmds.detect_chip(args.port, connect_attempts=2,
                                connect_mode="no_reset" if attach else "default_reset")
if chip.CHIP_NAME != "ESP32-C5":
    raise ValueError("requires ESP32-C5")
try:
    print(chip.get_chip_description(), "esptool", esptool.__version__)
    if attach:
        cause = chip.read_reg(0x600b0410) & 31
        strap = chip.read_reg(0x60091000) & 0xffff
        power = chip.read_reg(0x600b0158)
        print(f"ROM reset={cause:02x} strap={strap:04x} power={power:08x}")
        expected = (0xff800000,) if args.retained else (0x08000000, 0x0c000000)
        if power not in expected or chip.sync_stub_detected:
            raise RuntimeError("unexpected C5 ROM entry state")
    esptool.cmds.load_ram(chip, args)
    chip._port.timeout = .25
    end = time.monotonic() + 95
    while time.monotonic() < end:
        try:
            if not chip._port.is_open:
                chip._port.open()
            line = chip._port.readline().decode(errors="replace").strip()
        except serial.SerialException:
            chip._port.close()
            time.sleep(.2)
            continue
        if line:
            print(line, flush=True)
        if line == "DONE":
            break
        if "SPI_FAST_FLASH_BOOT" in line or "esp_image:" in line or "panic" in line or "abort()" in line or line.startswith("unexpected"):
            raise RuntimeError("listener failed")
    else:
        raise TimeoutError("no completion marker")
finally:
    if attach:
        chip._port.close()
    elif chip._port.is_open:
        chip.hard_reset()
