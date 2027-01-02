# SPDX-License-Identifier: MIT
"""Check all recorded RX groups, including missing, reordered and stale DONE controls."""
from pathlib import Path

logs = Path(__file__).parent / "results" / "pair"


def boots(filename, mode):
    lines = iter((logs / filename).read_text().splitlines())
    for reverse in (False, True):
        image = next(lines)
        assert image.startswith(f"image {mode} ESP32-C6 (QFN40) (revision v0.2) ")
        if not reverse:
            first = image
        assert image == first and len(bytes.fromhex(image.split()[-1])) == 32
        assert next(lines) == f"ID esp32c6 {mode}"
        yield lines, reverse
        assert next(lines) == "COMPLETE" and next(lines) == "reset C6"
    assert list(lines) == ["flash unchanged True"]


def observe(lines, off, white, n, state, word="dddd"):
    bits = " ".join(str(int(b) * n) for b in state)
    bb = 0x01004004 | off << 6
    assert next(lines) == f"OBS {off} {white} {n} {bits} {bb:08x} {word} {n} 0 {n}"


for rows, rev in boots("independent.txt", "pair"):
    assert next(rows) == f"POWER 0c000000 ec000000 {int(rev)}"
    arms = [(m, p) for m in (0, 16, 2, 6, 34, 4, 18) for p in (0, 1)]
    for mask, pulse in arms[::-1] if rev else arms:
        hits = 32 if mask == 34 or (mask & 2 and pulse) else 0
        assert next(rows) == f"MASK {mask << 24:08x} {pulse} {hits}"
        if mask in (6, 18):
            state = "111" if pulse else "000"
        else:
            state = "110" if mask & 2 else "000"
        for ch, off in enumerate((0, 24, 78), 37):
            observe(rows, off, ch, 20, state)
    assert next(rows) == "MASK 02000000 0 0"
    offsets = [0, 1, 2, 4, 8, 16, 32, 64, 78]
    for off in offsets[::-1] if rev else offsets:
        observe(rows, off, 37, 4, "110")
    for ch in (37, 38, 39):
        observe(rows, 24, ch, 4, "110")
    words = ["0889", "6eef"]
    for w in (words[::-1] if rev else words) + ["dddd"]:
        observe(rows, 24, 38, 4, "110", w)
print("C6 paired channel controls passed")



def check_reference(filename):
    totals = [0, 0, 0]
    for rows, rev in boots(filename, "reference"):
        controls = [0, 0, 0, 28 if rev else 26, 0, 26 if rev else 28, 0]
        for group, control in enumerate(controls):
            for i in range(3):
                key, *values = next(rows).split()
                assert key == "REF"
                ch, wrong, bit, mirror, same, other, addr, good, ready, end, off, *extra = map(int, values)
                assert ch == (39 - i if rev else 37 + i)
                assert wrong == (group == 1) and bit == control
                assert mirror == ready == end == 40
                assert same == (0 if bit else 40) and off == 40 - same
                assert other == (40 if group else 0)
                if filename == "reference.txt":
                    assert extra == [same if i == 2 else 0]
                else:
                    assert extra == [off, 40, 40, 0]
                if wrong or bit:
                    assert good == 0
                    assert addr == int(filename == "idle.txt" and not rev and bit == 26 and ch == 38)
                else:
                    assert 0 < good <= addr <= 40
                    totals[ch - 37] += good
    return totals


assert check_reference("reference.txt") == [117, 124, 115]
assert check_reference("idle.txt") == [117, 135, 125]
print("C6 initialized and idle comparisons passed")
