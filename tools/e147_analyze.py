#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: e147_analyze.py q1|q2|q3 C3LOG [C3LOG...]   (each .jsonl sits next to its log; E147+ tables)
q1: TX descriptor: bit 15 mark at event end vs the master's ack, CS1 +0x18 / +0x1c vs sniffer SN/NESN.  q2: RX status word vs sniffer.  q3: next-event first-frame cases."""
import sys, collections
sys.path.insert(0, __file__.rsplit('/', 1)[0])
import evcap_decode as ed, re

def rt_lines(path):
    out = []
    for l in open(path, errors='replace'):
        m = re.search(r'\bRT (\d+) cev=(\d+) own=([0-9a-f]{4}) hdr=([0-9a-f]{4}) ptr=([0-9a-f]{4}) rxc=(\d+) txc=(\d+) fl=([0-9a-f]{2}) hs=(\d+) b=([0-9a-f]{16})', l)
        if m: out.append(dict(i=int(m[1]), cev=int(m[2]), own=int(m[3], 16), hdr=int(m[4], 16), rxc=int(m[6]), txc=int(m[7]), fl=int(m[8], 16), b=m[10]))
    return out

def load(path):
    segs = ed.load_segments(path); fr, ss = ed.sniff_events(path.rsplit('.', 1)[0] + '.jsonl')
    if not segs or not ss: return None
    best = max(((i, j) + ed.align(s, sv) for i, s in enumerate(segs) for j, sv in enumerate(ss)), key=lambda t: t[3])
    i, j, off, votes = best
    if off is None or votes < 3:   # encrypted notifications carry no readable index: vote on (event, data length) pairs instead
        seg = segs[i]; sev = ss[j]; V = collections.Counter(); dl = collections.defaultdict(set)
        for ev, fs in sev.items():
            for f in fs:
                if f['dir'] == 'S>M' and f['len'] > 0: dl[ev].add(f['len'])
        for e in seg:
            for d in e['d']:
                if d['len']:
                    for ev, ls in dl.items():
                        if d['len'] in ls: V[(ev - e['cev']) & 0xffff] += 1
        if not V: return None
        off, votes = V.most_common(1)[0]
    return segs[i], ss[j], off, votes

def frames(sev, ev, d): return [x for x in sev.get(ev, []) if x['dir'] == d]

def q1(paths):
    C = collections.Counter(); W = collections.Counter(); P = collections.Counter()
    for p in paths:
        L = load(p)
        if not L: continue
        seg, sev, off, _ = L
        for e in seg:
            ev = (e['cev'] + off) & 0xffff
            S, Mn = frames(sev, ev, 'S>M'), frames(sev, ev + 1, 'M>S')
            for k, d in enumerate(e['d']):
                if d['len'] == 0: continue
                marked = bool(d['w0e'] & 0x8000); last = k == len(e['d']) - 1
                heard = [x for x in S if x['len'] == d['len'] and x['crc_ok']]
                key = ('marked' if marked else 'UNMARKED', 'heard' if heard else 'not-heard')
                if heard:
                    h = heard[-1]; nx = [x for x in S + Mn + frames(sev, ev, 'M>S') if x['dir'] == 'M>S' and ((x['pc'] - h['pc']) & 0xffff) == 1 and x['crc_ok']]   # the master frame right after ours, same event or the next
                    if nx: key += ('master ' + ('ACKs' if nx[0]['nesn'] != h['sn'] else 'NAKs') + ' it in the next frame' + (' (same event)' if nx[0]['ev_ctr'] == ev else ' (next event)'),)
                C[key] += 1
            # w0f bit 15 at announce (should be clear) and pointer advance
            for d in e['d']: W[('w0f bit15 at announce', bool(d['w0f'] & 0x8000), 'w0e bit15', bool(d['w0e'] & 0x8000))] += 1
            P[('sent_n', e['sent'], 'announced', len(e['d']), 'ptr moved', e['ptr0'] != e['ptr1'])] += 1
        # CS1+0x18 at fire begin vs sniffer state of previous event (last S frame sn, last M frame nesn)
        byc = {e['cev']: e for e in seg}
        for e in seg:
            ev = (e['cev'] + off) & 0xffff; prev = frames(sev, ev - 1, 'S>M'); pm = frames(sev, ev - 1, 'M>S'); cm = frames(sev, ev, 'M>S')
            if prev and pm and cm and all(x['crc_ok'] for x in (prev[-1], pm[-1], cm[0])) and (e['cev'] - 1) in byc:
                P[('cs18=%04x' % e['cs18'], 'prevS.sn=%d' % prev[-1]['sn'], 'prevS.nesn=%d' % prev[-1]['nesn'], 'prevM.sn=%d' % pm[-1]['sn'], 'curM.nesn=%d' % cm[0]['nesn'])] += 1
    for t, c in (('descriptor mark vs ack', C), ('w0 bit 15', W), ('pointer / cs18', P)):
        print('==', t)
        for k, v in sorted(c.items(), key=lambda kv: -kv[1]): print(v, k)

def q2(paths):
    C = collections.Counter(); ex = collections.defaultdict(list)
    for p in paths:
        L = load(p)
        if not L: continue
        seg, sev, off, _ = L; rt = rt_lines(p); byev = collections.defaultdict(list)
        for r in rt: byev[(r['cev'] + off) & 0xffff].append(r)
        for ev, rs in byev.items():
            M = frames(sev, ev, 'M>S')
            if len(M) != len(rs) and len(M) == 0: key0 = 'no sniffer frame'
            for k, r in enumerate(rs):
                len_ = r['hdr'] >> 8
                m = M[k] if len(M) == len(rs) else None
                if m is None: key = (hex(r['own']), 'len0' if len_ == 0 else 'len>0', 'unmatched')
                else: key = (hex(r['own']), 'len0' if len_ == 0 else 'len>0', 'sniff crc ' + ('ok' if m['crc_ok'] else 'BAD'), 'sniff len %s' % ('0' if m['len'] == 0 else '>0'), 'hdr-sn-match' if (r['hdr'] >> 3 & 1) == m['sn'] else 'sn-differs', 'enc' if m['enc'] else 'plain')
                C[key] += 1; ex[key].append('%s:ev%d' % (p.split('/')[-1], ev))
    for k, v in sorted(C.items(), key=lambda kv: -kv[1]): print(v, k, ex[k][:2])

def q3(paths):
    C = collections.Counter(); ex = collections.defaultdict(list)
    for p in paths:
        L = load(p)
        if not L: continue
        seg, sev, off, _ = L
        for ev in sorted(sev):
            S, Mc, Sn = frames(sev, ev, 'S>M'), frames(sev, ev + 1, 'M>S'), frames(sev, ev + 1, 'S>M')
            if not S or not Mc or not Sn or not (S[-1]['crc_ok'] and Mc[0]['crc_ok'] and Sn[0]['crc_ok']): continue
            nak = Mc[0]['nesn'] == S[-1]['sn']
            C[('last S frame ' + ('data' if S[-1]['len'] else 'empty'), 'master 1st ' + ('NAK' if nak else 'ACK'), 'our 1st reply ' + ('data' if Sn[0]['len'] else 'empty'), 'SN ' + ('same' if Sn[0]['sn'] == S[-1]['sn'] else 'new'), 'len same' if Sn[0]['len'] == S[-1]['len'] else 'len differs')] += 1
    for k, v in sorted(C.items(), key=lambda kv: -kv[1]): print(v, k)

{'q1': q1, 'q2': q2, 'q3': q3}[sys.argv[1]](sys.argv[2:])
