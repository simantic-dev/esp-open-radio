#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate recorded burst, APB bank and staged RX measurements."""
from pathlib import Path

LOG = Path(__file__).resolve().parents[2] / "docs/reference/c5-rx-memory.txt"


def check_stage(lines, direct):
    for p in (0, 1):
        for n in (reversed(range(6)) if p else range(6)):
            d = (0, 60, 72, 60, 72, 0)[n]
            for channel in ((39, 38, 37) if p else (37, 38, 39)):
                f = (0, 24, 78)[channel - 37]
                word = ((f + 4) * 65536 // d) & 65535 if d else 0x6667
                assert next(lines) == f"stage {p} {n} {word:04x}"
                if direct:
                    assert next(lines) == "staged 40"
                assert next(lines) == f"sum {f} 4 40 {0 if d else 40} 0 0 0"
                wrong = int(n in (3, 4))
                assert next(lines) == f"RX {wrong} {channel} 39 40 40 0 0 40 40 40 40 0 0"


def check_memory():
    sections = LOG.read_text().strip().split("\n\n")[1:]
    runs = ["burst", "banksweep", "width", "width2", "width3", "width4", "stage", "stagecheck"]
    assert len(sections) == len(runs)
    for name, section in zip(runs, sections):
        header, rom, ram, phy, *data, end = section.splitlines()
        assert header.startswith(name + "cold.bin SHA256 ")
        assert rom == "ROM reset=15 strap=0008 power=0c000000"
        assert ram == "C5 RAM reset=15 strap=0008 entry=0c000000"
        assert phy == "No PHY call"
        assert end == ("unexpected transition check" if name == "width" else "DONE")
        rows = iter(data)
        if name == "burst":
            for p in (0, 1):
                for i in range(64):
                    old, new = (6666, 6667) if p else (6667, 6666)
                    assert next(rows) == f"slot {63 - i if p else i} {66 + p}" + f" {old}" * 4 + f" {new} 11"
        elif name == "banksweep":
            for stage, clk in enumerate((4, 20, 4)):
                assert next(rows) == f"clock {stage} {clk:08x}"
                pages = {}
                for row in rows:
                    tag, offset, count, changed, same = row.split()
                    if offset.startswith("e"):
                        assert tag == "page" and same == "32" and changed == count
                        pages[int(offset, 16)] = int(count)
                    if offset == "ff80":
                        break
                assert sorted(pages) == list(range(0xe000, 0xf000, 128))
                assert sum(pages.values()) == 1021
            for p in (0, 1):
                for read in (p, 1-p, p):
                    assert next(rows) == f"view {p} {read} 1 1 1 1"
        elif name == "width4":
            assert next(rows) == "occupied 000000ff"
            for i in range(12):
                assert next(rows).startswith(f"baseline {i} ")
            for i in range(0, 1024, 32):
                tag, first, varying = next(rows).split()
                assert tag == "vary" and int(first) == i and (int(varying, 16) == 0) == (i < 832)
            for p in (0, 1):
                for i in range(4):
                    assert next(rows) == f"pattern {p} {i} 832 0"
            assert next(rows) == "restored 832"
        elif name.startswith("width"):
            # Early diagnostic builds, including the stopped first attempt.
            continue
        else:
            check_stage(rows, name == "stagecheck")
        assert not list(rows)
    print("C5 burst, APB window, 832-entry restoration and both staged runs passed")


if __name__ == "__main__":
    check_memory()
