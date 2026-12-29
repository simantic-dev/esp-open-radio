#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e257_ccm.py CHIP ROUNDS -- the link encryption of the Bluetooth MAC block against AES-CCM of the Core specification (Vol 6 Part E) in software.
Each round takes a random key, IV, packet counter and direction. tx: CHIP sends a packet with its encryption on, the other board receives it raw, the bytes
must be the software's. rx: the other board sends the software's bytes raw, CHIP must hand back the plain packet; then once with one bit of the
payload wrong and once with a wrong counter, to find the word that says so. pip install cryptography."""
import os, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
from cryptography.hazmat.primitives.ciphers.aead import AESCCM
chip, rounds = sys.argv[1], int(sys.argv[2]); peer = "esp32c5" if chip == "esp32c6" else "esp32c6"
dut, far = Node(chip), Node(peer); le = lambda b: int.from_bytes(b, "little")
def regs(k, iv, ctr, d, on, rx=False):   # key: byte 0 as given to AES is the low byte of +0x700
    c = 0x718 if rx else 0x710
    return tuple((0x700 + 4 * i, le(k[4 * i:4 * i + 4])) for i in range(4)) + ((c, ctr & 0xffffffff), (c + 4, ctr >> 32), (0x720, le(iv[:4])), (0x724, le(iv[4:])), (0x730, d), (0x728, on))
def move(tx, rx, n):   # the bytes of the first packet with a good CRC, and the words that could say how the check went
    rx.f.w(rx.buf + 0x400, 0); tx.send(1000, 500); r, st = b"", {}
    for _ in range(6):
        if rx.rx() == "good": st = {o: rx.f.r(M + o)[0] for o in (*range(0x100, 0x180, 4), *range(0x400, 0x440, 4), 0x864)}; r = rx.read(n); break
    tx.done(); return r, st
ok = [0, 0]; rounds_st = []
for i in range(rounds):
    k, iv, d = os.urandom(16), os.urandom(8), i & 1; ctr = le(os.urandom(5)) >> 1; n = 1 + os.urandom(1)[0] % 27; p = os.urandom(n)
    ct = AESCCM(k, 4).encrypt((ctr | d << 39).to_bytes(5, "little") + iv, p, b"\x02"); air = bytes([2, n + 4]) + ct
    dut.mac(extra=regs(k, iv, ctr, d, 1)); far.mac(); dut.load(bytes([2, n]) + p); r, _ = move(dut, far, n + 6); ok[0] += r == air
    if r != air: print("tx differs", r.hex(), air.hex())
    far.load(air); dut.mac(extra=regs(k, iv, ctr, d, 3, True)); r, good = move(far, dut, n + 2); ok[1] += r == bytes([2, n]) + p
    if r != bytes([2, n]) + p: print("rx differs", r.hex(), (bytes([2, n]) + p).hex())
    bad = bytearray(air); bad[2] ^= 1; far.load(bytes(bad)); dut.mac(extra=regs(k, iv, ctr, d, 3, True)); _, wrong = move(far, dut, n + 2)
    if good and wrong: rounds_st.append({o for o in good if good[o] != wrong[o]})
print(f"{chip}: sent as the specification says {ok[0]} of {rounds}; received and decrypted {ok[1]} of {rounds}; words that differ when the check is wrong, in every round: {[hex(o) for o in sorted(set.intersection(*rounds_st))] if rounds_st else None}")
