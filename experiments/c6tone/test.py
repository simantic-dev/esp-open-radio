# SPDX-License-Identifier: MIT
"""Check the tone reader on a synthetic line and replay the recorded phases."""
import cmath
import math
import re
from pathlib import Path

from tone import N, measure

# I = 300 cos, Q = 300 sin at -5.625 MHz (bin -576 of 8192 at 80 MS/s)
z = [300 * cmath.exp(-1j * math.tau * 576 * i / N) for i in range(N)]
f, level, above, rails, field = measure([(round(v.real) & 1023) | (round(v.imag) & 1023) << 10 | 0x3c << 20 for v in z])
assert abs(f + 5.625) < .01 and level > 40 and above > 60 and rails == 0 and field == 0x3c, (f, level, above)

want = {"tone-ch6-2437": 4.92, "tone-ch8-2447": -5.08, "tone-ch6-word-b000": 4.92 - .75, "tone-ch6-word-d000": 4.92 + 6.75,
        "tone-ch6-word-back": 4.92, "tone-ch6-rfrx-back": 4.92, "tone-ch6-synth-back": 4.92}
gone = {"tone-off", "tone-ch6-rfrx-off", "tone-ch6-synth-off", "tone-off-tx-reset"}
seen = {}
for line in (Path(__file__).parent / "results/tone.txt").read_text().splitlines():
    m = re.match(r"\d+ (\S+)\s+peak=\s*(\S+) MHz\s+(\S+) dB", line)
    if m:
        seen.setdefault(m[1], []).append((float(m[2]), float(m[3])))
assert set(seen) == set(want) | gone and sum(map(len, seen.values())) == 36
for label, rows in seen.items():
    for peak, level in rows:
        if label in want:
            assert abs(peak - want[label]) < .02 and level > 28, (label, peak, level)
        else:
            assert abs(peak - 4.92) > .5, (label, peak)

flat = {}
for n in range(1, 6):
    for line in (Path(__file__).parent / f"results/remove-{n}.txt").read_text().splitlines():
        m = re.match(r"(\w+): was", line)
        if m:
            name = m[1]
        m = re.match(r"  (removed|in reset|restored)\s+power=\s*\S+ dB (FLAT|live)", line)
        if m:
            flat.setdefault((name, m[1] == "restored"), []).append(m[2] == "FLAT")
for name in ("fe_160m", "icg_fe", "rst_wifibb"):
    assert all(flat[name, False]) and not any(flat[name, True]), name
assert len(flat["rst_fe", True]) == 6 and all(flat["rst_fe", False] + flat["rst_fe", True])
assert not any(v for (name, _), rows in flat.items() if name not in ("fe_160m", "icg_fe", "rst_wifibb", "rst_fe") for v in rows)
print("C6 tone reader and replay passed")
