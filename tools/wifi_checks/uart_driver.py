# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Scripted UART peer for tools/wifi_silicon_checks.py. The runner prepends `CMDS = [...]`; this types one fw/poke command per
reply line, after the banner, and logs each reply as `CHK <command> => <reply>` on stderr."""
class Peer:
    def __init__(self, ctx):
        self.ctx, self.buf, self.i = ctx, b"", -1

    def on_byte(self, b):
        self.buf += bytes([b]) if isinstance(b, int) else bytes(b)
        while b"\n" in self.buf:
            line, self.buf = self.buf.split(b"\n", 1)
            line = line.decode(errors="replace").strip()
            if self.i < 0 and not line.startswith("POKE ready"): continue   # ROM and bootloader output
            if not line or line[:3] in ("I (", "E (", "W ("): continue   # ESP-IDF log lines
            if self.i >= len(CMDS): return
            if self.i >= 0: self.ctx.info(f"CHK {CMDS[self.i]} => {line}")
            self.i += 1
            if self.i < len(CMDS): self.ctx.send((CMDS[self.i] + "\n").encode())
            else: self.ctx.info("CHK done")
