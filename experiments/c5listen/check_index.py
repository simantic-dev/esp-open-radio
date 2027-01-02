#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Predict the analog pair from the code, stride and known C5 table."""
from pathlib import Path

LOG = Path(__file__).resolve().parents[2] / "docs/reference/c5-rx-index.txt"


def index_rows(reverse):
    data = [0x63, 4, 0x63, 5]
    for i in range(2, 416):
        data.extend((0x10 + i // 32, 0x20 + i % 32))
    # Every candidate adjacent pair in the data area identifies one index.
    pairs = [bytes(data[i:i+2]).hex() for i in range(4, 831)]
    assert len(set(pairs)) == len(pairs)
    for g in (reversed(range(7)) if reverse else range(7)):
        stride = (2, 3, 4, 6, 4, 2, 2)[g]
        aux = 0x800080 if g == 4 else 0x800000
        add = 0 if g == 0 else 4
        yield f"group {g} {stride << 9:08x} {aux:08x} {add}"

        def pair(code):
            index = stride * (code + 2) - (2 if aux & 128 else 0)
            assert 4 <= index <= 830
            return pairs[index-4]

        for x in (reversed(range(128)) if reverse else range(128)):
            raw = x + (256 if g == 5 else 0)
            manual = x ^ 64
            ready = (x + add) % 128
            yield (f"code {raw} {manual} {manual} {pair(manual)} {x} "
                   f"{ready} {pair(ready)} {manual} {pair(manual)}")


def tune_rows(reverse, sequence):
    tables = [(60, 0), (60, 1), (72, 0), (72, 1)] if sequence else [(60, 0), (72, 0)]
    if reverse:
        tables.reverse()
    for d, swap in tables:
        if sequence:
            yield f"sequence {swap} 0a418820"
        for stage in ((0, 3, 2, 1) if reverse else (0, 1, 2, 3)):
            adc = int(stage != 1)
            for i in ((2, 1, 0) if reverse else (0, 1, 2)):
                x = (0, 24, 78)[i]
                target = ((x + 4) * 65536 // d) % 65536
                yield f"tune {d} {stage} {adc} {target:04x}"
                yield "staged 40"
                yield f"pair {target:04x} 40 40 6667 40 40"
                yield f"lookup 40 {40*adc}"
                if sequence:
                    on, off = ("20080000", "30083f7f") if swap else ("30083f7f", "20080000")
                    yield f"route68 {on} 40 {off} 40 40"
                yield f"sum {x} 4 40 {40 if d == tables[0][0] else 0} 0 0 0"
                yield f"RX {int(stage == 3)} {37+i} 39 40 40 0 40 0 40 40 40 0 0"


def check_index():
    _, *runs = LOG.read_text().strip().split("\n\n")
    names = ("indexf", "indexr", "seqf", "seqr", "tune2f", "tune2r")
    assert len(runs) == len(names)
    for section, name in zip(runs, names):
        header, rom, ram, phy, *rows, restored, done = section.splitlines()
        assert header.startswith(name + ".bin SHA256 ")
        assert len(bytes.fromhex(header.split()[-1])) == 32
        assert rom == "ROM reset=15 strap=0008 power=0c000000"
        assert ram == "C5 RAM reset=15 strap=0008 entry=0c000000"
        assert phy == "No PHY call"
        reverse = name.endswith("r")
        expected = list(index_rows(reverse) if name.startswith("index") else
                        tune_rows(reverse, name.startswith("seq")))
        assert len(rows) == len(expected)
        for got, want in zip(rows, expected):
            assert got == want, (name, got, want)
        assert (restored, done) == ("restored 832", "DONE")
    print("C5 INDEX 1792 paired trials, TUNE 1920 and SEQUENCE 3840 RX windows. Six tables restored.")


if __name__ == "__main__":
    check_index()
