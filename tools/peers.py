#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Poke a BLE controller ELF by hand with one of the link-layer test peers (table: docs/peers.md).

Every role is tools/conformance_peer.py (a simulator ScriptedBlePeer, public API only) with a preset PLAN, plus scenario
knobs (clock drift, power events, medium faults) from tools/fault_matrix.py. Prints the peer's EV lines; the air log is
OUT/frames.txt. Same black box as the test runners: nothing reads the firmware.

usage: peers.py ROLE ELF [--attr k=v ...] [--step MS:ACTION:JSONARGS ...] [--swallow OP ...] [--crc FRAC] [--late US]
                [--ppm PPM] [--dut-ppm PPM] [--power WHO:ACTION@SEC ...] [--secs N] [--seed N] [--out DIR]
  ROLE  central | hostile | peripheral | scanner | ext-advertiser   (the last two need simulator hooks: they say which)
  e.g.  peers.py central dut.elf --attr conn_interval=6 --step '2000:ctrl:[18,""]'      # 7.5 ms link, LL_PING_REQ at 2 s
        peers.py hostile dut.elf --crc 0.5 --ppm 250                                      # abuse + CRC window + drift
"""
import argparse, copy, json, pathlib, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import fault_matrix as FM  # noqa: E402

S = FM.S
HOSTILE = [(2 * S, "ctrl", (0xFE, "")), (300_000, "pdu", ("03081400",)), (300_000, "pdu", ("030512" + "00" * 4,)),
           (300_000, "pdu", ("0005" + "0401000100",)), (300_000, "pdu", ("0a050401000100", True)),
           (300_000, "pdu", ("0a050401000100", True)), (300_000, "ctrl", (0x06, "")), (300_000, "pdu", ("02fb" + "00" * 251,)),
           (1 * S, "att", (3,))]  # unknown opcode, short/long CtrData, LLID 0, SN replay x2, out-of-order, over-length data
ROLES = {"central": {"connects": 1, "steps": []}, "hostile": {"connects": 1, "steps": HOSTILE},
         "peripheral": {"connects": 0, "steps": []}}
NEEDS = {"scanner": "scan-req (simulator issue 5428)", "ext-advertiser": "raw-adv (simulator issue 5497)"}


def build(a):
    """argparse namespace -> a fault_matrix case (plan, impairment, power, DUT ppm)."""
    p = copy.deepcopy(ROLES[a.role])
    p["steps"] += [(int(ms) * 1000, act, tuple(json.loads(args or "[]"))) for ms, act, args in
                   (s.split(":", 2) + [""] * (2 - s.count(":")) for s in a.step)]
    p["attrs"] = {k: json.loads(v) for k, v in (x.split("=", 1) for x in a.attr)} | ({"clock_ppm": a.ppm} if a.ppm else {})
    if a.swallow:
        p["swallow"] = [int(x, 0) for x in a.swallow]
    rules = [{"kind": "corrupt", "probability": 1.0, "from": 4, "to": round(4 + a.crc * 4, 3)}] if a.crc else []
    faults = [{"action": "delay", "sender": FM.PE, "adv": "false", "nth": 60, "delay_us": a.late}] if a.late else []
    power = [{"machine" if w == "dut" else "peer": "dut" if w == "dut" else FM.PE, "action": act, "at": float(t)}
             for w, act, t in (x.replace("@", ":").split(":") for x in a.power)]
    return FM.case("peer", "-", "-", "-", "-", "-", "-", "-", plan=p, imp=FM.imp_yaml(rules, faults), secs=a.secs, seed=a.seed,
                   judge={"ppm": a.dut_ppm}, power=power)


def args(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("role", choices=list(ROLES) + list(NEEDS))
    ap.add_argument("elf")
    for k in ("attr", "step", "swallow", "power"):
        ap.add_argument(f"--{k}", action="append", default=[])
    ap.add_argument("--crc", type=float, help="every packet's CRC bad from 4 s for FRAC x the 4 s default timeout")
    ap.add_argument("--late", type=int, help="the 60th central data packet goes US late")
    ap.add_argument("--ppm", type=float, help="peer clock error")
    ap.add_argument("--dut-ppm", type=float, default=0)
    ap.add_argument("--secs", type=int, default=10)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out")
    return ap.parse_args(argv)


def selftest():
    c = build(args(["central", "x.elf", "--attr", "conn_interval=6", "--step", '2000:ctrl:[18,""]', "--step", "3000:disconnect",
                    "--ppm", "50", "--crc", ".5", "--power", "dut:reset@3.5", "--swallow", "0x08"]))
    assert c["plan"]["steps"] == [(2 * S, "ctrl", (18, "")), (3 * S, "disconnect", ())], c["plan"]
    assert c["plan"]["attrs"] == {"conn_interval": 6, "clock_ppm": 50} and c["plan"]["swallow"] == [8]
    assert "corrupt" in c["imp"] and c["power"] == [{"machine": "dut", "action": "reset", "at": 3.5}]
    assert build(args(["hostile", "x.elf"]))["plan"]["steps"][0] == (2 * S, "ctrl", (0xFE, ""))
    assert build(args(["peripheral", "x.elf"]))["plan"]["connects"] == 0


def main():
    selftest()
    a = args(sys.argv[1:])
    if a.role in NEEDS:
        sys.exit(f"{a.role}: no simulator hook yet: {NEEDS[a.role]}")
    out = pathlib.Path(a.out or tempfile.mkdtemp(prefix="peer-")).resolve()
    out.mkdir(parents=True, exist_ok=True)
    log, _, rc = FM.run1(build(a), pathlib.Path(a.elf).resolve(), out)
    print("\n".join(line for line in log.splitlines() if " EV " in line or "Traceback" in line or "Error" in line))
    print(f"sim exit {rc}; air log {out / 'frames.txt'}, console {out / 'console.txt'}")


if __name__ == "__main__":
    main()
