# SPDX-License-Identifier: MIT
"""Replay synthetic bench frames and check the controller's CRC register independently."""
import sys
from collections import Counter
from pathlib import Path

from bench import check_packet, crc24
from nrf_check import observe, synchronize

# E217 recorded the transmitted octets 97 f5 b9, low bit first.
assert crc24(bytes.fromhex("420f15e2c5eeffc0020106050945323135")) == 0xe9af9d


# A backlog can precede the sniffer response. Ignore stale records.
class QueuedSniffer:
    def send(self, command):
        assert command == 13
        self.queued = iter([[b"old!!\x02"], [b"reply\x0e"], [b"fresh\x02"]])

    def read_packets(self):
        return next(self.queued)


sniffer = QueuedSniffer()
synchronize(sniffer, 13, 14)
assert sniffer.read_packets() == [b"fresh\x02"]

# Wrap the E217 PDU in a synthetic nRF header and pad. Record no payload.
totals = {38: Counter()}
frame = bytes.fromhex("0a012600000000000000 d6be898e 420f 00 15e2c5eeffc0020106050945323135 97f5b9")
observe(frame, totals)
assert totals[38] == {"frames": 1, "both": 1, "mutated": 0, "wrong_seed": 0, "sniffer_only": 0, "software_only": 0}
observe(frame[:-1] + b"\xb8", totals)
observe(frame[:1] + b"\x00" + frame[2:], totals)
assert totals[38]["sniffer_only"] == totals[38]["software_only"] == 1
for invalid in (frame[:-1], frame + b"\x00", frame[:10] + b"\x00" + frame[11:], frame[:2] + b"\x00" + frame[3:]):
    observe(invalid, totals)
assert totals[38]["frames"] == 3

example = "P 37 42110601c6eeffc002010607084f52362d4241 b0bb9a -70 1"
assert check_packet(example, 37, "B") == ("A", -70)
for bad in ["b0bb9a", "4241", "37 ", "-70 1"]:
    try:
        check_packet(example.replace(bad, "0" * len(bad)), 37, "B")
    except ValueError:
        continue
    raise AssertionError(bad)


def replay(path):
    lines = path.read_text().splitlines()
    assert lines[-1] == "reset both"
    total = arms = 0
    image = lines[0].split()[1]
    counts = []
    hits = None
    for line in lines:
        row = line.split()
        if row[0] == "arm":
            assert len(row) == 4
            assert hits is None
            _, src, ch, tag = row
            hits = {}
            mhz = {37: 2402, 38: 2426, 39: 2480}[int(ch)]
            freq = mhz
            count = None
            command = "air"
            set_word = None
            ack = held = None
        elif row[0] == "command":
            command = row[1]
        elif row[0] == "SET":
            assert int(row[1]) == freq and row[3] == "1"
            set_word = row[2]
            assert int(set_word, 16) == round((freq - 2400) * 65536 / 60)
        elif row[0] == "END":
            assert row[1:4] == ["0", "14", set_word]
            if image == "center":
                center = {"37": "d6", "38": "c9"}[ch]
                assert row[4:] == [center, "42"]
                held = True
            else:
                assert len(row) == 4
        elif row[0] == "ACK":
            ack = list(map(int, row[1:]))
            assert ack[3:] == [42, 42, 42 if command == "bit" else 0]
        elif row[0] == "receiver_MHz":
            freq = int(row[1])
        elif row[0] == "P":
            seq, level = check_packet(line, int(ch), tag)
            assert seq not in hits and src == ch and freq == mhz
            hits[seq] = level
        elif row[0] == "RX":
            assert row[1:3] == [ch, tag] and row[3] == row[5] == "42"
            if image == "center":
                assert row[4] == "0"
            count = int(row[-1])
            assert count <= int(row[-2]) <= int(row[4])
        elif row[0] == "checked":
            assert row[1:4] == [src, ch, tag]
            assert len(hits) == int(row[4]) == count
            assert row[5] == ("".join(hits) or "-")
            if image != "rx":
                assert not count
                assert (set_word is not None) == (image in ("open", "center"))
            if image == "center":
                assert held and ack and ack[3:] == [42, 42, 0]
            if command == "bit":
                assert not hits and ack == [1, 1, 42, 42, 42, 42]
            counts.append(count)
            total += count
            arms += 1
            hits = None
    assert arms and hits is None
    print(path.name, arms, "arms", total, "verified")
    return counts


if sys.argv[1:]:
    for name in sys.argv[1:]:
        replay(Path(name))
else:
    logs = Path(__file__).parent / "results"
    counts = {p.stem: replay(p) for p in sorted(logs.glob("*.txt"))}
    assert counts["s3-control1"] == [0, 15, 0, 19, 24, 0, 0]
    assert counts["s3-control2"] == [0, 0, 17, 22, 0, 22, 0]
    assert counts["s3-tune1"] == [19, 0, 21, 13, 0, 17]
    assert counts["ack-tune"] == [19, 0, 20, 16, 0, 9]
    assert counts["bit-control"] == [15, 0, 16, 19, 0, 24]
    assert counts["bit-reverse"] == [24, 0, 23, 11, 0, 18]
    for key in ("s3-noinit1", "s3-noinit2"):
        assert counts[key] == [0] * 7
    for key in ("s3-open1", "s3-open2", "ack-open"):
        assert counts[key] == [0] * 5
    assert sum(map(sum, counts.values())) == 403
    window = logs / "window"
    assert replay(window / "0-rx.txt") == [20, 21]
    assert replay(window / "1-center.txt") == [0] * 5
    assert replay(window / "2-center.txt") == [0] * 5
    assert replay(window / "3-rx.txt") == [19, 21]
