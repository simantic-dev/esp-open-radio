#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Recompute C5 channel table predictions from the recorded test inputs."""
from pathlib import Path

LOG = Path(__file__).resolve().parents[2] / "docs/reference/c5-rx-table.txt"


def check_table():
    _, forward, reverse = LOG.read_text().strip().split("\n\n")
    for p, section in enumerate((forward, reverse)):
        rows = iter(section.splitlines())

        def expect(want):
            row = next(rows)
            assert row == want, (row, want)

        header = next(rows)
        assert header.startswith(("tableback" if p else "tableend") + ".bin SHA256 ")
        assert len(bytes.fromhex(header.split()[-1])) == 32
        expect("ROM reset=15 strap=0008 power=0c000000")
        expect("C5 RAM reset=15 strap=0008 entry=0c000000")
        expect("No PHY call")
        ref = {}
        for d in ((72, 60) if p else (60, 72)):
            words = [(code * 65536 // d) & 65535 for code in (4, 28, 82)]
            for mode in (reversed(range(7)) if p else range(7)):
                for i in ((2, 1, 0) if p else (0, 1, 2)):
                    other = (i + 1) % 3
                    rx = 24 if mode == 0 else 6 * (other if mode == 3 else i)
                    back = 24 if mode == 6 else 6 * other
                    cfg = (rx << 22) | (back << 12) | (0x42 if mode == 1 else 0x82)
                    target = words[i]
                    ready = [0x6667, target & 0xff00 | 0x67, target & 0xff00 | 0x67,
                             words[other], target, target, target][mode]
                    late = ready if mode == 6 else words[other]
                    if mode == 2:
                        late = late & 0xff00 | 0x67
                    manual = late if mode < 4 else 0xffff
                    expect(f"table {p} {d} {mode} {cfg:08x} {int(mode != 2)} {manual:04x} {target:04x}")
                    expect(f"staged {40 * (ready == target)}")
                    expect(f"pair {ready:04x} 40 40 {late:04x} 40 40")
                    matches = 40 * (ref.setdefault(i, ready) == ready)
                    expect(f"sum {(0, 24, 78)[i]} 4 40 {matches} 0 0 0")
                    changed = 40 * (ready != 0x6667)
                    expect(f"RX {int(mode == 5)} {37+i} 39 40 40 0 {changed} 0 40 40 40 0 0")
        expect("restored 832")
        expect("DONE")
        assert next(rows, None) is None
    print("C5 TABLE: 84 groups, 3360 windows, READY/END and late pairs verified")


if __name__ == "__main__":
    check_table()
