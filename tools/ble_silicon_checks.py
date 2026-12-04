#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Silicon facts about the ESP32-C3 Bluetooth LE core (0x60031000) and the block beside it (0x60035000) as simulator tests.
Runs the stock fw/poke image on `sim` with the scripted UART peer of tools/wifi_checks/uart_driver.py: `m b` (BT clocks),
the four register writes that power and clock the core (docs/measured-behaviour.md, "what does the vendor controller enable"),
`p b` (esp_phy_enable), then reads every word of docs/reference/e59-core-reset-values.txt (silicon, C3 rev v0.4, same state).
The expected values are read from that capture file; a mismatch is a SIMULATOR bug to file, never a reason to edit the file.
Only the ESP32-C3 has a capture; other chips exit 0 with nothing run (docs/ble-learned.md lists the bench captures needed).

usage: ble_silicon_checks.py SIM CHIP POKE_ELF [OUTDIR]
Exit 0 if every check passes."""
import pathlib, re, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent
E59 = HERE.parent / "docs/reference/e59-core-reset-values.txt"
# Left out of e59: mapping-table entries (core +0x200 and up, written by the bring-up firmware), the random seed at +0x15c,
# the 1 MHz counter 0x60035000, the random word 0x6003507c (both differ between reads; e58 shows other values), and
# 0x6003509c, which E59 lists as written by our own firmware (e58 reads it 0 before the vendor controller writes it).
SKIP = {0x6003115c, 0x60035000, 0x6003507c, 0x6003509c}
BRINGUP = ["m b",
           "w 600c0020 00000028",   # SYSTEM_BT_LPCK_DIV_INT = 40 (XTAL/40 = 1 MHz)
           "w 600c0024 04001000",   # SYSTEM_BT_LPCK_DIV_FRAC: select XTAL
           "w 60008088 00000000",   # RTC_CNTL_DIG_PWC: BT_FORCE_PD (bit 11) cleared
           "w 6000808c 00000080",   # RTC_CNTL_DIG_ISO: BT_FORCE_ISO (bit 22) cleared
           "p b"]

def expected():
    rows = []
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
    if chip != "esp32c3": print(f"{chip}: no silicon capture of the BLE core, nothing to check (docs/ble-learned.md)"); return
    out = pathlib.Path(sys.argv[4] if len(sys.argv) > 4 else tempfile.mkdtemp()); out.mkdir(parents=True, exist_ok=True)
    rows = expected()
    # `p b` answers two lines, so the driver pairs later replies one command late: key replies by the address they print,
    # and end with `b` so the last read is still answered before the peer stops.
    cmds = BRINGUP + [f"r {a:08x} 1" for a, _ in rows] + ["b"]
    peer = out / "peer.py"; peer.write_text(f"CMDS = {cmds!r}\n" + (HERE / "wifi_checks/uart_driver.py").read_text())
    board = out / "host.board"; board.write_text(f'host: UART.ScriptedUartPeer @ uart0\n    file: "{peer}"\n')
    run = subprocess.run([sim, "ESP32-C3", "run", "--elf", elf, "--board", str(board), "--timeout", "30", "--only-messages"],
                         capture_output=True, text=True)
    log = run.stdout + run.stderr; (out / f"{chip}.log").write_text(log)
    got = dict(re.findall(r"CHK .*? => R (\S+) (\S+)\s*$", log, re.M))
    if "CHK done" not in log: print(f"{chip}: peer did not finish; log {out / (chip + '.log')}")
    for c in BRINGUP:
        m = re.search(rf"CHK {re.escape(c)} => (.*)", log); print(f"{chip} setup  {c:22} => {m[1] if m else 'no reply'}")
    print(f"{chip} setup  esp_phy_enable(BT) {'returned' if 'P returned' in log else 'did NOT return'}")
    bad = 0
    for a, exp in rows:
        sim_v = got.get(f"{a:08x}")
        ok = sim_v == exp; bad += not ok
        print(f"{chip} {'PASS' if ok else 'SIM-MISMATCH':12} {a:08x} silicon {exp} sim {sim_v or 'no reply'}   [e59-core-reset-values.txt]")
    print(f"{chip}: {len(rows) - bad} of {len(rows)} checks pass")
    sys.exit(1 if bad else 0)

if __name__ == "__main__": main()
