#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Host side of fw/poke: register reads and writes executed by firmware on the chip (issue #52).
usage: fw_poke.py PORT 'r 20104000 8' 'w ADDR VALUE' 'd ADDR N MS' m p ...   (each argument is one command line; see fw/poke/main/main.c)
Host-side command: 'follow BASE N [VALUE]' writes zero to each of the N words at BASE (so that nothing printed is state left by
earlier firmware), then VALUE (default ffffffff) to each word alone and prints the other words of the block that changed."""
import sys, time, serial

class Fw:
    def __init__(self, port, reset=True):
        self.port = port; self.open()
        if reset:
            self.s.dtr = False; self.s.rts = True; time.sleep(0.1); self.s.rts = False
            try: self.wait("POKE ready", 6)
            except (TimeoutError, OSError, serial.SerialException):   # a USB serial/JTAG port goes away over the reset: reopen and ask
                self.open(); self.cmd("b")
    def open(self):
        for _ in range(40):
            try: self.s = serial.Serial(self.port, 115200, timeout=0.2); return
            except (OSError, serial.SerialException): time.sleep(0.25)
        raise TimeoutError(f"{self.port} did not come back")
    def wait(self, token, secs):
        """Read lines until one starts with token; returns it. Other lines (boot log, vendor prints) are kept in self.log."""
        end, self.log = time.time() + secs, []
        while time.time() < end:
            line = self.s.readline().decode(errors="replace").strip()   # returns at the newline, or empty after the port timeout
            if line.startswith(token): return line
            if line: self.log.append(line)
        raise TimeoutError(f"no '{token}' line; last lines: {self.log[-5:]}")
    def cmd(self, line, secs=5):
        self.s.write(line.encode() + b"\n"); return self.wait({"p": "P returned"}.get(line[0], line[0].upper()), secs)
    def r(self, addr, n=1): return [int(x, 16) for x in self.cmd(f"r {addr:x} {n:x}").split()[2:]]
    def w(self, addr, val): return int(self.cmd(f"w {addr:x} {val:x}").split()[2], 16)

if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    f = Fw(sys.argv[1])
    for c in sys.argv[2:]:
        if c.startswith("follow"):
            a = c.split(); base, n = int(a[1], 16), int(a[2], 0); val = a[3] if len(a) > 3 else "ffffffff"
            for i in range(n): f.w(base + 4 * i, 0)
            for i in range(n):
                t = f.cmd(f"t {base + 4 * i:x} {val} {base:x} {n:x} 0").split()[1:]
                if t: print(f"WRITE +{4 * i:#05x} <- {val}: " + "; ".join(f"+{int(t[k], 16) - base:#05x} {t[k + 1]}->{t[k + 2]}" for k in range(0, len(t), 3)), flush=True)
            continue
        try: print(f.cmd(c, 20))
        except TimeoutError as e: print(f"{c}: {e}")
        for l in f.log: print("   | " + l)
