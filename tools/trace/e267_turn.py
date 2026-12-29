#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e267_turn.py PORT SCAN_PYTHON words TABLE | value OFFSET VALUE... -- C6 Bluetooth MAC block: which word sets the time from a
received packet to our answer. Set up as e219_adv.py (scannable advertising, the Mac scanning actively as the peer); firmware
command a reports "turn": the time from the end event of a request to us to the end event of our response, on the chip.
words TABLE: each writable word of the table file (e213_mac_table.py) inverted alone, the set-up words left out; a line for
each word with which the turn or the counts differ from the runs with nothing changed (first and last line).
value OFFSET VALUE...: the word at OFFSET (hex) set to each VALUE; the turn, the counts and what the Mac reports.
No byte of a received packet leaves the chip. Own firmware fw/poke, own writes only."""
import sys, time, subprocess, re
sys.path.insert(0, __file__.rsplit("/", 2)[0])   # tools/, for fw_poke
from fw_poke import Fw, RST_CONF
exec(open(__file__.rsplit("/", 1)[0] + "/e219_adv.py").read().split("SCAN = ", 1)[1].split("M, RST", 1)[0].join(("SCAN = ", "")))   # the Mac's scanner of e219

M, RST, ADVA = 0x600a1000, RST_CONF, bytes.fromhex("21e2c6eeffc0")
SETUP = {0x844: None, 0x834: None, 0x51c: 0x89bed600, 0x524: 0x8e, 0x518: 0x020300ff, 0x50c: 0xf, 0x530: 1}
def load(base, pdu):
    for i in range(0, len(pdu), 4): f.w(base + i, int.from_bytes(pdu[i:i + 4].ljust(4, b"\0"), "little"))
def boot():
    global f, rst, buf
    f = Fw(sys.argv[1]); f.cmd("m b"); rst = f.r(RST)[0]; f.w(RST, rst | 3 << 17); f.w(RST, rst)
    f.cmd("p b", 20); f.cmd("e", 20); buf = int(f.cmd("b").split()[1], 16)
    SETUP[0x844], SETUP[0x834] = buf & 0xfff00000, (buf + 0x400) & 0xfffff
    load(buf, bytes([0x46, 12]) + ADVA + bytes.fromhex("0509") + b"E267")
boot()
def run(changes, count, byte=0x21, mac=False):
    load(buf + 0x100, bytes([0x44, 11]) + ADVA + bytes.fromhex("04ffffff") + bytes([byte]))
    f.w(RST, rst | 3 << 15); f.w(RST, rst)
    for o, v in list(SETUP.items()) + changes: f.w(M + o, v)
    p = subprocess.Popen([sys.argv[2], "-c", SCAN.replace("E219", "E267"), str(count * 0.035 + 3)]) if mac else None
    if mac: time.sleep(1.5)
    try: line = f.cmd(f"a {count:x} 14", count * 0.035 + 10)
    except (TimeoutError, OSError) as e: line = f"no answer ({type(e).__name__}: {e}); board reset and set up again"; boot()
    if p: p.wait()
    return line
def key(line): m = re.search(r"requests (\d+) responses (\d+).*turn (\d+)\.\.(\d+)", line); return m and tuple(int(x) for x in m.groups())
if sys.argv[3] == "words":
    table = [(int(m[1], 16), int(m[2], 16), int(m[3], 16)) for m in re.finditer(r"MACW \+(0x[0-9a-f]+) ([0-9a-f]{8}) writable ([0-9a-f]{8})", open(sys.argv[4]).read())]
    base = run([], 40); print("nothing changed:", base, flush=True); b = key(base)
    for o, d, mask in table:
        if o in SETUP or not mask: continue
        line = run([(o, d ^ mask)], 40); k = key(line)
        if not k or not k[0] or k[0] != k[1] or abs(k[2] - b[2]) > 3 or abs(k[3] - b[3]) > 3: print(f"+{o:#05x} <- {d ^ mask:08x}: {line}", flush=True)
    print("nothing changed:", run([], 40))
else:
    o = int(sys.argv[4], 16)
    for i, v in enumerate(sys.argv[5:]): print(f"+{o:#05x} = {v}, response byte {0x30 + i:x}: {run([(o, int(v, 16))], 100, 0x30 + i, True)}", flush=True)
f.w(RST, rst | 3 << 15); f.w(RST, rst); print("DONE")
