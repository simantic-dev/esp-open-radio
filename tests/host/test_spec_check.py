#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Host unit tests for tools/spec_check.py rule R3 (duplicate ATT notifications)."""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
import spec_check  # noqa: E402


def notify(pc, ev_ctr, sn, att_data="00120048"):
    return {
        "event": "data",
        "dir": "S>M",
        "crc_ok": True,
        "pc": pc,
        "ev_ctr": ev_ctr,
        "sn": sn,
        "len": 6,
        "att": "NOTIFY",
        "att_data": att_data,
    }


def main():
    # 1. Real duplicate (E143 shape): same handle+value, new SN, adjacent connection event.
    dup = spec_check.check([
        notify(10, 100, 0, "00120055"),
        notify(12, 101, 1, "00120055"),
    ])
    assert dup["R3 duplicate"][0] == 2 and dup["R3 duplicate"][1] == 1, dup["R3 duplicate"]

    # 2. Legitimate periodic repeat (e.g. Heart Rate repeating after 70 s).
    repeat = spec_check.check([
        notify(10, 100, 0, "00120048"),
        notify(200, 1500, 1, "00120048"),
    ])
    assert repeat["R3 duplicate"][0] == 2 and repeat["R3 duplicate"][1] == 0, repeat["R3 duplicate"]

    # 3. Legitimate repeat later followed immediately by a real duplicate at the new event.
    both = spec_check.check([
        notify(10, 100, 0, "00120048"),
        notify(200, 1500, 1, "00120048"),
        notify(202, 1501, 0, "00120048"),
    ])
    assert both["R3 duplicate"][0] == 3 and both["R3 duplicate"][1] == 1, both["R3 duplicate"]

    # 4. Same SN in adjacent event is a retransmit, not an R3 duplicate.
    retx = spec_check.check([
        notify(10, 100, 0, "00120048"),
        notify(12, 101, 0, "00120048"),
    ])
    assert retx["R3 duplicate"][0] == 1 and retx["R3 duplicate"][1] == 0, retx["R3 duplicate"]

    # 5. Connection event resets seen state even when ev_ctr restarts near 0.
    reset = spec_check.check([
        notify(10, 10, 0, "00120048"),
        {"event": "conn", "pc": 11},
        notify(12, 10, 1, "00120048"),
    ])
    assert reset["R3 duplicate"][0] == 2 and reset["R3 duplicate"][1] == 0, reset["R3 duplicate"]

    # 6. 16-bit ev_ctr wraparound still detects an adjacent duplicate.
    wrap = spec_check.check([
        notify(10, 65535, 0, "00120048"),
        notify(12, 0, 1, "00120048"),
    ])
    assert wrap["R3 duplicate"][0] == 2 and wrap["R3 duplicate"][1] == 1, wrap["R3 duplicate"]

    print("spec_check R3 tests passed")


if __name__ == "__main__":
    main()
