#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""usage: spec_check.py CAPTURE.jsonl [...]   (captures from tools/sniff_follow.py, data frames only are used)

Checks the slave's behaviour against Core Spec Vol 6 Part B 4.5.9 (acknowledgement and flow control) and 4.1.1 (T_IFS), per capture and in total.
A rule is only evaluated when the sniffer heard every frame involved (packet counter consecutive, CRC good), so a missed frame is never counted as a violation.
  R1 retransmit  : the master did not acknowledge our PDU (its NESN equals our SN): our next PDU must have the SAME SN and the SAME content
                   (length, and ATT/LL payload where the sniffer can read it; encrypted payloads are compared by length only)
  R2 toggle      : the master acknowledged our PDU (NESN differs from our SN): our next PDU must carry a NEW SN
  R3 duplicate   : a plain ATT notification must not reach the master twice under two SNs within adjacent connection events (same handle+value, different SN, ev_ctr delta <= 2, same connection)
  R4 T_IFS       : slave start minus master end = 150 us (+-3 us at LE 1M); airtime = (1+4+2+len+3) octets * 8 us
Exit status 1 if any rule has a violation."""
import json, sys, collections

def load(path):
    out = []
    for l in open(path):
        try: e = json.loads(l)
        except ValueError: continue
        if e.get('event') == 'data' and 'pc' in e: out.append(e)
        elif e.get('event') == 'adv' and e.get('type') == 5 and e.get('crc_ok'): out.append(dict(event='conn', pc=e.get('pc', -1)))
    return out

def content(e): return (e['len'], e.get('att_data') or e.get('ll_data') or '', e.get('att') or e.get('ll_ctrl') or '')

def check(frames):
    r = collections.defaultdict(lambda: [0, 0, []])   # rule -> [evaluated, violated, examples]
    seen = {}      # (handle,value) -> (sn, ev_ctr) of last delivery, reset at a new connection
    prev_s = None; prev_m = None
    def note(rule, bad, ex):
        r[rule][0] += 1
        if bad: r[rule][1] += 1; r[rule][2].append(ex)
    for i, e in enumerate(frames):
        if e['event'] == 'conn': seen = {}; prev_s = prev_m = None; continue
        if not e['crc_ok']: prev_s = prev_m = None if e['dir'] == 'M>S' else prev_m; continue
        if e['dir'] == 'M>S':
            prev_m = e; continue
        # slave frame e, good CRC. prev_m = the master frame just before (must be pc-adjacent)
        m = prev_m
        if m and ((e['pc'] - m['pc']) & 0xffff) == 1 and m['ev_ctr'] == e['ev_ctr']:
            # R4
            air = (1 + 4 + 2 + m['len'] + 3) * 8
            gap = (e['ts_us'] - m['ts_us']) & 0xffffffff
            note('R4 T_IFS', abs(gap - air - 150) > 3, (e['ev_ctr'], gap - air))
            # R1/R2 need our previous PDU and the master's answer to it (the master frame that preceded e carries the NESN)
            if prev_s and ((m['pc'] - prev_s['pc']) & 0xffff) == 1 and ((m['ev_ctr'] - prev_s['ev_ctr']) & 0xffff) <= 1:   # the sniffer's packet counter does not count an event it missed entirely (E166)
                acked = m['nesn'] != prev_s['sn']
                if not acked:
                    same = e['sn'] == prev_s['sn']
                    note('R1 retransmit', not (same and content(e) == content(prev_s)),
                         (e['pc'], e['ev_ctr'], 'sn %d->%d' % (prev_s['sn'], e['sn']), 'len %d->%d' % (prev_s['len'], e['len'])))
                else:
                    note('R2 toggle', e['sn'] == prev_s['sn'], (e['pc'], e['ev_ctr'], 'sn stays %d' % e['sn']))
        # R3: only flag repeats close enough in connection events to be a link-layer duplicate (E143), not periodic sensor values
        if e.get('att') == 'NOTIFY' and e['len'] > 0:
            k = e.get('att_data', '')[:8] and (e['att_data'][:4], e['att_data'][4:])
            if k:
                prev = seen.get(k)
                if prev is None:
                    seen[k] = (e['sn'], e['ev_ctr'])
                    note('R3 duplicate', False, None)
                else:
                    prev_sn, prev_ev = prev
                    delta = (e['ev_ctr'] - prev_ev) & 0xffff
                    if prev_sn != e['sn'] and delta <= 2:
                        note('R3 duplicate', True, (e['ev_ctr'], k[1][:8]))
                    elif delta > 2:
                        seen[k] = (e['sn'], e['ev_ctr'])
                        note('R3 duplicate', False, None)
        prev_s = e
    return r

def main():
    tot = collections.defaultdict(lambda: [0, 0])
    for p in sys.argv[1:]:
        r = check(load(p))
        line = ' '.join('%s %d/%d' % (k.split()[0], v[1], v[0]) for k, v in sorted(r.items()))
        print('%-28s violations/evaluated: %s' % (p.split('/')[-1], line))
        for k, v in r.items(): tot[k][0] += v[0]; tot[k][1] += v[1]
    print('TOTAL                        ' + '  '.join('%s: %d violations of %d checks' % (k, v[1], v[0]) for k, v in sorted(tot.items())))
    sys.exit(1 if any(v[1] for v in tot.values()) else 0)

if __name__ == '__main__': main()
