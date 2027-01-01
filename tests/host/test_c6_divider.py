#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Synthetic E278 bank reads, spectral controls and restoration on failure."""
import cmath
from contextlib import redirect_stdout
import io
import math
from pathlib import Path
import random
import sys
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "trace"))
from c6_divider import BIN, N, alias_trial, capture, line, words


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


def check_aliases(reverse, start=0xc000, fail=False, endpoints=False):
    regs = {4: 0x95, 5: 0x37}
    writes = []
    bins = {0xa000: -896, 0xa080: -886, 0xb000: -576, 0xb080: -566, 0xc080: -246, 0xc000: -256}

    def cmd(request):
        if request == "i 62 10":
            return "I 08"
        op, block, addr, *value = request.split()
        assert (op, block) == ("i", "63")
        address = int(addr, 16)
        reg = address % 32
        if value:
            writes.append(address)
            regs[reg] = int(value[0], 16)
        if fail and len(writes) == 4 and address == 0xe5:
            return "I ff"
        return f"I {regs[reg]:02x}"

    def sample(cmd):
        db = [0.0]*N
        db[bins[regs[4]*256 + regs[5]]] = 12.0
        return db, "0"

    log = io.StringIO()
    with patch("c6_divider.capture", sample), patch("c6_divider.time.sleep"), redirect_stdout(log):
        try:
            alias_trial(cmd, reverse, start, endpoints)
            assert not fail
        except RuntimeError as exc:
            assert fail and str(exc) == "page 7 disagrees"
    assert regs == {4: 0x95, 5: 0x37}
    assert writes[:2] == writes[-2:] == [4, 5]
    if fail:
        return
    addresses = [32*p+r for p in range(8) for r in (4, 5, 4, 5)]
    if endpoints:
        addresses = [5, 5, 229, 229, 229, 229, 5, 5]*4
    assert writes[2:-2] == (addresses[::-1] if reverse else addresses)
    rows = [r.split() for r in log.getvalue().splitlines() if r.startswith("alias ")]
    assert len(rows) == 32
    for row, address in zip(rows, writes[2:-2]):
        assert int(row[1], 16) == address and int(row[3]) == bins[int(row[2], 16)]
        assert row[4:7] == ["12.00", "0.00", "0.00"]


check_aliases(False)
check_aliases(True)
check_aliases(False, 0xa000)
check_aliases(True, 0xa000)
check_aliases(False, endpoints=True)
check_aliases(False, fail=True)
print("C6 alias sweep passed both orders and restored after a readback mismatch")
