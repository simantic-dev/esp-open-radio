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


def check_offsets(mode):
    totals = [[0, 0, 0] for _ in range(14)]
    assisted = mode == "gate_ref"
    for rows, reverse in boots(mode + ".txt", mode):
        order = list(range(14))
        if reverse:
            order[3:7] = reversed(order[3:7])
            order[9:12] = reversed(order[9:12])
        for stage in order:
            if not assisted and stage in (0, 1, 2, 8):
                continue
            correction = {1: 0, 3: 0, 5: 0, 9: 2, 11: 6}.get(stage, 4)
            for i in range(3):
                channel = 39 - i if reverse else 37 + i
                code = (0, 24, 78)[channel - 37] + correction
                key, ch, label, raw, count = next(rows).split()
                assert (key, int(ch), int(label)) == ("CODE", channel, stage)
                assert int(raw, 16) >> 8 == code
                entry = stage in (0, 1, 2, 8)
                assert int(count) == (1 if entry and not i else 40)
                key, *v = next(rows).split()
                assert key == "REF"
                ch, wrong, arm, mirror, same, other, addr, good, ready, end, off, idle, alias, sentinel, blank = map(int, v)
                assert (ch, arm, wrong) == (channel, stage, stage in (7, 12))
                assert mirror == ready == end == alias == sentinel == 40 and off == 0
                assert 0 <= good <= addr <= 40
                if assisted:
                    assert same == (40 if correction == 4 else 0)
                    assert other == (40 if stage else 0)
                    assert blank == (40 if code == 0 else 0)
                    if wrong or correction != 4:
                        assert addr == 0
                    else:
                        assert good > 0 and idle == 0
                else:
                    assert same == idle == 40 and other == addr == blank == 0
                totals[stage][channel - 37] += good
        if not assisted:
            check_steps(rows, reverse)
    return totals


def check_steps(rows, reverse):
    for bit in range(14)[::(-1 if reverse else 1)]:
        code = 1 << (bit - 7) if bit >= 7 else 0
        assert next(rows) == f"BIT {bit} {int(bit >= 4)} 1 {code}"
    inputs = [0, 1, 24, 78, 127]
    for arm in range(32)[::(-1 if reverse else 1)]:
        field = arm & 15
        delta = field if field < 8 else field - 16
        for i in range(5)[::(-1 if reverse else 1)]:
            auto = inputs[i]
            manual = inputs[(i + 2) % 5] if arm >= 16 else 0
            expected = (auto + delta) % 128
            assert next(rows) == f"STEP {field} {manual} {auto} {manual} {expected} {auto} dddd dddd"


assisted = check_offsets("gate_ref")
assert [sum(row) for row in assisted] == [119, 0, 113, 0, 108, 0, 115, 0, 105, 0, 110, 0, 0, 105]
assert assisted[10] == [33, 34, 43]
assert not any(map(sum, check_offsets("gate")))
print("C6 manual and automatic offsets and compensated BLE reception passed")


def check_path():
    masks = [(0xc4, 0xffff0000)] + [(r, 0xffffffff) for r in (0xc8, 0xd0, 0xd4, 0xd8, 0xdc)]
    masks += [(r, 255 << b) for r in (0xc8, 0xd4, 0xd8) for b in range(0, 32, 8)]
    counts = [[0, 0, 0] for _ in masks]
    controls = [0, 0, 0]
    for rows, rev in boots("path.txt", "gate_ref"):
        for group in range(38):
            wrong = group == 37
            arm = 17 - group // 2 if rev else group // 2
            reg, mask = masks[arm] if group % 2 and not wrong else (0, 0)
            for i in range(3):
                idx = 2 - i if rev else i
                code = (4, 28, 82)[idx]
                assert next(rows) == f"CODE {37+idx} {reg} {code:02x}00 12"
                key, *values = next(rows).split()
                assert key == "REF"
                ch, bad, off, mirror, same, other, addr, good, ready, end, done, idle, alias, check, blank = map(int, values)
                assert (ch, bad, off) == (37 + idx, wrong, reg)
                assert mirror == ready == end == alias == check == 12 and done == 0
                assert other == (12 if group else 0)
                changed = reg == 0xd8 and mask & 0xffff00
                assert same == (0 if changed else 12)
                assert idle == blank == (12 if reg == 0xd8 and mask == 0xffffffff else 0)
                silent = (reg == 0xc8 and mask & 255 or reg == 0xd4 and mask & 0xff00 and idx
                          or reg == 0xd8 and mask & 0xffff0000)
                if wrong or silent:
                    assert good == addr == 0
                else:
                    assert 0 < good <= addr <= 12
                (counts[arm] if reg else controls)[idx] += good
            nonzero = reg not in (0, 0xc4) and (reg != 0xd4 or mask not in (255, 0xff000000))
            assert next(rows) == f"PATH {group} {reg:02x} {mask:08x} {int(nonzero)} 1 1"
    assert controls == [191, 254, 215]
    assert counts[3] == [14, 0, 0] and counts[11] == [10, 0, 0]
    assert counts[15] == [16, 21, 19]


check_path()
print("C6 channel word and byte clears passed")


def check_drive(filename, assisted):
    words = [1 << bit for bit in range(8, 24)]
    words += [0x110, 0x120, 0x140, 0x180, 0x300, 0x500, 0x900, 0x1100,
              0xf0, 0xe0, 0xc0, 0x1c0, 7 << 10, 7 << 15, 7 << 20]
    words += [(a | b << 5) << shift for shift in (5, 10, 15) for a, b in ((7, 8), (8, 7))]
    codes = [0, 1, 2, 4, 28, 59, 60, 82]
    for rows, rev in boots(filename, "gate_ref" if assisted else "gate"):
        if not assisted:
            assert next(rows) == "ENTRY 00000000"
        idle = 0x0888 if assisted else 0xdddd
        for word in [0] + (words[::-1] if rev else words) + [0]:
            fields = {(word >> shift) & 31 for shift in (5, 10, 15, 20)}
            mask = (0xff00 if 8 in fields else 0) | (0xff if 7 in fields else 0)
            if not assisted:
                mask = 0
            for code in codes[::-1] if rev else codes:
                fraction = (code << 16) // 60
                ready = (idle & ~mask) | (fraction & mask)
                assert next(rows) == f"DRIVE {word:08x} {code} {code} {idle:04x} {ready:04x}"
                idle &= ~mask


check_drive("drive_ref.txt", True)
check_drive("drive.txt", False)
print("C6 automatic fraction byte selection passed")


def check_burst(assisted):
    mode = "gate_ref" if assisted else "gate"
    totals = [[0, 0, 0] for _ in range(6)]
    for rows, rev in boots("burst_ref.txt" if assisted else "burst.txt", mode):
        assert next(rows) == "BANK 256"
        previous = 0x0888 if assisted else 0xdddd

        def issue(first, last, after, host=1):
            nonlocal previous
            command = (0x8000 | (last << 6) | first) << (16 * host)
            assert next(rows) == f"BURST {command:08x} 1 1 {previous:04x} {after:04x}"
            previous = after

        starts = [0, 7, 31, 62]
        for i, slot in enumerate(starts[::-1] if rev else starts):
            word = 0x5ddd if i % 2 else 0x0888
            issue(slot, slot + 1, previous, host=0)
            issue(slot, slot, (word & 0xff00) | (previous & 255))
            issue(slot + 1, slot + 1, word)
            issue(slot, slot + 1, 0x7777)
        codes = [4, 28, 82]
        for stage in ([0, 3, 2, 1, 4, 5] if rev else range(6)):
            baseline = stage in (0, 5)
            for idx in ([2, 1, 0] if rev else range(3)):
                selected = (idx + (stage == 2)) % 3
                first = 62 if baseline else 2 * selected
                word = 0x0888 if baseline else ((codes[selected] << 16) // 60) & 0xffff
                issue(first, first + 1, word)
                assert next(rows) == f"CODE {37+idx} {stage} {codes[idx]:02x}00 40"
                key, *values = next(rows).split()
                assert key == "REF"
                ch, bad, arm, mirror, same, other, addr, good, ready, end, off, idle, alias, check, blank = map(int, values)
                assert (ch, bad, arm) == (37 + idx, stage == 4, stage)
                assert mirror == ready == end == alias == check == 40 and off == blank == 0
                matches = assisted if baseline else stage != 2
                assert same == 40 * matches
                assert other == (0 if stage in (0, 2) else 40)
                assert idle == (0 if assisted and baseline else 40)
                if assisted and baseline:
                    previous = 0
                if assisted and stage not in (2, 4):
                    assert 0 < good <= addr <= 40
                else:
                    assert good == addr == 0
                totals[stage][idx] += good
    return totals


assert not any(map(sum, check_burst(False)))
assert check_burst(True) == [[27, 36, 29], [30, 38, 33], [0, 0, 0],
                             [28, 41, 39], [0, 0, 0], [30, 43, 31]]
print("C6 modem I2C command pairs and BLE packet controls passed")


totals = [0] * 5
for rows, reverse in boots("count.txt", "gate_ref"):
    requests = (24, 0x118, 0x140, 64, 24)
    order = range(5, -1, -1) if reverse else range(6)
    groups = [(n, 0x11, 8, 0, 0) for n in (requests[::-1] if reverse else requests)]
    groups += [(24, 0x11 if i == 5 else 0x51, 4095 if i == 1 else 8, int(i == 2), int(i == 3))
               for i in order]
    armed = False
    for req, chain, limit, bad, wrong in groups:
        prefix, input_hex, bb, code, word, stable = next(rows).split()
        assert prefix == "TUNE" and int(input_hex, 16) == req and stable == "48"
        prefix, match_bits, error_bits, failures, different = next(rows).split()
        assert prefix == "FLAGS"
        prefix, ctrl, *counts = next(rows).split()
        assert prefix == "COUNT" and int(ctrl, 16) == chain
        limit_read, seed, inverted, addr, good, error, both, match, m_ok, stray, sw, ok, err, rssi = map(int, counts)
        assert (limit_read, seed, inverted) == (limit, bad, wrong)
        assert all(0 <= n <= 48 for n in (addr, good, error, both, match, m_ok, stray, sw, ok, err, rssi))
        offset = req & 127
        assert int(bb) == offset and int(code) == offset + 4
        assert int(word, 16) == ((offset + 4) * 65536 // 60) % 65536
        assert int(match_bits, 16) == bool(match) and int(error_bits, 16) == bool(error)
        assert int(failures) == error and int(different) == both == stray == 0
        assert good + error == addr == rssi
        if wrong or offset == 64:
            assert good == sw == 0
            if wrong or req == 0x140:
                assert addr == 0
        else:
            assert sw > 0
        if bad:
            assert good == ok == 0 and err == sw
        else:
            assert good == ok == sw and err == 0
        # The forward pass ends with bit 6 cleared, but the counter still fires.
        armed |= bool(chain & 0x40)
        assert match == (addr if armed and limit == 8 else 0)
        assert m_ok == (sw if armed and limit == 8 else 0)
        totals[0] += addr
        totals[1] += good
        totals[2] += error
        totals[3] += err
        if req == 0x118:
            totals[4] += good
assert totals == [663, 430, 233, 64, 59]
print("C6 channel map and receive events passed")


def check_edges(rows, reverse):
    def group(chain, threshold, idle=0, active=0, delay=0, *, expect):
        key, ctrl, limit, before, after, wait, *counts = next(rows).split()
        assert key == "EDGE" and int(ctrl, 16) == chain and int(limit) == threshold
        assert (int(before, 16), int(after, 16), int(wait)) == (idle, active, delay)
        valid, match, early, seen, cycles, ticks = map(int, counts)
        assert 0 < valid <= 32 and early == 0 and ticks == 160
        assert match == seen and 0 <= seen <= valid
        if expect is None:  # Longer thresholds depend on the packet length.
            assert seen > 0
        else:
            assert match == valid * expect
        if seen:
            # Polling resumes only after any delayed command.
            assert max(threshold, delay) * ticks <= cycles < (max(threshold, delay) + 2) * ticks
        else:
            assert cycles == 0
        return valid, match

    samples = [group(1, 32, expect=False)]
    levels = (8, 16, 32, 48, 64, 128, 256, 4095)
    for limit in levels[::-1] if reverse else levels:
        samples.append(group(0x41, limit, expect=None if limit in (128, 256) else limit < 4095))
    samples.append(group(1, 32, expect=True))
    samples.append(group(1, 32, 0x20, expect=False))
    samples.append(group(1, 32, 0x1c, expect=True))
    for delay in (48, 16, 0) if reverse else (0, 16, 48):
        samples.append(group(1, 32, 0x20, 0x1c, delay, expect=delay < 32))
        samples.append(group(0x41, 32, 0, 0x20, delay, expect=delay > 32))
    samples.append(group(0x41, 32, expect=True))
    samples.append(group(1, 32, 0x20, expect=False))
    return samples


observations = [pair for rows, reverse in boots("edges.txt", "gate_ref")
                for pair in check_edges(rows, reverse)]
assert list(map(sum, zip(*observations))) == [753, 477]
print("C6 packet threshold timing and delayed commands passed")
