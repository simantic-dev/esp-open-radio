#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the C5 SEQUENCE outcomes and time-bounded nRF peer counts."""
from pathlib import Path
import re

from check_index import LOG as INDEX_LOG, tune_rows

LOG = Path(__file__).resolve().parents[2] / "docs/reference/c5-rx-air.txt"


def check_air():
    _, forward, reverse = LOG.read_text().strip().split("\n\n")
    tokens = set()
    for rev, section in enumerate((forward, reverse)):
        rows = iter(section.splitlines())
        name = "seqr" if rev else "seqf"
        sender = next(rows)
        assert sender == "sender 1e275cd881a241ed8c55742b69da1870971f0ad836e691adaa025585537771e2"
        peer = next(rows)
        assert re.fullmatch(r"PEER map=7 token=[a-f0-9]{6}", peer)
        tokens.add(peer)
        assert next(rows) == "READY"
        initial, hits = next(rows).split()
        assert initial == "initial" and int(hits) > 0
        label, image, digest = next(rows).split()
        assert (label, image) == ("listener", name)
        assert f"{name}.bin SHA256 {digest}" in INDEX_LOG.read_text().splitlines()
        assert next(rows) == "ROM reset=15 strap=0008 power=0c000000"
        assert next(rows) == "C5 RAM reset=15 strap=0008 entry=0c000000"
        assert next(rows) == "No PHY call"
        channels = []
        for expected in tune_rows(rev, True):
            got = next(rows)
            if expected.startswith("RX "):
                fields = expected.split()
                # Reverse group 12 had one immediate return before the late sample.
                fields[8] = str(int(rev and len(channels) == 12))
                expected = " ".join(fields)
                channels.append(int(fields[2]))
            assert got == expected, (name, got, expected)
        assert next(rows) == "restored 832"
        assert next(rows) == "DONE"
        assert next(rows) == "END duration_ms=75000"
        last = same = 0
        interior = [0, 0, 0]
        for i, channel in enumerate(channels):
            kind, *data = next(rows).split()
            group, ch, start, stop, *counts = map(int, data)
            assert kind == "air" and (group, ch) == (i, channel)
            assert last <= start < stop - 240 and stop < 75000
            assert len(counts) == 3 and min(counts) >= 0
            last = stop
            assert counts[ch-37] > 0
            same += counts[ch-37]
            for j, count in enumerate(counts):
                interior[j] += count
        kind, *data = next(rows).split()
        totals = list(map(int, data))
        assert kind == "counts" and len(totals) == 3
        assert all(0 < n <= total for n, total in zip(interior, totals))
        label, duration = next(rows).split()
        assert label == "elapsed" and int(duration) > last
        label, outside, disagreement, valid, groups = next(rows).split()
        assert (label, outside, disagreement) == ("bounds", "0", "0")
        assert int(valid) >= sum(totals) and int(groups) == len(channels) == 48
        assert next(rows) == "COMPLETE" and next(rows, None) is None
        assert (totals, same) == (([195, 251, 307], 179) if rev else ([234, 286, 304], 199))
        print(name, totals, "same-channel reports", same, "across", len(channels), "groups")
    assert len(tokens) == 2


if __name__ == "__main__":
    check_air()
