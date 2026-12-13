#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Silicon facts about the S3/C3-layout Wi-Fi MAC block (base 0x60033000) as simulator tests. Runs the stock fw/poke image on
`sim` with a scripted UART peer that types its commands (tools/wifi_checks/uart_driver.py), and compares each reply with the value
measured on a real chip. EXPECTED values come from docs/reference/e204/e206 (cited per check); a mismatch is a SIMULATOR bug to
file, never a reason to edit the expectation. The ESP32-C3 block was not measured: it is held to the S3 table (as sim_wifi_mac.py).
Facts the sim cannot show (RF test, PHY timing) are in docs/wifi-learned.md, not here.

usage: wifi_silicon_checks.py SIM CHIP POKE_ELF [OUTDIR] [--masks POKE_AUTO_ELF]     CHIP: esp32s3 esp32c3
  --masks also runs tools/sim_wifi_mac.py (writable-bit masks, E204) on a poke image built with -DPOKE_AUTO=1
Exit 0 if every check passes."""
import pathlib, re, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent
B = 0x60033000
MCU = {"esp32s3": "ESP32-S3", "esp32c3": "ESP32-C3"}
ZERO4 = "00000000 00000000 00000000 00000000"

def w(off, v): return f"w {B + off:08x} {v}"
def r(off, n=1): return f"r {B + off:08x} {n}"
def W(off, v): return f"W {B + off:08x} {v}"
def R(off, *vals): return f"R {B + off:08x} " + " ".join(vals)

SLOTS = [(w(0xcd0 + 8 * n, "ffffffff"), None) for n in range(8)]
SLOT_ST = ["00800000", "00c00000", "00e00000", "00f00000", "00f80000", "00fc0000", "00fe0000", "00ff0000"]
slot_seq = []
for n in range(8):
    slot_seq += [(w(0xcd0 + 8 * n, "ffffffff"), None), (w(0xcd0 + 8 * n, "0"), None), (r(0xca8), R(0xca8, SLOT_ST[n]))]

RESET = [(w(0xc00, "00011104"), None), (w(0xc00, "00011114"), None)]   # E206 resets by toggling bit 4 of +0xc00 (value 00011114)
# (id, evidence, [(command, expected reply or None = not checked)])
CHECKS = [
    ("SLOT-1 bit 21 of slot word +0xcd0 raises cause 0x80000 and status 0x800000", "E204 e204-s3-wifi-mac-slotbit.txt:88-91; slots.txt:14-17", [
        (w(0xca4, "00ff0000"), None), (w(0xc40, "ffffffff"), None), (w(0xcd0, "00200000"), None), (w(0xcd0, "0"), None),
        (r(0xc38), R(0xc38, "00080000")), (r(0xca8), R(0xca8, "00800000"))]),
    ("SLOT-2 bits 31:30 alone (the blob's trigger) do nothing", "E204 e204-s3-wifi-mac-slots.txt:6-13", [
        (w(0xca4, "00ff0000"), None), (w(0xc40, "ffffffff"), None), (w(0xcd0, "80000000"), None), (w(0xcd0, "0"), None),
        (w(0xcd0, "40000000"), None), (w(0xcd0, "0"), None), (r(0xca8), R(0xca8, "00000000")), (r(0xc38), R(0xc38, "00000000"))]),
    ("SLOT-3 cause 0x80000 is cleared by +0xc40, not by +0xc3c", "E204 e204-s3-wifi-mac-slots.txt:15-21", [
        (w(0xcd0, "3fffffff"), None), (w(0xcd0, "0"), None), (w(0xc3c, "00080000"), None), (r(0xc38), R(0xc38, "00080000")),
        (w(0xc40, "00080000"), None), (r(0xc38), R(0xc38, "00000000"))]),
    ("SLOT-4 slots +0xcd0+8n set status bit 23-n, in order", "E204 e204-s3-wifi-mac-follow.txt WRITE +0xcd0..+0xd08", [
        (w(0xca4, "00ff0000"), None)] + slot_seq),
    ("SLOT-5 status +0xca8 is writable (00ff07ff) and cleared by +0xca4, +0xcac reads 0", "E204 e204-s3-wifi-mac-masks.txt; slots.txt:19-23", [
        (w(0xca4, "00ff0000"), None), (w(0xca8, "00ff0000"), W(0xca8, "00ff0000")),
        (w(0xcac, "00ff0000"), W(0xcac, "00000000")), (r(0xca8), R(0xca8, "00ff0000")),
        (w(0xca4, "00ff0000"), W(0xca4, "00000000")), (r(0xca8), R(0xca8, "00000000"))]),
    ("RXL-1 RX list: +0x088 follows the base, +0x08c keeps the first value until bit 4 of +0xc00 resets it", "E206 e206-s3-fw-rx-list.txt:6-9", [
        (w(0x088, "0"), None)] + RESET + [(r(0x088, 4), R(0x088, ZERO4)),
        (w(0x088, "00012340"), None), (r(0x088, 4), R(0x088, "00012340 00012340 00000000 00000000")),
        (w(0x088, "00012350"), None), (r(0x088, 4), R(0x088, "00012350 00012340 00000000 00000000")),
        (w(0x088, "00012360"), None), (r(0x088, 4), R(0x088, "00012360 00012340 00000000 00000000"))] + RESET + [
        (r(0x088, 4), R(0x088, "00012360 00000000 00000000 00000000"))]),
    ("INT-1 enable/raw words latch 1fa8ffff", "E204 e204-s3-wifi-mac-slots.txt:18-23", [
        (w(0xc30, "ffffffff"), W(0xc30, "1fa8ffff")), (w(0xc34, "ffffffff"), W(0xc34, "1fa8ffff")),
        (w(0xc38, "ffffffff"), W(0xc38, "1fa8ffff")), (r(0xc3c), R(0xc3c, "1fa8ffff"))]),
    ("INT-2 +0xc3c follows, zero enables mask it", "E204 e204-s3-wifi-mac-slots.txt:24-25", [
        (w(0xc30, "0"), None), (w(0xc34, "0"), None), (r(0xc30, 4), R(0xc30, "00000000 00000000 1fa8ffff 00000000"))]),
    ("INT-3 +0xc3c and +0xc40 read 0; writing them clears the cause", "E204 e204-s3-wifi-mac-slots.txt:1-4,26-27", [
        (w(0xc3c, "ffffffff"), W(0xc3c, "00000000")), (w(0xc40, "ffffffff"), W(0xc40, "00000000")),
        (r(0xc30, 4), R(0xc30, ZERO4))]),
]

def main():
    args = sys.argv[1:]
    masks = None
    if "--masks" in args: i = args.index("--masks"); masks = args[i + 1]; del args[i:i + 2]
    if len(args) < 3: sys.exit(__doc__)
    sim, chip, elf = args[:3]
    out = pathlib.Path(args[3] if len(args) > 3 else tempfile.mkdtemp()); out.mkdir(parents=True, exist_ok=True)
    cmds = ["m"] + [c for _, _, steps in CHECKS for c, _ in steps]
    peer = out / "peer.py"; peer.write_text(f"CMDS = {cmds!r}\n" + (HERE / "wifi_checks/uart_driver.py").read_text())
    board = out / "host.board"; board.write_text(f'host: UART.ScriptedUartPeer @ uart0\n    file: "{peer}"\n')
    run = subprocess.run([sim, MCU[chip], "run", "--elf", elf, "--board", str(board), "--timeout", "30", "--only-messages"],
                         capture_output=True, text=True)
    (out / f"{chip}.log").write_text(run.stdout + run.stderr)
    got = re.findall(r"CHK (.*?) => (.*)", run.stdout + run.stderr)
    if "CHK done" not in run.stdout + run.stderr: print(f"{chip}: peer did not finish ({len(got)} of {len(cmds)} replies); log {out / (chip + '.log')}")
    k = 1; bad = 0; rows = []
    for name, ev, steps in CHECKS:
        fails = []
        for cmd, exp in steps:
            if k >= len(got): fails.append(f"{cmd}: no reply"); break
            c, reply = got[k]; k += 1
            if exp is not None and reply.strip() != exp: fails.append(f"{cmd}: silicon {exp!r}, sim {reply.strip()!r}")
        rows.append((name, ev, fails)); bad += bool(fails)
    for name, ev, fails in rows:
        print(f"{chip} {'PASS' if not fails else 'SIM-MISMATCH':12} {name}   [{ev}]")
        for f in fails: print(f"      {f}")
    status = bad
    if masks:
        status |= subprocess.run([sys.executable, str(HERE / "sim_wifi_mac.py"), sim, chip, masks, str(out / "masks")]).returncode != 0
    print(f"{chip}: {len(CHECKS) - bad} of {len(CHECKS)} checks pass{', masks run' if masks else ''}")
    sys.exit(1 if status else 0)

if __name__ == "__main__": main()
