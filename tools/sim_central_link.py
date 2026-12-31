#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Our central on the simulator: tools/sim_central_exerciser on our controller connects to Espressif's stock bleprph (on
Espressif's controller), reads, changes the connection timing, pairs, reads encrypted and disconnects, then reconnects with the stored bond. Judged from the central's EX lines.

A regression run against a model, NOT evidence about silicon (CONTRIBUTING.md). The control: the same exerciser on
Espressif's controller as CENT_ELF must pass, which shows the test, not our controller, is right.

usage: sim_central_link.py CENT_ELF PERIPH_ELF     (tools/sim_images.sh builds cent-open, and cent and ctl for the control)
  PERIPH_MCU  the peripheral's chip (default ESP32-C3; images as for tools/sim_faults.py)
  SIM  the `sim` command (default: `sim` on the PATH)     OUT  keep the scenario, console and air capture here (default: a temp dir)
"""
import os, pathlib, re, subprocess, sys, tempfile

VIRTUAL_S = 60
CHECKS = {  # check: an EX line of cycle 1 that shows it
    "connected": r"cycle=1 connect rc=0$",
    "read ok": r"plain read handle=\d+ rc=0 ",
    "timing changed": r"event conn_update status=0 itvl=12 ",
    "encrypted": r"event enc_change status=0 encrypted=1",
    "read encrypted": r"enc read handle=\d+ rc=0 ",
    "disconnected": r"cycle=1 disconnect rc=0$",
}
BONDED = {  # the same for cycle 2; our peripheral then advertises from a private address
    "reconnected": r"cycle=2 connect rc=0$",
    "encrypted again": r"event enc_change status=0 encrypted=1",
}


def ex_lines(log):
    return re.findall(r"(?m)^\[cent\] .*EX: (.*?)\s*$", log)


def judge(log):
    """{check: passed} from the console."""
    ex = ex_lines(log)
    start = lambda n: next((i for i, s in enumerate(ex) if s.startswith(f"cycle={n} ")), len(ex))
    ok = {c: any(re.search(p, s) for s in part) for part, checks in ((ex[:start(2)], CHECKS), (ex[start(2):start(3)], BONDED))
          for c, p in checks.items()}
    ok["no crash"] = not re.search(r"Guru Meditation|abort\(\)|assert failed|stack overflow|Rebooting", log)
    return ok


def selftest():
    line = lambda s: f"[cent] [1.0s] (uart0) EX: {s}\n"
    good = "".join(map(line, ["cycle=1 connect rc=0", "plain read handle=3 rc=0 len=5",
                              "event conn_update status=0 itvl=12 latency=0 timeout=400", "event enc_change status=0 encrypted=1 bonded=1",
                              "enc read handle=3 rc=0 len=5", "cycle=1 alive_at_end=1", "cycle=1 disconnect rc=0",
                              "cycle=2 connect rc=0", "event enc_change status=0 encrypted=1 bonded=1"]))
    assert all(judge(good).values())
    assert [c for c, v in judge("").items() if v] == ["no crash"]
    assert not judge(line("cycle=1 connect rc=13"))["connected"]
    assert not judge(line("cycle=2 connect rc=0"))["connected"]
    assert not judge(good.replace("cycle=2 connect rc=0", "cycle=2 connect rc=13"))["reconnected"]
    assert not judge(line("event enc_change status=0 encrypted=1") + line("cycle=2 connect rc=0"))["encrypted again"]
    assert not judge(good + "Guru Meditation Error")["no crash"]


def run_pair(cent, periph, out, seconds, capture=True, mcu="ESP32-C3"):
    out.mkdir(parents=True, exist_ok=True)
    # Distinct factory MACs; the exerciser's default peer address is the peripheral's BT address (factory + 2).
    for n, mac in (("periph", "20"), ("cent", "30")):
        (out / f"{n}.board").write_text(f'// factory MAC\nefuse:\n    MacAddress: "02:b2:00:00:00:{mac}"\n')
    pcap = f"    pcap: {out}/air.pcap\n" if capture else ""
    (out / "scenario.yaml").write_text(
        f"machines:\n  periph: {{mcu: {mcu}, {'flash' if periph.suffix == '.bin' else 'elf'}: {periph}, overlay: {out}/periph.board}}\n"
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
    rc, log = run_pair(cent, periph, out, VIRTUAL_S, mcu=os.environ.get("PERIPH_MCU", "ESP32-C3"))
    for s in ex_lines(log):
        print(f"  cent EX: {s}")
    ok = judge(log)
    for c, v in ok.items():
        print(f"{c:16} {'pass' if v else 'FAIL'}")
    print(f"sim_central_link: {sum(not v for v in ok.values())} of {len(ok)} checks failed")
    sys.exit(bool(rc) or not all(ok.values()))


if __name__ == "__main__":
    main()
