#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E244, ESP32-S3: are the front-end words +0x014..+0x030 and +0x180..+0x1bc read only when something reloads them? Each group is
written with our own value (all zeros), the samples measured, then the DC correction switch found in E244 (+0x104 bit 28) is
turned off and on again and the samples measured again; the group is restored and the switch cycled once more.
usage: e244_table.py PORT      (receive test on the channel of E244_CHAN, as e244_cal.py; old values are restored, not printed)"""
import sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from e244_cal import Rig, fmt, FE

rig = Rig(sys.argv[1]); f = rig.f
def cycle():
    v = f.r(FE + 0x104)[0]; f.w(FE + 0x104, v ^ 1 << 28); m = rig.med(7); f.w(FE + 0x104, v); return m
print("## nothing written:           " + fmt(rig.med(9)), flush=True)
print("## +0x104 bit 28 inverted:    " + fmt(cycle()), flush=True)
print("## bit 28 back:               " + fmt(rig.med(9)), flush=True)
for name, offs in (("+0x014..+0x020", range(0x014, 0x024, 4)), ("+0x024..+0x030", range(0x024, 0x034, 4)), ("+0x180..+0x1bc", range(0x180, 0x1c0, 4))):
    was = {o: f.r(FE + o)[0] for o in offs}
    for val in (0, 0xffffffff):
        for o in offs: f.w(FE + o, val)
        print(f"## {name} = {val:08x}:   " + fmt(rig.med(9)), flush=True)
        print("   with bit 28 inverted:      " + fmt(cycle()), flush=True)
        print("   bit 28 back:               " + fmt(rig.med(9)), flush=True)
    for o in offs: f.w(FE + o, was[o])
    cycle(); print(f"   {name} restored, bit 28 cycled: " + fmt(rig.med(9)), flush=True)
