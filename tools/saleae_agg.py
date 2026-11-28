#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: saleae_agg.py DIR [--loss run1,run2 ...]   (DIR holds mark-<id>.csv (Saleae export), mark-<id>.jsonl (sniffer), mark-<id>.c3 per run;
the runs listed in --loss ended with a link loss, the others with the central's own disconnect at the end of the stages)
Aggregates tools/saleae_events.py over all runs: window length by the sniffer's frame count and MD bits, handler spans, gap, anomaly
pulses by kind (fire = at fire entry, an announced descriptor unmarked from the event before; rx = inside the drain, RX status bit 3;
end = after the drain, the first queued descriptor not marked sent), the same pulses against the EVCAP ring (unmarked events), and the
last 100 ms before the last event with the master heard."""
import sys, os, glob, json, collections, statistics as st
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import saleae_events as S, evcap_decode as D

def q(xs):
    xs = sorted(xs)
    return 'n=%d min %.1f med %.1f max %.1f' % (len(xs), xs[0], st.median(xs), xs[-1]) if xs else 'n=0'

def kind(e, a):
    if a < 1.0: return 'fire'
    r = e['rx'][1] if len(e['rx']) > 1 else None
    if r and r[0] <= a <= r[0] + r[1]: return 'rx'
    return 'end'

def main():
    d = sys.argv[1]; loss = set(sys.argv[sys.argv.index('--loss') + 1].split(',')) if '--loss' in sys.argv else set()
    allE = []; K = collections.Counter(); ring_unm = 0; pulse_end = 0; pulse_fire = 0; sent_gt = 0; qact_gt3 = 0; ring_ev = 0
    pre = {}; byrun = {}; rxp = []
    for csv in sorted(glob.glob(d + '/mark-*.csv')):
        rid = os.path.basename(csv)[5:-4]; base = csv[:-4]
        t, v = S.load(csv); E, marks = S.events(t, v)
        conns = S.sniff(base + '.jsonl') if os.path.exists(base + '.jsonl') else []
        for e in E:
            e['run'] = rid; fr = sorted(conns[e['link']].get(e['k'], [])) if e['link'] < len(conns) else []
            e['nfr'] = len(fr); e['frames'] = fr
        # MD bits per event from the jsonl
        mdev = collections.defaultdict(lambda: [0, 0])
        if conns:
            cur = -1
            for l in open(base + '.jsonl'):
                try: x = json.loads(l)
                except ValueError: continue
                if x.get('event') == 'adv' and x.get('type') == 5 and x.get('crc_ok'): cur += 1
                elif x.get('event') == 'data' and cur >= 0 and x.get('crc_ok') and x.get('md'): mdev[(cur, x['ev_ctr'])][0 if x['dir'] == 'M>S' else 1] = 1
        for e in E: e['mdm'], e['mds'] = mdev.get((e['link'], e['k']), (0, 0))
        for e in E:
            for a in e['an']: K[kind(e, a)] += 1
        pulse_fire += sum(1 for e in E for a in e['an'] if kind(e, a) == 'fire'); pulse_end += sum(1 for e in E for a in e['an'] if kind(e, a) == 'end')
        if os.path.exists(base + '.c3'):
            for s in D.load_segments(base + '.c3'):
                for x in s:
                    ring_ev += 1; ring_unm += x['sent'] < x['q0'][3]; sent_gt += x['sent'] > x['q0'][3]; qact_gt3 += x['q0'][3] > 3
        for lk, mt in enumerate(marks):   # every link that ended with a marker (the last link of a capture has none)
            L = [e for e in E if e['link'] == lk]
            if not L: continue
            heard = [e for e in L if any(f[2] == 'M>S' for f in e['frames'])]
            tl = heard[-1]['t0'] if heard else mt   # the sniffer's last event with a master frame, else the marker
            pre[(rid, lk)] = (rid in loss, [e for e in L if tl - 100000 <= e['t0'] <= tl + 50000], mt - tl)
            for i, e in enumerate(L):
                for a in e['an']:
                    if kind(e, a) == 'rx': rxp.append((rid, lk, len(L) - 1 - i, mt - e['t0']))
        byrun[rid] = (len(E), sum(len(e['an']) for e in E), rid in loss)
        allE += E
    print('runs %d, events %d' % (len(byrun), len(allE)))
    print('window dur us (all)        ', q([e['dur'] for e in allE]))
    print('gap end -> next fire us    ', q([e['gap'] for e in allE if e['gap'] is not None and e['gap'] < 20000]))
    print('fire-to-fire (t0 diff) us  ', q([b['t0'] - a['t0'] for a, b in zip(allE, allE[1:]) if a['run'] == b['run'] and a['link'] == b['link'] and b['k'] == a['k'] + 1]))
    print('announce span us           ', q([e['rx'][0][1] for e in allE if e['rx']])); print('drain span us              ', q([e['rx'][1][1] for e in allE if len(e['rx']) > 1]))
    print('drain start offset us      ', q([e['rx'][1][0] for e in allE if len(e['rx']) > 1])); print('window end - drain end us  ', q([e['dur'] - e['rx'][1][0] - e['rx'][1][1] for e in allE if len(e['rx']) > 1]))
    print('--- window by sniffer frames / MD (events the sniffer heard whole)')
    G = collections.defaultdict(list)
    for e in allE:
        if e['nfr']: G[(min(e['nfr'], 8), 'mdS%d' % e['mds'], 'mdM%d' % e['mdm'])].append(e['dur'])
    for k in sorted(G): print(('frames>=%d %s %s: dur ' % k) + q(G[k]))
    nf = collections.Counter(e['nfr'] for e in allE); print('events by frame count', sorted(nf.items()))
    print('--- anomaly pulses by kind', dict(K), ' events with a pulse', sum(1 for e in allE if e['an']), 'of', len(allE))
    print('EVCAP ring: events %d, unmarked at end (sent < q_act) %d, sent > q_act %d, q_act > 3 %d; Saleae end pulses %d, fire pulses %d' % (ring_ev, ring_unm, sent_gt, qact_gt3, pulse_end, pulse_fire))
    print('--- RX status bit 3 pulses (run, link, events before the link end marker, us before it):', [(r, l, n, round(u)) for r, l, n, u in rxp])
    print('--- last 100 ms before the last event with a master frame heard (to +50 ms), per link that ended with a marker')
    tot = {True: [0, 0], False: [0, 0]}
    for (rid, lk), (lo, es, d) in sorted(pre.items(), key=lambda kv: (int(kv[0][0]), kv[0][1])):
        tot[lo][0] += len(es); tot[lo][1] += sum(len(e['an']) for e in es)
        print('%s/%d %s events %d, marker %.0f ms after the last heard master event; pulses %s' % (rid, lk, 'LOSS' if lo else 'end ', len(es), d / 1e3, [(e['k'], kind(e, a), round(a)) for e in es for a in e['an']]))
    for lo in (True, False): print('window pulses per event, %s links: %d / %d' % ('loss' if lo else 'non-loss', tot[lo][1], tot[lo][0]))
    n = len(allE); print('all events: pulses per event %.5f' % (sum(len(e['an']) for e in allE) / n))
    print('per run (events, pulses, loss):', {k: v for k, v in byrun.items()})

if __name__ == '__main__': main()
