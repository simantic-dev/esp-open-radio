#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Silicon facts about the ESP32-C3 Bluetooth LE core (0x60031000) and the block beside it (0x60035000) as simulator tests.
Runs the stock fw/poke image on `sim` with the scripted UART peer of tools/wifi_checks/uart_driver.py: `m b` (BT clocks),
the four register writes that power and clock the core (docs/measured-behaviour.md, "what does the vendor controller enable"),
`p b` (esp_phy_enable), then reads every word of docs/reference/e59-core-reset-values.txt (silicon, C3 rev v0.4, same state).
The expected values are read from that capture file; a mismatch is a SIMULATOR bug to file, never a reason to edit the file.
The ESP32-S3 has a capture too (docs/reference/e200-s3-core-reset-values.txt, raw serial, after `m b` and `p b` only); its
expected values are the post-bring-up `r` replies in that file. Other chips exit 0 with nothing run (docs/ble-learned.md).

usage: ble_silicon_checks.py SIM CHIP POKE_ELF [OUTDIR]
Exit 0 if every check passes."""
import pathlib, re, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent
E59 = HERE.parent / "docs/reference/e59-core-reset-values.txt"
E200 = HERE.parent / "docs/reference/e200-s3-core-reset-values.txt"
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

def expected(chip):
    rows = []
    if chip == "esp32s3":
        # first reply to each address after the `> p b` marker in the raw transcript; the S3 reads are 64-word blocks
        vals, after = {}, False
        for line in E200.read_text().splitlines():
            if line == "> p b": after = True; continue
            f = line.split()
            if after and len(f) > 2 and f[0] == "R":
                for i, w in enumerate(f[2:]): vals.setdefault(int(f[1], 16) + 4 * i, w)
        for a in sorted(vals):
            if a in SKIP_S3 or 0x60031200 <= a < 0x60035000: continue
            rows.append((a, vals[a]))
        assert len(rows) > 20, "e200 parse"
        return rows
    for line in E59.read_text().splitlines():
        m = re.fullmatch(r"([0-9a-f]{8}) ([0-9a-f]{8})", line.strip())
        if not m: continue
        a = int(m[1], 16)
        if a in SKIP or 0x60031200 <= a < 0x60035000: continue
        rows.append((a, m[2]))
    assert len(rows) > 20, "e59 parse"
    return rows

def main():
    if len(sys.argv) < 4: sys.exit(__doc__)
    sim, chip, elf = sys.argv[1:4]
    if chip not in SIM_CHIP: print(f"{chip}: no silicon capture of the BLE core, nothing to check (docs/ble-learned.md)"); return
    bringup = BRINGUP_S3 if chip == "esp32s3" else BRINGUP
    src = E200.name if chip == "esp32s3" else E59.name
    out = pathlib.Path(sys.argv[4] if len(sys.argv) > 4 else tempfile.mkdtemp()); out.mkdir(parents=True, exist_ok=True)
    rows = expected(chip)
    # `p b` answers two lines, so the driver pairs later replies one command late: key replies by the address they print,
    # and end with `b` so the last read is still answered before the peer stops.
    cmds = bringup + [f"r {a:08x} 1" for a, _ in rows] + ["b"]
    peer = out / "peer.py"; peer.write_text(f"CMDS = {cmds!r}\n" + (HERE / "wifi_checks/uart_driver.py").read_text())
    board = out / "host.board"; board.write_text(f'host: UART.ScriptedUartPeer @ uart0\n    file: "{peer}"\n')
    run = subprocess.run([sim, SIM_CHIP[chip], "run", "--elf", elf, "--board", str(board), "--timeout", "30", "--only-messages"],
                         capture_output=True, text=True)
    log = run.stdout + run.stderr; (out / f"{chip}.log").write_text(log)
    got = dict(re.findall(r"CHK .*? => R (\S+) (\S+)\s*$", log, re.M))
    if "CHK done" not in log: print(f"{chip}: peer did not finish; log {out / (chip + '.log')}")
    for c in bringup:
        m = re.search(rf"CHK {re.escape(c)} => (.*)", log); print(f"{chip} setup  {c:22} => {m[1] if m else 'no reply'}")
    print(f"{chip} setup  esp_phy_enable(BT) {'returned' if 'P returned' in log else 'did NOT return'}")
    bad = 0
    for a, exp in rows:
        sim_v = got.get(f"{a:08x}")
        ok = sim_v == exp; bad += not ok
        print(f"{chip} {'PASS' if ok else 'SIM-MISMATCH':12} {a:08x} silicon {exp} sim {sim_v or 'no reply'}   [{src}]")
    print(f"{chip}: {len(rows) - bad} of {len(rows)} checks pass")
    sys.exit(1 if bad else 0)

if __name__ == "__main__": main()
