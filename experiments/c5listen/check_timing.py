#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Replay the C5 timing matrices. All timings are CPU cycle counts."""
from collections import defaultdict
from pathlib import Path
from statistics import median

LOG = Path(__file__).resolve().parents[2] / "docs/reference/c5-rx-timing.txt"


def matrix(name, p):
    if name == "timing":
        for word in (0, 0x180, 0x3160, 0x20e0):
            for sel in ("fffeff", "ffffef", "ffffff"):
                for h, s in ((2, 2), (4, 2), (8, 2), (2, 4), (2, 8)):
                    yield f"timing {p} {word:04x} {sel} {h} {s}", [(h, s)] * 6
    elif name == "count":
        masks = [(0, 0)] + [(1 << i, 0) for i in range(32)] + [(0, 1 << i) for i in range(7, 17)]
        for aux, extra in (masks[::-1] if p else masks):
            for h in (2, 8):
                yield f"count {p} {aux:08x} {extra:08x} {h}", [(h, 2)] * 4
    else:
        offsets = [(0xf038, 0, 1), (0x34, 0, 32), (0x2c, 0, 32), (0x20, 16, 32)]
        for offset, lo, hi in (offsets[::-1] if p else offsets):
            bits = list(range(lo, hi))
            for b in [-1] + (bits[::-1] if p else bits):
                value = 0 if b == -1 else 1 << b
                yield f"steps {p} {offset:04x} {b} {value:08x}", [(2, 2)] * 2 + [(8, 2)] * 2


def timing(name, rows):
    assert next(rows) == "entry fffeff 00000042 00000042"
    groups = defaultdict(list)
    for p in range(2):
        expected = list(matrix(name, p))
        if p and name == "timing":
            expected.reverse()
        for label, settings in expected:
            row = next(rows).split()
            assert " ".join(row[:-len(settings)]) == label, label
            for key, trial in zip(settings, row[-len(settings):]):
                read, manual, auto, a, b = trial.split("/")
                assert (a, b) == ("6666", "6667")
                groups[key].append((int(read), int(manual), int(auto)))
    values = {key: tuple(map(median, zip(*data))) for key, data in groups.items()}
    for key, data in groups.items():
        print(name, *key, len(data), *values[key])
    assert values[2, 2][1] < values[8, 2][1]
    assert values[2, 2][2] < values[8, 2][2]
    if name == "timing":
        assert values[2, 2][0] < values[2, 4][0] < values[2, 8][0]
        assert values[2, 2][1:] == values[2, 4][1:] == values[2, 8][1:]
        assert values[2, 2][0] == values[4, 2][0] == values[8, 2][0]


def phase(name, rows):
    curves = defaultdict(list)
    for p in range(2):
        for h in ((8, 2) if p else (2, 8)):
            for i in range(201):
                delay = (200 - i if p else i) * (60 if h == 2 else 150)
                tag, order, duration, target, *trials = next(rows).split()
                assert [tag, order, duration, target] == ["phase", str(p), str(h), str(delay)]
                assert len(trials) == 4
                for j, trial in enumerate(trials):
                    issue, read, end, flags, byte = trial.split("/")
                    req = p ^ (j // 2)
                    assert int(byte, 16) == 0x66 + ((j % 2) ^ (name == "swap"))
                    assert flags in (("00", "01", "11") if req else ("00",))
                    assert delay <= int(issue) < int(end) and int(read) > 0
                    curves[h, p, j % 2, req].append((delay, int(read)))
    for h in (2, 8):
        for req in (0, 1):
            jumps = []
            for p in (0, 1):
                for pos in (0, 1):
                    data = sorted(curves[h, p, pos, req])
                    jumps.append(sum(b[1] - a[1] > 180 for a, b in zip(data, data[1:])))
            print(name, h, "request" if req else "control", *jumps)
            if name == "quiet":
                assert jumps == [32 if req else 0] * 4



def main():
    sections = LOG.read_text().strip().split("\n\n")[1:]
    names = ["timing", "count", "steps", "phase", "start", "startcheck", "swap", "quiet"]
    assert len(sections) == len(names)
    for name, section in zip(names, sections):
        rows = iter(section.splitlines())
        assert next(rows).startswith(name + "cold.bin SHA256 ")
        assert next(rows) == "ROM reset=15 strap=0008 power=0c000000"
        assert next(rows) == "C5 RAM reset=15 strap=0008 entry=0c000000"
        assert next(rows) == "No PHY call"
        if name in ("timing", "count", "steps"):
            timing(name, rows)
        else:
            phase(name, rows)
        assert list(rows) == ["DONE"]


if __name__ == "__main__":
    main()
