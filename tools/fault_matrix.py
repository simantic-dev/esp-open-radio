#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Blind BLE fault matrix: every procedure x every fault point, swept over seeds, on the `sim` simulator.

Built on tools/conformance.py (same peer, same air-log parser, same rules): the ELF is a black box, stimulus comes only from
the scripted peer and the scenario's medium impairments, verdicts come only from the peer's events and the `--frames` air log.
Cases the simulator cannot stimulate yet are still generated with their expected spec outcome and reported as
`skip (peer: <hook>)`; HOOKS names each one. A model run, NOT evidence about silicon (CONTRIBUTING.md).

usage: fault_matrix.py --quick|--full [--control ELF] [--out DIR] [--seeds N] [--list] ELF     (ESP32-C3 only)
  --quick  the CI subset (one seed, coarse sweeps)     --full  the whole matrix, every seed (overnight)
  --list   print the generated cases and exit, no simulator
  Writes OUT/summary.md (one table) and OUT/cases.csv (one row per case). Exit 0 always (report-only).
"""
import argparse, concurrent.futures, csv, itertools, os, pathlib, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import conformance as C  # noqa: E402

S, MS = C.S, C.MS
ITV = 30 * MS  # the peer's connection interval (CONNECT_IND 30 ms)
UPD = (40, 0, 200)  # update to 50 ms, latency 0, supervision timeout 2 s: every timed case runs on these known parameters
TO = 2 * S

# The simulator hooks a case needs before it can run. Key -> what the simulator must add.
HOOKS = {
    "pdu-fault": "per-PDU impairment rule: match by direction + LLID/opcode (+ nth occurrence) and drop / corrupt CRC / delay by N us / "
                 "duplicate / drop only the ack (the next PDU from the receiver), simulator issue 5382",
    "raw-pdu": "peer sends a raw LL PDU (any opcode, length, payload, SN/NESN override), simulator issue 5382",
    "peer-ll": "peer starts the LL procedure itself (LL_CHANNEL_MAP_IND, LL_PHY_REQ, LL_LENGTH_REQ, LL_PING_REQ, LL_FEATURE_REQ, "
               "LL_VERSION_IND, LL_PAUSE_ENC_REQ) on demand, simulator issue 5382",
    "connect-params": "peer CONNECT_IND fields (interval, WinOffset, WinSize, latency, timeout, channel map, hop, SCA), simulator issue 5382",
    "peer-power": "peer power-off / reset at a virtual time (link state forgotten, then advertises or connects again)",
    "dut-power": "scenario power-off / reset of a machine at a virtual time (cold boot of the DUT ELF, same flash)",
    "burst-loss": "Gilbert-Elliott loss rule (p good->bad, p bad->good, loss in each state)",
    "ppm-peer": "clockPpm on a machine that carries a scripted BLE peer (today rejected), and a peer-side ppm",
    "sca": "peer advertises a chosen SCA in CONNECT_IND independent of its real drift",
    "scan-req": "peer as an active scanner (SCAN_REQ on demand) so scan response can be faulted",
    "dir-rules": "impairment rule sender/receiver naming a scripted peer (today only machines; the peer shares the DUT's machine)",
    "frames-full": "--frames logs whole PDUs and marks frames lost / corrupted by the medium, simulator issue 5383",
}

# procedure: (spec, requirement id it extends, PDUs in order as (name, sender), peer steps that run it or a hook)
PROCS = {
    "advertising":    ("4.4.2", "ADV-2", [("ADV_IND", "dut")], "pdu-fault"),
    "scan-response":  ("4.4.3.2", "SCN-1", [("ADV_IND", "dut"), ("SCAN_REQ", "peer"), ("SCAN_RSP", "dut")], "scan-req"),
    "conn-setup":     ("4.5.3-4.5.5", "CON-1", [("CONNECT_IND", "peer"), ("first central PDU", "peer"), ("first DUT PDU", "dut")], []),
    "conn-update":    ("5.1.1", "CON-9", [("LL_CONNECTION_UPDATE_IND", "peer"), ("ack", "dut"), ("instant event", "peer")],
                       [(2 * S, "update", UPD)]),
    "param-req":      ("5.1.7", "CON-10", [("LL_CONNECTION_PARAM_REQ", "peer"), ("LL_CONNECTION_PARAM_RSP", "dut"),
                                           ("LL_CONNECTION_UPDATE_IND", "peer")], [(2 * S, "param_req", (24, 24, 0, 300))]),
    "channel-map":    ("5.1.2", "CON-16", [("LL_CHANNEL_MAP_IND", "peer"), ("ack", "dut"), ("instant event", "peer")], "peer-ll"),
    "phy-update":     ("5.1.10", "FM-PHY", [("LL_PHY_REQ", "peer"), ("LL_PHY_RSP", "dut"), ("LL_PHY_UPDATE_IND", "peer")], "peer-ll"),
    "length-update":  ("5.1.9", "CON-11", [("LL_LENGTH_REQ", "peer"), ("LL_LENGTH_RSP", "dut")], "peer-ll"),
    "feature-exch":   ("5.1.4", "CON-5", [("LL_FEATURE_REQ", "peer"), ("LL_FEATURE_RSP", "dut")], "peer-ll"),
    "version-exch":   ("5.1.5", "CON-4", [("LL_VERSION_IND", "peer"), ("LL_VERSION_IND", "dut")], "peer-ll"),
    "ping":           ("5.1.8", "FM-PING", [("LL_PING_REQ", "peer"), ("LL_PING_RSP", "dut")], "peer-ll"),
    "enc-start":      ("5.1.3.1", "ENC-1", [("LL_ENC_REQ", "peer"), ("LL_ENC_RSP", "dut"), ("LL_START_ENC_REQ", "dut"),
                                            ("LL_START_ENC_RSP", "peer"), ("LL_START_ENC_RSP", "dut")], [(1 * S, "pair", ())]),
    "enc-restart":    ("5.1.3.2", "FM-ENCR", [("LL_PAUSE_ENC_REQ", "peer"), ("LL_PAUSE_ENC_RSP", "dut"), ("LL_PAUSE_ENC_RSP", "peer"),
                                              ("LL_ENC_REQ", "peer"), ("LL_ENC_RSP", "dut"), ("LL_START_ENC_REQ", "dut"),
                                              ("LL_START_ENC_RSP", "peer"), ("LL_START_ENC_RSP", "dut")],
                       [(1 * S, "pair", ()), (3 * S, "encrypt", ())]),
    "termination":    ("5.1.6", "CON-7", [("LL_TERMINATE_IND", "peer"), ("ack", "dut")], [(3 * S, "disconnect", ())]),
    "data-md":        ("4.5.6, 4.5.9", "FM-DATA", [("ATT request", "peer"), ("ATT response", "dut")], [(1 * S, "att", (40,))]),
}
# shortcut: data-md runs one request in flight at a time; MD-chained bursts need raw-pdu, upgrade when it lands

PDU_FAULTS = {  # fault: expected spec outcome when it hits one PDU
    "drop":     ("4.5.9", "PDU retransmitted with the same SN until acknowledged; procedure completes (or 0x22 after 40 s, 5.2)"),
    "corrupt":  ("4.5.9, 3.1.1", "CRC failure: not acknowledged (NESN unchanged), retransmitted, procedure completes"),
    "delay":    ("4.1.1, 4.5.9", "a PDU outside T_IFS is not received: retransmitted, procedure completes"),
    "dup":      ("4.5.9", "repeat with an old SN is acknowledged and ignored: no second delivery, no stale data"),
    "ack-loss": ("4.5.9", "sender retransmits (same SN); receiver acks and drops it; no duplicate delivered"),
}

SEEDS_FULL, LOSS_FULL, LOSS_QUICK = 8, (0, .01, .02, .05, .1, .2, .3, .4, .5), (0, .1, .3)


def case(cid, req, spec, family, proc, fault, point, expect, hook=None, plan=None, imp="", secs=14, seed=1, judge=None, **kw):
    return dict(id=cid, req=req, spec=spec, family=family, proc=proc, fault=fault, point=point, expect=expect, hook=hook,
                plan=plan, imp=imp, secs=secs, seed=seed, judge=judge or {}, **kw)


def rule(kind, p, d, start):
    assert d == "both"  # shortcut: one direction needs the dir-rules hook
    return f"        - kind: {kind}\n          probability: {p}\n          from: {start}\n"


def generate(full):
    seeds = [1 + 100 * k for k in range(SEEDS_FULL if full else 1)]
    loss = LOSS_FULL if full else LOSS_QUICK
    out = []
    # 1. procedure x PDU x fault: needs a per-PDU fault hook for every point
    for pr, (spec, req, pdus, run) in PROCS.items():
        for i, (pdu, who) in enumerate(pdus):
            for f, (fs, exp) in PDU_FAULTS.items():
                out.append(case(f"PDU/{pr}/{i}-{pdu}/{f}", req, f"{spec}; {fs}", "pdu-fault", pr, f, f"{pdu} ({who}->)", exp,
                                hook="pdu-fault" if isinstance(run, list) else run))
    # 2. procedure x loss/corrupt probability x direction x seed: runnable today for every procedure the peer can start
    for pr, (spec, req, pdus, run) in PROCS.items():
        for kind, p, d, s in itertools.product(("loss", "corrupt"), loss, ("both", "c2p", "p2c"), seeds):
            if p == 0 and (kind, d) != ("loss", "both"):
                continue
            cid = f"LOSS/{pr}/{kind}{int(p * 100)}/{d}/s{s}"
            exp = "procedure completes, or link ends with 0x08 / 0x22 only; never 0x3D (MIC); SN/NESN never violated; " \
                  "DUT advertises again after a lost link, not before the supervision timeout"
            if not isinstance(run, list) or d != "both":  # rules name machines; the peer shares the DUT's machine
                out.append(case(cid, req, f"{spec}; 4.5.9; 5.2", "loss", pr, kind, f"{d} p={p}", exp,
                                hook=run if not isinstance(run, list) else "dir-rules"))
                continue
            start = 3 if pr not in ("conn-setup",) else 0  # connect cleanly, then lose (the procedure starts >= 1 s after connect)
            imp = "    impairment:\n      rules:\n" + rule(kind, p, d, start) if p else ""
            out.append(case(cid, req, f"{spec}; 4.5.9; 5.2", "loss", pr, kind, f"{d} p={p}", exp,
                            plan={"connects": 1, "steps": [(1 * S, "update", UPD)] + run},
                            imp=imp, secs=16, seed=s, judge={"proc": pr, "must": p == 0, "sn": kind == "loss"}))
    for p, s in itertools.product((.05, .2, .5) if full else (.2,), seeds):
        out.append(case(f"LOSS/burst-ge{int(p * 100)}/s{s}", "FM-LOSS", "4.5.2, 4.5.9", "loss", "data-md", "burst", f"GE mean {p}",
                        "bursts shorter than the supervision timeout: link holds, every ATT response once, in order",
                        hook="burst-loss"))
    # 3. instants: DUT deaf for one/three events before, at, and after the instant of a Connection Update
    for off, w, s in itertools.product(range(-4, 5) if full else (-1, 0, 1), (1, 3), seeds[:3] if full else seeds):
        out.append(case(f"INST/conn-update/mute{w}@{off:+d}/s{s}", "CON-9", "5.1.1, 5.5.1, 4.5.2", "instant", "conn-update", "mute",
                        f"DUT deaf {w} ev at instant{off:+d}",
                        "link continues on the new parameters (the instant is applied even if the event is missed) or ends 0x08/0x28",
                        plan={"connects": 1, "steps": [(1 * S, "update", UPD), (2 * S, "update", (24, 0, 300))]}, secs=12, seed=s,
                        judge={"proc": "conn-update", "instant": (off, w)}))
    for pr in ("conn-update", "channel-map", "phy-update"):
        for when in ("past", "now", "0x7FFF ahead", "0x8000 ahead (wrap: past)"):
            past = when.startswith("past") or "wrap" in when
            out.append(case(f"INST/{pr}/instant-{when.split()[0]}{'-wrap' if 'wrap' in when else ''}", PROCS[pr][1],
                            "5.5.1, 2.4.2", "instant", pr, "instant", when,
                            "link ends 0x28 (Instant Passed)" if past else "applied at the instant, link holds", hook="raw-pdu"))
        for off, f in itertools.product((-1, 0, 1), ("drop", "corrupt")):
            out.append(case(f"INST/{pr}/{f}@{off:+d}", PROCS[pr][1], "5.5.1, 4.5.9", "instant", pr, f, f"event {off:+d} from instant",
                            "instant applied on schedule; link holds", hook="pdu-fault"))
    # 4. interruptions and power
    steps = list(PROCS)
    for pr in steps:
        run = PROCS[pr][3]
        for k in range(len(PROCS[pr][2]) + 1):
            exp = "DUT ends the link after its supervision timeout (not before), then advertises again"
            if isinstance(run, list) and pr != "conn-setup":  # steps are relative: silent k events (50 ms) after the procedure starts
                out.append(case(f"PWR/central-off/{pr}/step{k}", "CON-17", "4.5.2", "power", pr, "central-off",
                                f"step {k} (+{k * 50} ms)", exp, plan={"connects": 1, "steps": [(1 * S, "update", UPD)] + run +
                                [(k * 50 * MS or 1, "silent", ())]}, secs=16, judge={"readv": True}))
            else:
                out.append(case(f"PWR/central-off/{pr}/step{k}", "CON-17", "4.5.2", "power", pr, "central-off", f"step {k}", exp,
                                hook="peer-power" if pr == "conn-setup" else run))
            out.append(case(f"PWR/central-reset/{pr}/step{k}", "CON-8", "4.5.2, 4.5.5", "power", pr, "central-reset", f"step {k}",
                            "old link times out on the DUT; the central's new CONNECT_IND is answered", hook="peer-power"))
    for when in ("advertising", "connection", "encryption", "instant", "termination"):
        for f in ("power-off", "reset"):
            out.append(case(f"PWR/dut-{f}/{when}", "CON-17", "4.5.2, 4.4.2", "power", when, f"dut-{f}", when,
                            "peer sees supervision timeout 0x08; DUT boots and advertises again; a new connection works",
                            hook="dut-power"))
    for frac, s in itertools.product((.5, .9, 1.0, 1.1, 1.5) if full else (.9, 1.1), seeds[:3] if full else seeds):
        # mute = DUT neither sends nor hears; peer last hears it just before `from`
        out.append(case(f"MUTE/dut/{int(frac * 100)}pctTO/s{s}", "CON-6" if frac < 1 else "CON-17", "4.5.2", "mute", "conn", "mute",
                        f"{frac} x supervision timeout",
                        "link holds" if frac < 1 else "either (boundary)" if frac == 1 else "peer ends 0x08; DUT advertises again",
                        plan={"connects": 1, "steps": [(1 * S, "update", UPD), (4 * S, "att", (5,))]},
                        imp=f"    impairment:\n      mute:\n        - {{machine: dut, from: 4, to: {4 + frac * TO / S - .05:.3f}}}\n",
                        secs=12, seed=s, judge={"mute": frac}))
    # 5. clock
    for ppm, sca in itertools.product((0, 50, 250, 500, -500), ("match", "under")):
        out.append(case(f"CLK/dut{ppm:+d}ppm/sca-{sca}", "CLK-1", "4.2.2, 4.2.4, 4.5.7", "clock", "conn", "ppm", f"{ppm} ppm, SCA {sca}",
                        "window widening covers both SCAs: link holds and anchors move within the 4.5.7 bound"
                        if sca == "match" else "SCA under-reported: the link may fail; DUT must not widen beyond the 4.5.7 bound",
                        hook="ppm-peer"))
    # 6. soak
    for s in seeds[:2 if full else 0]:
        out.append(case(f"SOAK/600s-loss5/s{s}", "FM-SOAK", "4.5.2, 4.5.9, Vol 6 Part E 1", "soak", "data-md", "loss", "600 s, 5 %",
                        "encrypted link held 10 min under 5 % loss: no disconnect, no MIC failure, every ATT response once",
                        plan={"connects": 1, "steps": [(1 * S, "update", UPD), (1 * S, "pair", ())] +
                              [(10 * S, "att", (20,))] * 55}, imp="    impairment:\n      rules:\n" + rule("loss", .05, "both", 3),
                        secs=620, seed=s, judge={"sn": True, "soak": True}))
    # 7. adversarial peer
    adv = [
        ("unknown-opcode", "CON-12", "2.4.2.8", "LL_UNKNOWN_RSP with UnknownType = the opcode"),
        ("rsp-without-req", "CON-13", "5.2, 2.4.2", "unexpected LL_*_RSP ignored or LL_UNKNOWN_RSP; link holds"),
        ("ctrl-len-short", "CON-13", "2.4.2", "invalid length: ignored or LL_UNKNOWN_RSP; link holds"),
        ("ctrl-len-long", "CON-13", "2.4.2", "invalid length: ignored or LL_UNKNOWN_RSP; link holds"),
        ("start-enc-before-enc-req", "CON-13", "5.1.3.1", "out-of-order: LL_REJECT_EXT_IND 0x24 or link ends 0x3D/0x13; never plaintext leak"),
        ("second-update-before-instant", "CON-13", "5.1.1, 5.3", "one instant procedure at a time: link ends 0x2A or 0x23 (5.3)"),
        ("length-req-illegal", "CON-11", "5.1.9, 4.5.10", "values < 27 / > 251: link holds, values clamped or LL_UNKNOWN_RSP"),
        ("data-len-over-max", "CON-13", "4.5.10", "payload above the negotiated maximum: dropped, link holds"),
        ("llid-reserved", "CON-13", "2.4", "LLID 0 PDU ignored; link holds"),
    ]
    for name, req, spec, exp in adv:
        out.append(case(f"ADV/{name}", req, spec, "adversarial", "conn", "raw", name, exp, hook="raw-pdu"))
    out.append(case("ADV/collision-update-vs-dut-proc", "CON-13", "5.3", "adversarial", "conn-update", "collision",
                    "peer update at connect, during the DUT's own first procedures",
                    "both procedures complete or one is rejected with 0x23/0x2A; link holds",
                    plan={"connects": 1, "steps": [(0, "update", UPD), (0, "param_req", (24, 24, 0, 300))]}, secs=10,
                    judge={"collision": True}))
    edge = [("interval-min", "7.5 ms"), ("interval-max", "4 s"), ("winoffset-eq-interval", "WinOffset = connInterval"),
            ("winsize-max", "WinSize = min(10 ms, interval - 1.25 ms)"), ("latency-max", "latency 499 / limit"),
            ("timeout-min", "timeout = (1+latency) x interval x 2"), ("timeout-max", "32 s"), ("chmap-2ch", "2 used channels"),
            ("hop-5", "hop 5"), ("hop-16", "hop 16"), ("csa2", "ChSel=1")]
    for name, what in edge:
        out.append(case(f"ADV/connect-{name}", "CON-15", "2.3.3.1, 4.5.3", "adversarial", "conn-setup", "params", what,
                        "connection established and held 8 s with these parameters", hook="connect-params"))
    return out


# ---------------------------------------------------------------- judging (air log + peer events only)
def sn_invariant(r):
    """4.5.9, loss-robust: the DUT's NESN may change only after a central packet whose SN equals the old NESN, and its SN may
    move on only after a central NESN that differs from its last SN. A DUT reply implies its central packet arrived."""
    bad, n = [], 0
    for pk in r.links.values():
        pn = ps = None
        for e in C.events(pk):
            for cen, per in zip(e[0::2], e[1::2]):
                csn, cnesn = cen[2][0] >> 3 & 1, cen[2][0] >> 2 & 1
                psn, pnesn = per[2][0] >> 3 & 1, per[2][0] >> 2 & 1
                n += 1
                if pn is not None and pnesn != pn and csn != pn:
                    bad.append(f"t={per[0]} NESN advanced on a repeated central SN")
                if ps is not None and psn != ps and cnesn == ps:
                    bad.append(f"t={per[0]} SN advanced without an ack")
                pn, ps = pnesn, psn
    return bad, n


def proc_done(pr, r):
    chk = {"conn-update": C.chk_con9, "param-req": C.chk_con10, "enc-start": C.chk_enc1, "termination": C.chk_con7,
           "conn-setup": C.chk_con1}.get(pr)
    if pr == "enc-restart":
        return (C.P, "") if len(r.at("encrypted")) >= 2 else (C.F, f"{len(r.at('encrypted'))} encryption events, want 2")
    if pr == "data-md":
        got = [int(w.split()[1]) for _, w in r.ev if w.startswith("att-rsp")]
        if got != list(range(1, len(got) + 1)):
            return C.F, f"ATT responses out of order or repeated: {got[:12]}"
        return (C.P, f"{len(got)} responses") if len(got) == 40 else (C.F, f"{len(got)}/40 responses")
    return chk(r) if chk else (C.P, "")


def readv(r, after):
    """DUT advertises again after a link it lost; not before TO since the last central packet it answered."""
    last_dut = max((p[0] for pk in r.links.values() for e in C.events(pk) for p in r.dut_side(e)), default=None)
    adv = [p[0] for p in r.adv if p[0] > after and p[2][0] & 0xF in (0, 1, 2, 6)]
    if not adv:
        return C.F, "DUT never advertised again after the link was lost"
    if last_dut and adv[0] < last_dut + TO - 2 * MS:
        return C.F, f"DUT advertised {(adv[0] - last_dut) / 1e3:.0f} ms after its last answer (< supervision timeout {TO / 1e3:.0f} ms)"
    return C.P, f"advertising again {(adv[0] - (last_dut or after)) / 1e6:.2f} s after its last answer"


def judge(c, log, fr, rc):
    if rc not in (0, 1) or "Traceback" in log:
        return C.F, f"sim exited {rc}" + (", peer script error" if "Traceback" in log else "")
    r, j = C.Run(log, fr), c["judge"]
    if not r.at("connect 1"):
        return C.NR, "peer never connected"
    dis = [(t, w) for t, w in r.ev if w.startswith("disconnect")]
    planned = r.at("do disconnect") + r.at("do silent")
    if any("0x3d" in w for _, w in dis):
        return C.F, "MIC failure 0x3D (Vol 6 Part E 1)"
    if any(w.startswith("peer-error") for _, w in r.ev):
        return "skip (peer: refused)", next(w for _, w in r.ev if w.startswith("peer-error"))
    if j.get("sn"):
        bad, n = sn_invariant(r)
        if bad:
            return C.F, f"SN/NESN (4.5.9) {len(bad)}/{n}: {bad[0]}"
    if "mute" in j:
        f = j["mute"]
        if f < 1:
            return (C.F, f"link lost under a mute shorter than the timeout: {dis[0][1]}") if dis else (C.P, "held")
        if not dis:
            return (C.P, "held (boundary)") if f == 1 else (C.F, "peer never ended the link though the DUT was mute > timeout")
        if f > 1 and "0x08" not in dis[0][1]:
            return C.F, f"peer ended with {dis[0][1]}, want 0x08"
        return readv(r, dis[0][0]) if f > 1 else (C.P, dis[0][1] + " (boundary)")
    if j.get("readv"):
        if not r.at("do silent"):
            return C.NR, "link ended before the central fell silent: " + (dis[0][1] if dis else "?")
        return readv(r, r.at("do silent")[0])
    unplanned = [w for t, w in dis if not planned or t < min(planned)]
    if unplanned:
        why = unplanned[0]
        if j.get("must") or j.get("soak") or j.get("collision") or not any(x in why for x in ("0x08", "0x22", "0x28")):
            return C.F, f"link lost: {why}"
        if "instant" not in j:
            return C.P, f"ended with an allowed reason: {why}"
    if j.get("collision"):
        return C.P, "link held through the collision"
    if "instant" in j:
        if unplanned:
            return C.P, f"ended {unplanned[0]} (allowed at a missed instant)"
        return C.chk_con9(r)
    if j.get("soak"):
        return C.P, "held 600 s"
    v = proc_done(j["proc"], r)
    if v[0] != C.P and not j.get("must") and unplanned:
        return C.P, f"not completed, link ended {unplanned[0]}"
    if v[0] != C.P and not j.get("must"):  # under loss the procedure may still be retrying (5.2 allows 40 s)
        return C.NR, "procedure still pending at end of run: " + v[1]
    return v


def run_case(c, elf, out):
    d = out / c["id"].replace("/", "_")
    d.mkdir(parents=True, exist_ok=True)
    if "instant" in c["judge"]:
        c = dict(c, imp=mute_at_instant(c, elf, out))
    log, fr, rc = run1(c, elf, d)
    v = judge(c, log, fr, rc)
    for f in ("frames.txt", "console.txt"):  # captures add up over thousands of cases: keep only the verdict inputs we need
        if v[0] in (C.P, C.NR):
            (d / f).unlink(missing_ok=True)
    return v


CAL = {}


def mute_at_instant(c, elf, out):
    """Place the mute window from the peer's own anchors in an unimpaired run of the same seed (the peer, not the DUT, applies
    the instant on its side, so the instant is read from the central's packets only)."""
    key = (str(elf), c["seed"])
    if key not in CAL:
        d = out / f"cal-s{c['seed']}"
        d.mkdir(parents=True, exist_ok=True)
        log, fr, _ = run1(dict(c, imp=""), elf, d)
        r = C.Run(log, fr)
        CAL[key] = None
        if r.links:
            aa = next(iter(r.links))
            ind = [t for t, o, _ in C.ll_ops(r, aa, "peer") if o == 0x00]
            anchors = [e[0][0] for e in C.events(r.links[aa]) if len(ind) > 1 and e[0][0] > ind[1]]
            for a, b in zip(anchors, anchors[1:]):
                if b - a < 45 * MS:  # first 30 ms gap: the old-schedule instant anchor is 50 ms after a
                    CAL[key] = a + 50 * MS
                    break
    t = CAL[key]
    if t is None:
        return ""  # judged as a plain update then; the note in the CSV says the calibration failed
    off, w = c["judge"]["instant"]
    lo = t + off * 50 * MS - 25 * MS
    return f"    impairment:\n      mute:\n        - {{machine: dut, from: {lo / S:.4f}, to: {(lo + w * 50 * MS) / S:.4f}}}\n"


def run1(c, elf, d):
    (d / "peer.py").write_text(f"PLAN = {c['plan']!r}\n" + (C.HERE / "conformance_peer.py").read_text())
    (d / "dut.board").write_text(f'peer: Wireless.ScriptedBlePeer @ sysbus 0x21000000\n    file: "{d}/peer.py"\n')
    (d / "s.yaml").write_text(f"machines:\n  dut: {{mcu: ESP32-C3, elf: {elf}, overlay: {d}/dut.board}}\nmedia:\n"
                              f"  - type: ble\n    connect: [dut.radio, dut.peer]\n{c['imp']}seed: {c['seed']}\n")
    return C.sim(d, ["run", "--scenario", d / "s.yaml", "--timeout", str(c["secs"]), "--frames", d / "frames.txt",
                     "--frames-only", "ble"])


def evaluate(cases, elf, out):
    runnable = [c for c in cases if not c["hook"]]
    res = {}
    with concurrent.futures.ThreadPoolExecutor(2) as ex:  # at most two simulators at a time
        futs = {ex.submit(run_case, c, elf, out): c["id"] for c in runnable}
        for i, f in enumerate(concurrent.futures.as_completed(futs), 1):
            res[futs[f]] = f.result()
            print(f"[{i}/{len(runnable)}] {futs[f]}: {res[futs[f]][0]}", file=sys.stderr)
    return res


def selftest():
    line = lambda t, b: f"[dut] [{t / 1e6:.6f}s] (ble0) BLE Tx len={len(b)} data={b.hex(' ').upper()}\n"
    aa = bytes.fromhex("4BA6C350")
    ind = bytes.fromhex("D6BE898E") + bytes([0x05, 34]) + bytes(12) + aa + bytes(16)
    pk = lambda sn, nesn: aa + bytes([1 | nesn << 2 | sn << 3, 0])
    ok = line(0, ind) + line(10000, pk(0, 0)) + line(10230, pk(0, 1)) + line(40000, pk(0, 0)) + line(40230, pk(0, 1))
    assert sn_invariant(C.Run("", ok)) == ([], 2)  # central repeated SN 0 (our reply lost): NESN stays 1
    bad = ok.replace(line(40230, pk(0, 1)), line(40230, pk(0, 0)))  # NESN moved back on a repeated SN
    assert sn_invariant(C.Run("", bad))[0]
    ids = [c["id"] for c in generate(True)]
    assert len(ids) == len(set(ids)), "case ids must be unique"


def main():
    selftest()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--quick", action="store_true")
    g.add_argument("--full", action="store_true")
    ap.add_argument("--control")
    ap.add_argument("--out")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--only", help="run only case ids starting with this prefix")
    ap.add_argument("elf", nargs="?")
    a = ap.parse_args()
    cases = generate(a.full)
    if a.only:
        cases = [c for c in cases if c["id"].startswith(a.only)]
    if a.list:
        for c in cases:
            print(c["id"], c["req"], c["spec"], f"skip (peer: {c['hook']})" if c["hook"] else "run", "--", c["expect"], sep="\t")
        print(f"{len(cases)} cases, {sum(not c['hook'] for c in cases)} runnable", file=sys.stderr)
        return
    tmp = None if a.out else tempfile.TemporaryDirectory()
    out = pathlib.Path(a.out or tmp.name).resolve()
    out.mkdir(parents=True, exist_ok=True)
    res = evaluate(cases, pathlib.Path(a.elf).resolve(), out / "dut")
    ctl = evaluate(cases, pathlib.Path(a.control).resolve(), out / "control") if a.control else {}
    rows = []
    for c in cases:
        hook = f"skip (peer: {c['hook']})" if c["hook"] else None
        v, note = (hook, HOOKS.get(c["hook"], "")) if hook else res[c["id"]]
        cv = (hook if hook else ctl.get(c["id"], ("", ""))[0])
        if v == C.F and cv == C.F:
            v = "control-fails"
        rows.append({k: c[k] for k in ("id", "req", "spec", "family", "proc", "fault", "point", "seed", "expect")} |
                    {"verdict": v, "note": note, "control": cv, "control_note": ctl.get(c["id"], ("", ""))[1]})
    base = {r["proc"]: r["verdict"] for r in rows if r["id"].startswith("LOSS/") and "/loss0/" in r["id"]}
    for r in rows:  # an allowed link loss under faults means nothing when the unimpaired link already fails
        if r["family"] in ("loss", "instant") and r["verdict"] == C.P and "ended" in r["note"] and base.get(r["proc"]) != C.P:
            r["verdict"], r["note"] = C.NR, "the 0 % loss baseline of this procedure fails, not judged: " + r["note"]
    with open(out / "cases.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    col = lambda v: "skip (peer)" if v.startswith("skip (peer") else v
    verdicts = sorted({col(r["verdict"]) for r in rows}, key=lambda v: (v.startswith("skip"), v))
    fams = list(dict.fromkeys(r["family"] for r in rows))
    md = [f"### BLE fault matrix ({'full' if a.full else 'quick'}, {pathlib.Path(a.elf).name})", "",
          "| family | " + " | ".join(verdicts) + " |", "|---" * (len(verdicts) + 1) + "|"]
    for fam in fams + ["total"]:
        rs = [r for r in rows if fam in ("total", r["family"])]
        md.append(f"| {fam} | " + " | ".join(str(sum(col(r["verdict"]) == v for r in rs)) for v in verdicts) + " |")
    if ctl:
        cs = {}
        for r in rows:
            if not r["control"].startswith("skip"):
                cs[r["control"]] = cs.get(r["control"], 0) + 1
        md += ["", "control: " + ", ".join(f"{n} {k}" for k, n in cs.items())]
    fails = [r for r in rows if r["verdict"] in (C.F, "control-fails")]
    md += ["", f"failures ({len(fails)}):"] + [f"- {r['id']} [{r['req']}, {r['spec']}] {r['verdict']}: {r['note']}" for r in fails]
    (out / "summary.md").write_text("\n".join(md) + "\n")
    print("\n".join(md))
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
            f.write("\n".join(md) + "\n")


if __name__ == "__main__":
    main()
