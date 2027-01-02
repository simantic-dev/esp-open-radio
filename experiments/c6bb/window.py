# SPDX-License-Identifier: MIT
"""Load a standalone C6 window probe, or validate and tabulate existing logs."""
import argparse
import csv
import re
import sys
from pathlib import Path

import run


def interval(trace):
    # Require both boundaries. An entire scan of zeroes is not evidence.
    m = re.fullmatch(r"4+(0+)8+", trace)
    return (0x90 + m.start(1), 0x90 + m.end(1) - 1) if m else None


def rows(lines):
    it = iter(lines)
    head, case, power, _ = next(it).split()
    c = int(case, 16)
    if head != 'P' or power != '08000000' or c not in (*range(8), 10, 11):
        raise ValueError("unexpected start")
    grid = c & 8
    freqs = list(range(2402, 2460, 2)) if grid else [2402, 2426, 2450]
    if c & 1:
        freqs.reverse()
    if not grid:
        freqs.append(freqs[0])
    result = []
    for i, mhz in enumerate(freqs):
        before = next(it).split()
        scans = [next(it).split(), next(it).split()]
        after = next(it).split()
        stage = f"{i:02x}" if grid else f"{i:x}"
        if (before[:2] != ['G', stage] or after[:2] != before[:2] or
                len(before) != 7 or len(after) != 7 or before[-1] != 'e8000000'):
            raise ValueError("bad stage or power")
        word, auto, flags, status = (int(x, 16) for x in before[2:6])
        center, ready, final, high, low = (int(x, 16) for x in after[2:])
        if (max(auto, flags, status, ready, final, high, low) > 255 or
                word != round((mhz - 2400)*65536/60) or word != high*256 + low):
            raise ValueError("bus or word mismatch")
        for j, scan in enumerate(scans):
            if len(scan) != 3 or scan[:2] != ['D', str(j)] or not re.fullmatch('[0-9a-f]{97}', scan[2]):
                raise ValueError("incomplete scan")
        up, down = scans[::(-1 if c & 1 else 1)]
        up, down = up[2], down[2][::-1]
        if center:
            a, b = interval(up), interval(down)
            if (not a or not b or center != sum(b if c & 1 else a)//2 or
                    not max(a[0], b[0]) <= center <= min(a[1], b[1]) or final != 0):
                raise ValueError("unconfirmed center")
        iq = ''
        if not grid:
            for trigger in (0, 1):
                fields = next(it).split()
                if fields[:4] != ['S', stage, str(trigger), '1'] or fields[-1] != '0c2040':
                    raise ValueError("capture order")
                words = []
                for line in it:
                    if line == "E":
                        break
                    if not line.startswith("D "):
                        raise ValueError("capture data")
                    words.extend(run.decode(line.split()[1:]))
                if run.check(fields[1:], words):
                    raise ValueError("failed bank check")
                if trigger:
                    iq = run.low_pair_pattern(words)
        result.append([case, stage, mhz, f"{word:04x}", f"{auto:02x}", status,
                       up, down, f"{center:02x}" if center else '', ready, final, iq])
    if list(it) != ["Z"]:
        raise ValueError("missing clean end or extra data")
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('paths', nargs='+', type=Path)
    parser.add_argument('--port')
    parser.add_argument('--expected-mac')
    parser.add_argument('--log', type=Path)
    args = parser.parse_args()
    if args.port:
        mac = tuple(bytes.fromhex((args.expected_mac or '').replace(':', '')))
        if len(mac) != 6 or not args.log or len(args.paths) != 1:
            parser.error("supply one ELF, --expected-mac and a new --log")
        with args.log.open('x') as log:
            rows(run.run(args.port, mac, args.paths[0], log))
        print("Instrument checks passed", args.log)
    else:
        out = csv.writer(sys.stdout, lineterminator='\n')
        out.writerow("utc elf_sha256 case step_hex target_mhz word_hex auto_hex auto_status up down center_hex reg7 reg12 iq".split())
        for path in args.paths:
            lines = path.read_text().splitlines()
            meta = lines[0].split()
            if lines[-1] != '# hard reset sent' or meta[3] != 'SHA256':
                raise ValueError("missing provenance")
            for row in rows(line for line in lines if not line.startswith('#')):
                out.writerow([meta[1], meta[4], *row])
