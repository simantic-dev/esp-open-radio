# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""E58: diff two whole-chip dumps (experiments/e58v vendor vs experiments/e58o ours).
Lines are 'addr value' (stable) or 'addr ~value' (volatile, ignored)."""
import re, sys
from collections import defaultdict
def load(p):
    d = {}
    for l in open(p, 'rb').read().decode('utf-8', 'replace').splitlines():
        m = re.match(r'^([0-9a-f]{8}) (~?)([0-9a-f]{8})$', l.strip())
        if m and not m.group(2): d[int(m.group(1), 16)] = int(m.group(3), 16)
    return d
v, o = load(sys.argv[1]), load(sys.argv[2])
# exclude the EM mapping table (ours by design) and the exchange-table-derived bitmap regs
excl = lambda a: 0x60031204 <= a <= 0x600312fc or a in (0x600312c4, 0x600312c8)
diff = [(a, v.get(a), o.get(a)) for a in sorted(set(v) | set(o)) if v.get(a) != o.get(a) and not excl(a)]
blocks = defaultdict(list)
for a, x, y in diff: blocks[a & ~0xfff].append((a, x, y))
print(f"{len(diff)} words differ (stable in both or present in one), by 4 KiB block:")
for b in sorted(blocks):
    rows = blocks[b]
    print(f"\n-- 0x{b:08x}: {len(rows)} words --")
    for a, x, y in rows[:int(sys.argv[3]) if len(sys.argv) > 3 else 40]:
        f = lambda q: '   ----  ' if q is None else f'{q:08x}'
        print(f"  {a:08x}  vendor {f(x)}  ours {f(y)}")
    if len(rows) > 40 and len(sys.argv) <= 3: print(f"  ... {len(rows)-40} more")
