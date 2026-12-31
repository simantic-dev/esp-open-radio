#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Our central on the simulator: tools/sim_central_exerciser on our controller connects to Espressif's stock bleprph (on
Espressif's controller), reads, pairs, reads encrypted and disconnects. Judged from the central's first cycle of EX lines.

A regression run against a model, NOT evidence about silicon (CONTRIBUTING.md). The control: the same exerciser on
Espressif's controller as CENT_ELF must pass, which shows the test, not our controller, is right.

usage: sim_central_link.py CENT_ELF PERIPH_ELF     (tools/sim_images.sh builds cent-open, and cent and ctl for the control)
  SIM  the `sim` command (default: `sim` on the PATH)     OUT  keep the scenario, console and air capture here (default: a temp dir)
"""
import os, pathlib, re, subprocess, sys, tempfile

VIRTUAL_S = 60
CHECKS = {  # check: an EX line of cycle 1 that shows it
    "connected": r"cycle=1 connect rc=0$",
    "read ok": r"plain read handle=\d+ rc=0 ",
    "encrypted": r"event enc_change status=0 encrypted=1",
    "read encrypted": r"enc read handle=\d+ rc=0 ",
    "disconnected": r"cycle=1 disconnect rc=0$",
}


def ex_lines(log):
    return re.findall(r"(?m)^\[cent\] .*EX: (.*?)\s*$", log)


def judge(log):
    """{check: passed} from the console; cycle 1 only (bonded reconnects are not this test)."""
    ex = ex_lines(log)
    ex = ex[:next((i for i, s in enumerate(ex) if s.startswith("cycle=2 ")), len(ex))]
    ok = {c: any(re.search(p, s) for s in ex) for c, p in CHECKS.items()}
    ok["no crash"] = not re.search(r"Guru Meditation|abort\(\)|assert failed|stack overflow|Rebooting", log)
    return ok


def selftest():
    line = lambda s: f"[cent] [1.0s] (uart0) EX: {s}\n"
    good = "".join(map(line, ["cycle=1 connect rc=0", "plain read handle=3 rc=0 len=5", "event enc_change status=0 encrypted=1 bonded=1",
                              "enc read handle=3 rc=0 len=5", "cycle=1 alive_at_end=1", "cycle=1 disconnect rc=0"]))
    assert all(judge(good).values())
    assert [c for c, v in judge("").items() if v] == ["no crash"]
    assert not judge(line("cycle=1 connect rc=13"))["connected"]
    assert not judge(line("cycle=2 connect rc=0"))["connected"]  # only cycle 1 counts
    assert not judge(good + "Guru Meditation Error")["no crash"]


def run_pair(cent, periph, out, seconds, capture=True):
    out.mkdir(parents=True, exist_ok=True)
    # Distinct factory MACs; the exerciser's default peer address is the peripheral's BT address (factory + 2).
    for n, mac in (("periph", "20"), ("cent", "30")):
        (out / f"{n}.board").write_text(f'// factory MAC\nefuse:\n    MacAddress: "02:b2:00:00:00:{mac}"\n')
    pcap = f"    pcap: {out}/air.pcap\n" if capture else ""
    (out / "scenario.yaml").write_text(
        f"machines:\n  periph: {{mcu: ESP32-C3, elf: {periph}, overlay: {out}/periph.board}}\n"
        f"  cent: {{mcu: ESP32-C3, elf: {cent}, overlay: {out}/cent.board}}\n"
        f"media:\n  - type: ble\n    connect: [periph.radio, cent.radio]\n{pcap}seed: 1\n")
    con = out / "console.txt"
    con.unlink(missing_ok=True)
    p = subprocess.run([os.environ.get("SIM", "sim"), "run", "--scenario", out / "scenario.yaml", "--ascii", "periph.uart0,cent.uart0",
                        "--timeout", str(seconds), "--output", con], capture_output=True, text=True, timeout=300)
    if p.returncode:
        print(f"sim exited {p.returncode}: " + (p.stderr + p.stdout).strip()[-800:])
    log = con.read_text(errors="replace") if con.exists() else ""
    return p.returncode, log


def main():
    selftest()
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    cent, periph = (pathlib.Path(a).resolve() for a in sys.argv[1:3])
    for f in (cent, periph):
        if not f.is_file():
            sys.exit(f"no such image: {f}")
    tmp = None if os.environ.get("OUT") else tempfile.TemporaryDirectory()
    out = pathlib.Path(os.environ.get("OUT") or tmp.name).resolve()
    rc, log = run_pair(cent, periph, out, VIRTUAL_S)
    for s in ex_lines(log):
        print(f"  cent EX: {s}")
    ok = judge(log)
    for c, v in ok.items():
        print(f"{c:15} {'pass' if v else 'FAIL'}")
    print(f"sim_central_link: {sum(not v for v in ok.values())} of {len(ok)} checks failed")
    sys.exit(bool(rc) or not all(ok.values()))


if __name__ == "__main__":
    main()
