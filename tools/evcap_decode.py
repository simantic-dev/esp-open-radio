#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: evcap_decode.py C3LOG [SNIFF.jsonl] [--ctx N=4] [--classify] [--rxt]
--rxt: the RX tail ring (RT lines, last 64 descriptors per dump) and the per-link 'bad_rx seen=N dropped=M' / BX lines (E145/E146): prints every dump's bad_rx counters and each RT descriptor with status bit 3 set.
Decode the OPENBLE_EVCAP ring (the 'EC <n> <hex>' lines printed after a disconnect, E142; record layout is struct blecore_evrec in
blecore_conn.h). Without a sniffer capture: one line per recorded event. With one: for each R1 / R3 violation spec_check finds,
the events around it, ours (what was announced, +0 marks, pointer, queue) beside what the sniffer heard (M>S / S>M frames).
--classify (needs the sniffer capture; several C3LOG/jsonl pairs: pass the C3LOG paths, each .jsonl next to it): for every event that follows an event which
ended with a data descriptor not marked sent, count what the master's first frame did (ACK / NAK of our last frame), whether CS1 +0x18 was changed
by the hardware (not our parity write), and what our first reply was. E142 numbers come from this table.
Alignment: our connection event counter vs the sniffer's ev_ctr, by the notification index in the descriptors vs the NOTIFY counter."""
import sys, re, struct, collections, json
sys.path.insert(0, __file__.rsplit('/', 1)[0])
FMT = '<HHIHHH4B4BBB' + 'BBHHHHH' * 3 + 'HBBHBB' * 4
assert struct.calcsize(FMT) == 92

def load_segments(path):
    segs, cur = [], None
    for l in open(path, errors='replace'):
        m = re.search(r'EVCAP begin n=(\d+) size=(\d+)', l)
        if m: cur = []; segs.append(cur); continue
        m = re.search(r'\bEC (\d+) ([0-9a-f]{184})\s*$', l)
        if m and cur is not None: cur.append(decode(int(m.group(1)), bytes.fromhex(m.group(2))))
    return [s for s in segs if s]

def decode(n, b):
    v = struct.unpack(FMT, b); o = 14
    e = dict(n=n, cev=v[0], T=v[2], ptr0=v[3], cs18=v[4], ptr1=v[5], q0=v[6:10], q1=v[10:14], sent=v[14], nrx=v[15], d=[], r=[])
    k = 16
    for _ in range(3):
        idx, _r, w0f, hdr, nidx, ctr, w0e = v[k:k + 7]; k += 7
        if hdr or w0f or w0e: e['d'].append(dict(idx=idx, w0f=w0f, w0e=w0e, hdr=hdr, len=hdr >> 8, md=(hdr >> 4) & 1, llid=hdr & 3, nidx=None if nidx == 0xffff else nidx, ctr=None if ctr == 0xffff else ctr))
    for i in range(4):
        own, hdr, ln, t, fl, _r = v[k:k + 6]; k += 6
        if i < e['nrx']: e['r'].append(dict(own=own, hdr=hdr, sn=(hdr >> 3) & 1, nesn=(hdr >> 2) & 1, md=(hdr >> 4) & 1, len=ln, t=t, mirror_new=fl & 1, deliver=bool(fl & 2), s_nesn=(fl >> 2) & 1, sn_rule=(fl >> 3) & 1))
    return e

def ours(e):
    ds = ' '.join('[%d %04x>%04x %s%s%s]' % (d['idx'], d['w0f'], d['w0e'], 'len%d' % d['len'], '' if d['nidx'] is None else ' n%d' % d['nidx'], '' if d['ctr'] is None else ' c%d' % d['ctr']) for d in e['d'])
    rs = ' '.join('%s/sn%d nesn%d len%d @%d%s' % ('miss' if r['own'] & 1 else 'rx', r['sn'], r['nesn'], r['len'], r['t'], '' if r['mirror_new'] else ' DUP') for r in e['r'])
    return 'cev %d ptr %04x>%04x cs18 %04x q %s>%s sent %d ann %s rx %s' % (e['cev'], e['ptr0'], e['ptr1'], e['cs18'], list(e['q0']), list(e['q1']), e['sent'], ds, rs)

def sniff_events(path):
    import spec_check
    fr = spec_check.load(path); segs, cur = [], None
    for f in fr:
        if f.get('event') == 'conn': cur = collections.OrderedDict(); segs.append(cur)
        elif f.get('event') == 'data' and cur is not None: cur.setdefault(f['ev_ctr'], []).append(f)
    return fr, segs

def cnt(f):
    return int(f['att_data'][6:8] + f['att_data'][4:6], 16) if f.get('att') == 'NOTIFY' and f['len'] > 0 and len(f.get('att_data') or '') >= 8 else None

def sfmt(f):
    c = cnt(f)
    return '%s sn%d nesn%d md%d len%d%s%s' % ('M>S' if f['dir'] == 'M>S' else 'S>M', f['sn'], f['nesn'], f.get('md', 0), f['len'], '' if c is None else ' cnt=%d' % c, '' if f['crc_ok'] else ' BADCRC')

def align(seg, sev):
    """offset = sniffer ev_ctr - our cev: the mode over notification indices seen in both; returns (offset, votes)"""
    first_ours = {}
    for e in seg:
        for d in e['d']:
            if d['nidx'] is not None: first_ours.setdefault(d['nidx'], e['cev'])
    first_sn = {}
    for ev, fs in sev.items():
        for f in fs:
            c = cnt(f)
            if c is not None and f['dir'] == 'S>M': first_sn.setdefault(c, ev)
    votes = collections.Counter((first_sn[c] - first_ours[c]) & 0xffff for c in first_ours if c in first_sn)
    return votes.most_common(1)[0] if votes else (None, 0)

def classify(paths):
    c = collections.Counter(); ex = collections.defaultdict(list)
    for f in paths:
        segs = load_segments(f); fr, ss = sniff_events(f.rsplit('.', 1)[0] + '.jsonl')
        if not segs or not ss: continue
        sev = ss[0]; by = {e['cev']: e for e in segs[0]}
        for e in segs[0]:
            p = by.get(e['cev'] - 1)
            if not p or p['sent'] != 0 or not p['d'] or p['d'][0]['len'] == 0: continue
            Sp = [x for x in sev.get(p['cev'], []) if x['dir'] == 'S>M']; Mc = [x for x in sev.get(e['cev'], []) if x['dir'] == 'M>S']; Sc = [x for x in sev.get(e['cev'], []) if x['dir'] == 'S>M']
            if not Sp or not Mc or not Sc: continue
            last = Sp[-1]['sn']; d = e['d'][0] if e['d'] else None
            k = ('prev last S frame ' + ('data' if Sp[-1]['len'] else 'empty'), 'master 1st frame ' + ('ACKs it' if Mc[0]['nesn'] != last else 'NAKs it'),
                 'cs18 ' + ('as written' if e['cs18'] == (0x600b if (e['cev'] - 1) & 1 else 0x500b) else 'HW-changed'),
                 'our 1st reply ' + ('data' if Sc[0]['len'] else 'EMPTY') + (' new SN' if Sc[0]['sn'] != last else ' old SN'),
                 'desc at fire ' + ('announced' if d and not d['w0f'] & 0x8000 else 'NOT announced') + (', ptr=desc' if d and e['ptr0'] == 0x3c00 + 14 * d['idx'] else ', ptr!=desc'))
            c[k] += 1; ex[k].append('%s:%d' % (f.split('/')[-1], e['cev']))
    for k, v in sorted(c.items(), key=lambda kv: -kv[1]): print(v, ' | '.join(k), ex[k][:3])

def rxt(path):
    for l in open(path, errors='replace'):
        m = re.search(r'bad_rx seen=(\d+) dropped=(\d+)', l)
        if m: print('bad_rx seen=%s dropped=%s' % m.groups()); continue
        m = re.search(r'\b(BX \d+ .*)', l)
        if m: print('  ' + m.group(1)); continue
        m = re.search(r'\bRT (\d+) cev=(\d+) own=([0-9a-f]{4}) hdr=([0-9a-f]{4}) .*?rxc=(\d+) txc=(\d+) fl=([0-9a-f]{2}) .*b=([0-9a-f]{16})', l)
        if m and int(m.group(3), 16) & 8:
            h = int(m.group(4), 16); print('  RT bit3: i=%s cev=%s own=%s hdr=%s len=%d rxc=%s txc=%s fl=%s tail=%s' % (m.group(1), m.group(2), m.group(3), m.group(4), h >> 8, m.group(5), m.group(6), m.group(7), m.group(8)))

def main():
    if '--rxt' in sys.argv: return rxt([x for x in sys.argv[1:] if not x.startswith('--')][0])
    if '--classify' in sys.argv: return classify([x for x in sys.argv[1:] if not x.startswith('--')])
    a = [x for x in sys.argv[1:] if not x.startswith('--')]; ctx = 4
    if '--ctx' in sys.argv: ctx = int(sys.argv[sys.argv.index('--ctx') + 1]); a.remove(str(ctx))
    segs = load_segments(a[0])
    if len(a) < 2:
        for i, s in enumerate(segs):
            print('== segment %d: %d events' % (i, len(s)))
            for e in s: print(ours(e))
        return
    import spec_check
    fr, ssegs = sniff_events(a[1]); res = spec_check.check(fr)
    viol = []
    for rule, (n, bad, ex) in ((k, (v[0], v[1], v[2])) for k, v in res.items()):
        if rule.startswith('R1'): viol += [(rule, x[1], x[2:]) for x in ex]
        if rule.startswith('R3'): viol += [(rule, x[0], x[1:]) for x in ex]
    for rule, ev, info in viol:
        print('##### %s at sniffer event %d %s' % (rule, ev, info))
        done = False
        for si, sev in enumerate(ssegs):
            if ev not in sev: continue
            best = max(((i,) + align(s, sev) for i, s in enumerate(segs)), key=lambda t: t[2], default=None)
            if not best or best[1] is None or best[2] < 3: continue
            i, off, votes = best; byc = {e['cev']: e for e in segs[i]}
            print('  our segment %d, offset %d (%d notification indices agree)' % (i, off, votes))
            for x in range(ev - ctx, ev + ctx + 1):
                c = (x - off) & 0xffff
                print('  ev %5d %s' % (x, '<== VIOLATION' if x == ev else ''))
                print('      sniffer: ' + ' | '.join(sfmt(f) for f in sev.get(x, [])))
                print('      ours   : ' + (ours(byc[c]) if c in byc else '(not recorded: idle event or overwritten)'))
            done = True; break
        if not done: print('  no aligned EVCAP segment (dump lost or too few matching indices)')

if __name__ == '__main__': main()
