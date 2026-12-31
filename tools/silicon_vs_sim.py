#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Show where the simulator differs from recorded silicon, per chip and per requirement. Report only: always exits 0.

usage: silicon_vs_sim.py --chip c3|s3|c6 [--conformance FILE] [--ble-checks FILE] [--wifi-checks FILE] [--frames FILE]
                         [--md OUT.md]   |   --selftest
  silicon rows   docs/reference/silicon-verdicts/<chip>-ble.json (each row cites its source file:line)
  --conformance  stdout of tools/conformance.py (the 56-row sim runner)
  --ble-checks / --wifi-checks  stdout of ble_silicon_checks.py / wifi_silicon_checks.py: their expected values ARE silicon
                 measurements, so each PASS / SIM-MISMATCH line is a row whose silicon verdict is pass
  --frames       sim --frames log of experiments/c6adv: ADV_IND (header type 0) seen on air passes C6's ADV-ONAIR row
Classes: agree | sim bug candidate (silicon pass, sim not pass) | silicon-only fail (silicon fail, sim pass; firmware/test
question) | sim-only pass (sim pass, nothing to compare on silicon) | not observable on silicon."""
import argparse, json, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

def norm_sim(v):
    v = v.strip()
    return "pass" if v == "pass" else "fail" if v == "FAIL" else "not reached" if v == "not-reached" else v or "absent"

def parse_conformance(text):
    rows = {}
    for l in text.splitlines():
        m = re.match(r"([A-Z][A-Z0-9]*(?:-[A-Z]+)?-\d+)\s+(pass|FAIL|control-fails|not-reached|skip \([^)]*\))\s+\S.*?(?: -- (.*))?$", l)
        if m: rows[m[1]] = (norm_sim(m[2]), (m[3] or "")[:100])
    return rows

def parse_checks(text, first_word=False):
    rows = {}
    for l in text.splitlines():
        m = re.match(r"\S+ (PASS|SIM-MISMATCH)\s+(.+?)(?:   silicon (\S+) sim (.+?))?\s+\[(.*)\]\s*$", l)
        if m:
            name, _, rest = m[2].strip().partition(" ") if first_word else (m[2].strip(), "", "")
            rows[name] = ("pass" if m[1] == "PASS" else "fail", f"silicon {m[3]} sim {m[4]}" if m[3] else rest, m[5])
    return rows

def parse_frames(text):  # the `--frames` BLE line format of tools/conformance.py frames(); ADV_IND = adv access address, header type 0
    n = 0
    for data in re.findall(r"BLE Tx .*?data=([0-9A-F ]+)", text):
        b = bytes.fromhex(data)
        n += len(b) > 4 and b[:4] == bytes.fromhex("D6BE898E") and b[4] & 0xF == 0
    return {"ADV-ONAIR": ("pass" if n else "fail", f"{n} ADV_IND in --frames" if n else "no ADV_IND in --frames (simulator issue 6284)")}

def classify(sil, sim):
    if sil == "not observable": return "sim-only pass" if sim == "pass" else "not observable"
    if sil == "pass": return "agree" if sim == "pass" else "sim bug candidate"
    if sil == "fail": return "silicon-only fail" if sim == "pass" else "agree"
    return "agree" if sim == sil else "not observable"  # not reached on silicon

def compare(silicon, sim, extra=()):
    """silicon: id -> {silicon, evidence, source}; sim: id -> (verdict, note). Returns list of (id, sil, sim, class, evidence)."""
    out = []
    for k, r in silicon.items():
        s, note = sim.get(k, ("absent", ""))
        out.append((k, r["silicon"], s, classify(r["silicon"], s), f'{r["evidence"][:90]} [{r["source"]}]' + (f"; sim: {note}" if note else "")))
    for k, (v, note, src) in extra:
        out.append((k, "pass", v, classify("pass", v), f"{note} [{src}]".strip()))
    return out

def render(chip, rows):
    cls = lambda c: sum(r[3] == c for r in rows)
    summ = (f"{cls('agree')} agree, {cls('sim-only pass')} sim-only pass, {cls('sim bug candidate')} silicon-only pass (sim bug candidate), "
            f"{cls('silicon-only fail')} silicon-only fail, {cls('not observable')} not observable on silicon")
    md = [f"### {chip.upper()}: silicon vs simulator", summ, "", "| ID | silicon | sim | agrees? | evidence |", "|---|---|---|---|---|"]
    md += [f"| {k} | {a} | {b} | {c} | {e.replace('|', '/')} |" for k, a, b, c, e in rows]
    return "\n".join(md) + "\n"

def selftest():
    sil = {"A-1": {"silicon": "pass", "evidence": "e", "source": "f:1"}, "A-2": {"silicon": "pass", "evidence": "e", "source": "f:2"},
           "A-3": {"silicon": "not observable", "evidence": "e", "source": "f:3"}, "A-4": {"silicon": "not observable", "evidence": "e", "source": "f:4"},
           "A-5": {"silicon": "fail", "evidence": "e", "source": "f:5"}, "A-6": {"silicon": "pass", "evidence": "e", "source": "f:6"}}
    sim = parse_conformance("A-1   pass   2.1  req -- ok\nA-2   FAIL   2.1  req -- bad\nA-3   pass   x  y\nA-4   skip (peer)   x  y\nA-5   pass  x y\n")
    assert sim["A-2"] == ("fail", "bad") and sim["A-4"][0] == "skip (peer)", sim
    r = compare(sil, sim)
    assert [x[3] for x in r] == ["agree", "sim bug candidate", "sim-only pass", "not observable", "silicon-only fail", "sim bug candidate"], r
    assert r[5][2] == "absent"
    assert "1 agree, 1 sim-only pass, 2 silicon-only pass (sim bug candidate), 1 silicon-only fail, 1 not observable" in render("x", r)
    c = parse_checks("esp32c3 PASS         60031000 core0          silicon 00 sim 00   [e59:3]\nesp32c3 SIM-MISMATCH 60031004 core1          silicon 01 sim 02   [e59:4]\nesp32c3 PASS         INT-1 words x   [e204:5]\n")
    c = {**c, **parse_checks("esp32c3 PASS         INT-1 words x   [e204:5]\n", True)}
    assert c["60031000 core0"][0] == "pass" and c["60031004 core1"][0] == "fail" and c["INT-1"][2] == "e204:5", c
    assert parse_frames("[0.1s] (ble0) BLE Tx len=20 data=D6 BE 89 8E 00 10 AA")["ADV-ONAIR"][0] == "pass" and parse_frames("")["ADV-ONAIR"][0] == "fail"
    print("selftest ok")

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--chip"); ap.add_argument("--conformance"); ap.add_argument("--ble-checks"); ap.add_argument("--wifi-checks")
    ap.add_argument("--frames"); ap.add_argument("--md"); ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest: return selftest()
    rd = lambda p: pathlib.Path(p).read_text(errors="replace") if p and pathlib.Path(p).exists() else ""
    silicon = json.loads((ROOT / f"docs/reference/silicon-verdicts/{a.chip}-ble.json").read_text())["rows"]
    sim = {**parse_conformance(rd(a.conformance)), **parse_frames(rd(a.frames) if a.frames else "")} if a.chip != "c6" or a.frames else parse_conformance(rd(a.conformance))
    extra = [(f"BLE-REG {k}", v) for k, v in parse_checks(rd(a.ble_checks)).items()] + [(f"WIFI {k}", v) for k, v in parse_checks(rd(a.wifi_checks), True).items()]
    md = render(a.chip, compare(silicon, sim, [(k, v) for k, v in extra]))
    print(md)
    if a.md: pathlib.Path(a.md).write_text(md)

if __name__ == "__main__": main()
