#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: violation_context.py CAPTURE.jsonl [N=3]  -- for each spec_check R1 / R3 violation, print the frames of the N events before and after it.
Per frame: M>S or S>M, SN/NESN, MD, length, and for a plain ATT notification its counter (first two value octets). A master frame with no S>M reply after it is a silent slave event."""
import json, sys, collections
sys.path.insert(0, __file__.rsplit('/', 1)[0])
import spec_check
fr = spec_check.load(sys.argv[1]); N = int(sys.argv[2]) if len(sys.argv) > 2 else 3
by_ev = collections.OrderedDict()
for e in fr:
    if e.get('event') == 'data': by_ev.setdefault(e['ev_ctr'], []).append(e)
evs = list(by_ev)
def fmt(e):
    c = ''
    if e.get('att') == 'NOTIFY': c = ' cnt=%d' % int(e['att_data'][4:6] + e['att_data'][2:4], 16) if False else ' cnt=%s' % e['att_data'][4:8]
    return '%s sn%d nesn%d md%d len%d%s%s' % ('M>S' if e['dir'] == 'M>S' else 'S>M', e['sn'], e['nesn'], e.get('md', 0), e['len'], c, '' if e['crc_ok'] else ' BADCRC')
hits = []   # (ev_ctr, what)
seen = {}; prev_s = None; prev_m = None
for e in fr:
    if e.get('event') != 'data': prev_s = prev_m = None; seen = {}; continue
    if e['dir'] == 'M>S': prev_m = e; continue
    m = prev_m; prev_m = None
    if m and prev_s and ((m['pc'] - prev_s['pc']) & 0xffff) == 1 and m['nesn'] == prev_s['sn'] and not (e['sn'] == prev_s['sn'] and spec_check.content(e) == spec_check.content(prev_s)):
        hits.append((e['ev_ctr'], 'R1 sn %d->%d len %d->%d' % (prev_s['sn'], e['sn'], prev_s['len'], e['len'])))
    if e.get('att') == 'NOTIFY' and e['len'] > 0:
        k = (e['att_data'][:4], e['att_data'][4:])
        if k in seen and seen[k] != e['sn']: hits.append((e['ev_ctr'], 'R3 duplicate cnt=%s' % k[0]))
        seen.setdefault(k, e['sn'])
    prev_s = e
for ev, what in hits:
    print('== event %d: %s' % (ev, what))
    i = evs.index(ev)
    for j in range(max(0, i - N), min(len(evs), i + N + 1)):
        k = evs[j]; gap = '' if j == 0 else ' (+%d)' % (k - evs[j - 1])
        print('  ev %d%s%s' % (k, gap, '  <--' if k == ev else ''))
        for e in by_ev[k]: print('     ' + fmt(e))
        if not any(e['dir'] == 'S>M' for e in by_ev[k]): print('     [no slave frame heard]')
