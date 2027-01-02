#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Synthetic E278 bank reads, spectral controls and restoration on failure."""
import cmath
import math
from pathlib import Path
import random
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "trace"))
from c6_divider import BIN, N, capture, line, words


def bank(mhz):
    rng = random.Random(278)
    x, y, data = [], [], []
    for i in range(N):
        z = 100*cmath.exp(1j*math.tau*i*mhz/80)
        x.append(round(z.real + 20 + rng.gauss(0, 4)))
        y.append(round(z.imag - 60 + rng.gauss(0, 4)))
        data.append(f"{0xa3700000 | ((y[-1] & 1023) << 10) | (x[-1] & 1023):08x}")

    def cmd(request):
        if request == "g 2000 0":
            return f"G 1 {N} {sum(x)} {sum(y)} {sum(v*v for v in x)} {sum(v*v for v in y)}" + " 0"*14
        _, address, count = request.split()
        start = (int(address, 16) - 0x40840000)//4
        return f"R {address} " + " ".join(data[start:start+int(count, 16)])

    return cmd


for pll in (2437, 2442, 2447, 2452, 2457):
    target = pll*5/6 - 2040
    db, rails = capture(bank(target))
    freq, level, contrast = line(db, -target)
    assert abs(freq-target) <= BIN/2 and 38 < level < 41 and contrast > 40
    assert rails == "0" and line(db, pll/6-400)[2] < 15

commands = []
def interrupted(request):
    commands.append(request)
    if request.startswith("g "):
        raise TimeoutError()
    return "I " + request.split()[-1].zfill(2)

try:
    words(interrupted)
    raise AssertionError("missed failed capture")
except TimeoutError:
    assert commands[-2:] == ["i 63 4 04", "i 63 5 05"]
print("C6 divider passed five signed tones and frequency word restoration")
