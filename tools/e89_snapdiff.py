# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
import re, sys
snaps = {}; cur = None; kind = None
for line in open('e89-c3.txt', errors='replace'):
    m = re.match(r'SNAP (\w+) (core|em):', line)
    if m: cur, kind = m.group(1), m.group(2); snaps.setdefault(cur, {'core': {}, 'em': {}}); continue
    m = re.match(r'SNAP ([ce])([0-9a-f]{3,4}):(.*)', line)
    if m and cur:
        base = int(m.group(2), 16); vals = m.group(3).split()
        step = 4 if m.group(1) == 'c' else 2
        for i, v in enumerate(vals): snaps[cur]['core' if m.group(1) == 'c' else 'em'][base + i * step] = v
names = list(snaps); print('snapshots', names)
for kind in ('core', 'em'):
    keys = sorted(set().union(*[snaps[n][kind] for n in names]))
    print('==', kind, 'offsets that differ across snapshots ==')
    for k in keys:
        vs = [snaps[n][kind].get(k, '-') for n in names]
        if len(set(vs)) > 1: print('%s %04x  ' % (kind[0], k) + '  '.join(vs))
