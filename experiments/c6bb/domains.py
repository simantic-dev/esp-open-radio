# SPDX-License-Identifier: MIT
"""C6 reset domains. Public RX test, addresses and measured signal statistics only."""

import argparse
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

from run import low_pair_pattern

FE, BB, FREQ = (0x600A9810, 1 << 14), (0x600A9810, 1 << 8), (0x600A00C0, 1 << 30)
PAGES = ((0x600A0000, 58), (0x600A0400, 41), (0x600A0800, 87), (0x600A7000, 121))


# Address, mask, active during the intervention.
CASES = {
    "bb": (*BB, 1),
    "fe": (*FE, 1),
    "freq": (*FREQ, 0),
    "omit": (*FE, 1),
    "rxpower": (0x600B0154, 1 << 29, 0),
    "fe160": (0x600A9814, 1 << 14, 0),
    "fe80": (0x600A9814, 1 << 13, 0),
    "agc": (0x600A7030, 1 << 29, 1),
    "bbgate": (0x600A981C, 2, 0),
}


def handshake(read, write, sample, mode):
    # Public ESP-IDF v6.1.1 FECOEX reset, request and done bits.
    reg, reset = FREQ
    status, request, done = 0x600A00CC, 1 << 14, 1 << 8

    def observe(stage):
        flags = [int(bool(read(status)[0] & done)) for _ in range(3)]
        print("done", stage, *flags, flush=True)
        sample(stage)

    saved = read(reg)[0]
    if not (saved & reset) or (saved & request):
        raise ValueError("unexpected channel controls")
    observe("start")
    try:
        write(reg, saved & ~reset)
        observe("held")
        write(reg, saved)
        observe("released")
        if mode != "sham":
            write(reg, saved | request)
            write(reg, saved)
        observe("pulse")
        time.sleep(0.25)
        observe("delayed")
    finally:
        write(reg, saved)
        if (read(reg)[0] ^ saved) & (request | reset):
            raise ValueError("control restore failed")


def direct(cmd, reverse):
    # E278 predictions. Compare the two signed bins in the same bank.
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/trace"))
    from c6_divider import capture

    def byte(block, address, value=None):
        request = f"i {block:x} {address:x}"
        if value is not None:
            request += f" {value:02x}"
        result = int(cmd(request).split()[1], 16)
        if value is not None and result != value:
            raise RuntimeError("analog write did not hold")
        return result

    div, high, low = byte(0x62, 16), byte(0x63, 4), byte(0x63, 5)
    try:
        byte(0x62, 16, div | 8)
        byte(0x63, 5, 0)
        for v in ((0xB0, 0xA0) if reverse else (0xA0, 0xB0)) * 4:
            byte(0x63, 4, v)
            time.sleep(0.05)
            levels, rails = capture(cmd)
            if byte(0x63, 4) != v or byte(0x63, 5) != 0 or byte(0x62, 16) != (div | 8):
                raise RuntimeError("tuning changed during capture")
            print(f"tune {v:02x}00 {levels[-896]:.2f} {levels[-576]:.2f} {rails}", flush=True)
    finally:
        try:
            byte(0x63, 4, high)
        finally:
            try:
                byte(0x63, 5, low)
            finally:
                byte(0x62, 16, div)


def experiment(cmd, mode):
    def read(a, n=1):
        line = cmd(f"r {a:x} {n:x}").split()
        if len(line) != n + 2 or int(line[1], 16) != a:
            raise ValueError("bad read")
        return [int(v, 16) for v in line[2:]]

    def write(a, v):
        if int(cmd(f"w {a:x} {v:x}").split()[1], 16) != a:
            raise ValueError("bad write")

    def sample(label):
        time.sleep(0.04)
        for _ in range(3):
            row = cmd("g 2000 0").split()
            if row[:3] != ["G", "1", "8192"] or len(row) != 21:
                raise ValueError("capture failed")
            n, i, q, ii, qq = map(int, row[2:7])
            v = (ii + qq) * n - i * i - q * q
            print(label, v, row[12], flush=True)

    def inspect_bank(label):
        # Keep only aggregate counts. The g reply must describe this exact SRAM bank.
        g = cmd("g 2000 0").split()
        if len(g) != 21 or g[:3] != ["G", "1", "8192"]:
            raise ValueError("capture failed")
        bank = [w & 0xFFFFF for i in range(8) for w in read(0x40840000 + 4096 * i, 1024)]
        counts = Counter(bank)
        x = [((w + 512) & 1023) - 512 for w in bank]
        y = [(((w >> 10) + 512) & 1023) - 512 for w in bank]
        if [sum(x), sum(y), sum(v * v for v in x), sum(v * v for v in y)] != list(map(int, g[3:7])):
            raise ValueError("bank statistics differ")
        changes = sum(bank[i] != bank[i - 1] for i in range(1, len(bank)))
        print(
            "bank",
            label,
            len(counts),
            changes,
            g[12],
            min(x),
            max(x),
            min(y),
            max(y),
            low_pair_pattern(bank),
            *(f"{w:05x}*{n}" for w, n in counts.most_common(4) if len(counts) <= 4),
            flush=True,
        )

    def region():
        return {a + 4 * i: w for a, n in PAGES for i, w in enumerate(read(a, n))}

    def phase(name):
        sample(name)
        r = region()
        time.sleep(0.02)
        s = region()
        return {a: w for a, w in r.items() if s[a] == w}

    if mode.startswith(("basic-fields", "basic-ack")):
        gate, mask, _ = CASES["bbgate"]
        power = 0x600B0154
        original, saved = read(power)[0], read(gate)[0]
        offsets = [
            0x410,
            0x414,
            0x420,
            0x44C,
            0x450,
            *range(0x468, 0x4A4, 4),
            *range(0x814, 0x82C, 4),
            0x834,
            *range(0x8C8, 0x8D8, 4),
            *range(0x8E0, 0x908, 4),
            0x958,
        ]
        reverse = mode.endswith("reverse")
        try:
            write(power, original & ~(1 << 28))
            if read(power)[0] & (1 << 28):
                raise ValueError("TX control not off")
            write(gate, saved | mask)
            sample("before")
            if mode.startswith("basic-ack"):
                result = cmd(f"l c0 {int(reverse)}")
                print("field c0", result, flush=True)
                if not result.startswith("L ack "):
                    raise RuntimeError("channel control failed")
                sample("after")
                return
            for offset, bit in ((0x981C, 2), (0x9814, 1 << 14)):
                result = cmd(f"l {offset:x} {int(reverse)}")
                print(f"control {offset:04x} {result}", flush=True)
                if result != f"L ok {bit:08x}":
                    raise RuntimeError("positive control did not stop samples")
            for offset in reversed(offsets) if reverse else offsets:
                result = cmd(f"l {offset:x} {int(reverse)}")
                print(f"field {offset:03x} {result}", flush=True)
                if not (result.startswith("L ok ") or result == "L unstable"):
                    raise RuntimeError("stopped on failed field control")
            print("total", cmd("l 0 0"), flush=True)
            sample("after")
        finally:
            write(gate, saved)
            write(power, original)
            if read(gate)[0] != saved or read(power)[0] != original:
                raise ValueError("restore failed")
        return
    if mode in ("basic-wake", "basic-off", "basic-clocks", "noinit", "noinit-fe", "noinit-swap"):
        # On basic-wake and basic-off the only PHY enable has already been paired with disable.
        gate, mask, _ = CASES["bbgate"]
        power, clocks, fo = 0x600B0154, 0x600A9814, 0x600A9818
        saved = {a: read(a)[0] for a in (power, clocks, fo, gate)}
        if saved[power] & 0x10000000:
            raise ValueError("TX power control active after disable")
        sample("baseline")
        try:
            write(clocks, saved[clocks] | 0x1E4C0)
            write(fo, saved[fo] | 0x1E4C0)
            write(gate, saved[gate] | mask)
            if mode == "noinit-fe":
                reset, bit = FE
                original = read(reset)[0]
                try:
                    write(reset, original | bit)
                finally:
                    write(reset, original)
            if mode == "noinit-swap":
                write(power, saved[power] | 0xE0000000)
                if read(power)[0] & 0xF0000000 != 0xE0000000:
                    raise ValueError("unexpected RX power")
            sample("first")
            inspect_bank("first")
            if mode == "noinit-swap":
                write(power, saved[power])
            elif mode != "basic-off":
                write(power, saved[power] | 0xE0000000)
                if read(power)[0] & 0xF0000000 != 0xE0000000:
                    raise ValueError("unexpected RX power")
            sample("second")
            inspect_bank("second")
            handshake(read, write, sample, "request")
            write(gate, saved[gate] & ~mask)
            sample("closed")
            write(gate, saved[gate] | mask)
            sample("opened")
        finally:
            for a in (gate, power, fo, clocks):
                write(a, saved[a])
            if any(read(a)[0] != v for a, v in saved.items()):
                raise ValueError("restore failed")
        sample("returned")
        return
    if mode.startswith(("basic", "init", "clock-only")):
        gate, mask, _ = CASES["bbgate"]
        saved = read(gate)[0]
        sample("baseline")
        try:
            if mode.startswith("basic") or mode in ("init-bb", "init-both", "clock-only"):
                write(gate, saved | mask)
                if not read(gate)[0] & mask:
                    raise ValueError("BB write not accepted")
            sample("before")
            if mode == "basic":
                inspect_bank("enabled")
            if "tune" in mode:
                direct(cmd, mode.endswith("-reverse"))
                sample("after")
            else:
                handshake(read, write, sample, "sham" if mode in ("init", "init-bb") else "request")
        finally:
            write(gate, saved)
            if read(gate)[0] != saved:
                raise ValueError("BB restore")
        sample("returned")
        return
    if mode in ("request", "sham"):
        return handshake(read, write, sample, mode)
    if mode.startswith("req-"):
        name = mode[4:]
        addr, mask, level = CASES[name]
        saved = read(addr)[0]
        if bool(saved & mask) == level:
            raise ValueError("intervention already active")
        sample("reference")
        try:
            write(addr, saved ^ mask)
            if not (read(addr)[0] ^ saved) & mask:
                raise ValueError("control did not change")
            if name == "fe":
                write(addr, saved)
            handshake(read, write, sample, mode)
        finally:
            write(addr, saved)
            if (read(addr)[0] ^ saved) & mask:
                raise ValueError("restore failed")
        sample("returned")
        handshake(read, write, sample, mode)
        return
    addr, mask, level = CASES[mode]
    saved = read(addr)[0]
    if bool(saved & mask) == level:
        raise ValueError("intervention already active")
    before = phase("start")
    try:
        if mode != "omit":
            write(addr, saved ^ mask)
            if not (read(addr)[0] ^ saved) & mask:
                raise ValueError("intervention not accepted")
        during = phase("held")
    finally:
        if mode != "omit":
            write(addr, saved)
            if (read(addr)[0] ^ saved) & mask:
                raise ValueError("reset release failed")
    after = phase("released")
    time.sleep(0.25)
    later = phase("delayed")
    for tag, r in [("held", during), ("released", after), ("delayed", later)]:
        common = sorted(before.keys() & r.keys())
        print("diff", tag, len(common), *(f"{a:08x}" for a in common if before[a] != r[a]))


def main():
    import esptool.cmds

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--expected-mac", required=True)
    parser.add_argument(
        "mode",
        choices=[
            *CASES,
            "init",
            "init-bb",
            "init-req",
            "init-both",
            "clock-only",
            "basic",
            "basic-wake",
            "basic-off",
            "basic-clocks",
            "noinit",
            "noinit-fe",
            "noinit-swap",
            "basic-ack",
            "basic-ack-reverse",
            "basic-fields",
            "basic-fields-reverse",
            "basic-tune",
            "basic-tune-reverse",
            "init-tune",
            "init-tune-reverse",
            "request",
            "sham",
            *("req-" + c for c in ("fe", "bb", "fe160", "fe80", "rxpower", "bbgate")),
        ],
    )
    args = parser.parse_args()
    expected = tuple(bytes.fromhex(args.expected_mac.replace(":", "")))
    for alias in sorted({args.port, args.port.replace("/cu.", "/tty.")}):
        busy = subprocess.run(["/usr/sbin/lsof", alias], timeout=5, capture_output=True, check=False)
        if busy.returncode != 1 or busy.stdout or busy.stderr:
            raise RuntimeError(f"Could not confirm exclusive access to {alias}")
    chip = esptool.get_default_connected_device(
        [args.port], port=args.port, connect_attempts=3, initial_baud=115200, chip="auto"
    )
    try:
        if chip.CHIP_NAME != "ESP32-C6" or chip.read_mac() != expected:
            raise ValueError("expected C6 identity mismatch")
        basic = args.mode.startswith("basic")
        noinit = args.mode.startswith("noinit")
        build = "c6noinit" if noinit else ("c6basic" if basic else "e278-c6uart")
        image = Path(__file__).resolve().parents[2] / "build" / build / "poke.bin"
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

        time.sleep(0.4)
        if not cmd("b").startswith("B 408"):
            raise RuntimeError("missing poke RAM buffer")
        setup = ["m"]
        disabled = args.mode in ("basic-wake", "basic-off", "basic-clocks")
        if basic:
            if args.mode != "basic-clocks":
                setup.append("p 1")
                if disabled:
                    setup.append("p 0")
        elif not noinit and args.mode != "clock-only":
            setup.append("x i")
            if not args.mode.startswith("init"):
                setup.append("x r 7 0")
        for request in setup:
            if cmd(request) != request[0].upper() + " ok":
                raise RuntimeError(request)
        time.sleep(0.5)
        try:
            experiment(cmd, args.mode)
        finally:
            if args.mode == "clock-only" or disabled or noinit:
                print("restored clock controls")
            else:
                expected = "P ok" if basic else "X ok"
                if cmd("p 0" if basic else "x s") != expected:
                    raise RuntimeError("RX stop failed")
                print("restored", expected)
    finally:
        chip.hard_reset(uses_usb=False)
        chip._port.close()


if __name__ == "__main__":
    main()
