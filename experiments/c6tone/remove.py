#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""E290. Which known conditions do live C6 samples need? Espressif's RF test RX runs on
channel 7 (fw/poke UART RAM build). For each named condition: three captures as found, clear our bits,
three captures, write the old value back, three captures. Receive only: bits are only cleared or restored.
Conditions marked LOSSY drop state the restore cannot bring back; run one per boot, last."""
import argparse
import math
import subprocess
import time
from pathlib import Path

SYS = 0x600A9800
# name: (kind, address or (block, reg), bits to clear)
CONDITIONS = {
    "rfrx_pbus": ("mem", 0x600B0154, 1 << 29),          # PMU_RF_PWC XPD_RFRX_PBUS
    "ckgen_i2c": ("mem", 0x600B0154, 1 << 30),          # PMU_RF_PWC XPD_CKGEN_I2C
    "perif_i2c": ("mem", 0x600B0154, 3 << 26),          # PMU_RF_PWC XPD_PERIF_I2C and its reset
    "fe_clk_en": ("mem", SYS + 0x14, 0x00F1F800),       # MODEM_SYSCON_CLK_CONF1 FE_* enables
    "fe_80m": ("mem", SYS + 0x14, 1 << 13),
    "fe_160m": ("mem", SYS + 0x14, 1 << 14),
    "fe_apb": ("mem", SYS + 0x14, 1 << 16),
    "fe_clk_fo": ("mem", SYS + 0x18, 0x00F1F800),       # the same, force on
    "bb_clk_en": ("mem", SYS + 0x14, 0x000807FF),       # WIFIBB_*, WIFIMAC, WIFI_APB enables
    "bb_clk_fo": ("mem", SYS + 0x18, 0x000807FF),
    "icg_fe": ("mem", SYS + 0x0C, 0xF << 12),           # CLK_CONF_POWER_ST FE map
    "icg_wifi": ("mem", SYS + 0x0C, 0xF << 20),
    "divider": ("ana", (0x62, 16), 8),                  # E278 bit, for reference
    # LOSSY
    "txrf_i2c": ("mem", 0x600B0154, 1 << 28),           # block 0x6B loses its registers
    "pll_i2c": ("mem", 0x600B0154, 1 << 31),            # blocks 0x62, 0x63 lose their registers
    "synth_enable": ("ana", (0x62, 0), 1 << 5),         # search result is lost
    "rst_fe": ("reset", SYS + 0x10, 1 << 14),           # hold MODEM_SYSCON_RST_FE, then release
    "rst_wifibb": ("reset", SYS + 0x10, 1 << 8),
}


def main():
    import esptool.cmds
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--expected-mac", required=True)
    parser.add_argument("--conditions", required=True, help="comma list, in order")
    args = parser.parse_args()
    names = args.conditions.split(",")
    unknown = [n for n in names if n not in CONDITIONS]
    if unknown:
        parser.error(f"unknown condition {unknown}")
    expected = tuple(bytes.fromhex(args.expected_mac.replace(":", "")))
    for alias in (args.port, args.port.replace("/cu.", "/tty.")):
        busy = subprocess.run(["/usr/sbin/lsof", alias], check=False, timeout=5, capture_output=True)
        if busy.returncode != 1 or busy.stdout or busy.stderr:
            raise RuntimeError(f"Could not confirm exclusive access to {alias}")
    chip = esptool.get_default_connected_device([args.port], port=args.port, connect_attempts=3,
                                                 initial_baud=115200, chip="auto")
    try:
        if chip.CHIP_NAME != "ESP32-C6" or chip.read_mac() != expected:
            raise ValueError("expected C6 identity mismatch")
        image = Path(__file__).resolve().parents[2] / "build/e278-c6uart/poke.bin"
        chip.change_baud(921600)
        esptool.cmds.load_ram(chip, argparse.Namespace(filename=str(image)))
        port = chip._port
        port.timeout = 2

        def cmd(request):
            port.write((request + "\n").encode())
            prefix = request[0].upper() + " "
            end = time.monotonic() + 10
            while time.monotonic() < end:
                s = port.readline().decode(errors="replace").strip()
                if s.startswith(prefix) and (prefix != "I " or len(s) == 4):
                    return s
            raise TimeoutError(prefix)

        def get(kind, where):
            if kind == "ana":
                return int(cmd(f"i {where[0]:x} {where[1]:x}").split()[1], 16)
            return int(cmd(f"r {where:x} 1").split()[2], 16)

        def put(kind, where, value):
            if kind == "ana":
                cmd(f"i {where[0]:x} {where[1]:x} {value:02x}")
            else:
                cmd(f"w {where:x} {value:x}")

        def captures(label):
            for _ in range(3):
                time.sleep(.05)
                g = cmd("g 2000 0").split()
                if g[1] == "error":
                    print(f"  {label:9s} capture failed ({' '.join(g[2:])})", flush=True)
                    continue
                n, si, sq, sii, sqq = (int(x) for x in g[2:7])
                var = (sii + sqq) / n - (si / n) ** 2 - (sq / n) ** 2
                print(f"  {label:9s} power={10 * math.log10(var) if var > 0 else float('-inf'):6.1f} dB "
                      f"{'FLAT' if var == 0 else 'live'} meanI={si / n:+7.1f} meanQ={sq / n:+7.1f} "
                      f"field[27:20]={int(g[8]):02x}..{int(g[9]):02x} rails={g[12]}", flush=True)

        time.sleep(.4)
        if not cmd("b").startswith("B 408"):
            raise RuntimeError("missing poke RAM buffer")
        for request in ("m", "x i", "x r 7 0"):
            if cmd(request) != request[0].upper() + " ok":
                raise RuntimeError(request)
        time.sleep(.5)
        try:
            for name in names:
                kind, where, bits = CONDITIONS[name]
                old = get(kind, where)
                print(f"{name}: was {old:08x}, our bits set before: {old & bits:x} of {bits:x}", flush=True)
                captures("as found")
                if kind == "reset":
                    put(kind, where, old | bits)
                    print(f"  held in reset, reads {get(kind, where):08x}", flush=True)
                    captures("in reset")
                    put(kind, where, old & ~bits)
                else:
                    put(kind, where, old & ~bits)
                    print(f"  cleared, reads {get(kind, where):08x}", flush=True)
                    captures("removed")
                    put(kind, where, old)
                print(f"  written back, reads {get(kind, where):08x}", flush=True)
                captures("restored")
        finally:
            print(cmd("x s"), flush=True)
    finally:
        chip.hard_reset(uses_usb=False)
        chip._port.close()


if __name__ == "__main__":
    main()
