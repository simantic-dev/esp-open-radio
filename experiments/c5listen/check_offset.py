#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the recorded C5 channel experiment and print retained SUM totals."""
from collections import Counter
from pathlib import Path

LOG = Path(__file__).resolve().parents[2] / "docs/reference"


def rows(name, tag):
    for line in (LOG / f"c5-channel-{name}.txt").read_text().splitlines():
        if line.startswith(tag + " ") and line.split()[1][0].isdigit():
            yield line.split()[1:]


def check_path():
    # Each input walks independently with the other fixed at 24, then all
    # 32 codes of [27:23] run at three MAC offsets. Both orders are recorded.
    cases = Counter()
    for base in (0x40000000, 0x50000000, 0x54000000, 0x74000000):
        for x in (0, 1, 2, 4, 8, 16, 24, 32, 39, 64, 78):
            cases[base | x, 24] += 2
            cases[base | 24, x] += 2
    for code in range(32):
        for freq in (0, 24, 78):
            cases[0x50000018 | (code << 23), freq] += 2
    for control, low, freq, mirror, pulse, ready, end, off, later, flags, pair in rows("offset", "path"):
        w, n, f = int(control, 16), int(low), int(freq)
        cases[w, f] -= 1
        assert n == w & 255 and int(mirror) == f and pair == "6667"
        enabled = bool(w & (1 << 28))
        auto = enabled and not w & (1 << 29)
        correction = (((w >> 24) + 8) & 15) - 8
        manual = (n << 8 if enabled else 0) | (2 * n)
        active = ((f + correction) & 127) << 8 if auto else 0
        idle = manual if auto else 2 * n
        expected = (manual, active, active, idle | (0x8000 if auto else 0), idle)
        assert tuple(int(x, 16) for x in (pulse, ready, end, off, later)) == expected, control
        assert flags == ("11101" if auto else "10000" if enabled else "00000")
    assert not any(cases.values()), "missing or duplicate PATH trial"


def check_sum():
    counts, matches, verified = Counter(), Counter(), Counter()
    pending = None
    rows_per_run = Counter()
    for line in (LOG / "c5-channel-sum.txt").read_text().splitlines():
        if ".bin SHA256 " in line:
            assert pending is None
            run = line.split(".")[0]
        elif line.startswith("sum ") and line.split()[1].isdigit():
            assert pending is None
            pending = list(map(int, line.split()[1:]))
        elif line.startswith("RX ") and pending is not None:
            g, ch, _, ready, end, off, _, _, alias, stable, mirror, addr, good = map(int, line.split()[1:])
            rows_per_run[run] += 1
            freq, add, *checks = pending
            pending = None
            assert freq == (0, 24, 78)[ch - 37] + (0, 4, 0, 4, 4, 8)[g]
            assert add == (4, 0, 0, 0, 4, -4)[g]
            assert ready == end == alias == stable == mirror == 40 and off == 0
            assert checks[0] == (0 if run == "sumwarm2" else 40)
            if run == "sumfinal":
                assert checks[-1] == 0
            if run == "sumstatus":
                assert checks[2:] == [0, 0, 40]
            assert 0 <= good <= addr <= 40
            if g in (1, 2, 4) or run == "sumcold":
                assert addr == 0
            if run in ("sumwarm2", "sumfinal", "sumstatus"):
                counts[g, ch] += 40
                matches[g] += addr
                verified[g] += good
    assert pending is None
    assert rows_per_run == dict(sumcold=42, sumwarm2=42, sumfinal=42, sumstatus=42, upper=24)
    for g in range(6):
        windows = 480 if g == 0 else 240
        assert all(counts[g, ch] == windows for ch in (37, 38, 39))
        print(f"group {g}: {3 * windows} windows, {matches[g]} matches, {verified[g]} verified")


if __name__ == "__main__":
    check_path()
    check_sum()
