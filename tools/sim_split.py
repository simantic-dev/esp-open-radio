#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""The gate on a simulator suite: every row passes, or the table in docs/simulator.md says why it does not run yet.

usage: sim_split.py SUITE RESULTS   |   --selftest
  SUITE    a name from the table's Suite column
  RESULTS  cases.csv of fault_matrix.py or ll_brute.py, or the stdout of conformance*.py, *_silicon_checks.py,
           sim_central_link.py, sim_faults.py (rows <case>.s<seed>/<check>)
Exit 1: a row that does not pass and is not listed, a table line that matches no row, or no rows at all.
A listed row that passes is reported, not failed: CI takes the newest simulator, and a fix there must not turn a pull request red."""
import collections, csv, fnmatch, os, pathlib, re, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import silicon_vs_sim as V  # noqa: E402

DOC = pathlib.Path(__file__).resolve().parent.parent / "docs/simulator.md"
MISSING = ("simulator", "test", "controller")


def table(text):
    """[(suites, row patterns, missing, why)]"""
    body = text.split("<!-- split:begin -->")[1].split("<!-- split:end -->")[0]
    out = []
    for l in body.strip().splitlines()[2:]:
        suites, rows, missing, why = (c.strip() for c in l.strip().strip("|").split("|"))
        assert missing in MISSING and why and re.findall(r"`(.+?)`", rows), f"bad line: {l}"
        out.append((suites.split(", "), re.findall(r"`(.+?)`", rows), missing, why))
    return out


def rows(path):
    """{row id: verdict}, "pass" when it passed."""
    text = path.read_text(errors="replace")
    if path.suffix == ".csv":
        return {r["id"]: r["verdict"] for r in csv.DictReader(text.splitlines())}
    out = {k: v[0] for k, v in (V.parse_conformance(text) | V.parse_checks(text)).items()}
    out.update((m[1], m[2]) for m in re.finditer(r"(?m)^([a-z][a-z ]+?)\s{2,}(pass|FAIL)$", text))  # sim_central_link.py
    out.update(("MASKS", m[1].lower()) for m in re.finditer(r"(?m)^\S+ (PASS|FAIL)\s+console:", text))  # sim_wifi_mac.py
    out.update((f"{m[1]}/{m[2]}", m[3]) for m in re.finditer(r"(?m)^([\w-]+\.s\d+)\s+([a-z-]+)\s+(pass|KNOWN FAIL|SIM ISSUE|NEW FAIL)", text))  # sim_faults.py
    return out


def split(suite, got, tab):
    """(rows that must pass and do, {missing: rows not run yet}, problems, table lines that can go)"""
    hit = lambda pats, i, v: any(fnmatch.fnmatchcase(i, p) or v == p for p in pats)
    lines = [(p, m) for s, p, m, _ in tab if suite in s]
    listed = {i: m for p, m in reversed(lines) for i, v in got.items() if hit(p, i, v)}
    bad = [f"{i}: {v}, not listed in docs/simulator.md" for i, v in got.items() if v != "pass" and i not in listed]
    done = []
    for p, _ in lines:
        mine = [v for i, v in got.items() if hit(p, i, v)]
        if not mine:
            bad.append(f"the line for {', '.join(p)} matches no row: delete or correct it")
        elif all(v == "pass" for v in mine):
            done.append(", ".join(p))
    runs = [i for i, v in got.items() if v == "pass" and i not in listed]
    return runs, collections.Counter(listed.values()), bad if got else ["no rows: the suite did not run"], done


def selftest():
    tab = table("<!-- split:begin -->\n| Suite | Rows | Missing | Why |\n|---|---|---|---|\n| a, b | `X-*`, `skip (model)` | test | w |\n<!-- split:end -->")
    s = lambda got, suite="a": split(suite, got, tab)
    assert s({"Y": "pass", "X-1": "FAIL", "Z": "skip (model)"}) == (["Y"], {"test": 2}, [], [])
    assert s({"Y": "FAIL", "X-1": "FAIL"})[2] == ["Y: FAIL, not listed in docs/simulator.md"]
    assert s({"Y": "FAIL"}, "c")[2] and s({})[2] == ["no rows: the suite did not run"]
    assert "matches no row" in s({"Y": "pass"})[2][0]
    assert s({"X-1": "pass"})[2:] == ([], ["X-*, skip (model)"])
    with tempfile.NamedTemporaryFile("w", suffix=".txt") as f:
        f.write("C5-LL-1 pass 5.1.5 x -- y\nloss-5.s2            connects   KNOWN FAIL (mic)\nloss-5.s2            ran        pass\n")
        f.flush()
        assert rows(pathlib.Path(f.name)) == {"C5-LL-1": "pass", "loss-5.s2/connects": "KNOWN FAIL", "loss-5.s2/ran": "pass"}
    assert table(DOC.read_text())


def main():
    selftest()
    if sys.argv[1:] == ["--selftest"]:
        return print("sim_split selftest passed")
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    suite, path = sys.argv[1], pathlib.Path(sys.argv[2])
    tab = table(DOC.read_text())
    runs, wait, bad, done = split(suite, rows(path) if path.is_file() else {}, tab)
    total = f"{suite}: {len(runs)} rows run and pass; not run yet: " + (", ".join(f"{wait[m]} {m}" for m in MISSING if wait[m]) or "none") + f"; {len(bad)} problem(s)"
    out = [total] + [f"PROBLEM  {b}" for b in bad] + [f"NOW RUNS  {d}: delete its line in docs/simulator.md" for d in done]
    print("\n".join(out))
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
            f.write("\n### Simulator split\n" + "".join(f"- {l}\n" for l in out))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
