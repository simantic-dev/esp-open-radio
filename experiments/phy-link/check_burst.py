# SPDX-License-Identifier: MIT
"""Replay the first accepted channel 39 frame per role 40 RAM load."""
import gzip
import re
import sys
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def lane(raw, shift):
    return [(((x >> shift) & 1023) ^ 512) - 512 for x in raw]


def crc24(data):
    # Same bit ordering as tools/trace/e217_rx.py.
    reg = [(0x555555 >> i) & 1 for i in range(24)]
    for byte in data:
        for bit in range(8):
            fb = ((byte >> bit) & 1) ^ reg[23]
            reg = [fb] + reg[:23]
            for tap in (1, 3, 4, 6, 9, 10):
                reg[tap] ^= fb
    return sum(reg[23-i] << i for i in range(24)).to_bytes(3, "little")


def replay(raw, offset):
    require(len(raw) == 6144 and 0 <= offset <= len(raw)-216*16-7, "bad sample range")
    z = [complex(i, q) for i, q in zip(lane(raw, 0), lane(raw, 10))]
    dc = sum(z[2048:4096:8])
    bias = complex((dc.real+16)//32, (dc.imag+16)//32)
    v = [sum(z[i:i+8])-bias for i in range(offset, offset+216*16)]
    bits = [sum((a.conjugate()*b).imag for a, b in zip(v[i:i+8], v[i+8:i+16])) < 0
            for i in range(0, len(v), 16)]
    require(sum(b << i for i, b in enumerate(bits[:40])) == 0x8e89bed6aa, "bad sync")
    reg = [1, 1, 0, 0, 1, 1, 1]  # Channel 39, leading one followed by 100111
    frame = bytearray(22)
    for i, bit in enumerate(bits[40:]):
        out = reg[-1]
        frame[i//8] |= (bit ^ out) << (i%8)
        reg = [out] + reg[:-1]
        reg[4] ^= out
    require(crc24(frame[:-3]) == frame[-3:], "bad CRC")
    require(frame[0] & 0x4f == 0x42 and frame[1:-3] ==
            bytes.fromhex("1133910f6176c20201060709") + b"RWAIR?", "wrong peer or payload")
    return frame.hex()


def check(run):
    lines = run.splitlines()
    for marker in ("IQ complete=1 restored=1", "CAP samples=3 misses=0 held=1",
                   "RESTORE defaults=1 control=1 route=1 power=1", "END iq"):
        require(lines.count(marker) == 1, marker)
    peer = "ROLE 42 esp32c3" in lines
    require(lines.count("ROLE 42 esp32c3") <= 1, "duplicate peer")
    require(peer == ("END duration_ms=2600" in lines), "incomplete peer")
    summary = re.findall(r"^RF matches=(\d+) offset=(\d+)$", run, re.M)
    require(len(summary) == 1, "missing or duplicate summary")
    count, offset = map(int, summary[0])
    matches = re.findall(r"^MATCH ch=39 frame=([0-9a-f]{44}) crc=ok$", run, re.M)
    require(len(matches) == count and peer == (count > 0), "unexpected match count")
    ticks = re.findall(r"^RX (\d+) count=([1-9]\d*) triggers=\d+ matched=(\d+)$", run, re.M)
    require([int(t[0]) for t in ticks] == list(range(10)) and int(ticks[-1][2]) == count,
            "incomplete run")
    cumulative = 0
    for line in lines:
        if line.startswith("MATCH "):
            cumulative += 1
        if line.startswith("RX "):
            require(line.endswith(f" matched={cumulative}"), "inconsistent running count")
    require(cumulative == count, "inconsistent total")
    raw = []
    for pos, data in re.findall(r"^D 1 (\d+) ([0-9a-f]{160})$", run, re.M):
        require(int(pos) == len(raw), "missing or repeated sample")
        raw.extend(int(data[i:i+5], 16) for i in range(0, 160, 5))
    if not peer:
        require(not raw and offset == 0, "unexpected idle capture")
        return "idle,0,-"
    decoded = replay(raw, offset)
    require(all(m == decoded for m in matches), "console and samples differ")
    return f"peer,{count},{decoded}"


if __name__ == "__main__":
    path = Path(sys.argv[1])
    text = gzip.open(path, "rt").read() if path.suffix == ".gz" else path.read_text()
    runs = text.split("ROLE 40 esp32s3")[1:]
    require(runs, "no role 40 runs")
    print("run,mode,matches,first_frame_with_crc")
    for i, run in enumerate(runs, 1):
        print(i, check(run), sep=",")
