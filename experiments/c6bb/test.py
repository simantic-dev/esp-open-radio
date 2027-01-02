# SPDX-License-Identifier: MIT
"""Check flat I/Q under changing status and reject damaged instrument logs."""
import csv
import io
from pathlib import Path
from contextlib import redirect_stdout
from unittest.mock import patch

import domains
import run
import window


def synthetic():
    lines = ["P 060c0"]
    for stage in range(10):
        lines += [f"G {stage} 060c0 00000000 08000000",
                  f"S {stage} 0 1 0 0000 0036ee8f 0000 1 00000000 0c2040",
                  "D a5a0055a*2000", "E",
                  f"S {stage} 1 1 1 2000 0000201d 2000 1 00000000 0c2040",
                  "D " + "200f07c1*003e 400f07c1 500f07c1 " * 128, "E"]
    return lines + ["Z"]


rows = synthetic()
out = io.StringIO()
assert run.summarise(rows, out)
assert out.getvalue().count("period64=1 iq_vary=0") == 10
assert run.stats([0x200f07c1, 0x400f07c1])["mean"] == (-63, -63)
assert run.stats([0x200f07c1, 0x400f07c2])["varying"] & 0xfffff
for index, bad in [(1, "G 0 060c0 00000000 18000000"),
                   (2, "S 0 0 1 0 0000 0036ee8f 0000 0 00000000 0c2040"),
                   (3, "D 00000000*2000"), (6, "D 00000000*1fff"), (-1, "X")]:
    damaged = rows.copy()
    damaged[index] = bad
    assert not run.summarise(damaged, io.StringIO())
assert not run.summarise(rows[:-8] + ["Z"], io.StringIO())
print("C6 baseband controls passed")

assert run.low_pair_pattern([0x200f07c1, 0x500f07c1]*4096) == "constant"
assert run.low_pair_pattern([0xd82ca, 0xd72de]*4096) == "alternating"
assert run.low_pair_pattern([1, 2]*4095 + [2, 1]) == "unclassified"


def check_handshake(mode):
    writes = []
    old = (1 << 30) | 42
    def read(addr):
        return [old if addr == domains.FREQ[0] else 0]
    def sample(phase):
        if phase == "held" and mode == "interrupted":
            raise TimeoutError
    with redirect_stdout(io.StringIO()), patch("domains.time.sleep"):
        try:
            domains.handshake(read, lambda a, v: writes.append(v), sample, mode)
            assert mode != "interrupted"
        except TimeoutError:
            assert mode == "interrupted"
    assert writes[0] == 42 and writes[-1] == old
    assert ((old | 0x4000) in writes) == (mode == "request")


for mode in ("request", "sham", "interrupted"):
    check_handshake(mode)
print("C6 constant, alternating and request controls passed")

for direction in (0, 0x20000):
    ack = [f"P {direction | 0x12000:x} 08000000 c6ac"]
    for i in range(4):
        arm = 3 - i if direction else i
        ack.append(f"G {i} {arm} {32 if arm == 3 else 0:02x}")
    assert run.summarise(ack + ["Z"], io.StringIO())
    assert not run.summarise(ack[:-1] + ["Z"], io.StringIO())
    assert not run.summarise(ack[:-1] + ["G 3 2 21", "Z"], io.StringIO())
    assert not run.summarise(["P 12000 18000000 c6ac", *ack[1:], "Z"], io.StringIO())
print("C6 request arm, count and RF guards passed")

channel = ["P 10f c6fe"] + [
    f"G {line.split()[1]} 10f 0 e8000000 42004000 0 100 100 0 0 0" if line.startswith("G ") else line
    for line in rows[1:]
]
out = io.StringIO()
assert run.summarise(channel, out)
assert out.getvalue().count("channel_done=011") == 10
for corrupt in ("10f 0 f8000000", "103 0 e8000000", "10f 0 08000000"):
    assert not run.summarise([channel[0], channel[1].replace("10f 0 e8000000", corrupt), *channel[2:]], io.StringIO())

# Complete paired sweeps, a valid return to center, and damaged controls.
sample = ["P a 08000000 4087e580"]
for i in range(29):
    word = round((2 + 2*i)*65536/60)
    sample += [f"G {i:02x} {word:04x} 088 003 004 e8000000",
               "D 0 " + "4"*68 + "0"*5 + "8"*24,
               "D 1 " + "8"*24 + "0"*5 + "4"*68,
               f"G {i:02x} d6 003 000 {word >> 8:03x} {word & 255:03x}"]
sample.append("Z")
assert len(window.rows(sample)) == 29
for n, bad in [(2, "D 0 " + "0"*97), (3, "D 1 " + "8"*97), (3, sample[3][:-1]),
               (4, sample[4].replace("d6", "d5")), (4, sample[4][:-1]+"0"), (-1, "X")]:
    changed = sample.copy()
    changed[n] = bad
    try:
        window.rows(changed)
    except ValueError:
        continue
    raise AssertionError(bad)

with (Path(__file__).resolve().parents[2] / "docs/reference/c6-window.csv").open() as f:
    records = list(csv.DictReader(f))
cross, grid = records[:32], records[32:]
assert len(grid) == 116 and all(r["iq"] == "constant" for r in cross)
assert {r["case"] for r in cross} == set("01234567")
assert {r["case"] for r in grid} == set("ab")
assert sum(r["auto_status"] == "0" for r in grid) == 50
assert sum(r["up"] == r["down"] for r in grid) == 111
for r in records:
    bounds = [window.interval(r[key]) for key in ("up", "down")]
    if r["case"] in "23ab":
        center = int(r["center_hex"], 16)
        assert r["reg12"] == "0" and all(a <= center <= b for a, b in bounds)
        assert center == sum(bounds[int(r["case"], 16) & 1]) // 2
    else:
        assert not r["center_hex"] and bounds == [None, None]
print("C6 tuning windows and paired sweep controls passed")
