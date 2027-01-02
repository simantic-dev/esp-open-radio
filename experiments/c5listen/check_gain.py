#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate the C5 front-end comparisons and print per-stage totals."""
from collections import Counter
from pathlib import Path

LOG = Path(__file__).resolve().parents[2] / "docs/reference/c5-rx-gain.txt"


def check_slots(lines, reverse):
    words = [x << shift for shift in (5, 10, 15, 20) for x in range(32)]
    for shift in (5, 10, 15):
        for a, b in ((7, 8), (8, 7), (11, 12), (12, 11)):
            words.append((a | (b << 5)) << shift)
    for word in (words[::-1] if reverse else words):
        assert lines.pop(0) == f"slots {reverse} {word:08x}" + " 6667/6667" * 3


def check_markers(lines, reverse):
    words = [0, 0x180, 0x3160, 0x20e0]
    bits = range(31, -1, -1) if reverse else range(32)
    for word in (words[::-1] if reverse else words):
        for i, bit in enumerate([-1, *bits]):
            aux = 0 if bit < 0 else 1 << bit
            pair = "6667" if (reverse + i) % 2 else "6666"
            prefix = f"marker {reverse} {word:04x} {bit} {aux:08x}"
            assert lines.pop(0) == prefix + f" {pair}/{pair}" * 3


def check(run, lines):
    counts = Counter()
    assert lines.pop() == "DONE"
    cold = run == "pair78cold"
    if cold:
        assert lines.pop(0) == "ROM reset=01 strap=0008 power=08000000"
        assert lines.pop(0) == "C5 RAM reset=01 strap=0008 entry=0c000000"
    elif run in ("slotscold", "markercold"):
        assert lines.pop(0) == "ROM reset=15 strap=0008 power=0c000000"
        assert lines.pop(0) == "C5 RAM reset=15 strap=0008 entry=0c000000"
    else:
        assert lines.pop(0) == "ROM reset=15 strap=0008 power=ff800000"
    assert lines.pop(0) == "No PHY call"
    for p in range(2):
        if run == "slotscold":
            check_slots(lines, p)
            continue
        if run == "markercold":
            check_markers(lines, p)
            continue
        if run == "walk":
            bits = range(31, -1, -1) if p else range(32)
            for i in [-1, *bits, 32, 33]:
                result = ["01", "01", "00" if i in (7, 8, 32) else "11"]
                if p:
                    result.reverse()
                assert lines.pop(0).split() == ["walk", str(p), str(i), *result]
            continue
        if run == "neighbor":
            stages = [(f"neighbor {p} {offset} {s} 1 {int(s != 1)}", offset, s, s == 3)
                      for offset in (("24", "34") if p else ("34", "24")) for s in range(4)]
        elif run in ("gain", "edges"):
            order = [0, 1, 0, 2, 0, 3, 0, 4] if run == "gain" else [0, 4, 1, 2, 3, 4, 0]
            if p:
                order = [4 - s if 1 <= s <= 3 else s for s in order]
            stages = [(f"gain {p} {s}", run, s, s == 4 or (run == "edges" and s != 0))
                      for s in order]
        else:
            assert run in ("pair78", "pair78cold")
            order = [0, 1, 2, 3, 4, 5, 0]
            stages = [(f"pair78 {p} {s}", run, s, s == 5) for s in (order[::-1] if p else order)]
        for label, key, stage, wrong in stages:
            assert lines.pop(0) == label
            for ch in ([39, 38, 37] if p else [37, 38, 39]):
                if run == "edges" and wrong:
                    for phase in range(2):
                        tag, sample, n, mask, every, pairs = lines.pop(0).split()
                        assert (tag, int(sample), n, mask) == ("move", phase, "40", "0107c000")
                        assert int(every, 16) & ~int(mask, 16) == 0 and 0 < int(pairs) <= 40 * 512
                if run in ("gain", "edges"):
                    assert lines.pop(0) == f"gates {40*(stage==1)} {40*(stage!=2)} {40*(stage!=3)}"
                freq = (0, 24, 78)[ch - 37]
                tag, f, add, hits, matched, *_ = lines.pop(0).split()
                assert (tag, int(f), add, hits) == ("sum", freq, "4", "40")
                row = lines.pop(0).split()
                assert row[0] == "RX"
                g, c, idle, r, e, off, change, ret, alias, stable, mirror, addr, good = map(int, row[1:])
                assert g == wrong and c == ch and r == e == alias == stable == mirror == 40
                assert off == 0 and 0 <= good <= addr <= 40 and (not wrong or good == 0)
                if cold:
                    assert change == addr == good == 0 and ret == int(matched) == 40
                else:
                    blocked = (key == "34" and stage == 1) or (run == "pair78" and 1 <= stage <= 3)
                    assert change == 40 * (ch == 39 and not blocked)
                    assert int(matched) == 40 * (ch != 39 or not blocked)
                for field, n in zip(("windows", "changes", "matches", "verified"), (40, change, addr, good)):
                    counts[key, stage, field] += n
    assert not lines
    for k, s in sorted({(k, s) for k, s, _ in counts}):
        print(k, s, *(counts[k, s, f] for f in ("windows", "changes", "matches", "verified")))


if __name__ == "__main__":
    print("probe stage windows changes matches verified")
    sections = LOG.read_text().strip().split("\n\n")[1:]
    runs = [section.split(".")[0] for section in sections]
    assert runs[:5] == ["gain", "edges", "neighbor", "walk", "pair78"]
    assert runs[5:] == ["pair78cold", "slotscold", "markercold"]
    for section in sections:
        header, *data = section.splitlines()
        check(header.split(".")[0], data)
