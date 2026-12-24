#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Blind BLE fault matrix: every procedure x every fault point, swept over seeds, on the `sim` simulator.

Built on tools/conformance.py (same peer, same air-log parser, same rules): the ELF is a black box, stimulus comes only from
the scripted peer and the scenario's medium impairments, verdicts come only from the peer's events and the `--frames` air log.
Cases the simulator cannot stimulate yet are still generated with their expected spec outcome and reported as
`skip (peer: <hook>)`; HOOKS names each one. A model run, NOT evidence about silicon (CONTRIBUTING.md).

usage: fault_matrix.py --quick|--full [--control ELF] [--out DIR] [--seeds N] [--list] [--chip CHIP] ELF
  --chip   a conformance.py chip (default esp32c3)
  --quick  the CI subset (one seed, coarse sweeps)     --full  the whole matrix, every seed (overnight)
  --list   print the generated cases and exit, no simulator
  Writes OUT/summary.md (one table) and OUT/cases.csv (one row per case). Exit 0 always: tools/sim_split.py is the gate.
"""
import argparse, concurrent.futures, csv, itertools, os, pathlib, sys, tempfile, threading

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import conformance as C  # noqa: E402

S, MS = C.S, C.MS
UPD = (40, 0, 200)  # update to 50 ms, latency 0, supervision timeout 2 s: every timed case runs on these known parameters
TO = 2 * S
MCU = "ESP32-C3"  # set by --chip

# The simulator hooks a case still needs. Key -> what the simulator must add.
HOOKS = {
    "pdu-relative": "fault on the PDU that FOLLOWS a matched one (the ack of a control PDU, the first PDU after an instant): "
                    "faults: today match by sender/llid/opcode/empty/nth only, with no connection-event filter (simulator issue 5407 limit)",
    "event-counter": "peer reads its connection event counter (ctx), so an instant can be set exactly now / N events ahead",
    "sca-only": "peer SCA field independent of its clock is possible (Peer.sca), but no per-direction window-widening probe: "
                "the DUT's receive window opening is not on --frames (needs an RX-window line), simulator issue 5383",
    "peer-terminate-retx": "a central ScriptedBlePeer that keeps the link until its LL_TERMINATE_IND is acknowledged and "
                           "retransmits it (5.1.6): today it reports 0x13 as soon as the PDU is queued, so a lost one is never resent",
    "peer-host": "a ScriptedBlePeer on a machine of its own (no firmware), so `power:` on the DUT machine leaves the peer "
                 "running: today a machine power-off also powers off every peer in it (simulator issue 5416 docs/scenario-power.md)",
    "scan-req": "a central peer that also sends SCAN_REQ (active scan) before connecting, so scan response can be faulted",
}

PE, DU = "dut.peer", "dut.radio"  # --frames from= names of the scripted peer and the DUT radio
CTRL = {"LL_CONNECTION_UPDATE_IND": 0x00, "LL_CHANNEL_MAP_IND": 0x01, "LL_TERMINATE_IND": 0x02, "LL_ENC_REQ": 0x03,
        "LL_ENC_RSP": 0x04, "LL_START_ENC_REQ": 0x05, "LL_START_ENC_RSP": 0x06, "LL_FEATURE_REQ": 0x08, "LL_FEATURE_RSP": 0x09,
        "LL_PAUSE_ENC_REQ": 0x0A, "LL_PAUSE_ENC_RSP": 0x0B, "LL_VERSION_IND": 0x0C, "LL_CONNECTION_PARAM_REQ": 0x0F,
        "LL_CONNECTION_PARAM_RSP": 0x10, "LL_PING_REQ": 0x12, "LL_PING_RSP": 0x13, "LL_LENGTH_REQ": 0x14, "LL_LENGTH_RSP": 0x15,
        "LL_PHY_REQ": 0x16, "LL_PHY_RSP": 0x17, "LL_PHY_UPDATE_IND": 0x18}
ENCRYPTED = {"LL_START_ENC_RSP", "LL_PAUSE_ENC_REQ", "LL_PAUSE_ENC_RSP"}  # sent encrypted: opcode not visible to an opcode filter

# procedure: (spec, requirement id it extends, PDUs in order as (name, sender), peer steps that run it, DUT reply opcodes that
# complete it or None when the procedure has its own check)
PROCS = {
    "advertising":    ("4.4.2", "ADV-2", [("ADV_IND", "dut")], [], None),
    "scan-response":  ("4.4.3.2", "SCN-1", [("ADV_IND", "dut"), ("SCAN_REQ", "peer"), ("SCAN_RSP", "dut")], "scan-req", None),
    "conn-setup":     ("4.5.3-4.5.5", "CON-1", [("CONNECT_IND", "peer"), ("first central PDU", "peer"), ("first DUT PDU", "dut")], [], None),
    "conn-update":    ("5.1.1", "CON-9", [("LL_CONNECTION_UPDATE_IND", "peer"), ("ack", "dut"), ("instant event", "peer")],
                       [(2 * S, "update", (24, 0, 300))], None),
    "param-req":      ("5.1.7", "CON-10", [("LL_CONNECTION_PARAM_REQ", "peer"), ("LL_CONNECTION_PARAM_RSP", "dut"),
                                           ("LL_CONNECTION_UPDATE_IND", "peer")], [(2 * S, "param_req", (24, 24, 0, 300))], None),
    "channel-map":    ("5.1.2", "CON-16", [("LL_CHANNEL_MAP_IND", "peer"), ("ack", "dut"), ("instant event", "peer")],
                       [(2 * S, "chmap", (0x0F0F0F0F0F,))], ()),
    "phy-update":     ("5.1.10", "FM-PHY", [("LL_PHY_REQ", "peer"), ("LL_PHY_RSP", "dut"), ("LL_PHY_UPDATE_IND", "peer")],
                       [(2 * S, "ctrl", (0x16, "0101")), (300 * MS, "ctrl", (0x18, "00000000"))], (0x17, 0x07, 0x11)),
    "length-update":  ("5.1.9", "CON-11", [("LL_LENGTH_REQ", "peer"), ("LL_LENGTH_RSP", "dut")],
                       [(2 * S, "ctrl", (0x14, "fb004808fb004808"))], (0x15, 0x07)),
    "feature-exch":   ("5.1.4", "CON-5", [("LL_FEATURE_REQ", "peer"), ("LL_FEATURE_RSP", "dut")],
                       [(2 * S, "ctrl", (0x08, "0100000000000000"))], (0x09,)),
    "version-exch":   ("5.1.5", "CON-4", [("LL_VERSION_IND", "peer"), ("LL_VERSION_IND", "dut")],
                       [(2 * S, "ctrl", (0x0C, "0effff0000"))], (0x0C,)),
    "ping":           ("5.1.8", "FM-PING", [("LL_PING_REQ", "peer"), ("LL_PING_RSP", "dut")], [(2 * S, "ctrl", (0x12, ""))],
                       (0x13, 0x07)),
    "enc-start":      ("5.1.3.1", "ENC-1", [("LL_ENC_REQ", "peer"), ("LL_ENC_RSP", "dut"), ("LL_START_ENC_REQ", "dut"),
                                            ("LL_START_ENC_RSP", "peer"), ("LL_START_ENC_RSP", "dut")], [(1 * S, "pair", ())], None),
    "enc-restart":    ("5.1.3.2", "FM-ENCR", [("LL_PAUSE_ENC_REQ", "peer"), ("LL_PAUSE_ENC_RSP", "dut"), ("LL_PAUSE_ENC_RSP", "peer"),
                                              ("LL_ENC_REQ", "peer"), ("LL_ENC_RSP", "dut"), ("LL_START_ENC_REQ", "dut"),
                                              ("LL_START_ENC_RSP", "peer"), ("LL_START_ENC_RSP", "dut")],
                       [(1 * S, "pair", ()), (3 * S, "encrypt", ())], None),
    "termination":    ("5.1.6", "CON-7", [("LL_TERMINATE_IND", "peer"), ("ack", "dut")], [(3 * S, "disconnect", ())], None),
    "data-md":        ("4.5.6, 4.5.9", "FM-DATA", [("ATT request", "peer"), ("ATT response", "dut")], [(1 * S, "att", (40,))], None),
}
# shortcut: data-md runs one request in flight at a time; MD-chained bursts are not driven, upgrade with send_pdu MD bursts

PDU_FAULTS = {  # fault: (faults: action, delay_us, spec, expected outcome)
    "drop":     ("drop", 0, "4.5.9", "PDU retransmitted with the same SN until acknowledged; procedure completes (or 0x22 after 40 s, 5.2)"),
    "corrupt":  ("corrupt", 0, "4.5.9, 3.1.1", "CRC failure: not acknowledged (NESN unchanged), retransmitted, procedure completes"),
    "delay":    ("delay", 1000, "4.1.1, 4.5.9", "a PDU 1 ms late misses T_IFS: not received, retransmitted, procedure completes"),
    "dup":      ("duplicate", 150, "4.5.9", "repeat with an old SN is acknowledged and ignored: no second delivery, no stale data"),
    "ack-loss": (None, 0, "4.5.9", "sender retransmits (same SN); receiver acks and drops it; no duplicate delivered"),
}

SEEDS_FULL, LOSS_FULL, LOSS_QUICK = 8, (0, .01, .02, .05, .1, .2, .3, .4, .5), (0, .1, .3)
BASE = [(1 * S, "update", UPD)]  # every procedure runs on 50 ms / 2 s timeout links


def case(cid, req, spec, family, proc, fault, point, expect, hook=None, plan=None, imp="", secs=14, seed=1, judge=None, **kw):
    return dict(id=cid, req=req, spec=spec, family=family, proc=proc, fault=fault, point=point, expect=expect, hook=hook,
                plan=plan, imp=imp, secs=secs, seed=seed, judge=judge or {}, **kw)


def imp_yaml(rules=(), faults=(), mute=()):
    y = "    impairment:\n"
    for key, items in (("rules", rules), ("faults", faults), ("mute", mute)):
        if items:
            y += f"      {key}:\n" + "".join("        - {" + ", ".join(f"{k}: {v}" for k, v in it.items()) + "}\n" for it in items)
    return y if rules or faults or mute else ""


DIRS = {"both": {}, "c2p": {"sender": PE, "receiver": DU}, "p2c": {"sender": DU, "receiver": PE}}


def pdu_filter(pdu, who):
    """faults: filter for the first occurrence of this PDU, or None when it cannot be addressed by sender/llid/opcode/nth."""
    snd = {"sender": PE if who == "peer" else DU}
    if pdu in CTRL and pdu not in ENCRYPTED:
        return snd | {"llid": 3, "opcode": hex(CTRL[pdu]), "nth": 2 if CTRL[pdu] == 0 and who == "peer" else 1}  # BASE sent update #1
    if pdu == "ATT request" or pdu == "ATT response":
        return snd | {"llid": 2, "nth": 3}  # mid-stream: the 3rd ATT PDU from that side
    if pdu in ("ADV_IND", "CONNECT_IND"):
        return snd | {"adv": "true", "nth": 3 if pdu == "ADV_IND" else 1}
    if pdu in ("first central PDU", "first DUT PDU"):
        return snd | {"adv": "false", "nth": 1}
    return None


def plan_of(run, extra=(), connects=1, **kw):
    return {"connects": connects, "steps": BASE + list(run) + list(extra), **kw}


def generate(full):
    seeds = [1 + 100 * k for k in range(SEEDS_FULL if full else 1)]
    loss = LOSS_FULL if full else LOSS_QUICK
    out = []
    # 1. procedure x PDU x fault
    for pr, (spec, req, pdus, run, _) in PROCS.items():
        for i, (pdu, who) in enumerate(pdus):
            for f, (act, dly, fs, exp) in PDU_FAULTS.items():
                cid, flt = f"PDU/{pr}/{i}-{pdu}/{f}", pdu_filter(pdu, who)
                hook = run if isinstance(run, str) else None if act and flt else "pdu-relative"
                if pr == "termination" and who == "peer" and not hook:
                    hook = "peer-terminate-retx"
                if pr in ("advertising", "conn-setup") and not hook:
                    exp = "the next advertising event / CONNECT_IND retry connects; link held" if f != "dup" else exp
                fault = (flt or {}) | ({"action": act} if act else {}) | ({"delay_us": dly} if dly else {})
                out.append(case(cid, req, f"{spec}; {fs}", "pdu-fault", pr, f, f"{pdu} ({who}->)", exp, hook=hook,
                                plan=plan_of(run if isinstance(run, list) else [], connects=2 if pr == "conn-setup" else 1),
                                imp=imp_yaml(faults=[fault]) if not hook else "", secs=12,
                                judge={"proc": pr, "must": f != "dup" or True, "fault": True}))
    # 2. procedure x loss/corrupt/burst probability x direction x seed
    for pr, (spec, req, pdus, run, _) in PROCS.items():
        if pr in ("advertising",):
            continue
        for kind, p, d, s in itertools.product(("loss", "corrupt"), loss, DIRS, seeds):
            if p == 0 and (kind, d) != ("loss", "both"):
                continue
            exp = "procedure completes, or link ends with 0x08 / 0x22 only; never 0x3D (MIC); SN/NESN never violated"
            cid = f"LOSS/{pr}/{kind}{int(p * 100)}/{d}/s{s}"
            if isinstance(run, str):
                out.append(case(cid, req, f"{spec}; 4.5.9; 5.2", "loss", pr, kind, f"{d} p={p}", exp, hook=run))
                continue
            r = {"kind": kind, "probability": p, "from": 0 if pr == "conn-setup" else 1.5} | DIRS[d]
            out.append(case(cid, req, f"{spec}; 4.5.9; 5.2", "loss", pr, kind, f"{d} p={p}", exp, plan=plan_of(run),
                            imp=imp_yaml(rules=[r]) if p else "", secs=16, seed=s,
                            judge={"proc": pr, "must": p == 0, "sn": kind == "loss" and d != "p2c"}))
    for (pgb, pbg), d, s in itertools.product(((.02, .25), (.05, .1), (.1, .05)) if full else ((.05, .1),), DIRS, seeds):
        mean = pgb / (pgb + pbg)
        r = {"kind": "burst", "p_good_bad": pgb, "p_bad_good": pbg, "loss_good": 0.0, "loss_bad": 1.0, "from": 1.5} | DIRS[d]
        out.append(case(f"LOSS/burst-gb{int(pgb * 100)}-bg{int(pbg * 100)}/{d}/s{s}", "FM-LOSS", "4.5.2, 4.5.9", "loss", "data-md",
                        "burst", f"{d} GE mean loss {mean:.0%}, mean burst {1 / pbg:.0f} PDUs",
                        "link holds or ends 0x08 only; every ATT response once, in order; SN/NESN never violated",
                        plan=plan_of(PROCS["data-md"][3]), imp=imp_yaml(rules=[r]), secs=16, seed=s,
                        judge={"proc": "data-md", "must": False, "sn": d != "p2c"}))
    # 3. instants
    for off, w, s in itertools.product(range(-4, 5) if full else (-1, 0, 1), (1, 3), seeds[:3] if full else seeds):
        out.append(case(f"INST/conn-update/mute{w}@{off:+d}/s{s}", "CON-9", "5.1.1, 5.5.1, 4.5.2", "instant", "conn-update", "mute",
                        f"DUT deaf {w} ev at instant{off:+d}",
                        "link continues on the new parameters (the instant is applied even if the event is missed) or ends 0x08/0x28",
                        plan=plan_of([(2 * S, "update", (24, 0, 300))]), secs=12, seed=s, judge={"proc": "conn-update", "instant": (off, w)}))
    past = {"conn-update": (0x00, "01" + "0000" + "2800" + "0000" + "c800" + "0000"),  # the link's own 50 ms / 2 s, instant 0 = past
            "channel-map": (0x01, "ffffffff1f" + "0000"), "phy-update": (0x18, "0101" + "0000")}
    for pr in past:
        for when in ("past", "now", "0x7FFF ahead", "0x8000 ahead (wrap: past)"):
            pst = when.startswith("past") or "wrap" in when
            cid = f"INST/{pr}/instant-{when.split()[0]}{'-wrap' if 'wrap' in when else ''}"
            ok = when == "past"
            out.append(case(cid, PROCS[pr][1], "5.5.1, 2.4.2", "instant", pr, "instant", when,
                            "link ends 0x28 (Instant Passed)" if pst else "applied at the instant, link holds",
                            hook=None if ok else "event-counter", plan=plan_of([(2 * S, "ctrl", past[pr])]), secs=12,
                            judge={"reason": "0x28"}))
        for off, f in itertools.product((-1, 0, 1), ("drop", "corrupt")):
            out.append(case(f"INST/{pr}/{f}@{off:+d}", PROCS[pr][1], "5.5.1, 4.5.9", "instant", pr, f, f"event {off:+d} from instant",
                            "instant applied on schedule; link holds", hook="pdu-relative"))
    # 4. interruptions and power (power: entries apply at 1 ms slice boundaries: every power timing check allows +1 ms)
    for pr, (spec, req, pdus, run, _) in PROCS.items():
        for k in range(len(pdus) + 1):
            if isinstance(run, str) or pr in ("advertising", "conn-setup"):
                for f in ("off", "reset"):
                    out.append(case(f"PWR/central-{f}/{pr}/step{k}", "CON-17", "4.5.2", "power", pr, f"central-{f}", f"step {k}",
                                    "DUT ends the link after its supervision timeout, then advertises again",
                                    hook=run if isinstance(run, str) else "pdu-relative"))
                continue
            out.append(case(f"PWR/central-off/{pr}/step{k}", "CON-17", "4.5.2", "power", pr, "central-off", f"step {k} (+{k * 50} ms)",
                            "DUT ends the link after its supervision timeout (not before), then advertises again",
                            plan=plan_of(run), secs=16, judge={"readv": True, "power": ("peer", "off", k)}))
            out.append(case(f"PWR/central-reset/{pr}/step{k}", "CON-8", "4.5.2, 4.5.5", "power", pr, "central-reset",
                            f"step {k} (+{k * 50} ms)", "old link times out on the DUT; the central's new CONNECT_IND is answered",
                            plan=plan_of(run, connects=2), secs=16, judge={"reconnect": True, "power": ("peer", "reset", k)}))
    for when, run in (("advertising", []), ("connection", [(3 * S, "att", (5,))]), ("encryption", PROCS["enc-start"][3]),
                      ("instant", [(2 * S, "update", (24, 0, 300))]), ("termination", [(3 * S, "disconnect", ())])):
        for f in ("off", "reset"):
            out.append(case(f"PWR/dut-{f}/{when}", "CON-17", "4.5.2, 4.4.2", "power", when, f"dut-{f}", when,
                            "peer sees supervision timeout 0x08 (not before it, +1 ms); DUT boots, advertises, and a new connection works",
                            hook="peer-host"))  # power: off on machine dut also powers off the peer on it (scenario-power.md)
    for frac, s in itertools.product((.5, .9, 1.0, 1.1, 1.5) if full else (.9, 1.1), seeds[:3] if full else seeds):
        out.append(case(f"MUTE/dut/{int(frac * 100)}pctTO/s{s}", "CON-6" if frac < 1 else "CON-17", "4.5.2", "mute", "conn", "mute",
                        f"{frac} x supervision timeout",
                        "link holds" if frac < 1 else "either (boundary)" if frac == 1 else "peer ends 0x08; DUT advertises again",
                        plan=plan_of([(4 * S, "att", (5,))]),
                        imp=imp_yaml(mute=[{"machine": "dut", "from": 4, "to": round(4 + frac * TO / S - .05, 3)}]),
                        secs=12, seed=s, judge={"mute": frac}))
    # 5. clock: DUT radio clockPpm, peer clock_ppm the other way, SCA the peer declares
    sca_of = lambda ppm: next(i for i, lo in enumerate((251, 151, 101, 76, 51, 31, 21, 0)) if ppm >= lo)  # Table 2.2
    for ppm, sca in itertools.product((0, 50, 250, 500) if full else (0, 250), ("match", "under")):
        if ppm == 0 and sca == "under":
            continue
        for sign in ((1, -1) if ppm else (1,)):
            p = sign * ppm
            out.append(case(f"CLK/dut{p:+d}-peer{-p:+d}ppm/sca-{sca}", "CLK-1", "4.2.2, 4.2.4, 4.5.7", "clock", "conn", "ppm",
                            f"DUT {p:+d} ppm, central {-p:+d} ppm, SCA {sca}",
                            "link held 10 s with anchors drifting inside the window widening" if sca == "match"
                            else "SCA under-reported: link may be lost (0x08 only); no crash, DUT advertises again",
                            plan=plan_of([(3 * S, "att", (20,))], attrs={"clock_ppm": -p, "sca": sca_of(ppm) if sca == "match" else 7}),
                            secs=14, judge={"proc": "data-md", "must": sca == "match", "ppm": p}))
    # 6. soak
    for s in seeds[:2 if full else 0]:
        out.append(case(f"SOAK/600s-loss5/s{s}", "FM-SOAK", "4.5.2, 4.5.9, Vol 6 Part E 1", "soak", "data-md", "loss", "600 s, 5 %",
                        "encrypted link held 10 min under 5 % loss: no disconnect, no MIC failure, every ATT response once",
                        plan=plan_of([(1 * S, "pair", ())] + [(10 * S, "att", (20,))] * 55),
                        imp=imp_yaml(rules=[{"kind": "loss", "probability": .05, "from": 3}]), secs=620, seed=s,
                        judge={"sn": True, "soak": True}))
    # 7. adversarial peer
    adv = [
        ("unknown-opcode", "CON-12", "2.4.2.8", "LL_UNKNOWN_RSP with UnknownType 0xFE", ("ctrl", (0xFE, ""))),
        ("rsp-without-req", "CON-13", "5.2, 2.4.2", "unexpected LL_FEATURE_RSP ignored or LL_UNKNOWN_RSP; link holds",
         ("ctrl", (0x09, "0100000000000000"))),
        ("ctrl-len-short", "CON-13", "2.4.2", "LL_LENGTH_REQ 1 octet short: ignored or LL_UNKNOWN_RSP; link holds", ("pdu", ("03081400",))),
        ("ctrl-len-long", "CON-13", "2.4.2", "LL_PING_REQ 4 octets long: ignored or LL_UNKNOWN_RSP; link holds", ("pdu", ("030512" + "00" * 4,))),
        ("start-enc-rsp-unsolicited", "CON-13", "5.1.3.1", "out of order: ignored, LL_UNKNOWN_RSP / LL_REJECT_EXT_IND, or DUT "
         "terminates; never a hang (0x08)", ("ctrl", (0x06, ""))),
        ("length-req-illegal", "CON-11", "5.1.9, 4.5.10", "values < 27: link holds", ("ctrl", (0x14, "0a000a000a000a00"))),
        ("data-len-over-max", "CON-13", "4.5.10", "251-octet payload before any length update: dropped, link holds", ("pdu", ("02fb" + "00" * 251,))),
        ("llid-reserved", "CON-13", "2.4", "LLID 0 PDU ignored; link holds", ("pdu", ("0000",))),
        ("sn-replay", "CON-3", "4.5.9", "PDU repeated with the old SN (keep_seq): acked, not delivered twice; link holds",
         ("pdu", ("0103" + "0c0000", True))),
    ]
    for name, req, spec, exp, step in adv:
        out.append(case(f"ADV/{name}", req, spec, "adversarial", "conn", "raw", name, exp,
                        plan=plan_of([(2 * S, *step), (3 * S, "att", (3,))]), secs=10,
                        judge={"hold": True, "unknown": 0xFE if name == "unknown-opcode" else None,
                               "dut_may_end": name.startswith("start-enc")}))
    out.append(case("ADV/second-update-before-instant", "CON-13", "5.1.1, 5.3", "adversarial", "conn-update", "collision",
                    "two LL_CONNECTION_UPDATE_IND before the first instant", "link ends 0x2A/0x23, or holds", hook="event-counter"))
    out.append(case("ADV/collision-update-vs-dut-proc", "CON-13", "5.3", "adversarial", "conn-update", "collision",
                    "peer update at connect, during the DUT's own first procedures",
                    "both procedures complete or one is rejected with 0x23/0x2A; link holds",
                    plan={"connects": 1, "steps": [(1, "update", UPD), (1, "param_req", (24, 24, 0, 300))]}, secs=10,
                    judge={"collision": True}))
    edge = [("interval-min", "7.5 ms", {"conn_interval": 6}), ("interval-max", "4 s", {"conn_interval": 3200, "conn_timeout": 3200}),
            ("winoffset-eq-interval", "WinOffset = connInterval", {"win_offset": 24}),
            ("winsize-max", "WinSize = 8 (10 ms)", {"win_size": 8}),
            ("latency-max", "latency 499 at 30 ms, timeout 32 s", {"conn_latency": 499, "conn_timeout": 3200}),
            ("timeout-min", "timeout 70 ms > 2 x 30 ms", {"conn_timeout": 7}), ("timeout-max", "32 s", {"conn_timeout": 3200}),
            ("chmap-2ch", "2 used channels (0, 1)", {"channel_map": 3}), ("hop-5", "hop 5", {"hop": 5}), ("hop-16", "hop 16", {"hop": 16}),
            ("csa2", "ChSel=1", {"chsel": True})]
    for name, what, attrs in edge:
        out.append(case(f"ADV/connect-{name}", "CON-15", "2.3.3.1, 4.5.3", "adversarial", "conn-setup", "params", what,
                        "connection established and held 10 s with these parameters",
                        plan={"connects": 1, "attrs": attrs, "steps": [(3 * S, "att", (3,))]}, secs=14 if name != "interval-max" else 20,
                        judge={"hold": True, "need_answer": True}))
    if not full:  # CI subset: one fault kind per PDU, both-direction loss, first and last power step
        out = [c for c in out if c["hook"] or not (
            (c["family"] == "pdu-fault" and c["fault"] != "drop") or
            (c["family"] == "loss" and not c["point"].startswith("both")) or
            (c["family"] == "power" and c["point"].startswith("step") and not c["point"].startswith(("step 0", "step 2 ")))
            or (c["family"] == "power" and "-reset" in c["fault"] and c["point"].startswith("step")))]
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
    chk = {"conn-update": last_update_held, "param-req": C.chk_con10, "enc-start": C.chk_enc1, "termination": C.chk_con7,
           "conn-setup": C.chk_con1}.get(pr)
    if pr == "enc-restart":
        return (C.P, "") if len(r.at("encrypted")) >= 2 else (C.F, f"{len(r.at('encrypted'))} encryption events, want 2")
    if pr == "data-md":
        got = [int(w.split()[1]) for _, w in r.ev if w.startswith("att-rsp")]
        if got != list(range(1, len(got) + 1)):
            return C.F, f"ATT responses out of order or repeated: {got[:12]}"
        n = sum(int(w.split("[")[1].rstrip("]")) for _, w in r.ev if w.startswith("do att"))
        return (C.P, f"{len(got)} responses") if len(got) == n else (C.F, f"{len(got)}/{n} responses")
    if chk:
        return chk(r)
    want = PROCS.get(pr, (0, 0, 0, 0, None))[4]
    if want:
        t0 = 0 if pr == "version-exch" else min((t for t, w in r.ev if w.startswith("do ctrl")), default=0)  # 5.1.5: one per link
        got = [o for t, o, _ in dut_ops(r) if t > t0 and o in want]
        return (C.P, f"DUT replied 0x{got[0]:02x}") if got else (C.F, f"no DUT reply in {[hex(o) for o in want]}")
    return C.P, "link held"


def last_update_held(r):
    """5.1.1 for the last LL_CONNECTION_UPDATE_IND: from 1 s after it, the DUT answers events no closer than the new interval."""
    aa = next(iter(r.links))
    ind = [p for t, o, p in C.ll_ops(r, aa, "peer") if o == 0x00]
    if not ind:
        return C.NR, "no LL_CONNECTION_UPDATE_IND on air"
    itvl = int.from_bytes(ind[-1][2][6:8], "little") * 1250
    ev = [e[0][0] for e in C.events(r.links[aa]) if e[0][0] > ind[-1][0] + S and r.dut_side(e)]
    gaps = [b - a for a, b in zip(ev, ev[1:])]
    if not gaps:
        return C.F, "no answered event after the instant"
    if min(gaps) < itvl - 100 or min(gaps) > itvl + 100:
        return C.F, f"DUT answers events {min(gaps)} us apart, new interval {itvl} us"
    return C.P, f"new interval {itvl} us held"


def last_dut_tx(r):
    return max((p[0] for pk in r.links.values() for e in C.events(pk) for p in r.dut_side(e)), default=None)


def readv(r, after):
    """DUT advertises again after a link it lost; not before TO since the last central packet it answered."""
    last_dut = last_dut_tx(r)
    adv = [p[0] for p in r.adv if p[0] > after and p[2][0] & 0xF in (0, 1, 2, 6)]
    if not adv:
        return C.F, "DUT never advertised again after the link was lost"
    if last_dut and adv[0] < last_dut + TO - 2 * MS:
        return C.F, f"DUT advertised {(adv[0] - last_dut) / 1e3:.0f} ms after its last answer (< supervision timeout {TO / 1e3:.0f} ms)"
    return C.P, f"advertising again {(adv[0] - (last_dut or after)) / 1e6:.2f} s after its last answer"


def dut_ops(r):
    return [(t, o, p) for aa in r.links for t, o, p in C.ll_ops(r, aa, "dut")]


def judge(c, log, fr, rc):
    if rc not in (0, 1) or "Traceback" in log:
        return C.F, f"sim exited {rc}" + (", peer script error" if "Traceback" in log else "")
    r, j = C.Run(log, fr), c["judge"]
    if "cal-failed" in j:
        return "skip (calibration)", j["cal-failed"]
    if not r.at("connect 1"):
        if j.get("dutpower") and j["dutpower"][1] == "advertising":
            return C.F, "peer never connected after the DUT's power cycle while advertising"
        return C.NR, "peer never connected"
    dis = [(t, w) for t, w in r.ev if w.startswith("disconnect")]
    planned = r.at("do disconnect") + r.at("do silent") + j.get("power_at", [])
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
        if dis and dis[0][0] < 4 * S:  # the mute starts at 4 s
            return C.NR, f"link lost before the mute: {dis[0][1]}"
        if f < 1:
            return (C.F, f"link lost under a mute shorter than the timeout: {dis[0][1]}") if dis else (C.P, "held")
        if not dis:
            return (C.P, "held (boundary)") if f == 1 else (C.F, "peer never ended the link though the DUT was mute > timeout")
        if f > 1 and "0x08" not in dis[0][1]:
            return C.F, f"peer ended with {dis[0][1]}, want 0x08"
        return readv(r, dis[0][0]) if f > 1 else (C.P, dis[0][1] + " (boundary)")
    if j.get("fault") and j["proc"] in ("conn-setup", "advertising"):  # a fault before the link exists: some link must come up
        up = [k for k, pk in r.links.items() if sum(bool(r.dut_side(e)) for e in C.events(pk)) >= 10]
        return (C.P, f"link {list(r.links).index(up[0]) + 1} of {len(r.links)} established") if up else \
            (C.F, f"no link established in {len(r.links)} CONNECT_IND(s): " + (dis[0][1] if dis else "no answer"))
    if j.get("dutpower"):
        f, when = j["dutpower"]
        if when == "advertising":
            return (C.P, "connected after the power cycle") if r.links else (C.F, "no link after the power cycle")
        t0 = j["power_at"][0]
        early = [w for t, w in dis if t < t0]
        if early:
            return C.NR, f"link ended before the power event: {early[0]}"
        if not dis:
            return C.F, "peer never lost the link though the DUT lost power"
        if when != "termination":
            if "0x08" not in dis[0][1]:
                return C.F, f"peer ended with {dis[0][1]}, want 0x08 (DUT lost power)"
            last = last_dut_tx(r) or t0
            if dis[0][0] < last + TO - 1 * MS:
                return C.F, f"peer declared the link lost {(dis[0][0] - last) / 1e3:.0f} ms after the DUT's last packet (< timeout)"
        return (C.P, f"{dis[0][1]}, then reconnected") if r.at("connect 2") else (C.F, "no new connection after the DUT came back")
    if j.get("readv") or j.get("reconnect"):
        t0 = j["power_at"][0]
        if sum(bool(r.dut_side(e)) for pk in r.links.values() for e in C.events(pk) if e[0][0] < t0) < 10:
            return C.NR, "no established link (10 answered events) before the central lost power"
        if [w for t, w in dis if t < t0] or (r.at("do disconnect") and min(r.at("do disconnect")) < t0):
            return C.NR, "link ended before the central lost power"
        if j.get("reconnect"):
            return (C.P, "DUT answered the reset central's new CONNECT_IND") if r.at("connect 2") else \
                (C.F, "no second connection after the central reset")
        return readv(r, t0)
    unplanned = [w for t, w in dis if not planned or t < min(planned)]
    if j.get("proc") == "enc-restart" and unplanned and "0x06" in unplanned[0]:
        return C.NR, "re-encryption refused 0x06 (the host kept no LTK: no bond), restart not exercised"
    if j.get("reason"):
        if not dis:
            return C.F, f"link held: an instant in the past must end it with {j['reason']} (5.5.1)"
        return (C.P, dis[0][1]) if j["reason"] in dis[0][1] else (C.F, f"ended {dis[0][1]}, want {j['reason']} (Instant Passed)")
    if j.get("hold"):
        if j.get("need_answer") and not any(r.dut_side(e) for pk in r.links.values() for e in C.events(pk)):
            return C.F, "CONNECT_IND never answered"
        if unplanned and not (j.get("dut_may_end") and "0x08" not in unplanned[0]):
            return C.F, f"link lost: {unplanned[0]}"
        if j.get("unknown") is not None:
            u = [p for _, o, p in dut_ops(r) if o == 0x07]
            if not u:
                return C.F, "no LL_UNKNOWN_RSP to opcode 0xFE (2.4.2.8)"
            if len(u[0][2]) < 4 or u[0][2][3] != j["unknown"]:
                return C.F, f"LL_UNKNOWN_RSP UnknownType {u[0][2][3:4].hex()} != fe"
        got = [w for _, w in r.ev if w.startswith("att-rsp")]
        if len(got) != len(set(got)):
            return C.F, f"ATT response delivered twice: {got}"
        return C.P, "link held" + (f", {unplanned[0]}" if unplanned else "")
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
        return last_update_held(r)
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
    j = c["judge"]
    if "instant" in j or "power" in j or "dutpower" in j:
        c = place(c, elf, out)
    try:
        log, fr, rc = run1(c, elf, d)
    except SystemExit as e:  # the scenario does not build: this `sim` predates a key the case needs (faults:, power:, ...)
        return "skip (peer: sim too old)", str(e).splitlines()[-1][:160]
    if isinstance(rc, tuple):  # C.model_gap: the simulator did not carry the run
        return rc
    v = judge(c, log, fr, rc)
    for f in ("frames.txt", "console.txt"):  # captures add up over thousands of cases: keep only failures
        if v[0] != C.F:
            (d / f).unlink(missing_ok=True)
    return v


CAL, CAL_LOCK = {}, threading.Lock()


def calibrate(c, elf, out):
    """An unimpaired run of the same plan and seed: the virtual times faults and power events are placed at. Read from the
    peer's events and the central's packets only."""
    key = (str(elf), c["seed"], repr(c["plan"]))
    with CAL_LOCK:
        if key not in CAL:
            d = out / f"cal-{len(CAL)}"
            d.mkdir(parents=True, exist_ok=True)
            log, fr, _ = run1(dict(c, imp="", power=None, ppm=0), elf, d)
            CAL[key] = C.Run(log, fr)
            (d / "frames.txt").unlink(missing_ok=True)
            (d / "console.txt").unlink(missing_ok=True)
        return CAL[key]


def instant_time(r, which=-1):
    """The old-schedule anchor of the last update's instant, from the central's own anchors (it applies the instant itself)."""
    if not r.links:
        return None
    aa = next(iter(r.links))
    ind = [t for t, o, _ in C.ll_ops(r, aa, "peer") if o == 0x00]
    if not ind:
        return None
    anchors = [e[0][0] for e in C.events(r.links[aa]) if e[0][0] > ind[which]]
    for a, b in zip(anchors, anchors[1:]):
        if b - a < 45 * MS:  # first 30 ms gap: the old (50 ms) schedule's instant anchor is 50 ms after a
            return a + 50 * MS
    return None


def place(c, elf, out):
    r, j = calibrate(c, elf, out), dict(c["judge"])
    c = dict(c, judge=j)
    if "instant" in j:
        t = instant_time(r)
        if t is None:
            j["cal-failed"] = "no instant in the unimpaired run"
            return c
        off, w = j["instant"]
        lo = t + off * 50 * MS - 25 * MS
        return dict(c, imp=imp_yaml(mute=[{"machine": "dut", "from": round(lo / S, 4), "to": round((lo + w * 50 * MS) / S, 4)}]))
    if "power" in j:
        who, act, k = j["power"]
        acts = [t for t, w in r.ev if w.startswith("do ")]
        if not acts:
            j["cal-failed"] = "the procedure never started in the unimpaired run"
            return c
        t = acts[-1] + k * 50 * MS + 1 * MS  # step k = k events (50 ms) after the procedure starts
        j["power_at"] = [t]
        return dict(c, power=[{"peer": PE, "action": act, "at": round(t / S, 4)}])
    f, when = j["dutpower"]
    if when == "advertising":
        t = 500 * MS
    else:
        if not r.at("connect 1"):
            j["cal-failed"] = "no connection in the unimpaired run"
            return c
        if when == "connection":
            t = r.at("do att")[0] + 20 * MS
        elif when == "encryption":
            aa = next(iter(r.links), None)
            enc = [t for t, o, _ in C.ll_ops(r, aa, "peer") if o == 0x03] if aa else []
            if not enc:
                j["cal-failed"] = "no LL_ENC_REQ in the unimpaired run"
                return c
            t = enc[0] + 1 * MS
        elif when == "instant":
            t = instant_time(r)
            if t is None:
                j["cal-failed"] = "no instant in the unimpaired run"
                return c
        else:
            t = r.at("do disconnect")[0] + 5 * MS
    j["power_at"] = [t]
    ev = [{"machine": "dut", "action": "off", "at": round(t / S, 4)}, {"machine": "dut", "action": "on", "at": round(t / S + .5, 4)}] \
        if f == "off" else [{"machine": "dut", "action": "reset", "at": round(t / S, 4)}]
    return dict(c, power=ev)


def run1(c, elf, d):
    (d / "peer.py").write_text(f"PLAN = {c['plan']!r}\n" + (C.HERE / "conformance_peer.py").read_text())
    (d / "dut.board").write_text(f'peer: Wireless.ScriptedBlePeer @ sysbus 0x21000000\n    file: "{d}/peer.py"\n')
    ppm = c["judge"].get("ppm", 0) if c.get("ppm", 1) else 0
    pw = "".join("  - {" + ", ".join(f"{k}: {v}" for k, v in e.items()) + "}\n" for e in c.get("power") or [])
    (d / "s.yaml").write_text(f"machines:\n  dut: {{mcu: {MCU}, elf: {elf}, overlay: {d}/dut.board"
                              + (f", clockPpm: {ppm}" if ppm else "") + "}\nmedia:\n"
                              f"  - type: ble\n    connect: [dut.radio, {PE}]\n{c['imp']}" + (f"power:\n{pw}" if pw else "")
                              + f"seed: {c['seed']}\n")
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
    ap.add_argument("--chip", default="esp32c3", choices=[k for k, v in C.MCU.items() if v])
    ap.add_argument("elf", nargs="?")
    a = ap.parse_args()
    global MCU
    MCU = C.MCU[a.chip]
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
        if r["family"] in ("loss", "instant", "clock") and r["verdict"] == C.P and "ended" in r["note"] and base.get(r["proc"]) != C.P:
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
