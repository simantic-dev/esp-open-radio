# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Load one C6 digital baseband probe into C6 RAM over the UART bridge, keep the raw
log and summarise every shot. RAM only, receive only. Without a port: analyse saved logs."""
import argparse
import hashlib
import subprocess
import sys
import time
from pathlib import Path

N, MARK = 8192, 0xA5A0055A


def s10(v):
    return ((v + 512) & 1023) - 512


def decode(tokens):
    words = []
    for token in tokens:
        word, _, run = token.partition("*")
        words += [int(word, 16)] * (int(run, 16) if run else 1)
    return words


def parse(lines):
    """Header fields, stage rows and shots [(stage, trigger, fields, words)] from a probe log."""
    header, stages, shots, current, end = None, {}, [], None, None
    for line in lines:
        kind, *rest = line.split()
        if kind == "P":
            header = rest
        elif kind == "G":
            stages[int(rest[0])] = rest
        elif kind == "S":
            current = (rest, [])
        elif kind == "D":
            current[1].extend(rest)
        elif kind == "E":
            shots.append((int(current[0][0]), int(current[0][1]), current[0], decode(current[1])))
        elif kind in ("Z", "X"):
            end = kind
    return header, stages, shots, end


def check(fields, words):
    """E272 instrument checks for one shot. Returns a list of failures."""
    _, trigger, _, done, index, _, written, guard, owner = (int(x, 16) for x in fields[:9])
    bad = []
    if len(words) != N:
        bad.append("length")
    if not guard:
        bad.append("guard")
    if owner & 0x10f00:
        bad.append("owner")
    if trigger and (not done or index != N):
        bad.append("completion")
    if not trigger and (done or index or written or set(words) != {MARK}):
        bad.append("omitted trigger moved")
    if trigger and written != N:
        bad.append("incomplete bank")
    if written != sum(w != MARK for w in words):
        bad.append("written count")
    return bad


def low_pair_pattern(words):
    """Only low 20 bits. Even a nonperiodic bank needs a separate RF check."""
    if len(words) < 3:
        raise ValueError("short I/Q bank")
    a, b = words[0] & 0xfffff, words[1] & 0xfffff
    if all((word & 0xfffff) == (b if i % 2 else a) for i, word in enumerate(words)):
        return "constant" if a == b else "alternating"
    return "unclassified"


def stats(words):
    x, y = [s10(w) for w in words], [s10(w >> 10) for w in words]
    vary = 0
    for w in words:
        vary |= w ^ words[0]
    n = len(words)
    return {
        "unique": len(set(words)), "varying": vary,
        "changes": sum(words[i] != words[i - 1] for i in range(1, n)),
        "mean": (sum(x) / n, sum(y) / n),
        "var": (sum(v * v for v in x) / n - (sum(x) / n) ** 2, sum(v * v for v in y) / n - (sum(y) / n) ** 2),
        "rails": sum(a in (511, -512) or b in (511, -512) for a, b in zip(x, y)),
    }


def summarise(lines, out=sys.stdout):
    header, stages, shots, end = parse(lines)
    failures = [] if end == "Z" and header else ["no clean end marker"]
    print("P", *(header or []), file=out)
    if header and header[-1] == "c6ac":
        mask, power = (int(word, 16) for word in header[:2])
        if power & 0xf0000000 or shots or list(stages) != list(range(4)):
            failures.append("invalid completion test")
        for step, row in stages.items():
            arm, count = (int(word, 16) for word in row[1:])
            expected_arm = 3 - step if mask & 0x20000 else step
            if arm != expected_arm or count > 32:
                failures.append("invalid arm or count")
            print(f"arm={arm} acknowledged={count}/32", file=out)
        print("RESULT", failures or "instrument checks passed", file=out)
        return not failures
    if [(s, t) for s, t, _, _ in shots] != [(s, t) for s in range(10) for t in (0, 1)]:
        failures.append("incomplete or reordered shots")
    channel = header and header[-1] == "c6fe"
    if channel:
        for stage, row in stages.items():
            if len(row) < 11 or row[1] != header[0]:
                failures.append("invalid channel stage")
                continue
            flags = "".join(str(int(word, 16) >> 8 & 1) for word in row[5:8])
            print(f"stage={stage} channel={row[4]} channel_done={flags}", file=out)
    for stage, trigger, fields, words in shots:
        if stage not in stages or len(words) < 3:
            failures.append("missing stage or empty bank")
            continue
        power = int(stages[stage][3], 16) & 0xf0000000
        # The channel probe explicitly tags its header. The clock check never powers RF.
        expected = 0xe0000000 if channel and int(header[0], 16) & 8 else 0
        if power != expected:
            failures.append("unexpected RF power controls")
        bad = check(fields, words)
        failures += [f"stage {stage} trigger {trigger}: {b}" for b in bad]
        s = stats(words)
        period64 = words[:64]*128 == words and s["changes"] > 0
        print(f"stage={stage} clocks={stages[stage][1]} trigger={trigger} mux={fields[2]} done={fields[3]} index={int(fields[4], 16)} "
              f"cycles={int(fields[5], 16)} written={int(fields[6], 16)} unique={s['unique']} changes={s['changes']} "
              f"iq_pattern={low_pair_pattern(words)} period64={int(period64)} iq_vary={int(bool(s['varying'] & 0xfffff))} varying={s['varying']:08x} first={words[0]:08x} meanI={s['mean'][0]:.1f} meanQ={s['mean'][1]:.1f} "
              f"varI={s['var'][0]:.1f} varQ={s['var'][1]:.1f} rails={s['rails']} lanes={fields[9] if len(fields) > 9 else 'c2040'} {'FAIL ' + ','.join(bad) if bad else 'ok'}",
              file=out)
    print("RESULT", "FAIL: " + "; ".join(failures) if failures else f"instrument checks passed, end {end}", file=out)
    return not failures


def image(path):
    from elftools.elf.elffile import ELFFile
    with path.open("rb") as source:
        elf = ELFFile(source)
        sections = sorted((s["sh_addr"], s.data()) for s in elf.iter_sections() if s["sh_flags"] & 2 and s.data_size)
        base, data = 0x40800000, b""
        for addr, blob in sections:
            if addr < base + len(data) or addr + len(blob) > base + 8192:
                raise ValueError("Expected a small contiguous C6 RAM image at 0x40800000")
            data += bytes(addr - base - len(data)) + blob
        if not base <= elf.header.e_entry < base + len(data):
            raise ValueError("Entry point outside the RAM image")
        return elf.header.e_entry, base, data + bytes(-len(data) % 4)


def run(port, expected, elf, log):
    import esptool
    if not Path(port).is_char_device():
        raise ValueError("Use a UART0 bridge")
    for alias in sorted({port, port.replace("/cu.", "/tty.")}):
        busy = subprocess.run(["/usr/sbin/lsof", alias], timeout=5, capture_output=True, check=False)
        if busy.returncode != 1 or busy.stdout or busy.stderr:
            raise RuntimeError(f"Could not confirm exclusive access to {alias}")
    entry, base, data = image(elf)
    print(f"# {time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())} {elf.name} SHA256 "
          f"{hashlib.sha256(elf.read_bytes()).hexdigest()} esptool {esptool.__version__}", file=log, flush=True)
    loader = esptool.get_default_connected_device([port], port=port, connect_attempts=2,
                                                   initial_baud=115200, chip="auto")
    lines = []
    try:
        if loader.CHIP_NAME != "ESP32-C6" or loader.read_mac() != expected:
            raise ValueError("Connected board did not match expected C6 identity")
        print(f"# identity matched, {loader.get_chip_description()}, crystal {loader.get_crystal_freq()} MHz, "
              "reset by RTS into ROM download mode", file=log, flush=True)
        loader.change_baud(921600)
        size = loader.ESP_RAM_BLOCK
        loader.mem_begin(len(data), (len(data) + size - 1) // size, size, base)
        for sequence, offset in enumerate(range(0, len(data), size)):
            loader.mem_block(data[offset:offset + size], sequence)
        loader.mem_finish(entry)
        loader._port.timeout = .5
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            line = loader._port.readline().decode(errors="replace").strip()
            if line[:2] in ("P ", "G ", "S ", "D ") or line in ("E", "Z", "X"):
                lines.append(line)
                print(line, file=log)
                if line in ("Z", "X"):
                    return lines
        raise TimeoutError("No firmware completion marker")
    finally:
        try:
            loader.hard_reset(uses_usb=False)
            print("# hard reset sent", file=log, flush=True)
        finally:
            loader._port.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", type=Path, help="probe ELF to run, or a saved log to analyse")
    parser.add_argument("--port")
    parser.add_argument("--expected-mac")
    parser.add_argument("--log", type=Path, help="raw log to write (required with --port)")
    args = parser.parse_args()
    if args.port:
        expected = tuple(bytes.fromhex((args.expected_mac or "").replace(":", "")))
        if len(expected) != 6 or not args.log or args.log.exists():
            parser.error("--port requires --expected-mac and a new --log path")
        with args.log.open("w") as log:
            lines = run(args.port, expected, args.target, log)
    else:
        lines = [l.strip() for l in args.target.read_text().splitlines() if not l.startswith("#")]
    sys.exit(not summarise(lines))
