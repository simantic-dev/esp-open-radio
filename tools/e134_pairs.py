#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: e134_pairs.py DIR  -- reads DIR/b<N>-c3.log (trace build console), b<N>-sn.jsonl (tools/sniff_follow.py), b<N>-s3.log.
For every connection event whose first PDU was announced but not marked sent and was sent again in the next event (E134), print what the nRF sniffer heard from the slave in both events."""
import json,re,sys,collections
T=sys.argv[1]
for run in range(1,7):
    tr={}
    for l in open(f"{T}/b{run}-c3.log",errors="replace"):
        m=re.search(r"tr P(\d+) (\d+)/(\d+)/(\d+) E(\d)/(\d+) (\w+)>(\w+)/",l)
        if m: tr[int(m.group(1))]=tuple(int(m.group(i)) for i in (2,3,4))+(m.group(7),m.group(8))
    sn=collections.defaultdict(list)
    for l in open(f"{T}/b{run}-sn.jsonl"):
        try: e=json.loads(l)
        except: continue
        if e.get('event')=='data': sn[e['ev_ctr']].append(e)
    s3=open(f"{T}/b{run}-s3.log",errors="replace").read()
    ok="tput-dle: 60 of 60" in s3 and "tput-enc: 60 of 60" in s3
    pairs=[n for n in tr if tr[n][0]>=1 and tr[n][2]==0 and n+1 in tr and tr[n+1][2]>=1]
    print(f"run{run} {'PASS' if ok else 'FAIL'}: trace events {len(tr)}, unmarked-then-resent pairs {len(pairs)}")
    for n in sorted(pairs):
        def fr(ev):
            return [f"{e['dir'][0]}{'D' if e['len']>0 and e['dir']=='S>M' else ''}sn{e['sn']}n{e['nesn']}{'' if e['crc_ok'] else 'x'}L{e['len']}" for e in sn.get(ev,[]) if e['dir']=='S>M' and e['len']>0]
        a,b=fr(n),fr(n+1)
        print(f"   P{n}->{n+1} trace {tr[n][:3]}->{tr[n+1][:3]}  air ev{n}: {a or '-'}  ev{n+1}: {b or '-'}")
