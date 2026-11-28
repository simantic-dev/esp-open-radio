#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: saleae_events.py DIGITAL.csv [--sniff SNIFF.jsonl] [--jsonl OUT.jsonl] [--ev CH=7 --rx CH=6 --an CH=5]
Turns a Saleae Logic 2 digital export (transitions, "Time [s],Channel N,...") of the OPENBLE_GPIO_MARK pins
(components/blecore/blecore_mark.h: CH7 event window, CH6 rx/announce handler, CH5 anomaly pulse) into one record per event:
  link, k (event index within the link, 0 = first window after the link's setup), t0, dur (window length, us), gap (previous window end
  to this window start, us), rx = [(start-offset, length) us ...] handler spans inside the window, an = [offset us ...] anomaly pulses
  inside the window, an_gap = pulses between windows (offset from the previous window end).
A CH5 pulse wider than LONG_US (default 8 us) is the link-end marker: it starts a new link. Times are in us.
With --sniff (tools/sniff_follow.py jsonl, one connection per link in order, ev_ctr = k): per event the first master frame start and the
last frame end are added (m0, send, sniffer clock, us), and a per-run linear fit sniffer = a + b * saleae over the first-master-frame vs window
start removes the unknown clock offset and drift; 'lag' = (m0 - fit) is then the master anchor jitter and 'tail' = window end - last frame end
minus the same quantity at the start (offset-free: how much longer the software window runs than the air activity).
Prints min / median / max and counts of each quantity."""
import sys, csv, json, argparse, statistics as st, collections

LONG_US = 8.0

def load(path):
    rows = csv.reader(open(path)); hdr = next(rows)
    ch = {}
    for i, h in enumerate(hdr[1:], 1):
        d = ''.join(c for c in h if c.isdigit())
        if d: ch[int(d)] = i
    t = []; v = {c: [] for c in ch}
    for r in rows:
        if len(r) < len(hdr): continue
        t.append(float(r[0]))
        for c, i in ch.items(): v[c].append(int(r[i]))
    return t, v

def spans(t, s):
    out = []; up = None; prev = 0
    for ti, si in zip(t, s):
        if si and not prev: up = ti
        if not si and prev and up is not None: out.append((up * 1e6, ti * 1e6))
        prev = si
    return out

def events(t, v, ev=7, rx=6, an=5):
    W = [w for w in spans(t, v[ev]) if w[0] > 0.0]   # a window high from the first row is the floating pin before the link setup, not an event
    R = spans(t, v[rx]); A = spans(t, v[an])
    ends = [a for a in A if a[1] - a[0] > LONG_US]; A = [a for a in A if a[1] - a[0] <= LONG_US]
    marks = sorted(e[0] for e in ends)
    out = []; link = 0; k = 0; prev_end = None
    import bisect
    rs = [r[0] for r in R]; as_ = [a[0] for a in A]
    for w in W:
        while link < len(marks) and w[0] > marks[link]: link += 1; k = 0; prev_end = None
        # k restarts at each link
        rr = [(round(R[i][0] - w[0], 2), round(R[i][1] - R[i][0], 2)) for i in range(bisect.bisect_left(rs, w[0] - 0.01), bisect.bisect_right(rs, w[1])) ]
        aa = [round(a - w[0], 2) for a in as_[bisect.bisect_left(as_, w[0]):bisect.bisect_right(as_, w[1])]]
        ag = [round(a - prev_end, 2) for a in as_[bisect.bisect_right(as_, prev_end):bisect.bisect_left(as_, w[0])]] if prev_end is not None else []
        out.append(dict(link=link, k=k, t0=round(w[0], 2), dur=round(w[1] - w[0], 2), gap=round(w[0] - prev_end, 2) if prev_end is not None else None, rx=rr, an=aa, an_gap=ag))
        prev_end = w[1]; k += 1
    return out, marks

def air(l): return (1 + 4 + 2 + l + 3) * 8

def sniff(path):
    """per connection (in order): {ev_ctr: [(ts_us, end_us, dir)]}, CRC-ok data frames only"""
    conns = []; cur = None
    for l in open(path):
        try: e = json.loads(l)
        except ValueError: continue
        if e.get('event') == 'adv' and e.get('type') == 5 and e.get('crc_ok'): cur = collections.defaultdict(list); conns.append(cur)
        elif e.get('event') == 'data' and cur is not None and e.get('crc_ok'):
            cur[e['ev_ctr']].append((e['ts_us'], e['ts_us'] + air(e['len']), e['dir']))
    return conns

def fit(x, y):   # least squares y = a + b x, one outlier-trim pass
    for _ in range(2):
        n = len(x); mx = sum(x) / n; my = sum(y) / n
        b = sum((p - mx) * (q - my) for p, q in zip(x, y)) / sum((p - mx) ** 2 for p in x); a = my - b * mx
        r = [q - (a + b * p) for p, q in zip(x, y)]; s = sorted(abs(z) for z in r)[int(0.9 * n)]
        keep = [i for i in range(n) if abs(r[i]) <= s]; x = [x[i] for i in keep]; y = [y[i] for i in keep]
    return a, b

def stat(name, xs):
    xs = [x for x in xs if x is not None]
    if not xs: print('%-34s n=0' % name); return
    print('%-34s n=%-6d min %.2f  med %.2f  max %.2f' % (name, len(xs), min(xs), st.median(xs), max(xs)))

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('csv'); ap.add_argument('--sniff'); ap.add_argument('--jsonl')
    ap.add_argument('--ev', type=int, default=7); ap.add_argument('--rx', type=int, default=6); ap.add_argument('--an', type=int, default=5)
    a = ap.parse_args()
    t, v = load(a.csv); E, marks = events(t, v, a.ev, a.rx, a.an)
    if a.sniff:
        conns = sniff(a.sniff); pairs = collections.defaultdict(list)
        for e in E:
            if e['link'] < len(conns):
                f = sorted(conns[e['link']].get(e['k'], []))
                if f:
                    e['m0'] = next((x[0] for x in f if x[2] == 'M>S'), None); e['send'] = f[-1][1]
                    if e['m0'] is not None: pairs[e['link']].append(e)
        for lk, ps in pairs.items():
            if len(ps) < 20: continue
            # sniffer ts_us wraps at 2^32
            x = [p['t0'] for p in ps]; base = ps[0]['m0']
            y = [((p['m0'] - base + 2 ** 31) % 2 ** 32) - 2 ** 31 for p in ps]
            A, B = fit(x, y)
            for p, yy in zip(ps, y):
                p['lag'] = round(yy - (A + B * p['t0']), 2)
                se = ((p['send'] - base + 2 ** 31) % 2 ** 32) - 2 ** 31
                p['air_span'] = round(se - yy, 2)                      # first master start to last frame end, sniffer clock
                p['tail'] = round(p['dur'] - p['air_span'], 2)         # software window minus the air activity, offset-free
    if a.jsonl:
        with open(a.jsonl, 'w') as f:
            for e in E: f.write(json.dumps(e) + '\n')
    print('events %d, links %d (link-end markers %d)' % (len(E), len(set(e['link'] for e in E)), len(marks)))
    stat('window dur us', [e['dur'] for e in E]); stat('gap (end -> next fire) us', [e['gap'] for e in E])
    stat('first rx span len us', [e['rx'][0][1] for e in E if e['rx']]); stat('second rx span len us', [e['rx'][1][1] for e in E if len(e['rx']) > 1])
    stat('first rx span start offset us', [e['rx'][0][0] for e in E if e['rx']]); stat('rx spans per event', [len(e['rx']) for e in E])
    print('anomaly pulses in windows %d, between windows %d, events with >=1: %d' % (sum(len(e['an']) for e in E), sum(len(e['an_gap']) for e in E), sum(1 for e in E if e['an'] or e['an_gap'])))
    if a.sniff:
        stat('lag (m0 - fit) us', [e.get('lag') for e in E]); stat('tail = window - air span us', [e.get('tail') for e in E])

if __name__ == '__main__': main()
