# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""E56 differential: diff each variant's pre-START EM/register state against v0.

EM addresses are resolved to EM OFFSETS through the mapping table the firmware
itself programs (regs 0x204..0x2c0, 0x2e0..0x2fc; EM = (reg>>18)<<2,
RAM = ((reg&0x3ffff)<<2)|0x3fc00000), so results are in the core's address
space, not the heap's. Input: e55_v<n>_p2_log.txt from e55_run.py.
Usage: e56_diff.py summary | dump | diff
"""
import re, sys, os
T = os.environ.get("E55_DIR", "/tmp")
NAMES = {1: 'random addr', 2: 'adv data bytes', 3: 'adv data -3 len',
         4: 'interval 200ms', 5: 'chmap 37 only', 6: 'ADV_NONCONN_IND'}

def mapping(path):
    m = {}
    for l in open(path):
        r = re.search(r'W 0x(2[0-9A-F]{2}) = 0x([0-9A-F]{8})', l)
        if not r: continue
        reg = int(r.group(1), 16); v = int(r.group(2), 16)
        if ((0x204 <= reg <= 0x2c0) or (0x2e0 <= reg <= 0x2fc)) and (v & 0x3ffff):
            m[((v & 0x3ffff) << 2) | 0x3fc00000] = (v >> 18) << 2
    return m

def to_em(m, ram):
    # Blocks are contiguous in RAM and variable-sized (the firmware packs
    # them): the owning block is the one with the greatest base <= ram.
    below = [b for b in m if b <= ram]
    if not below: return None
    base = max(below)
    return m[base] + (ram - base) if ram - base < 0x1000 else None

def parse(v):
    path = f"{T}/e55_v{v}_p2_log.txt"; m = mapping(path); ev = []
    for l in open(path):
        r = re.match(r'\[uart\] (\d+) E55 PHASE (\w+)', l)
        if r: ev.append((int(r.group(1)), 'phase', r.group(2), 0)); continue
        r = re.match(r'\[acc\] (\d+) ([RW]) 0x([0-9A-F]+) = 0x([0-9A-F]+)', l)
        if r: ev.append((int(r.group(1)), 'reg' + r.group(2), int(r.group(3), 16), int(r.group(4), 16))); continue
        r = re.match(r'\[etw\] (\d+) W 0x([0-9A-F]+) w(\d) = 0x([0-9A-F]+)', l)
        if r:
            em = to_em(m, int(r.group(2), 16))
            if em is not None:
                ev.append((int(r.group(1)), 'em', em, (int(r.group(4), 16), int(r.group(3)))))
    ev.sort(key=lambda e: e[0])
    out = []; phase = "PRE"
    for t, k, a, val in ev:
        if k == 'phase': phase = a; continue
        out.append((t, phase, k, a, val))
        if k == 'regW' and a == 0x100 and val & 0x80000000: break   # first START
    return out

def config(evs):
    em = {}; regs = {}
    for t, ph, k, a, val in evs:
        if k == 'em':
            v, w = val
            for i in range(w): em[a + i] = (v >> (8 * i)) & 0xff
        elif k == 'regW': regs.setdefault(a, []).append(val)
    return em, regs

def ranges(offs):
    rng = []
    for a in sorted(offs):
        if rng and a <= rng[-1][1] + 2: rng[-1][1] = a
        else: rng.append([a, a])
    return ' '.join(f'{lo:04x}-{hi:04x}' for lo, hi in rng)

base = parse(0); em0, r0 = config(base)
mode = sys.argv[1] if len(sys.argv) > 1 else 'diff'
if mode == 'summary':
    for p in ['CTRL_INIT', 'CTRL_ENABLE', 'HCI_RESET', 'SET_ADV_PARAMS', 'SET_ADV_DATA', 'ADV_ENABLE']:
        seen = []
        for t, pp, k, a, val in base:
            if pp == p and k == 'regW' and a not in seen: seen.append(a)
        emo = {a for t, pp, k, a, val in base if pp == p and k == 'em'}
        print(f"{p}: {len(seen)} regs written: " + ' '.join(f'{a:03x}' for a in seen))
        print(f"   EM: {len(emo)} bytes in {ranges(emo)}")
elif mode == 'sequence':
    # Ordered register writes up to the first START, EM bursts collapsed to
    # one line naming the EM range touched. This is the vendor's bringup.
    burst = None
    def flush():
        global burst
        if burst: print(f"{burst[0]:15s} {burst[1]:8d}   EM {burst[2]:04x}..{burst[3]:04x} ({burst[4]} stores)"); burst = None
    for t, ph, k, a, val in base:
        if k == 'em':
            if burst and burst[0] == ph: burst[2] = min(burst[2], a); burst[3] = max(burst[3], a + val[1]); burst[4] += 1
            else: flush(); burst = [ph, t, a, a + val[1], 1]
        elif k == 'regW':
            flush(); print(f"{ph:15s} {t:8d} W 0x{a:03x} = 0x{val:08x}")
    flush()
elif mode == 'dump':
    def dump(lo, hi, name):
        print(f"--- {name}: EM 0x{lo:04x}..0x{hi:04x}, state at first START, v0 ---")
        for a in range(lo, hi, 16):
            print(f"  {a:04x}: " + ' '.join('--' if em0.get(x) is None else f'{em0[x]:02x}' for x in range(a, min(a + 16, hi))))
    dump(0x0000, 0x0020, "exchange table entries 0-1")
    dump(0x0400, 0x0440, "control structure (entry bytes 8-9 = 0x0200 halfwords)")
    dump(0x1400, 0x1418, "tx descriptor")
    dump(0x2400, 0x2420, "adv data buffer (descriptor data pointer 0x2400)")
elif mode == 'diff':
    for v in sorted(NAMES):
        ev = parse(v); em, r = config(ev)
        d = [(a, em0.get(a), em.get(a)) for a in sorted(set(em0) | set(em)) if em0.get(a) != em.get(a)]
        print(f"\n=== v{v} ({NAMES[v]}) vs v0: {len(d)} EM bytes differ ===")
        runs = []
        for a, x, y in d:
            if runs and a == runs[-1][-1][0] + 1: runs[-1].append((a, x, y))
            else: runs.append([(a, x, y)])
        for run in runs:
            f = lambda q: '--' if q is None else f'{q:02x}'
            print(f"  EM 0x{run[0][0]:04x}: v0 [{' '.join(f(x) for a, x, y in run)}]  v{v} [{' '.join(f(y) for a, x, y in run)}]")
        rd = [(a, r0.get(a), r.get(a)) for a in sorted(set(r0) | set(r)) if r0.get(a) != r.get(a)]
        for a, x, y in rd[:8]:
            print(f"  reg 0x{a:03x}: v0 {['%08x' % q for q in (x or [])][:5]}  v{v} {['%08x' % q for q in (y or [])][:5]}")
