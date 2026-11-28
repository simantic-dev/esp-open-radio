#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: air_profile.py LABEL=glob [LABEL=glob ...]   (sniff_follow.py jsonl captures; side-by-side air profile, E156)
Per controller (label): every quantity is min / median / max (n). Only CRC-ok, pc-consecutive frames are used for a quantity that
needs two frames; connection-setup events (ev_ctr < 8) are skipped. Slave = the DUT, master = the S3."""
import json, sys, glob, statistics as st, collections

def air(l): return (1 + 4 + 2 + l + 3) * 8
def load(p):
    out = []
    for l in open(p):
        try: e = json.loads(l)
        except ValueError: continue
        if e.get('event') == 'data' and 'pc' in e: out.append(e)
    return out
def summ(v):
    return 'n=0' if not v else '%s / %s / %s (n=%d)' % (min(v), st.median(v), max(v), len(v))
def ok(a, b): return a['crc_ok'] and b['crc_ok'] and ((b['pc'] - a['pc']) & 0xffff) == 1

def profile(files):
    D = collections.defaultdict(list); C = collections.Counter()
    for p in files:
        fr = load(p)
        ev = collections.OrderedDict()
        for e in fr:
            if e['ev_ctr'] >= 8: ev.setdefault(e['ev_ctr'], []).append(e)
        prev_last = None
        for k, es in ev.items():
            good = all(es[i]['crc_ok'] and (i == 0 or ok(es[i - 1], es[i])) for i in range(len(es)))
            C['events'] += 1
            if not good: C['events_not_clean'] += 1; prev_last = None; continue
            C['events_clean'] += 1
            D['frames/event'].append(len(es))
            ss = [e for e in es if e['dir'] == 'S>M']; ms = [e for e in es if e['dir'] == 'M>S']
            D['slave frames/event'].append(len(ss)); D['master frames/event'].append(len(ms))
            if ss:
                C['first slave frame: ' + ('empty' if ss[0]['len'] == 0 else 'data')] += 1
                if any(e['len'] > 0 for e in ss): C['events with a slave data PDU'] += 1; C['  ... data PDU first slave reply'] += ss[0]['len'] > 0
                C['slave MD=1 on last frame'] += ss[-1]['md'] == 1
                C['master MD=1 on any frame'] += any(e['md'] for e in ms)
                C['slave MD=1 on any non-last frame'] += any(e['md'] for e in ss[:-1])
                C['slave frames: empty'] += sum(e['len'] == 0 for e in ss)
                for e in ss:
                    if e['len'] > 0: D['slave PDU length (len>0)'].append(e['len']); C['slave enc flag set on len>0 PDU'] += bool(e['enc'])
            for e in ms:
                if e['len'] > 0: D['master PDU length (len>0)'].append(e['len'])
            D['event on air us (first start to last end)'].append(es[-1]['ts_us'] - es[0]['ts_us'] + air(es[-1]['len']) if es[-1]['ts_us'] >= es[0]['ts_us'] else 0)
            for a, b in zip(es, es[1:]):
                g = ((b['ts_us'] - a['ts_us']) & 0xffffffff) - air(a['len'])
                D['T_IFS after master frame (us, slave start - master end)' if a['dir'] == 'M>S' else 'T_IFS after slave frame (us, master start - slave end)'].append(g)
                C['T_IFS slave |gap-150|>3'] += (a['dir'] == 'M>S' and abs(g - 150) > 3)
            if prev_last is not None and ((es[0]['pc'] - prev_last['pc']) & 0xffff) == 1:
                D['gap last frame end -> next event first frame (us)'].append(((es[0]['ts_us'] - prev_last['ts_us']) & 0xffffffff) - air(prev_last['len']))
            if prev_last is not None and ev.get(k - 1):
                D['anchor to anchor (us)'].append((es[0]['ts_us'] - ev[k - 1][0]['ts_us']) & 0xffffffff)
            prev_last = es[-1]
        # four next-event cases + retransmit patterns, over adjacent slave/master/slave triples (same or next event)
        sl = [e for e in fr if e['ev_ctr'] >= 8]
        for i in range(len(sl) - 2):
            a, m, b = sl[i], sl[i + 1], sl[i + 2]
            if not (a['dir'] == 'S>M' and m['dir'] == 'M>S' and b['dir'] == 'S>M' and ok(a, m) and ok(m, b)): continue
            acked = m['nesn'] != a['sn']
            where = 'same event' if a['ev_ctr'] == b['ev_ctr'] else 'next event'
            kind = 'data' if a['len'] > 0 else 'empty'
            if acked: res = 'new SN ' + ('data' if b['len'] > 0 else 'empty')
            else: res = ('same SN same len (ok)' if b['sn'] == a['sn'] and b['len'] == a['len'] else
                         'same SN other len (R1)' if b['sn'] == a['sn'] else 'new SN (R1)')
            C['%s slave %s + master %s -> %s' % (where, kind, 'ACK' if acked else 'NAK', res)] += 1
    return D, C

def main():
    prof = {}
    for arg in sys.argv[1:]:
        lab, g = arg.split('=', 1); fs = sorted(glob.glob(g)); prof[lab] = profile(fs); print('# %s: %d captures' % (lab, len(fs)))
    labs = list(prof)
    keys = sorted(set(k for l in labs for k in prof[l][0]))
    print('\n## distributions (min / median / max (n)), us unless stated')
    for k in keys: print('%s\n' % k + ''.join('    %-8s %s\n' % (l, summ(prof[l][0][k])) for l in labs), end='')
    ck = sorted(set(k for l in labs for k in prof[l][1]))
    print('\n## counts')
    for k in ck: print('%-70s' % k + ''.join(' %s=%d' % (l, prof[l][1][k]) for l in labs))
main()
