#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e257_mic.py CHIP ROUNDS -- which word of the Bluetooth MAC block says that a decrypted packet's integrity check failed. Random key, IV and counter each
round; the other board sends the right packet, the packet with a payload bit wrong, and with a check bit wrong (the radio CRC is good in all three). After
each, every word of the block is read; printed: the words that split the right packets from the wrong ones in all rounds."""
import os, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
from cryptography.hazmat.primitives.ciphers.aead import AESCCM
chip, rounds = sys.argv[1], int(sys.argv[2]); dut, far = Node(chip), Node("esp32c5" if chip == "esp32c6" else "esp32c6"); le = lambda b: int.from_bytes(b, "little")
good, bad = [], []
def snap(air, k, iv, ctr):
    far.load(air); dut.mac(extra=tuple((0x700 + 4 * i, le(k[4 * i:4 * i + 4])) for i in range(4)) + ((0x718, ctr), (0x71c, 0), (0x720, le(iv[:4])), (0x724, le(iv[4:])), (0x730, 0), (0x728, 3)))
    far.send(500, 500)
    for _ in range(6):
        if dut.rx() == "good": w = [x for a in range(0, 0x1000, 0x100) for x in dut.f.r(M + a, 0x40)]; far.done(); return w
    far.done()
for _ in range(rounds):
    k, iv, ctr, p = os.urandom(16), os.urandom(8), le(os.urandom(4)), os.urandom(12); a = bytes([2, 16]) + AESCCM(k, 4).encrypt(ctr.to_bytes(5, "little") + iv, p, b"\x02")
    w = snap(a, k, iv, ctr); w and good.append(w)
    for at in (3, 17): x = bytearray(a); x[at] ^= 4; w = snap(bytes(x), k, iv, ctr); w and bad.append(w)
print(f"{chip}: {len(good)} right, {len(bad)} wrong")
for i in range(1024):
    g, b = {w[i] for w in good}, {w[i] for w in bad}
    for bit in range(32):
        gb, bb = {v >> bit & 1 for v in g}, {v >> bit & 1 for v in b}
        if len(gb) == len(bb) == 1 and gb != bb: print(f"  +{4 * i:#05x}[{bit}]: {gb.pop()} when right, {bb.pop()} when wrong")
