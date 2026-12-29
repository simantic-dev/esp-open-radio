#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Poke the ESP32-C3's radio registers from the host, chip in download mode, no firmware (issue #52).
Everything goes through esptool's read_reg / write_reg, so each line printed is one question to the silicon and its answer.
usage: phy_poke.py PORT COMMAND...   (commands are defined at the bottom; run with no command to list them)
Analog-I2C transaction (E75, and ANA_CONFIG_REG of the public regi2c_ctrl.h): clear the block's bit in 0x6000e044, write
block | reg << 8 | data << 16 | flags to 0x6000e004, wait for bit 25 to clear, the byte read is in [23:16]."""
import sys, esptool

RTC_OPTIONS0, RTC_ANA_CONF = 0x60008000, 0x60008034
ANA_CONFIG, ANA_CONFIG2, I2C_CMD = 0x6000e044, 0x6000e048, 0x6000e004
PU = {"pll": 1 << 31, "ckgen": 1 << 30, "rfrx": 1 << 28, "txrf": 1 << 27}   # RTC_CNTL_*_I2C_PU / RFRX_PBUS_PU

SEL = {0x61: 8, 0x62: 11, 0x63: 9, 0x64: 8, 0x65: 16, 0x66: 17, 0x67: 10, 0x69: 8, 0x6a: 13, 0x6b: 12, 0x6d: 14}   # MEASURED by `scan` (E178)

MODEM_SEL = {0x61: 8, 0x62: 5, 0x63: 4, 0x66: 7, 0x67: 2, 0x69: 9, 0x6a: 6, 0x6b: 3, 0x6d: 10, 0x6e: 11}   # C6, C5, S31 (E180, E182, E183)
# Per chip: the analog-I2C master. C3: E75 and E178. C6: the published esp_rom_hp_regi2c_esp32c6.c (ANA_CONF1 written whole with one
# bit clear, I2C0_CTRL / I2C1_CTRL, master clock enable in MODEM_LPCON_CLK_CONF bit 2; MODEM_LPCON_I2C_MST_CLK_CONF bit 0, as the published
# bootloader sets it: without it the first transaction never ends on about half of the connections, E243).
PROFILE = {
    "ESP32-C3": dict(conf=0x6000e044, keep=True, ones=0x3ff << 8, cmd=0x6000e004, sels=range(8, 18), rd=0x04000000, clk=()),
    "ESP32-S3": dict(conf=0x6000e044, keep=True, ones=0x7ff << 8, cmd=0x6000e004, sels=range(8, 19), rd=0x04000000, clk=(), sel={0x69: 18}),   # published words are the C3's, plus select bit 18
    "ESP32-C6": dict(conf=0x600af81c, keep=False, ones=0x00ffffff, cmd=0x600af800, sels=range(0, 24), rd=0, master=1, clk=((0x600af018, 1 << 2), (0x600af01c, 1 << 2), (0x600af010, 1)),   # clock enable and force-on (the master reads zero without the second)
                     pwc=0x600b0154, pu={"pll": 1 << 31, "ckgen": 1 << 30, "rfrx": 1 << 29, "txrf": 1 << 28, "perif": 1 << 27}, sel=MODEM_SEL,
                     btclk=((0x600a9818, 3 << 17),), window=(0x600a0000, 0x600b0000)),   # MODEM_SYSCON_CLK_CONF1_FORCE_ON: CLK_BT_APB_FO, CLK_BT_FO
    # C5: the same modem-side master as the C6 (DR_REG_I2C_ANA_MST_BASE; the published LP_I2C_ANA_MST at 0x600b2400 reaches only the
    # five always-on blocks). Power bits: the published PMU_RF_PWC.
    "ESP32-C5": dict(conf=0x600af81c, keep=False, ones=0x00ffffff, cmd=0x600af800, sels=range(0, 24), rd=0, master=1, clk=((0x600af018, 1 << 2), (0x600af01c, 1 << 2)),
                     pwc=0x600b0158, pu={"pll": 1 << 31, "ckgen": 1 << 30, "rfrx": 1 << 29, "txrf": 1 << 28, "perif": 1 << 27, "rx5g": 1 << 25, "tc5g": 1 << 24, "ckgen5g": 1 << 23}, sel=MODEM_SEL,
                     btclk=((0x600a9c08, 7 << 5),), window=(0x600a0000, 0x600b0000)),   # MODEM_SYSCON_CLK_CONF_FORCE_ON: CLK_BTBB_FO, CLK_BTMAC_FO, CLK_BT_APB_FO
    # S31: the same modem-side master at MODEM_LPCON + 0x800. Power: PMU_RF_PWC XPD_RF_CIRCUIT [31:16], bits not named in the headers.
    "ESP32-S31": dict(conf=0x2010f81c, keep=False, ones=0x00ffffff, cmd=0x2010f800, sels=range(0, 24), rd=0, master=1, clk=((0x2010f018, 1 << 2), (0x2010f01c, 1 << 2)),
                      pwc=0x20704184, pu={f"b{n}": 1 << n for n in range(16, 32)}, sel={**MODEM_SEL, 0x6d: 15},
                      btclk=((0x20109c08, 7 << 5),), window=(0x20100000, 0x20110000)),   # the same three bits as the C5; CLK_BT_APB_FO alone is enough (E188)
}

class Chip:
    def __init__(self, port):
        self.port = port; self.esp = esptool.get_default_connected_device([port], port=port, connect_attempts=3, initial_baud=115200, chip="auto")
        self.p = PROFILE[self.esp.CHIP_NAME]; self.master = self.p.get("master", 0); SEL.update(self.p.get("sel", {}))
        print(f"chip {self.esp.CHIP_NAME}", flush=True)
        for a, b in self.p["clk"]: self.w(a, self.r(a) | b)
    def r(self, a): return self.esp.read_reg(a)
    def w(self, a, v): self.esp.write_reg(a, v & 0xffffffff)
    def ana(self, block, reg, sel, data=None, flags=None):
        """One analog-I2C transaction with select bit `sel` cleared (C6: through I2C0_CTRL or I2C1_CTRL, self.master); returns the command register after it finished."""
        p = self.p; cmd = p["cmd"] + 4 * self.master
        self.w(p["conf"], ((self.r(p["conf"]) if p["keep"] else 0) | p["ones"]) & ~(1 << sel))
        if flags is None: flags = p["rd"] if data is None else 0x01000000
        self.w(cmd, block | reg << 8 | (data or 0) << 16 | flags)
        for _ in range(20):
            v = self.r(cmd)
            if not v & 1 << 25: return v
        return None
    def rd(self, block, reg, sel):
        v = self.ana(block, reg, sel); return None if v is None else v >> 16 & 0xff

def cmd_state(c, a):
    for n, x in (("RTC_OPTIONS0", RTC_OPTIONS0), ("RTC_ANA_CONF", RTC_ANA_CONF), ("I2C_MST_ANA_CONF0", 0x6000e040), ("ANA_CONFIG", ANA_CONFIG),
                 ("ANA_CONFIG2", ANA_CONFIG2), ("I2C_CMD", I2C_CMD), ("DIG_PWC", 0x60008088), ("DIG_ISO", 0x6000808c)):
        print(f"{n:18s} {x:08x} = {c.r(x):08x}")

def cmd_findsel(c, a):
    """findsel BLOCK [REG...]: which select bit of ANA_CONFIG (8..17) makes BLOCK answer? Prints the bytes read under each."""
    block = int(a[0], 16); regs = [int(x) for x in a[1:]] or [0, 1, 2, 3]
    for sel in c.p["sels"]:
        print(f"block {block:02x} sel {sel:2d}: " + " ".join("--" if (b := c.rd(block, r, sel)) is None else f"{b:02x}" for r in regs))

def cmd_scan(c, a):
    """scan: every block id 0x60..0x6f under every select bit 8..17; prints the pairs that answer, with registers 0..31."""
    if a: c.master = int(a[0])   # scan 1: the second master (C6: I2C1_CTRL)
    for block in range(0x60, 0x70):
        for sel in c.p["sels"]:
            first = [c.rd(block, r, sel) for r in range(4)]
            if all(b in (None, 0xff) for b in first) or all(b in (None, 0x00) for b in first): continue
            row = first + [c.rd(block, r, sel) for r in range(4, 32)]
            print(f"block {block:02x} sel {sel:2d}: " + " ".join("--" if b is None else f"{b:02x}" for b in row), flush=True)

def cmd_pu(c, a):
    """pu NAME... | pu none: set exactly these RTC_CNTL_ANA_CONF power bits (pll ckgen rfrx txrf), leave the other bits as they are."""
    reg, pu = c.p.get("pwc", RTC_ANA_CONF), c.p.get("pu", PU)   # C5, C6: PMU_RF_PWC
    v = c.r(reg) & ~sum(pu.values())
    for n in a:
        if n != "none": v |= pu[n]
    c.w(reg, v); print(f"power word {reg:08x} = {c.r(reg):08x}")

def row(c, block, n=16): return " ".join("--" if (b := c.rd(block, r, SEL[block])) is None else f"{b:02x}" for r in range(n))

def cmd_dump(c, a):
    """dump BLOCK...: registers 0..15 of each block."""
    for x in a: print(f"block {int(x, 16):02x}: {row(c, int(x, 16))}")

def cmd_wr(c, a):
    """wr BLOCK REG VALUE: write one analog register, then print the block."""
    block, reg, val = int(a[0], 16), int(a[1]), int(a[2], 16)
    c.ana(block, reg, SEL[block], data=val); print(f"wrote {block:02x}.{reg} = {val:02x}; block {block:02x}: {row(c, block)}")

def cmd_rwmask(c, a):
    """rwmask BLOCK REG...: write ff then 00 to each register, read back, restore. Prints which bits stick and any other
    register of the block that changed while doing it."""
    block = int(a[0], 16); sel = SEL[block]
    for reg in (int(x) for x in a[1:]):
        before = [c.rd(block, r, sel) for r in range(16)]
        c.ana(block, reg, sel, data=0xff); hi = [c.rd(block, r, sel) for r in range(16)]
        c.ana(block, reg, sel, data=0x00); lo = [c.rd(block, r, sel) for r in range(16)]
        c.ana(block, reg, sel, data=before[reg]); after = [c.rd(block, r, sel) for r in range(16)]
        side = [f"{r}:{before[r]:02x}>{hi[r]:02x}>{lo[r]:02x}>{after[r]:02x}" for r in range(16) if r != reg and len({before[r], hi[r], lo[r], after[r]}) > 1]
        print(f"{block:02x}.{reg:<2d} was {before[reg]:02x}  ff->{hi[reg]:02x}  00->{lo[reg]:02x}  writable mask {hi[reg] ^ lo[reg]:02x}  restored {after[reg]:02x}  side effects: {' '.join(side) or 'none'}", flush=True)

def cmd_mmio(c, a):
    """mmio HEADER [TAG]: read every address listed in a C header (experiments/phytrace/main/phy_addrs.h) and print `MMIO TAG addr value`."""
    import re
    tag = a[1] if len(a) > 1 else "-"
    for x in re.findall(r"0x([0-9a-f]{8})u", open(a[0]).read()):
        try: print(f"MMIO {tag} {x} {c.r(int(x, 16)):08x}", flush=True)
        except Exception as e: print(f"MMIO {tag} {x} FAILED {type(e).__name__}", flush=True); raise

def cmd_bits(c, a):
    """bits ADDR MASK PROBE...: set each bit of MASK alone on top of the word's current value, read the probe addresses, restore."""
    addr, mask, probes = int(a[0], 16), int(a[1], 16), [int(x, 16) for x in a[2:]]
    was = c.r(addr); print(f"{addr:08x} = {was:08x}; none set:  " + " ".join(f"{c.r(p):08x}" for p in probes), flush=True)
    for b in range(32):
        if not mask >> b & 1: continue
        c.w(addr, was | 1 << b); print(f"  + bit {b:2d}: " + " ".join(f"{c.r(p):08x}" for p in probes), flush=True); c.w(addr, was)
    c.w(addr, was | mask); print(f"  + all:    " + " ".join(f"{c.r(p):08x}" for p in probes)); c.w(addr, was)

def cmd_r(c, a):
    """r ADDR...: read words."""
    print(" ".join(f"{int(x, 16):08x}={c.r(int(x, 16)):08x}" for x in a), flush=True)

def cmd_w(c, a):
    """w ADDR VALUE [MASK]: write a word (only the MASK bits if given), print it read back."""
    addr, val = int(a[0], 16), int(a[1], 16); mask = int(a[2], 16) if len(a) > 2 else 0xffffffff
    c.w(addr, (c.r(addr) & ~mask) | (val & mask)); print(f"{addr:08x} <- {val:08x}/{mask:08x}; reads {c.r(addr):08x}", flush=True)

def cmd_page(c, a):
    """page BASE [NWORDS]: read a run of words (default one 4 KB page); prints the non-zero ones and how the page repeats."""
    base = int(a[0], 16); n = int(a[1], 0) if len(a) > 1 else 1024
    v = [c.r(base + 4 * i) for i in range(n)]
    nz = [(i, x) for i, x in enumerate(v) if x]
    rep = next((p for p in (16, 32, 64, 128, 256, 512) if p < n and v[:n - p] == v[p:]), None)
    print(f"PAGE {base:08x} {n} words, {len(nz)} non-zero, last non-zero +{4 * nz[-1][0] if nz else 0:#x}, repeats every {rep and hex(rep * 4)}", flush=True)
    for i, x in nz:
        if rep is None or i < rep: print(f"PAGEW {base + 4 * i:08x} {x:08x}")

def cmd_anafull(c, a):
    """anafull BLOCK...: registers 0..255 of each block; prints the first 32 and the period at which they repeat."""
    for x in a:
        b = int(x, 16); v = [c.rd(b, r, SEL[b]) for r in range(256)]
        rep = next((p for p in (8, 16, 32, 64, 128) if v[:256 - p] == v[p:]), None)
        print(f"ANAFULL {b:02x} repeats every {rep}: " + " ".join(f"{y:02x}" for y in v[:32]), flush=True)

def cmd_probe(c, a):
    """probe BLOCK...: registers 0..7 of each block under every select bit, raw, so a block that reads all zero can be told from no answer (ff)."""
    for x in a:
        b = int(x, 16)
        print(f"PROBE {b:02x}: " + "  ".join(f"{sel}:" + "".join("--" if (y := c.rd(b, r, sel)) is None else f"{y:02x}" for r in range(8)) for sel in c.p["sels"]), flush=True)

def cmd_effects(c, a):
    """effects W BLOCK:LO-HI... O BLOCK:LO-HI... M BASE:LO-HI...: cause and effect. Invert each W register, then each of its bits alone,
    and print the observers (O analog registers, M memory-mapped words by index) that read differently while it is changed and the
    same before and after. The per-bit pass reads three times each way, so a status register that moves by itself is not reported."""
    kind, W, O = None, [], []
    for x in a:
        if x in ("W", "O", "M"): kind = x; continue
        b, _, r = x.partition(":"); lo, _, hi = r.partition("-"); b, lo = int(b, 16), int(lo); hi = int(hi or lo)
        for i in range(lo, hi + 1): (W if kind == "W" else O).append((b, i) if kind != "M" else (b + 4 * i, None))
    snap = lambda obs: [c.r(b) if r is None else c.rd(b, r, SEL[b]) for b, r in obs]
    name = lambda o: f"{o[0]:08x}" if o[1] is None else f"{o[0]:02x}.{o[1]}"
    def trial(b, r, val, was, obs, n):
        before = [snap(obs) for _ in range(n)]; c.ana(b, r, SEL[b], data=val)
        during = [snap(obs) for _ in range(n)]; c.ana(b, r, SEL[b], data=was); after = [snap(obs) for _ in range(n)]
        out = []
        for i, o in enumerate(obs):
            rest, moved = {x[i] for x in before + after}, {x[i] for x in during}
            if o != (b, r) and not rest & moved: out.append((o, "/".join(f"{x:02x}" for x in sorted(rest)) + ">" + "/".join(f"{x:02x}" for x in sorted(moved))))
        return out
    for b, r in W:
        was = c.rd(b, r, SEL[b]); hits = trial(b, r, was ^ 0xff, was, O, 1)
        print(f"REG {b:02x}.{r} was {was:02x} inverted: " + (" ".join(f"{name(o)}:{d}" for o, d in hits) or "none"), flush=True)
        for k in range(8) if hits else ():
            h = trial(b, r, was ^ 1 << k, was, [o for o, _ in hits], 3)
            if h: print(f"BIT {b:02x}.{r}[{k}] {was >> k & 1}->{~was >> k & 1}: " + " ".join(f"{name(o)}:{d}" for o, d in h), flush=True)

def cmd_masks(c, a):
    """masks BASE [NWORDS]: memory-mapped words. Read each twice (LIVE = it changed by itself), then write all ones, all zeros and the
    old value back; prints the words that hold or accept anything, and any word that ended up different from where it started."""
    base = int(a[0], 16); n = int(a[1], 0) if len(a) > 1 else 256
    a1 = [c.r(base + 4 * i) for i in range(n)]; a2 = [c.r(base + 4 * i) for i in range(n)]
    for i in range(n):
        if a1[i] != a2[i]: print(f"LIVE {base + 4 * i:08x} {a1[i]:08x} -> {a2[i]:08x}")
    for i in range(n):
        x = base + 4 * i; was = c.r(x); c.w(x, 0xffffffff); hi = c.r(x); c.w(x, 0); lo = c.r(x); c.w(x, was)
        if hi or lo or was: print(f"MASK {x:08x} was {was:08x} ff->{hi:08x} 00->{lo:08x} writable {hi ^ lo:08x} restored {c.r(x):08x}", flush=True)
    for i, y in enumerate(c.r(base + 4 * i) for i in range(n)):
        if y != a1[i]: print(f"CHANGED {base + 4 * i:08x} {a1[i]:08x} -> {y:08x}")

def cmd_sweep(c, a):
    """sweep BLOCK REG LO-HI[/STEP] OR OBS...: write each value of the range (hex), OR'd with OR, to one analog register and print
    the observers (BLOCK.REG, hex block) read three times after each; the register is restored at the end."""
    b, r = int(a[0], 16), int(a[1]); rng, _, step = a[2].partition("/"); lo, hi = (int(x, 16) for x in rng.split("-")); orv = int(a[3], 16)
    obs = [(int(x.split(".")[0], 16), int(x.split(".")[1])) for x in a[4:]]; was = c.rd(b, r, SEL[b])
    print(f"SWEEP {b:02x}.{r} (was {was:02x}) observers " + " ".join(f"{ob:02x}.{orr}" for ob, orr in obs), flush=True)
    for v in range(lo, hi + 1, int(step or "1", 16)):
        c.ana(b, r, SEL[b], data=v | orv)
        print(f"  {v | orv:02x}: " + "  ".join("/".join(f"{c.rd(ob, orr, SEL[ob]):02x}" for _ in range(3)) for ob, orr in obs), flush=True)
    c.ana(b, r, SEL[b], data=was)

def cmd_follow(c, a):
    """follow BASE WLO-WHI OLO-OHI [VALUE]: which words follow which. Offsets in hex. Writes zero to every W word first (so nothing
    printed is state left by earlier firmware), then VALUE (default all ones) to each W word alone, and prints the O words that
    read differently from just before; the W word is written zero again afterwards and O is re-read as the new baseline."""
    base = int(a[0], 16); (wl, wh), (ol, oh) = ([int(x, 16) for x in r.split("-")] for r in a[1:3]); val = int(a[3], 16) if len(a) > 3 else 0xffffffff
    W, O = range(wl, wh + 1, 4), range(ol, oh + 1, 4)
    for o in W: c.w(base + o, 0)
    snap = lambda: {o: c.r(base + o) for o in O}
    was = snap(); print("BASELINE " + (" ".join(f"+{o:#05x}={v:08x}" for o, v in was.items() if v) or "all zero"), flush=True)
    for o in W:
        c.w(base + o, val); now = snap(); c.w(base + o, 0)
        d = [f"+{k:#05x} {was[k]:08x}->{now[k]:08x}" for k in O if k != o and now[k] != was[k]]
        if d: print(f"WRITE +{o:#05x} <- {val:08x}: " + "; ".join(d), flush=True)
        was = snap() if d else was

def cmd_btclk(c, a):
    """btclk: set the chip's published Bluetooth clock force-on bits (C6, C5, S31), print the words read back."""
    for addr, bits in c.p["btclk"]: c.w(addr, c.r(addr) | bits); print(f"btclk {addr:08x} = {c.r(addr):08x}", flush=True)

def cmd_window(c, a):
    """window [btclk] [BASE END]: the modem window one 1 KB block at a time: words +0, +4, +8 and +0x3fc of each. A read of a
    clock-gated block stops the loader answering (E184), so after a failure the tool reconnects and goes on. With `btclk` the
    Bluetooth clock bits are set first and again after every reconnect."""
    bt = bool(a) and a[0] == "btclk"; a = a[bt:]
    base, end = (int(a[0], 16), int(a[1], 16)) if a else c.p["window"]
    if bt: cmd_btclk(c, [])
    for b in range(base, end, 0x400):
        try: print(f"WIN {b:08x} ok " + " ".join(f"{c.r(b + o):08x}" for o in (0, 4, 8, 0x3fc)), flush=True)
        except Exception as e:
            print(f"WIN {b:08x} NO ANSWER ({type(e).__name__})", flush=True)
            try: c.esp._port.close()
            except Exception: pass
            c.__init__(c.port)
            if bt: cmd_btclk(c, [])

def cmd_rstmap(c, a):
    """rstmap FILE BASE RSTREG BIT...: which reset bit returns which part of a 4 KB block to its default (E212). FILE is a capture of
    the block with PAGEW (default) and MASK lines. Inverts up to six fully writable words per 0x100, sets and clears one bit of
    RSTREG, prints back-at-default/changed per 0x100. Leaves the sampled words inverted: pulse the block's reset bits afterwards."""
    import re
    base, rst = int(a[1], 16), int(a[2], 16); default, full = {}, []
    for l in open(a[0]):
        m = re.match(r"PAGEW ([0-9a-f]{8}) ([0-9a-f]{8})", l)
        if m: default[int(m[1], 16) - base] = int(m[2], 16)
        m = re.match(r"MASK ([0-9a-f]{8}) .* writable ffffffff", l)
        if m: full.append(int(m[1], 16) - base)
    pick = [o for r in range(0, 0x1000, 0x100) for o in [x for x in full if r <= x < r + 0x100][:6]]
    for bit in [None] + [int(x) for x in a[3:]]:
        for o in pick: c.w(base + o, ~default.get(o, 0))
        per = {}
        dirty = [o for o in pick if c.r(base + o) != default.get(o, 0)]
        if bit is not None: c.w(rst, c.r(rst) | 1 << bit); c.w(rst, c.r(rst) & ~(1 << bit))
        for o in dirty: d = per.setdefault(o & 0xf00, [0, 0]); d[0] += 1; d[1] += c.r(base + o) == default.get(o, 0)
        print(f"RSTMAP bit {bit}: " + " ".join(f"+{r:#05x}:{b}/{d}" for r, (d, b) in sorted(per.items())), flush=True)

def cmd_reset(c, a):
    """reset: hard-reset the chip out of download mode into its application."""
    c.esp.hard_reset(); print("reset")

CMDS = {k[4:]: v for k, v in globals().items() if k.startswith("cmd_")}
if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__ + "\ncommands: " + " ".join(CMDS))
    c = Chip(sys.argv[1]); args = sys.argv[2:]
    while args:   # several commands in one connection, separated by "--"
        n = args.index("--") if "--" in args else len(args)
        CMDS[args[0]](c, args[1:n]); args = args[n + 1:]
