#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Compare crystal lines with C6 analog 0x62, register 16 bit 3 clear/set/restored.
Receive only. Use the E278 UART RAM build in fw/README.md and esptool 4.x.
Divider hypothesis from h0m3us3r/eSpDR and kbeckmann/esp32-multiband-sdr.
"""
import argparse
import cmath
import math
from pathlib import Path
import statistics
import time

N = 8192
BIN = 80 / N  # MHz


def fft(z):
    if len(z) == 1:
        return z
    even = fft(z[::2])
    odd = [x * cmath.exp(-1j * math.tau * i / len(z)) for i, x in enumerate(fft(z[1::2]))]
    return [a+b for a, b in zip(even, odd)] + [a-b for a, b in zip(even, odd)]


def spectrum(z):
    mean = sum(z) / N
    windowed = [(x-mean) * (.5 - .5*math.cos(math.tau*i/N)) for i, x in enumerate(z)]
    return [20*math.log10(max(abs(x)*2/N, 1e-12)) for x in fft(windowed)]


def line(db, mhz):
    """Strongest bin near either sign, level and contrast against the local median."""
    k = round(mhz / BIN)
    i = max((s*j for j in range(k-2, k+3) for s in (-1, 1)), key=db.__getitem__)
    floor = statistics.median(db[(i+j) % N] for j in range(-40, 41) if abs(j) >= 5)
    return i * BIN, db[i], db[i]-floor


def capture(cmd):
    g = cmd("g 2000 0").split()
    if len(g) != 21 or g[:3] != ["G", "1", str(N)]:
        raise RuntimeError("incomplete capture")
    z = []
    for start in range(0, N, 1024):
        addr = 0x40840000 + 4*start
        row = cmd(f"r {addr:x} 400").split()
        if len(row) != 1026 or int(row[1], 16) != addr:
            raise RuntimeError("short or misplaced bank read")
        for w in (int(x, 16) for x in row[2:]):
            z.append(complex(((w+512) & 1023)-512, (((w >> 10)+512) & 1023)-512))
    x, y = [v.real for v in z], [v.imag for v in z]
    if [sum(x), sum(y), sum(v*v for v in x), sum(v*v for v in y)] != list(map(int, g[3:7])):
        raise RuntimeError("bank differs from firmware statistics")
    return spectrum(z), g[12]


def report(cmd, pll, state, bit):
    time.sleep(.05)
    db, rails = capture(cmd)
    if (int(cmd("i 62 10").split()[1], 16) >> 3 & 1) != bit:
        raise RuntimeError("divider changed during capture")
    print(pll, state, bit, rails, end=" ")
    for ratio in (1, 5/6, 1/6):
        f, level, contrast = line(db, math.remainder(pll*ratio, 40))
        print(f"{f:+9.5f} {level:5.1f} {contrast:5.1f}", end="  ")
    peak = max((i for i in range(-N//2, N//2) if abs(i) > 10), key=db.__getitem__)
    print("peak", peak*BIN, flush=True)


def words(cmd):
    # E247: directly step the fractional word within the measured lock range.
    hi, lo = (int(cmd(f"i 63 {r}").split()[1], 16) for r in (4, 5))

    def write(h, l):
        for r, byte in ((4, h), (5, l)):
            if int(cmd(f"i 63 {r} {byte:02x}").split()[1], 16) != byte:
                raise RuntimeError("frequency word readback failed")

    try:
        for high in (0xb0, 0xd0, 0xa0, 0xc0, 0xb0):
            write(high, 0)
            report(cmd, 2400 + 60*high/256, f"{high:02x}00", 1)
    finally:
        write(hi, lo)


def alias_trial(cmd, descending, start, endpoints=False):
    """E278 follow-up: distinguish a changed readback from a changed spectrum."""
    def read(address):
        return int(cmd(f"i 63 {address:x}").split()[1], 16)

    def put(address, value):
        if int(cmd(f"i 63 {address:x} {value:02x}").split()[1], 16) != value:
            raise RuntimeError(f"alias {address:02x} write failed")

    def verify(word):
        for page in range(8):
            if (read(32*page+4) << 8 | read(32*page+5)) != word:
                raise RuntimeError(f"page {page} disagrees")

    # E247 and E278 predict 5/6 of the PLL setting minus 51 crystal harmonics.
    def index(w):
        return round(((2400 + 60*w/65536)*5/6 - 2040)/BIN)

    saved = read(4) << 8 | read(5)
    try:
        put(4, start >> 8)
        put(5, 0)
        verify(start)
        # Each transition changes one byte. Reverse both cycles on boot two.
        high_mask = start ^ 0xb000
        steps = (high_mask, 0x80) if not descending else (0x80, high_mask)
        word = start
        print("# address word predicted_bin target_dB other_low_dB other_high_dB contrast_dB global_bin rails")
        if endpoints:
            # Repeat C000 <-> C080 through 05 and E5 in balanced order.
            transitions = [(p, 0x80) for p in (0, 7, 7, 0)*4 for _ in range(2)]
        else:
            pages = range(7, -1, -1) if descending else range(8)
            transitions = [(p, mask) for p in pages for mask in steps * 2]
        for page, mask in transitions:
            target = word ^ mask
            high = mask == high_mask
            address = page*32 + (4 if high else 5)
            put(address, target >> 8 if high else target & 255)
            verify(target)
            word = target
            time.sleep(.05)
            db, rails = capture(cmd)
            if not int(cmd("i 62 10").split()[1], 16) & 8:
                raise RuntimeError("divider changed")
            verify(target)
            k = index(target)
            floor = statistics.median(db[k+j] for j in range(-40, 41) if abs(j) >= 5)
            peak = max((j for j in range(-N//2, N//2) if abs(j) > 10), key=db.__getitem__)
            print(f"alias {address:02x} {target:04x} {k} {db[k]:.2f} {db[index(target^0x80)]:.2f} "
                  f"{db[index(target^high_mask)]:.2f} {db[k]-floor:.2f} {peak} {rails}", flush=True)
    finally:
        try:
            put(4, saved >> 8)
        finally:
            put(5, saved & 255)
        verify(saved)
        print("restored all eight frequency word pairs", flush=True)


def run(port, setting):
    channel = int(setting) if setting.isdecimal() else 7
    port.timeout = 2

    def cmd(request):
        port.write((request+"\n").encode())
        prefix = request[0].upper()+" "
        end = time.monotonic()+10
        while time.monotonic() < end:
            s = port.readline().decode(errors="replace").strip()
            if s.startswith(prefix) and (prefix != "I " or len(s) == 4):
                return s
        raise TimeoutError(prefix)

    def select(value):
        if int(cmd(f"i 62 10 {value:02x}").split()[1], 16) != value:
            raise RuntimeError("divider readback failed")

    # The ROM loader can consume the first console line on UART handoff.
    time.sleep(.4)
    if not cmd("b").startswith("B 408"):
        raise RuntimeError("missing poke RAM buffer")
    print("C6 poke ready", flush=True)
    for request in ("m", "x i", f"x r {channel} 0"):
        if cmd(request) != request[0].upper()+" ok":
            raise RuntimeError(request)
    time.sleep(.5)
    pll = 2407 + 5*channel
    original = int(cmd("i 62 10").split()[1], 16)
    try:
        for state, value in (("clear", original & ~8), ("set", original | 8), ("restore", original)):
            select(value)
            report(cmd, pll, state, (value >> 3) & 1)
            if state == "set" and not setting.isdecimal():
                if setting == "words":
                    words(cmd)
                else:
                    alias_trial(cmd, setting.endswith("-reverse"), 0xa000 if "-ab" in setting else 0xc000,
                                endpoints=setting == "endpoints")
                report(cmd, pll, "return", 1)
    finally:
        try:
            select(original)
        finally:
            if cmd("x s") != "X ok":
                raise RuntimeError("RX stop failed")
        print("restored X ok", flush=True)


if __name__ == "__main__":
    import esptool.cmds
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--expected-mac", required=True)
    parser.add_argument("setting", choices=[str(i) for i in range(1, 14)] + [
        "words", "aliases", "aliases-reverse", "aliases-ab", "aliases-ab-reverse", "endpoints"])
    args = parser.parse_args()
    expected = tuple(bytes.fromhex(args.expected_mac.replace(":", "")))
    chip = esptool.get_default_connected_device([args.port], port=args.port, connect_attempts=3,
                                                 initial_baud=115200, chip="auto")
    try:
        if chip.CHIP_NAME != "ESP32-C6" or chip.read_mac() != expected:
            raise ValueError("expected C6 identity mismatch")
        image = Path(__file__).resolve().parents[2] / "build/e278-c6uart/poke.bin"
        chip.change_baud(921600)
        esptool.cmds.load_ram(chip, argparse.Namespace(filename=str(image)))
        run(chip._port, args.setting)
    finally:
        chip.hard_reset(uses_usb=False)
        chip._port.close()
