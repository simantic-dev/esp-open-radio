#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e259_rest.py slots | level | list | chain [CHIP] -- what is left of the Bluetooth MAC block, on a link between the C5 and the C6; CHIP (default esp32c5) is under test.
  slots  which base word and prefix byte each value of +0x52c sends: the other board listens on every combination
  level  bit fields of the MAC and baseband blocks that follow the sender's level (6 levels, 4 packets each); baseband: offsets and ranks only
  list   the words +0x600.. as a list of device addresses: what changes when the packet's address is entry N, for each value of +0x640
  chain  bits 7:4 of +0x200, one at a time, on a receive and on a send: MAC words that differ from the run without the bit"""
import collections, os, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
mode = sys.argv[1]; chip = sys.argv[2] if len(sys.argv) > 2 else "esp32c5"; dut, far = Node(chip), Node("esp32c5" if chip == "esp32c6" else "esp32c6")
block = lambda base: [x for a in range(0, 0x1000, 0x100) for x in dut.f.r(base + a, 0x40)]
def heard(n=1, tries=8):
    for _ in range(tries):
        if dut.rx() == "good": return True
if mode == "slots":
    B0, B1, P = 0x764129, 0x5a31c6, [0x71, 0x82, 0x93, 0xa4, 0xb5, 0xc6, 0xd7, 0xe8]; dut.load(bytes([2, 4, 1, 2, 3, 4]))
    for n in range(8):
        dut.mac(extra=((0x51c, B0 << 8), (0x520, B1 << 8), (0x524, int.from_bytes(bytes(P[:4]), "little")), (0x528, int.from_bytes(bytes(P[4:]), "little")), (0x52c, n)))
        far.mac(extra=((0x854, 2000),)); hits = []; dut.send(4000, 400)
        for bn, b in (("+0x51c", B0), ("+0x520", B1)):
            for i, p in enumerate(P):
                far.m(0x51c, b << 8); far.m(0x524, p); g = sum(far.rx() == "good" for _ in range(3)); g >= 2 and hits.append(f"{bn} with byte {i & 3} of +0x{0x524 + i // 4 * 4:x}")
        dut.done(); print(f"+0x52c = {n}: {hits}", flush=True)
    for n in range(8):
        far.aa = (B0 if n == 0 else B1) | P[n] << 24; far.mac(); far.load(bytes([2, 4, 1, 2, 3, 4])); far.send(3000, 400)
        dut.mac(extra=((0x51c, B0 << 8), (0x520, B1 << 8), (0x524, int.from_bytes(bytes(P[:4]), "little")), (0x528, int.from_bytes(bytes(P[4:]), "little")), (0x854, 2000), (0x530, 0xff)))
        a = sum(dut.rx() == "good" for _ in range(8)); w = {o: dut.f.r(M + o)[0] for o in (0x404, 0x408)}; dut.m(0x530, 1 << n); b = sum(dut.rx() == "good" for _ in range(8)); dut.m(0x530, 0xff & ~(1 << n)); c = sum(dut.rx() == "good" for _ in range(8))
        far.done(); print(f"peer on address {n}: +0x530 = ff: {a} of 8, only bit {n}: {b}, all but bit {n}: {c}; after ff: " + " ".join(f"+{o:#x}={v:x}" for o, v in w.items()), flush=True)
if mode == "level":
    far.load(bytes([2, 30]) + bytes(range(30))); lv = [6, 7, 8, 9, 0xb, 0xd] if chip == "esp32c5" else [0xa, 0xb, 0xc, 0xd, 0xe, 0xf]; got = {}
    dut.mac(extra=((0x854, 10600), (0x200, int(os.environ.get("CHAIN", "1"), 16))))
    for r in range(4):
        for l in lv:
            far.m(0x50c, l); far.send(300, 1000)
            if heard(): got.setdefault(l, []).append((block(M), block(B)))
            far.done()
    for name, k in (("MAC", 0), ("baseband", 1)):
        for i in range(1024):
            for lo in range(0, 32, 1):
                for w in (8, 7, 6):
                    if lo + w > 32 or lo and all(s[k][i] >> lo - 1 & 1 == s[k][i] >> lo + w - 1 & 1 for v in got.values() for s in v): continue
                    f = [[s[k][i] >> lo & (1 << w) - 1 for s in got[l]] for l in lv if l in got]; f = [[x - (1 << w) if x >> w - 1 else x for x in v] for v in f]; med = [sorted(v)[len(v) // 2] for v in f]
                    if all(b > a for a, b in zip(med, med[1:])) or all(b < a for a, b in zip(med, med[1:])):
                        if all(max(v) - min(v) <= 6 for v in f) and 8 <= abs(med[-1] - med[0]) <= 60: print(f"{name} +{4 * i:#05x}[{lo + w - 1}:{lo}]: medians {med} at levels {[hex(l) for l in lv]}", flush=True); break
if mode == "list":
    A = bytes.fromhex("112233445566"); far.load(bytes([0x42, 10]) + A + b"abcd"); far.send(60000, 1000)
    def run(entry, en, a=A):
        dut.mac(extra=((0x854, 10600), (0x600 + 4 * entry, int.from_bytes(a[:4], "little")), (0x620 + 4 * entry, int.from_bytes(a[4:], "little")), (0x640, en)))
        return block(M) if heard() else None
    own = set(range(0x600 // 4, 0x644 // 4)); X = bytes.fromhex("112233445567")
    for en in (0x0001, 0x0101, 0x0100, 0x0002, 0x0202):
        for entry in (0, 1):
            m = [run(entry, en) for _ in range(3)]; n = [run(entry, en, X) for _ in range(3)]
            print(f"+0x640 = {en:04x}, our address in entry {entry} against one bit off: " + (", ".join(f"+{4 * i:#05x} {m[0][i]:x} / {n[0][i]:x}" for i in range(1024) if i not in own and len({w[i] for w in m}) == len({w[i] for w in n}) == 1 and m[0][i] != n[0][i]) or "no difference" if all(m) and all(n) else "a run heard nothing"), flush=True)
if mode == "chain":
    far.load(bytes([2, 30]) + bytes(range(30))); far.send(60000, 1000)
    def run(bits, tx):
        dut.mac(extra=((0x854, 10600), (0x200, 1 | bits)))
        if tx: dut.tx(); time.sleep(0.01); return block(M)
        return block(M) if heard() else None
    for tx in (0, 1):
        z = [run(0, tx) for _ in range(4)]
        for bit in (4, 5, 6, 7):
            y = [run(1 << bit, tx) for _ in range(4)]
            if not all(y): print(f"{'send' if tx else 'receive'} bit {bit}: a run heard nothing"); continue
            print(f"{'send' if tx else 'receive'} bit {bit}: " + (", ".join(f"+{4 * i:#05x} {sorted({w[i] for w in z})[0]:x} -> {'/'.join(f'{v:x}' for v in sorted({w[i] for w in y}))}" for i in range(1024) if i != 0x80 and len({w[i] for w in z}) == 1 and not {w[i] for w in z} & {w[i] for w in y}) or "no difference"), flush=True)
