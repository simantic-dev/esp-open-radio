# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""pair.py -- two boards with fw/poke as a link bench: Node(chip) sets up the Bluetooth MAC block of a C5 or C6 from our own writes.
Set C5 and C6 in the environment to the serial ports of the ESP32-C5 and ESP32-C6 boards (or pass port= to Node).
A private access address keeps the room out: only packets of the other board are counted. Imported by the e255+ scripts.
The bench C6 sends at +0x50c = 0xd or less: at 0xf its USB hub drops the port within seconds (seen on channels 0 and 17)."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import fw_poke
M, B = 0x600a1000, 0x600a2000
RSTC = {"esp32c5": 0x600a9c10, "esp32c6": 0x600a9810}
AA, CRCI = 0x71764129, 0x123456          # ours; the Core specification's rules for access addresses hold
PORT_ENV = {"esp32c5": "C5", "esp32c6": "C6"}

def port_for(chip):
    env = PORT_ENV[chip]
    p = os.environ.get(env)
    if not p:
        sys.exit(f"missing {chip} serial port: set the {env} environment variable")
    return p

class _Ports:
    def __getitem__(self, chip): return port_for(chip)
    def get(self, chip, default=None): return os.environ.get(PORT_ENV[chip], default) if chip in PORT_ENV else default
    def __contains__(self, chip): return chip in PORT_ENV

PORT = _Ports()

class Node:
    def __init__(self, chip, aa=AA, crci=CRCI, port=None):
        fw_poke.CHIP = chip; self.chip = chip; self.f = fw_poke.Fw(port or port_for(chip)); self.aa, self.crci = aa, crci   # Fw checks the boot banner
        self.f.cmd("m b"); self.reset(0xc); self.reset(3); self.f.cmd("p b", 20); self.buf = int(self.f.cmd("b").split()[1], 16)
        if chip == "esp32c5": self.f.w(B + 0x82c, 0)
        else:
            self.f.w(B + 8, self.f.r(B + 8)[0] & ~(1 << 19)); self.f.w(B + 0xc, self.f.r(B + 0xc)[0] & ~(0x3f << 24) | 0x3e << 24)
            self.f.w(B + 0x50, self.f.r(B + 0x50)[0] & ~(1 << 9)); self.f.w(B + 0x8c8, 0)
        self.mac()
    def reset(self, bits): a = RSTC[self.chip]; r = self.f.r(a)[0] & ~(0xf << 15); self.f.w(a, r | bits << 15); self.f.w(a, r)
    def m(self, o, v): self.f.w(M + o, v)
    def mac(self, ch=17, extra=()):       # data channel 17 = 2440 MHz, no advertising there
        self.reset(3); self.ch = ch; mhz = (0, 24, 78)[ch - 37] if ch > 36 else 2 + 2 * ch if ch < 11 else 4 + 2 * ch
        for o, v in ((0x844, self.buf & 0xfff00000), (0x830, self.buf & 0xfffff), (0x834, self.buf + 0x400 & 0xfffff), (0x51c, self.aa << 8 & 0xffffffff), (0x524, self.aa >> 24), (0x53c, self.crci),
                     (0x518, 0x020300ff), (0x508, mhz), (0x554, 0x40 | ch), (0x50c, 0xf if self.chip == "esp32c5" else 0xd), (0x530, 1), (0x200, 1), *extra): self.m(o, v)
    def load(self, pdu, at=0):
        pdu += bytes(-len(pdu) % 4)
        for i in range(0, len(pdu), 4): self.f.w(self.buf + at + i, int.from_bytes(pdu[i:i + 4], "little"))
    def read(self, n, at=0x400): return b"".join(x.to_bytes(4, "little") for x in self.f.r(self.buf + at, (n + 3) // 4))[:n]
    def send(self, count, gap_us=1000):   # returns at once; done() waits
        self.f.s.write(f"s {count:x} {M + 0x10:x} 1 14 {M:x} 1 {gap_us:x}\n".encode()); self.t = count * (gap_us + 40) / 1e6
    def done(self): self.f.wait("S", self.t + 4)
    def tx(self): self.m(0x10, 1); [self.m(e, 0) for e in (0x100, 0x104, 0x10c, 0x110)]; self.m(0, 1)
    def rx(self):                         # one receive: "good", "bad" (CRC), or None when nothing came in 100 ms or in the window of +0x854
        for e in (0x130, 0x10c, 0x104, 0x100): self.m(e, 0)
        cyc = int(self.f.cmd(f"u {M + 4:x} 1 {M + 0x10c:x} 1").split()[1]); ok = self.f.r(M + 0x130)[0]; st = self.f.r(M + 0x860)[0]; self.m(0x10, 1)
        return "good" if ok else "bad" if cyc and st != 1 else None
