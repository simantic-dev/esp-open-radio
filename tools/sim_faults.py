#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""The simulator findings of E173 as regression cases: our peripheral against tools/sim_central_exerciser, with injected faults.

A regression run against a model, NOT evidence about silicon (CONTRIBUTING.md). A failure that looks like an open bug in KNOWN
is reported as KNOWN FAIL; any other failure is a NEW FAIL and the run exits 1. Which case hits which bug moves from build to
build, so known bugs are matched by what the central saw, not by case.

FIXING A KNOWN BUG: delete its line from KNOWN in the same change. Its symptom then counts as a new failure, so the run passes
only if no case and seed shows it any more.

usage: sim_faults.py PERIPH_ELF CENT_ELF [case ...]        (tools/sim_images.sh builds both)
  PERIPH_ELF  examples/nimble-peripheral for the ESP32-C3, or for the chip named in PERIPH_MCU (ESP32-S3: same BLE core)
  CENT_ELF    tools/sim_central_exerciser
  SIM    the `sim` command (default: `sim` on the PATH)     OUT  keep consoles here (default: a temp dir)
  SEEDS  runs of each case, each with a different simulator seed (default 1)
  JOBS   simulator runs side by side (default: one per core)
  GITHUB_STEP_SUMMARY  if set, a table of the open bugs is appended to it
"""
import concurrent.futures, os, pathlib, re, subprocess, sys, tempfile

VIRTUAL_S = 45


def mute(machine, a, b):
    return f"    impairment:\n      mute:\n        - {{machine: {machine}, from: {a}, to: {b}}}\n"


def rule(kind, p, sender=None, receiver=None):
    y = f"    impairment:\n      rules:\n        - kind: {kind}\n          probability: {p}\n"
    return y + (f"          sender: {sender}\n          receiver: {receiver}\n" if sender else "")


# name: (medium impairment, peripheral clock ppm, central clock ppm, seed, mute window or None, checks)
ALL = ("link-held", "connects", "no-mic", "chan-map")
CASES = {
    "baseline":       ("", 0, 0, 1, None, ALL),
    "cent-vanish":    (mute("cent", 5, 20), 0, 0, 1, (5, 20), ALL + ("recovers",)),
    "cent-blip-1s":   (mute("cent", 5, 6), 0, 0, 1, (5, 6), ALL + ("recovers",)),
    "periph-deaf-3s": (mute("periph", 5, 8), 0, 0, 1, (5, 8), ALL + ("recovers",)),
    "corrupt-c2p-20": (rule("corrupt", 0.2, "cent", "periph"), 0, 0, 1, None, ALL),
    "corrupt-p2c-20": (rule("corrupt", 0.2, "periph", "cent"), 0, 0, 1, None, ALL),
    "loss-5":         (rule("loss", 0.05), 0, 0, 2, None, ALL),
    "loss-30":        (rule("loss", 0.3), 0, 0, 1, None, ALL),
    "ppm-500":        ("", 500, -500, 1, None, ALL),
    "ppm-3000":       ("", 3000, 0, 1, None, ()),  # out of specification: only "no crash"
}

KNOWN = {  # open bugs, E173
    "reconnect":  "connection never established (0x3e, 574): seen on S3 boards too (E226, #94); not in simulator 0.11.10, back in 0.11.11 under 30% loss (#29)",
    "mic":        "MIC failure (573) when frames are lost or corrupted",
    "ppm-connect": "connect times out (13) with clocks 500 ppm apart, cause unknown",
    "central-hang": "the stock central's host never reports a connection the peripheral logged, then its connects return 6",
}
# Entries of KNOWN that real boards do not show: a simulator (or stock central) issue, reported as SIM ISSUE with where it is tracked.
# Move a bug here only with a board result on its issue; delete it from both when the simulator is fixed. The list: issue #105.
SIM_ISSUE = {
    "central-hang": "suspected, not confirmed: the peripheral's side of the link is normal (#29)",
    "mic": "simantic-dev/pyrite#4732; every failure follows a PDU resent under a new SN, the class boards lost with KEEP_PARITY (E143: 0 of 20 runs) (#30)",
}

NOT_TESTED = [
    "connection-establishment failure",
    "malformed or out-of-order LL control PDUs",
    "write without response, indications, 2M PHY, peripheral-initiated update, directed/extended advertising",
    "bonded reconnect with a private address",
    "controller function and HCI command coverage",
]


def judge(name, log, window, checks, known=KNOWN):
    """{failed check: KNOWN bug name, or None for a new failure}, from the central's EX lines (plus console crash text)."""
    ex = [(float(t), s) for t, s in re.findall(r"(?m)^\[cent\] \[([\d.]+)s\] \(uart0\) EX: (.*)$", log)]
    failed = {}

    def fail(check, bugs):  # one unmatched occurrence makes the check new
        if bugs:
            failed[check] = bugs[0] if all(b in known for b in bugs) else None

    if re.search(r"Guru Meditation|abort\(\)|assert failed|stack overflow|Rebooting", log):
        failed["no-crash"] = None
    if not any(s.startswith("cycle=1 connect") for _, s in ex):
        failed["ran"] = None
    start, end = window or (0, -1)
    at = lambda pattern: [t for t, s in ex if re.match(pattern, s)]
    tries = [(t, int(m.group(1))) for t, s in ex if (m := re.match(r"cycle=\d+ connect rc=(-?\d+)", s))]
    if "link-held" in checks:  # supervision timeouts the injected fault does not explain
        upd = at(r"event conn_update status=520\b")
        fail("link-held", ["update" if any(abs(t - u) < 0.1 for u in upd) else None
                           for t in at(r"event (disconnect reason|conn_update status|enc_change status)=520\b")
                           if not (window and start <= t <= end + 6)])
    if "connects" in checks:
        up = [float(t) for t in re.findall(r"(?m)^\[periph\] \[([\d.]+)s\] \(uart0\) gap: connect status 0", log)]
        hung = any(rc == -1 and any(t - 11 < u < t for u in up) for t, rc in tries)  # the peripheral was connected while the central's step timed out
        mic = at(r"event (disconnect reason|enc_change status)=573\b") if name.startswith(("loss", "corrupt")) else []  # after a MIC failure the central's next connect can time out with the peripheral advertising (loss-30 seed 201, simulator 0.11.9)
        fail("connects", ["central-hang" if hung and rc in (-1, 6) else "reconnect" if rc == 7 and "reason = 0x3e" in log else "ppm-connect" if rc == 13 and name == "ppm-500" else "mic" if rc == 13 and any(m < t for m in mic) else None
                          for t, rc in tries if rc and not (window and start <= t <= end + 1)])
    if "no-mic" in checks:
        fail("no-mic", ["mic" if name.startswith(("loss", "corrupt")) else None
                        for _ in at(r"event (disconnect reason|enc_change status)=573\b")])
    if "chan-map" in checks:  # the peripheral asks its own controller for the link's channel map on every connect (LE Read Channel Map)
        maps = re.findall(r"gap: channel map rc (-?\d+) ([0-9a-f]{10})", log)
        if any(rc != "0" or int(m, 16) == 0 for rc, m in maps):
            failed["chan-map"] = None
    if "recovers" in checks and not any(rc == 0 and t > end for t, rc in tries):
        after = [rc for t, rc in tries if t > end]   # no reconnect after the fault: the reconnect bug if that is all that failed
        failed["recovers"] = "reconnect" if "reconnect" in known and after and all(rc == 7 for rc in after) and "reason = 0x3e" in log else None
    return failed


def selftest():
    every = ("update", "reconnect", "mic", "ppm-connect", "central-hang")  # independent of which lines are still in KNOWN
    j = lambda *args: judge(*args, known=every)
    line = lambda t, s: f"[cent] [{t}s] (uart0) EX: {s}\n"
    ok = line(2.0, "cycle=1 connect rc=0")
    assert j("baseline", ok, None, ALL) == {}
    assert j("baseline", "", None, ALL) == {"ran": None}
    died = ok + line(9.0, "event conn_update status=520 itvl=12") + line(9.01, "event disconnect reason=520")
    assert j("baseline", died, None, ALL) == {"link-held": "update"}
    assert j("baseline", died + line(20.0, "event disconnect reason=520"), None, ALL) == {"link-held": None}
    again = ok + line(9.0, "cycle=2 connect rc=7")
    assert j("baseline", again, None, ALL) == {"connects": None}
    assert j("baseline", again + "Reattempt connection; reason = 0x3e", None, ALL) == {"connects": "reconnect"}
    hang = "[periph] [2.6s] (uart0) gap: connect status 0 handle 1\n" + line(12.0, "cycle=1 connect rc=-1") + line(20.0, "cycle=2 connect rc=6")
    assert j("baseline", hang, None, ALL) == {"connects": "central-hang"}
    assert j("baseline", line(12.0, "cycle=1 connect rc=-1"), None, ALL) == {"connects": None}
    late = line(9.0, "event disconnect reason=573") + line(30.0, "cycle=3 connect rc=13")
    assert j("loss-30", ok + late, None, ALL) == {"connects": "mic", "no-mic": "mic"}
    assert j("baseline", ok + late, None, ALL) == {"connects": None, "no-mic": None}  # only where frames are lost or corrupted
    assert j("loss-30", ok + line(30.0, "cycle=3 connect rc=13"), None, ALL) == {"connects": None}  # and only after a MIC failure
    assert set(SIM_ISSUE) <= set(KNOWN)
    mic = ok + line(9.0, "event disconnect reason=573")
    assert j("loss-5", mic, None, ALL) == {"no-mic": "mic"} and j("baseline", mic, None, ALL) == {"no-mic": None}
    assert j("cent-vanish", ok, (5, 20), ("recovers",)) == {"recovers": None}
    cm = lambda rc, m: ok + f"[periph] [2.1s] (uart0) gap: channel map rc {rc} {m}\n"
    assert j("baseline", cm(0, "ffffffff1f"), None, ALL) == {}
    assert j("baseline", cm(513, "0000000000"), None, ALL) == {"chan-map": None} and j("baseline", cm(0, "0000000000"), None, ALL) == {"chan-map": None}
    assert judge("baseline", died, None, ALL, known=()) == {"link-held": None}  # a bug removed from KNOWN fails the run


def main():
    selftest()
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    periph, cent = (pathlib.Path(a).resolve() for a in sys.argv[1:3])
    for f in (periph, cent):
        if not f.is_file():
            sys.exit(f"no such image: {f}")
    names = sys.argv[3:] or list(CASES)
    tmp = None if os.environ.get("OUT") else tempfile.TemporaryDirectory()
    out = pathlib.Path(os.environ.get("OUT") or tmp.name).resolve()
    out.mkdir(parents=True, exist_ok=True)
    # Distinct factory MACs; the exerciser's default peer address is the peripheral's BT address (factory + 2).
    for n, mac in (("periph", "20"), ("cent", "30")):
        (out / f"{n}.board").write_text(f'// factory MAC\nefuse:\n    MacAddress: "02:b2:00:00:00:{mac}"\n')
    new, seen = [], {k: [] for k in KNOWN}
    seeds = int(os.environ.get("SEEDS", "1"))
    pmcu, skipped = os.environ.get("PERIPH_MCU", "ESP32-C3"), 0
    def one(job):  # -> (run, skip line or None, sim's exit status, failed checks, error text)
        name, k = job
        extra, pp, cp, seed, window, checks = CASES[name]
        seed += 100 * k
        run = f"{name}.s{seed}"
        if pp and pmcu != "ESP32-C3":  # the simulator refuses the scenario: not a pass
            return run, f"{run:20} {'ran':10} SKIP (model): clockPpm is not modelled on the {pmcu}, simulator issue 5932", 0, {}, ""
        m = "".join(f"  {n}: {{mcu: {mcu}, elf: {e}, overlay: {out}/{n}.board" + (f", clockPpm: {ppm}" if ppm else "") + "}\n"
                    for n, e, ppm, mcu in (("periph", periph, pp, pmcu), ("cent", cent, cp, "ESP32-C3")))
        (out / f"{run}.yaml").write_text(f"machines:\n{m}media:\n  - type: ble\n    connect: [periph.radio, cent.radio]\n{extra}seed: {seed}\n")
        con = out / f"{run}.console.txt"
        con.unlink(missing_ok=True)
        err = ""
        try:
            p = subprocess.run([os.environ.get("SIM", "sim"), "run", "--scenario", out / f"{run}.yaml", "--ascii", "periph.uart0,cent.uart0",
                                "--timeout", str(VIRTUAL_S), "--output", con], capture_output=True, text=True, timeout=300)
            rc = p.returncode
            if rc:
                err = f"{run}: sim exited {rc}: " + (p.stderr + p.stdout).strip()[-800:]
        except subprocess.TimeoutExpired:
            rc = "wall-clock timeout"
        failed = judge(name, con.read_text(errors="replace") if con.exists() else "", window, checks)
        if rc != 0:
            failed["ran"] = None
        return run, None, rc, failed, err

    # Each run is its own single-threaded simulator process, so they run side by side, one per core (JOBS overrides).
    # Results are printed in case order whatever order they finish in.
    jobs = [(n, k) for n in names for k in range(seeds)]
    with concurrent.futures.ThreadPoolExecutor(int(os.environ.get("JOBS") or os.cpu_count() or 1)) as pool:
        results = list(pool.map(one, jobs))
    for (name, _), (run, skip, rc, failed, err) in zip(jobs, results):
        if skip:
            skipped += 1
            print(skip, flush=True)
            continue
        if err:
            print(err, flush=True)
        for c in dict.fromkeys(("ran", "no-crash") + CASES[name][5]):
            bug = failed.get(c)
            verdict = "pass" if c not in failed else f"{'SIM ISSUE' if bug in SIM_ISSUE else 'KNOWN FAIL'} ({bug})" if bug else "NEW FAIL"
            if bug:
                seen[bug].append(run)
            if verdict == "NEW FAIL":
                new.append(f"{run} {c}")
            print(f"{run:20} {c:10} {verdict}", flush=True)
    runs = len(names) * seeds
    rows = [(k, text, list(dict.fromkeys(seen[k]))) for k, text in KNOWN.items()]
    for k, text, hit in rows:
        print(f"{'SIM ISSUE' if k in SIM_ISSUE else 'OPEN BUG':15} {k}: {text}{' [' + SIM_ISSUE[k] + ']' if k in SIM_ISSUE else ''}; " + (f"seen in {', '.join(hit)}" if hit else "not seen in this run"))
    for n in NOT_TESTED:
        print(f"NOT TESTED      {n}")
    total = f"sim_faults: {len(new)} new failure(s), {sum(len(v) for k, v in seen.items() if k not in SIM_ISSUE)} known failure(s), {sum(len(seen[k]) for k in SIM_ISSUE)} simulator issue(s) in {runs} runs" + (f", {skipped} skipped (model)" if skipped else "")
    print(total)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        md = [f"### Simulator fault cases", total, "", "| open bug | kind | what fails | runs showing it |", "|---|---|---|---|"]
        md += [f"| `{k}` | {'simulator issue: ' + SIM_ISSUE[k] if k in SIM_ISSUE else 'controller bug'} | {text} | {len(hit)} of {runs} |" for k, text, hit in rows]
        md += ["", "Not seen does not mean fixed. To claim a fix, delete the bug's line from `KNOWN` in `tools/sim_faults.py`."]
        md += [""] + [f"- NEW FAIL: `{n}`" for n in new]
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
            f.write("\n".join(md) + "\n")
    sys.exit(bool(new))


if __name__ == "__main__":
    main()
