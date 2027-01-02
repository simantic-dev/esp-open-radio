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
args = parser.parse_args()
chip = esptool.get_default_connected_device([args.port], port=args.port, connect_attempts=2,
                                            initial_baud=115200, chip="auto")
if chip.CHIP_NAME != "ESP32-C5":
    raise ValueError("requires ESP32-C5")
try:
    print(chip.get_chip_description(), "esptool", esptool.__version__)
    esptool.cmds.load_ram(chip, args)
    chip._port.timeout = .25
    end = time.monotonic() + 55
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
    if chip._port.is_open:
        chip.hard_reset()
