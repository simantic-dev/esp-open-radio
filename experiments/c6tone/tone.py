#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""E290. External test tone into the C6 under Espressif's RF test RX (channel 7, 2442 MHz).
A second board (fw/poke RAM build) sends ESP-IDF's public single tone, `x o CHAN BACKOFF`. Both boards RAM only.
Each phase: three captures, every bank kept, strongest bin outside +/-100 kHz and its height above the median bin.
The tone ends with the transmitter's reset; the RF test stop call did not end it."""
import argparse
import statistics
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/trace"))
import c6_divider as e278

N = e278.N


class Board:
    def __init__(self, port, chip_name, mac, image, usb):
        import esptool.cmds
        for alias in (port, port.replace("/cu.", "/tty.")):
            busy = subprocess.run(["/usr/sbin/lsof", alias], check=False, timeout=5, capture_output=True)
            if busy.returncode != 1 or busy.stdout or busy.stderr:
                raise RuntimeError(f"Could not confirm exclusive access to {alias}")
        self.usb = usb
        self.chip = esptool.get_default_connected_device([port], port=port, connect_attempts=3, initial_baud=115200, chip="auto")
        try:
            if self.chip.CHIP_NAME != chip_name or bytes(self.chip.read_mac()) != bytes.fromhex(mac.replace(":", "")):
                raise ValueError(f"{chip_name} identity mismatch")
            if not usb:
                self.chip.change_baud(921600)
            esptool.cmds.load_ram(self.chip, argparse.Namespace(filename=str(image)))
            self.port = self.chip._port
            self.port.timeout = 2
            time.sleep(.6)
        except BaseException:
            self.close()
            raise

    def cmd(self, request):
        self.port.write((request + "\n").encode())
        prefix = request[0].upper() + " "
        end = time.monotonic() + 10
        while time.monotonic() < end:
            s = self.port.readline().decode(errors="replace").strip()
            if s.startswith(prefix) and (prefix != "I " or len(s) == 4):
                return s
        raise TimeoutError(prefix)

    def ana(self, block, reg, value=None):
        return int(self.cmd(f"i {block:x} {reg:x}" + ("" if value is None else f" {value:02x}")).split()[1], 16)

    def close(self):
        try:
            self.chip.hard_reset(uses_usb=self.usb)
        finally:
            self.chip._port.close()


def measure(words):
    z = [complex(((w + 512) & 1023) - 512, (((w >> 10) + 512) & 1023) - 512) for w in words]
    db = e278.spectrum(z)
    peak = max((i for i in range(-N // 2, N // 2) if abs(i) > 10), key=db.__getitem__)
    rails = sum(v.real in (511, -512) or v.imag in (511, -512) for v in z)
    return peak * e278.BIN, db[peak], db[peak] - statistics.median(db), rails, words[0] >> 20 & 255


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("rx-port", "rx-mac", "rx-image", "tx-port", "tx-mac", "tx-chip", "tx-image"):
        parser.add_argument("--" + name, required=True)
    parser.add_argument("--backoff", type=int, required=True)
    parser.add_argument("--out", type=Path, required=True)
    a = parser.parse_args()
    a.out.mkdir()
    rx = Board(a.rx_port, "ESP32-C6", a.rx_mac, Path(a.rx_image), False)
    try:
        tx = Board(a.tx_port, a.tx_chip, a.tx_mac, Path(a.tx_image), True)
        try:
            shot = 0

            def phase(label):
                nonlocal shot
                for _ in range(3):
                    time.sleep(.05)
                    g = rx.cmd("g 2000 0").split()
                    if g[1] == "error":
                        print(f"{shot:02d} {label:28s} capture failed", flush=True)
                        shot += 1
                        continue
                    words = []
                    for start in range(0, N, 1024):
                        row = rx.cmd(f"r {0x40840000 + 4 * start:x} 400").split()
                        if len(row) != 1026:
                            raise RuntimeError("short bank read")
                        words += [int(x, 16) for x in row[2:]]
                    (a.out / f"{shot:02d}-{label}.words").write_text("\n".join(f"{w:08x}" for w in words) + "\n")
                    f, level, above, rails, field = measure(words)
                    print(f"{shot:02d} {label:28s} peak={f:+9.4f} MHz {level:5.1f} dB, {above:5.1f} dB above median, "
                          f"rails={rails} field={field:02x}", flush=True)
                    shot += 1

            def tone(channel):
                if tx.cmd(f"x o {channel} {a.backoff}") != "X ok":
                    raise RuntimeError("tone start")
                time.sleep(.5)

            if not rx.cmd("b").startswith("B 408"):
                raise RuntimeError("missing poke RAM buffer")
            for request in ("m", "x i", "x r 7 0"):
                if rx.cmd(request) != request[0].upper() + " ok":
                    raise RuntimeError(request)
            print("tx banner check:", tx.cmd("b"), flush=True)
            if tx.cmd("x i") != "X ok":
                raise RuntimeError("tx init")
            time.sleep(.5)
            hi, lo, ctl, pwc = rx.ana(0x63, 4), rx.ana(0x63, 5), rx.ana(0x62, 0), int(rx.cmd("r 600b0154 1").split()[2], 16)
            try:
                phase("tone-off")
                for ch in (6, 8, 6):
                    tone(ch)
                    phase(f"tone-ch{ch}-{2407 + 5 * ch}")
                for high in (0xb0, 0xd0):                       # our own frequency word, as E278
                    rx.ana(0x63, 4, high)
                    rx.ana(0x63, 5, 0)
                    phase(f"tone-ch6-word-{high:02x}00")
                rx.ana(0x63, 4, hi)
                rx.ana(0x63, 5, lo)
                phase("tone-ch6-word-back")
                rx.cmd(f"w 600b0154 {pwc & ~(1 << 29):x}")       # XPD_RFRX_PBUS off
                phase("tone-ch6-rfrx-off")
                rx.cmd(f"w 600b0154 {pwc:x}")
                phase("tone-ch6-rfrx-back")
                rx.ana(0x62, 0, ctl & ~0x20)                    # synthesiser enable off; last, the search is lost
                phase("tone-ch6-synth-off")
                rx.ana(0x62, 0, ctl)
                phase("tone-ch6-synth-back")
                tx.close()
                tx = None
                time.sleep(1)
                phase("tone-off-tx-reset")
            finally:
                rx.ana(0x63, 4, hi)
                rx.ana(0x63, 5, lo)
                rx.cmd(f"w 600b0154 {pwc:x}")
                print("receiver word and power written back,", rx.cmd("x s"), flush=True)
        finally:
            if tx:
                tx.close()
    finally:
        rx.close()


if __name__ == "__main__":
    main()
