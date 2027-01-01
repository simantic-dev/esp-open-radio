# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E70: bisect the E57 replay table on silicon with the on-chip 5-event oracle.

Usage: e57_bisect.py <port> <e57_table.h> <state.json> [--probe idx,idx,...]

experiments/e57 arm 23 must be flashed. Each probe writes a skip bitmap to flash at
0x1F0000 with esptool, resets the board over RTS, and reads the
"E57 ORACLE" line. ddmin over row indices: rows that can be skipped together
without the oracle failing are dropped; the survivors are what the core needs
(in this table's order). State is saved after every probe so a run can resume.
"""
import sys, os, re, json, time, struct, zlib, subprocess
PY = os.environ.get('IDF_PYTHON', sys.executable)
if len(sys.argv) > 1 and sys.argv[1] in ('-h', '--help'):
    print(__doc__.strip())
    sys.exit(0)
if len(sys.argv) < 4:
    sys.exit('usage: e57_bisect.py <port> <e57_table.h> <state.json> [--probe idx,idx,... | --rate | --rate-bisect <base_state.json>]')
port, table, state_path = sys.argv[1:4]
ONAIR = os.environ.get('E70_S3')          # E70b: judge by the S3 receiver (experiments/e69 built with E69_FOREVER=1) instead of the chip's own line
ADDR = os.environ.get('OPENBLE_ADDR', '14:63:93:').encode()   # address (or prefix) of the C3 under test as the S3 prints it; default: the Espressif prefix
ARM = 27 if ONAIR else 23
s3 = None
if ONAIR:
    import serial
    s3 = serial.Serial(); s3.port = ONAIR; s3.baudrate = 115200; s3.timeout = 0.2; s3.dtr = False; s3.rts = False; s3.open()
rows = re.findall(r'\{(\d),(\d),0x([0-9a-f]{4,5}),0x([0-9a-f]{8})\}', open(table).read())
N = len(rows)
tmp = os.environ.get('CLAUDE_JOB_DIR', '/tmp') + '/tmp'
os.makedirs(tmp, exist_ok=True)

def probe(skip):
    """skip: set of row indices to skip. Returns (pass, line)."""
    bm = bytearray((N + 7) // 8)
    for i in skip: bm[i >> 3] |= 1 << (i & 7)
    tag = zlib.crc32(bytes(bm)) & 0xffffffff
    blob = b'E57SKIP1' + struct.pack('<II', N, tag) + bytes(bm)
    f = os.path.join(tmp, 'skip.bin'); open(f, 'wb').write(blob)
    m = None; buf = b''
    for attempt in range(3):
        # esptool's watchdog reset boots the app reliably over USB-Serial-JTAG on macOS;
        # an RTS/DTR reset from pyserial lands in ROM download mode now and then.
        r = subprocess.run([PY, '-m', 'esptool', '--chip', 'esp32c3', '--port', port, '--baud', '921600', '--after', 'watchdog_reset', 'write_flash', '0x1F0000', f], capture_output=True, text=True)
        if r.returncode != 0: time.sleep(1); continue
        time.sleep(0.5)
        if ONAIR:
            s3.reset_input_buffer(); t = time.time(); hits = 0; sb = b''
            while time.time() - t < 12:
                sb += s3.read(65536)
                hits = sb.count(ADDR)
            open(os.path.join(tmp, 'probe_last.txt'), 'wb').write(sb)
            probe.last_hits = hits
            return hits >= 3, 'on-air reports in 12 s: %d (tag %08x)' % (hits, tag)
        import serial
        s = serial.Serial(); s.port = port; s.baudrate = 115200; s.timeout = 0.2; s.dtr = False; s.rts = False; s.open()
        t = time.time(); buf = b''
        while time.time() - t < 25:
            buf += s.read(65536)
            m = re.search(rb'E57 ORACLE arm %d tag ([0-9a-f]{8}) .*pass (\d)' % ARM, buf)
            if m: break
        s.close()
        open(os.path.join(tmp, 'probe_last.txt'), 'wb').write(buf)
        if m: break
        if b'waiting for download' in buf and b'app_main' not in buf: continue     # reset went to ROM download mode: try again
        app_boots = buf.count(b'SPI_FAST_FLASH_BOOT')
        if b'Guru Meditation' in buf or app_boots > 1: return False, 'crashed (%d app boots, %d bytes): rows needed' % (app_boots, len(buf))
        return None, 'no oracle line (%d bytes)' % len(buf)
    if not m: return None, 'no oracle line after retries (%d bytes)' % len(buf)
    if int(m.group(1), 16) != tag: return None, 'tag mismatch %s vs %08x' % (m.group(1).decode(), tag)
    return m.group(2) == b'1', m.group(0).decode()

def log(*a):
    print(time.strftime('%H:%M:%S'), *a, flush=True)

if len(sys.argv) > 4 and sys.argv[4] == '--rate':
    # E74: on-air report rate of the kept set plus each dropped group (needs E70_S3)
    st = json.load(open(state_path)); keep = set(st['keep'])
    def grp(i):
        k, w, a, v = rows[i]; a = int(a, 16)
        if k == '1': return 'EM'
        if k == '0': return 'walk +0x0f8' if a == 0xf8 else 'core other'
        ab = 0x60000000 + a * 4
        return 'RF' if 0x6001c000 <= ab < 0x6001d000 else ('BB' if 0x60011000 <= ab < 0x60012000 else ('coex' if 0x60035000 <= ab < 0x60036000 else 'other MMIO'))
    groups = {}
    for i in range(N):
        if i in keep or rows[i][0] == '1': continue
        groups.setdefault(grp(i), []).append(i)
    for label, extra in [('kept set only', [])] + sorted(groups.items()) + [('everything', [i for i in range(N) if rows[i][0] != '1'])]:
        skip = set(i for i in range(N)) - keep - set(extra)
        for rep in range(2):
            ok, line = probe(skip); log('%-14s +%3d rows ->' % (label, len(extra)), line)
    sys.exit(0)
if len(sys.argv) > 4 and sys.argv[4] == '--rate-bisect':
    # E74: which of the 'core other' rows carry the on-air rate (pass = 25+ reports in 12 s) on top of the kept set
    base_state = json.load(open(sys.argv[5])); base = set(base_state['keep'])
    cand = [i for i in range(N) if i not in base and rows[i][0] == '0' and int(rows[i][2], 16) != 0xf8]
    st = json.load(open(state_path)) if os.path.exists(state_path) else {'keep': cand, 'n': 2, 'probes': []}
    keep = st['keep']; n = st['n']
    def rate_probe(sub):
        skip = set(range(N)) - base - set(sub); ok, line = probe(skip)
        st['probes'].append([sorted(sub), probe.last_hits]); json.dump(st, open(state_path, 'w'))
        return probe.last_hits >= 25, line
    while True:
        chunks = [keep[i * len(keep) // n:(i + 1) * len(keep) // n] for i in range(n)]
        reduced = False
        for c in chunks:
            if not c: continue
            cnd = [i for i in keep if i not in set(c)]
            ok, line = rate_probe(cnd); log('rate: keep %d, drop chunk of %d ->' % (len(keep), len(c)), ok, line)
            if ok: keep = cnd; n = max(n - 1, 2); reduced = True; st['keep'] = keep; st['n'] = n; break
        if not reduced:
            if n >= len(keep): break
            n = min(n * 2, len(keep))
    st['keep'] = keep; st['done'] = True; json.dump(st, open(state_path, 'w'))
    log('RATE DONE: %d rows carry the rate' % len(keep))
    for i in keep: print('  row %4d core +0x%s = 0x%s' % (i, rows[i][2], rows[i][3]))
    sys.exit(0)
if len(sys.argv) > 4 and sys.argv[4] == '--probe':
    skip = set(int(x) for x in sys.argv[5].split(',') if x != '')
    ok, line = probe(skip); log('probe skip=%d ->' % len(skip), ok, line); sys.exit(0)

cand0 = [i for i in range(N) if not (ONAIR and rows[i][0] == '1')]     # on-air mode: EM rows are not in play
state = json.load(open(state_path)) if os.path.exists(state_path) else {'keep': cand0, 'n': 2, 'probes': []}
keep = state['keep']; n = state['n']
# certification: empty skip must pass, everything skipped must fail
if not state['probes']:
    ok0, l0 = probe(set(range(N)) - set(cand0)); ok1, l1 = probe(set(range(N)))
    log('certify: skip none ->', ok0, l0); log('certify: skip all ->', ok1, l1)
    state['probes'] += [[[], ok0], [list(range(N)), ok1]]
    if ok0 is not True or ok1 is not False: log('ORACLE NOT CERTIFIED; stopping'); json.dump(state, open(state_path, 'w')); sys.exit(1)
# ddmin: try removing each of n chunks of the current keep set
while True:
    if len(keep) < 2 and n > len(keep): break
    chunks = [keep[i::n] for i in range(n)]
    chunks = [keep[i * len(keep) // n:(i + 1) * len(keep) // n] for i in range(n)]
    reduced = False
    for c in chunks:
        if not c: continue
        cand = [i for i in keep if i not in set(c)]
        skip = set(range(N)) - set(cand)
        ok, line = probe(skip)
        state['probes'].append([sorted(skip), ok]); state['keep'] = keep; state['n'] = n
        json.dump(state, open(state_path, 'w'))
        log('keep %d, drop chunk of %d ->' % (len(keep), len(c)), ok, line)
        if ok is None: continue          # board hiccup: leave the chunk in
        if ok:
            keep = cand; n = max(n - 1, 2); reduced = True; break
    if not reduced:
        if n >= len(keep): break
        n = min(n * 2, len(keep))
state['keep'] = keep; state['n'] = n; state['done'] = True
json.dump(state, open(state_path, 'w'))
log('DONE: %d of %d rows needed' % (len(keep), N))
for i in keep:
    k, w, a, v = rows[i]
    print('  row %4d kind %s w%s addr 0x%s val 0x%s' % (i, k, w, a, v))
