#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Silicon facts about the ESP32-C3 Bluetooth LE core (0x60031000) and the block beside it (0x60035000) as simulator tests.
Runs the stock fw/poke image on `sim` with the scripted UART peer of tools/wifi_checks/uart_driver.py: `m b` (BT clocks),
the four register writes that power and clock the core (docs/measured-behaviour.md, "what does the vendor controller enable"),
`p b` (esp_phy_enable), then reads every word of docs/reference/e59-core-reset-values.txt (silicon, C3 rev v0.4, same state) plus the words only the
raw captures e204/e205 (C3 rev v0.4, 2026-12-04) list: 0x60031178, 0x6003117c, 0x600353f8.
The expected values are read from that capture file; a mismatch is a SIMULATOR bug to file, never a reason to edit the file.
The ESP32-S3 has captures too: e200 (post-bring-up core and 0x60035000 reads), e202 (power-on core window, read before
`m b`) and e203 (clock and power words after `m b` and `p b`, the poke section); see docs/ble-learned.md. Other chips exit 0 with nothing run (docs/ble-learned.md).

usage: ble_silicon_checks.py SIM CHIP POKE_ELF [OUTDIR]
Exit 0 if every check passes."""
import pathlib, re, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent
E59 = HERE.parent / "docs/reference/e59-core-reset-values.txt"
E204 = HERE.parent / "docs/reference/e204-c3-core-before-after.txt"
E205 = HERE.parent / "docs/reference/e205-c3-ble-counter.txt"
E200 = HERE.parent / "docs/reference/e200-s3-core-reset-values.txt"
E202 = HERE.parent / "docs/reference/e202-s3-core-before-after.txt"
E203 = HERE.parent / "docs/reference/e203-s3-pwr-clk-at-enable.txt"
# Left out of e59: mapping-table entries (core +0x200 and up, written by the bring-up firmware), the random seed at +0x15c,
# the 1 MHz counter 0x60035000, the random word 0x6003507c (both differ between reads; e58 shows other values), and
# 0x6003509c, which E59 lists as written by our own firmware (e58 reads it 0 before the vendor controller writes it).
SKIP = {0x6003115c, 0x60035000, 0x6003507c, 0x6003509c}
# S3: the same counter and random word; 0x6003509c is checked (no C3 bring-up writes on the S3 path, see BRINGUP_S3).
SKIP_S3 = {0x6003115c, 0x60035000, 0x6003507c}
BRINGUP = ["m b",
           "w 600c0020 00000028",   # SYSTEM_BT_LPCK_DIV_INT = 40 (XTAL/40 = 1 MHz)
           "w 600c0024 04001000",   # SYSTEM_BT_LPCK_DIV_FRAC: select XTAL
           "w 60008088 00000000",   # RTC_CNTL_DIG_PWC: BT_FORCE_PD (bit 11) cleared
           "w 6000808c 00000080",   # RTC_CNTL_DIG_ISO: BT_FORCE_ISO (bit 22) cleared
           "p b"]
BRINGUP_S3 = ["m b", "p b"]   # what fw/poke does on the S3 (e200 header); no extra writes
SIM_CHIP = {"esp32c3": "ESP32-C3", "esp32s3": "ESP32-S3"}

def replies(path, after=None, before=None):
    """first reply word to each address in a raw transcript, from the line `after` (None: start) up to the line `before`
    (None: end). The S3 reads are 64- and 128-word blocks; each R line gives one word per address."""
    vals, on = {}, after is None
    for line in path.read_text().splitlines():
        if after is not None and line == after: on = True; continue
        if before is not None and line == before: break
        f = line.split()
        if on and len(f) > 2 and f[0] == "R":
            for i, w in enumerate(f[2:]): vals.setdefault(int(f[1], 16) + 4 * i, w)
    return vals

def expected(chip):
    rows = []
    if chip == "esp32s3":
        # after `m b` and `p b`: the e200 core and 0x60035000 reads, and the e203 clock/power words (poke section)
        vals = {}
        for path in (E200, E203):
            for a, w in replies(path, after="> p b").items(): vals.setdefault(a, (w, path.name))
        for a in sorted(vals):
            if a in SKIP_S3 or 0x60031200 <= a < 0x60035000: continue
            rows.append((a, vals[a][0], vals[a][1]))
        assert len(rows) > 20, "e200 parse"
        return rows
    for line in E59.read_text().splitlines():
        m = re.fullmatch(r"([0-9a-f]{8}) ([0-9a-f]{8})", line.strip())
        if not m: continue
        a = int(m[1], 16)
        if a in SKIP or 0x60031200 <= a < 0x60035000: continue
        rows.append((a, m[2], E59.name))
    assert len(rows) > 20, "e59 parse"
    # words e59 does not list: the last r reply to each address in the raw captures (e204 after bring-up, e205)
    for f, addrs in ((E204, (0x60031178, 0x6003117c)), (E205, (0x600353f8,))):
        for a in addrs:
            if any(r[0] == a for r in rows): continue   # e59 may already list it
            hits = [l.split() for l in f.read_text().splitlines() if l.startswith(f"R {a:08x} ")]
            assert hits, f"{f.name} {a:08x}"
            rows.append((a, hits[-1][2], f.name))
    return rows

def pre_rows():
    """S3 power-on state: the 128 core words (+0x000..+0x1fc) read before `m b` (e202 first capture)"""
    return [(a, w, E202.name) for a, w in sorted(replies(E202, before="> m b").items()) if a not in SKIP_S3]

def main():
    if len(sys.argv) < 4: sys.exit(__doc__)
    sim, chip, elf = sys.argv[1:4]
    if chip not in SIM_CHIP: print(f"{chip}: no silicon capture of the BLE core, nothing to check (docs/ble-learned.md)"); return
    bringup = BRINGUP_S3 if chip == "esp32s3" else BRINGUP
    out = pathlib.Path(sys.argv[4] if len(sys.argv) > 4 else tempfile.mkdtemp()); out.mkdir(parents=True, exist_ok=True)
    rows = expected(chip)
    # S3 only: the power-on words are read first, before `m b`; their replies are the first len(pre) R lines of the log.
    pre = pre_rows() if chip == "esp32s3" else []
    # `p b` answers two lines, so the driver pairs later replies one command late: key replies by the address they print,
    # and end with `b` so the last read is still answered before the peer stops.
    cmds = [f"r {a:08x} 1" for a, _, _ in pre] + bringup + [f"r {a:08x} 1" for a, _, _ in rows] + ["b"]
    peer = out / "peer.py"; peer.write_text(f"CMDS = {cmds!r}\n" + (HERE / "wifi_checks/uart_driver.py").read_text())
    board = out / "host.board"; board.write_text(f'host: UART.ScriptedUartPeer @ uart0\n    file: "{peer}"\n')
    run = subprocess.run([sim, SIM_CHIP[chip], "run", "--elf", elf, "--board", str(board), "--timeout", "30", "--only-messages"],
                         capture_output=True, text=True)
    log = run.stdout + run.stderr; (out / f"{chip}.log").write_text(log)
    replied = re.findall(r"CHK .*? => R (\S+) (\S+)\s*$", log, re.M)
    got = dict(replied)
    pre_got = dict(replied[:len(pre)])
    if "CHK done" not in log: print(f"{chip}: peer did not finish; log {out / (chip + '.log')}")
    for c in bringup:
        m = re.search(rf"CHK {re.escape(c)} => (.*)", log); print(f"{chip} setup  {c:22} => {m[1] if m else 'no reply'}")
    print(f"{chip} setup  esp_phy_enable(BT) {'returned' if 'P returned' in log else 'did NOT return'}")
    bad = 0
    for label, got_v, checks in (("power-on", pre_got, pre), ("after bring-up", got, rows)):
        for a, exp, src in checks:
            sim_v = got_v.get(f"{a:08x}")
            ok = sim_v == exp; bad += not ok
            print(f"{chip} {'PASS' if ok else 'SIM-MISMATCH':12} {a:08x} {label:14} silicon {exp} sim {sim_v or 'no reply'}   [{src}]")
    print(f"{chip}: {len(rows) + len(pre) - bad} of {len(rows) + len(pre)} checks pass")
    sys.exit(1 if bad else 0)

if __name__ == "__main__": main()
