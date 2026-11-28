# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""E70: report the rows the bisection kept, as a sequence to write into blecore.
Usage: e70_report.py <state.json> <e57_table.h>"""
import sys, json, re
state = json.load(open(sys.argv[1])); rows = re.findall(r'\{(\d),(\d),0x([0-9a-f]{4,5}),0x([0-9a-f]{8})\}', open(sys.argv[2]).read())
keep = state['keep']
def name(k, a):
    a = int(a, 16)
    if k == '0': return 'core +0x%03x' % a
    if k == '1': return 'EM   0x%04x' % a
    ab = 0x60000000 + a * 4
    for base, tag in ((0x60011000, 'BB'), (0x60035000, 'coex'), (0x6001c000, 'RF'), (0x60033000, 'X33'), (0x60010000, 'M10')):
        if base <= ab < base + 0x1000: return '%s +0x%03x' % (tag, ab - base)
    return 'abs 0x%08x' % ab
print('%d of %d rows kept (done=%s, %d probes)' % (len(keep), len(rows), state.get('done'), len(state['probes'])))
from collections import Counter
print('by kind:', Counter(rows[i][0] for i in keep))
for i in keep:
    k, w, a, v = rows[i]
    print('  %4d  %-14s w%s = 0x%s' % (i, name(k, a), w, v))
