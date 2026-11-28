# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
import sys, re
# blecent EM map (the simulator, blecent-flash.bin): logical -> RAM
blocks = [(0x0000,0x3fca0e84,0x154),(0x0400,0x3fca0fd8,0x444),(0x0c00,0x3fca141c,0x284),(0x1000,0x3fca16a0,0xcc),
          (0x1400,0x3fca176c,0x504),(0x1c00,0x3fca1c70,0x224),(0x2000,0x3fca1e94,0x304),
          (0x7400,0x3fca2198,0x6c),(0x7800,0x3fca2204,0x114),(0x7c00,0x3fca2318,0x114),(0x8000,0x3fca242c,0x114),
          (0x8400,0x3fca2540,0x114),(0x8800,0x3fca2654,0x114),(0x8c00,0x3fca2768,0x114),(0x9000,0x3fca287c,0x114),
          (0x9400,0x3fca2990,0x114),(0x9800,0x3fca2aa4,0x100)]
tag = sys.argv[2] if len(sys.argv) > 2 else 'cb10'
def em(a):
    for lo, ram, n in blocks:
        if ram <= a < ram + n: return lo + a - ram
    return None
for l in open(sys.argv[1], errors='replace'):
    if l.startswith('[esp32c3-ble]') or l.startswith('[ble-tap]') or l.startswith('[uart'):
        print(l.rstrip()); continue
    m = re.match(r'\[etw:(\w+)\] (\d+) W 0x([0-9A-F]+) w(\d) = 0x([0-9A-F]+)', l)
    if not m or m.group(1) != tag: continue
    t, a, w, v = int(m.group(2)), int(m.group(3),16), int(m.group(4)), int(m.group(5),16)
    if 0x60031000 <= a < 0x60031400:
        print(f"{t} REG +0x{a-0x60031000:03x} = 0x{v:0{w*2}x}")
    else:
        o = em(a)
        print(f"{t} EM  0x{o:04x} w{w} = 0x{v:0{w*2}x}" if o is not None else f"{t} RAM 0x{a:08x} w{w} = 0x{v:0{w*2}x}")
