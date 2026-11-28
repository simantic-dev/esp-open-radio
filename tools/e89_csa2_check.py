# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
import sys
lines = [l.split() for l in open(sys.argv[1]) if 'aaaf9a' in l]
AA = 0xaf9a8da5; hop = 10
chm = int.from_bytes(bytes.fromhex('ff3f020000'), 'little')
used = [c for c in range(37) if chm >> c & 1]
def csa1(n):
    u = ((n + 1) * hop) % 37
    return u if chm >> u & 1 else used[u % len(used)]
def perm(v):
    v = int('{:016b}'.format(v)[::-1], 2) if False else v
    r = 0
    for b in range(8):
        if v >> b & 1: r |= 1 << (7 - b)
    return r
def csa2(n):
    cid = (AA >> 16) ^ (AA & 0xffff)
    x = n ^ cid
    for _ in range(3):
        x = (perm(x >> 8) << 8) | perm(x & 0xff); x = (17 * x + cid) & 0xffff
    x ^= cid
    u = x % 37
    return u if chm >> u & 1 else used[(len(used) * x) >> 16]
t0 = int(lines[0][0]); seen = {}
for l in lines:
    if l[3] != 'dir1': continue
    n = round((int(l[0]) - t0) / 30000)
    seen.setdefault(n, int(l[1][2:]))
ok1 = sum(csa1(n) == c for n, c in seen.items() if n < 600); ok2 = sum(csa2(n) == c for n, c in seen.items() if n < 600)
tot = sum(1 for n in seen if n < 600)
print('events', tot, 'CSA1 match', ok1, 'CSA2 match', ok2)
print('first 12 sniffed', [seen.get(n) for n in range(12)]); print('csa2', [csa2(n) for n in range(12)]); print('csa1', [csa1(n) for n in range(12)])
# spec sample (Core Vol 6 Part C 3.1): AA 0x8E89BED6, all 37 channels, counters 1,2,3 -> 20, 6, 21
AA, chm, used = 0x8E89BED6, (1 << 37) - 1, list(range(37))
print('spec sample', [csa2(n) for n in (1, 2, 3)], 'expect [20, 6, 21]')
