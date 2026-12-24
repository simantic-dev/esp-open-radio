#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Brute-force BLE link layer cases, enumerated from Core 6.0 Vol 6 Part B (not from any implementation).

Same black box as tools/fault_matrix.py (whose runner, scenario writer and judge this reuses): stimulus only from the
ScriptedBlePeer (tools/conformance_peer.py) and medium faults, verdicts only from peer events and the `--frames` air log.
Every case names its requirement (conformance row or R- ID) and spec section; its verdict follows from the spec text.
Cases a stimulus hook is missing for are generated and reported `skip (peer: <hook>)` (HOOKS). Model run, not silicon.

usage: ll_brute.py --quick|--full [--chip CHIP] [--role periph|central] [--control ELF] [--out DIR] [--only PREFIX] [--list] ELF
  --role  the DUT's role on the link: periph (default; the peer is the central) or central (the DUT scans and connects
          to an advertising peer, e.g. stock blecent). Cases of the other role are not run.
  Writes OUT/summary.md and OUT/cases.csv like fault_matrix.py. Exit 0 always: tools/sim_split.py is the gate.
"""
import argparse, itertools, pathlib, sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import conformance as C  # noqa: E402
import fault_matrix as FM  # noqa: E402

S, MS, PE, DU = C.S, C.MS, FM.PE, FM.DU
HOOKS = dict(FM.HOOKS, **{
    "raw-adv": "peer sends raw advertising-channel PDUs (any PDU type, length, TxAdd/RxAdd/ChSel, AUX_* chains, periodic "
               "trains), so a scanning/initiating DUT can be fed every Table 2.3 PDU, and CONNECT_IND bits beyond the attrs "
               "(simulator issue 5497)",
    "peer-phy": "peer follows an LL_PHY_UPDATE_IND (or CONNECT_IND on an AUX_ADV_IND) onto LE 2M / LE Coded S2/S8, with the "
                "PHY on --frames, so PHY procedures can complete and 2M/Coded timing be judged (simulator issue 5498)",
    "peer-timing": "peer anchor/response offset knob (place its packet x us from the anchor or from T_IFS), so window "
                   "widening and T_IFS +/- edges can be driven one packet at a time (simulator issue 5499)",
})

# LL control opcodes (2.4.2, Table 2.18) and CtrData length. Lengths after 0x29 are not asserted (None): those opcodes
# are swept at every length and judged only on link survival.
OPS = {0x00: ("CONNECTION_UPDATE_IND", 11), 0x01: ("CHANNEL_MAP_IND", 7), 0x02: ("TERMINATE_IND", 1), 0x03: ("ENC_REQ", 22),
       0x04: ("ENC_RSP", 12), 0x05: ("START_ENC_REQ", 0), 0x06: ("START_ENC_RSP", 0), 0x07: ("UNKNOWN_RSP", 1),
       0x08: ("FEATURE_REQ", 8), 0x09: ("FEATURE_RSP", 8), 0x0A: ("PAUSE_ENC_REQ", 0), 0x0B: ("PAUSE_ENC_RSP", 0),
       0x0C: ("VERSION_IND", 5), 0x0D: ("REJECT_IND", 1), 0x0E: ("PERIPHERAL_FEATURE_REQ", 8), 0x0F: ("CONNECTION_PARAM_REQ", 23),
       0x10: ("CONNECTION_PARAM_RSP", 23), 0x11: ("REJECT_EXT_IND", 2), 0x12: ("PING_REQ", 0), 0x13: ("PING_RSP", 0),
       0x14: ("LENGTH_REQ", 8), 0x15: ("LENGTH_RSP", 8), 0x16: ("PHY_REQ", 2), 0x17: ("PHY_RSP", 2), 0x18: ("PHY_UPDATE_IND", 4),
       0x19: ("MIN_USED_CHANNELS_IND", 2), 0x1A: ("CTE_REQ", 1), 0x1B: ("CTE_RSP", 0), 0x1C: ("PERIODIC_SYNC_IND", 34),
       0x1D: ("CLOCK_ACCURACY_REQ", 1), 0x1E: ("CLOCK_ACCURACY_RSP", 1), 0x1F: ("CIS_REQ", 35), 0x20: ("CIS_RSP", 8),
       0x21: ("CIS_IND", 15), 0x22: ("CIS_TERMINATE_IND", 3), 0x23: ("POWER_CONTROL_REQ", 3), 0x24: ("POWER_CONTROL_RSP", 4),
       0x25: ("POWER_CHANGE_IND", 4), 0x26: ("SUBRATE_REQ", 10), 0x27: ("SUBRATE_IND", 10), 0x28: ("CHANNEL_REPORTING_IND", 3),
       0x29: ("CHANNEL_STATUS_IND", 10)} | {o: (f"OP_{o:02X}", None) for o in range(0x2A, 0x3D)}
LAST_DEFINED = 0x3C  # LL_FRAME_SPACE_RSP (4.6.46); everything above is reserved for future use: LL_UNKNOWN_RSP (2.4.2.8)
VALID = {0x08: "0100000000000000", 0x0E: "0100000000000000", 0x0C: "0effff0000", 0x14: "fb004808fb004808", 0x16: "0101",
         0x0F: "18001800000058020000000000000000000000ffff", 0x1D: "00", 0x23: "01007f", 0x1A: "14"}  # well-formed CtrData
# replies the spec requires to a well-formed request in an idle link (5.1.x; 2.4.2.8 / 5.1.x: an unsupported procedure
# gets LL_UNKNOWN_RSP, a refused one LL_REJECT_EXT_IND). Keyed by DUT role: the peer sends the request.
MUST = {"periph": {0x08: (0x09,), 0x0C: (0x0C,), 0x12: (0x13, 0x07), 0x14: (0x15, 0x07), 0x16: (0x17, 0x07, 0x11),
                   0x0F: (0x10, 0x11, 0x07), 0x1D: (0x1E, 0x07), 0x23: (0x24, 0x07, 0x11), 0x1A: (0x1B, 0x07, 0x11),
                   0x03: (0x04, 0x0D, 0x11)},
        "central": {0x0E: (0x09, 0x07), 0x0C: (0x0C,), 0x12: (0x13, 0x07), 0x14: (0x15, 0x07), 0x16: (0x18, 0x07, 0x11),
                    0x0F: (0x00, 0x11, 0x07), 0x1D: (0x1E, 0x07), 0x23: (0x24, 0x07, 0x11), 0x1A: (0x1B, 0x07, 0x11)}}
IDLE = 30 * MS * 400 // 10  # the peer's default link: 30 ms interval, 4 s supervision timeout
# shortcut: links run on the peer's default CONNECT_IND (30 ms / 4 s); upgrade by sweeping the base link too
STATES = {"first": [], "idle": [], "in-update": [(2 * S, "update", (40, 0, 400))],
          "encrypted": [(1 * S, "pair", ())]}  # the stimulus goes 0 / 1 s / 30 ms / 2 s after the last of these
GAP = {"first": 0, "idle": 3 * S, "in-update": 30 * MS, "encrypted": 2 * S}
SCA_PPM = (500, 250, 150, 100, 75, 50, 30, 20)  # Table 2.2: worst case of each SCA value


def c(cid, req, spec, family, expect, role="periph", **kw):
    kw.setdefault("secs", 8)
    return FM.case(f"LL/{cid}", req, spec, family, family, kw.pop("fault", "-"), kw.pop("point", "-"), expect, role=role, **kw)


def plan(role, steps, **kw):
    return {"connects": 0 if role == "central" else 1, "steps": list(steps), **kw}


def pdu(op, n, payload=None):
    body = bytes.fromhex(payload) if payload is not None else bytes(n)
    body = (body + bytes(n))[:n]
    return f"03{n + 1:02x}{op:02x}{body.hex()}"


def ctrl_cases(full):
    out = []
    for role, state in itertools.product(("periph", "central"), STATES if full else ("idle",)):
        if role == "central" and state in ("in-update", "encrypted"):
            continue  # a peripheral peer cannot start a connection update or pairing
        for op in range(256 if full else 0x48):
            name, n = OPS.get(op, (f"RFU_{op:02X}", None))
            lens = sorted({0, 1, 26} | ({n - 1, n, n + 1} - {-1} if n is not None else set())) if full or op > LAST_DEFINED \
                else sorted({n, n + 1} - {None} if n is not None else {0})
            if not full and op > LAST_DEFINED and op not in (0x3D, 0x3F, 0x40, 0x47):
                continue
            for ln in lens:
                if ln > 26:
                    continue
                steps = STATES[state] + [(GAP[state], "pdu", (pdu(op, ln, VALID.get(op)),)), (1 * S, "att", (2,))]
                cid, spec = f"ctrl/{role}/{state}/{op:02x}-{name}/len{ln}", "2.4.2"
                if state == "encrypted":
                    out.append(c(cid, "ENC-2", "Vol 6 Part E 1; 5.1.3", "ctrl", "plaintext control PDU on an encrypted link: "
                                 "MIC check fails, DUT ends the link with 0x3D", role, plan=plan(role, steps), secs=10,
                                 judge={"ll": "end", "reason": 0x3D, "len": ln}))
                elif op > LAST_DEFINED:
                    out.append(c(cid, "CON-12", "2.4.2.8", "ctrl", f"LL_UNKNOWN_RSP UnknownType 0x{op:02x}; link holds", role,
                                 plan=plan(role, steps), judge={"ll": "reply", "want": (0x07,), "unknown": op}))
                elif op == 0x02 and ln == n:
                    out.append(c(cid, "CON-7", "5.1.6", "ctrl", "LL_TERMINATE_IND acknowledged, DUT silent on the link after",
                                 role, plan=plan(role, steps), judge={"ll": "terminated"}))
                elif op in MUST[role] and n is not None and ln >= n and state != "in-update":
                    # a CtrData longer than defined may be ignored or refused as unknown (stock answers LL_UNKNOWN_RSP)
                    want = MUST[role][op] + ((0x07,) if ln > n else ())
                    out.append(c(cid, "CON-13", spec, "ctrl", f"reply in {[hex(o) for o in want]}; link holds",
                                 role, plan=plan(role, steps), judge={"ll": "reply", "want": want, "any_time": op == 0x0C}))
                else:
                    out.append(c(cid, "CON-13", spec, "ctrl", "outcome not fixed by the spec: link holds or ends; "
                                 "the DUT advertises again after it ends", role, plan=plan(role, steps),
                                 judge={"ll": "hold-or", "allow": "any", "readv": True}))
                if full and n is not None and ln == n and state == "idle" and op in MUST[role]:
                    for f in ("drop", "corrupt"):  # the stimulus itself lost once: retransmitted, same reply (4.5.9)
                        out.append(c(f"{cid}/{f}", "CON-3", "4.5.9; 2.4.2", "ctrl", "retransmitted, same reply", role,
                                     plan=plan(role, steps), judge={"ll": "reply", "want": MUST[role][op]},
                                     imp=FM.imp_yaml(faults=[{"action": f, "sender": PE, "llid": 3, "opcode": hex(op)}])))
    return out


def connect_cases(full):
    """CONNECT_IND fields (2.3.3.1, 4.5.3-4.5.5), one at a time; the rest at the peer's defaults (30 ms, 4 s, WinSize 2)."""
    out = []
    ok = lambda v, lo, hi: lo <= v <= hi
    sweeps = {"conn_interval": range(0, 3210) if full else (5, 6, 7, 3200, 3201),
              "conn_latency": range(0, 520) if full else (0, 1, 132, 133, 499, 500),  # 133 > timeout/(2 interval) - 1 at 30 ms/4 s
              "conn_timeout": range(0, 3210) if full else (0, 9, 10, 11, 3200, 3201),
              "win_offset": range(0, 25) if full else (0, 1, 23, 24, 25),
              "win_size": range(0, 12) if full else (0, 1, 8, 9),
              "hop": range(0, 32) if full else (4, 5, 16, 17),
              "sca": range(0, 8)}
    for k, vals in sweeps.items():
        for v in vals:
            if full and k in ("conn_interval", "conn_timeout") and not (v < 12 or v > 3190 or v % 97 == 0):
                continue  # shortcut: full sweeps the ends and every 97th value of the 3200-wide ranges, upgrade with --only
            itv, lat, to = (v if k == "conn_interval" else 24), (v if k == "conn_latency" else 0), (v if k == "conn_timeout" else 400)
            legal = {"conn_interval": ok(v, 6, 3200), "conn_latency": ok(v, 0, 499) and (1 + v) * itv * 1.25 * 2 < to * 10,
                     "conn_timeout": ok(v, 10, 3200) and v * 10 > 2 * itv * 1.25, "win_offset": ok(v, 0, itv),
                     "win_size": ok(v, 1, min(8, itv - 1)), "hop": ok(v, 5, 16), "sca": True}[k]
            secs = 8 + (2 * itv * 1.25e-3 if k == "conn_interval" else 0)
            attrs = {k: v} | ({"conn_timeout": 3200} if k == "conn_interval" and v > 1000 else {})
            out.append(c(f"connect/{k}={v}", "CON-15" if legal else "INI-2", "2.3.3.1; 4.5.3-4.5.5", "connect",
                         "connection answered and held" if legal else "illegal field: link held, or no link and the DUT "
                         "advertises again; never stuck silent", plan=plan("periph", [(3 * S, "att", (2,))], attrs=attrs),
                         secs=int(secs), judge={"hold": True, "need_answer": True} if legal else {"ll": "illegal-connect"}))
    for n in (range(0, 38) if full else (0, 1, 2, 3, 9, 36, 37)):
        m = (1 << n) - 1
        out.append(c(f"connect/chmap-{n}ch", "CON-15" if n >= 2 else "INI-2", "2.3.3.1; 4.5.8", "connect",
                     "held on the channels given" if n >= 2 else "fewer than 2 channels: illegal (see above)",
                     plan=plan("periph", [(3 * S, "att", (2,))], attrs={"channel_map": m}),
                     judge={"hold": True, "need_answer": True, "chmap": m} if n >= 2 else {"ll": "illegal-connect"}))
    for bits in ((1 << 37), (1 << 39), (0x1F << 35)):
        out.append(c(f"connect/chmap-rfu-{bits:x}", "INI-2", "2.3.3.1", "connect", "RFU bits 37-39 set: illegal",
                     plan=plan("periph", [(3 * S, "att", (2,))], attrs={"channel_map": (1 << 37) - 1 | bits}),
                     judge={"ll": "illegal-connect"}))
    for ppm_i, sca in itertools.product((0, 1) if full else (0,), range(8)):  # 4.2.2/4.5.7: peer within its declared SCA
        ppm = SCA_PPM[sca] * (1, 2)[ppm_i]
        for sign in (1, -1):
            out.append(c(f"connect/sca{sca}-peer{sign * ppm:+d}ppm", "CLK-1", "4.2.2; 4.5.7", "clock",
                         "held: the central's clock is within the SCA it declared" if not ppm_i else
                         "central twice its declared SCA: may lose the link (0x08 only); no hang",
                         plan=plan("periph", [(2 * S, "att", (20,))], attrs={"sca": sca, "clock_ppm": sign * ppm}), secs=12,
                         judge={"hold": True, "need_answer": True} if not ppm_i else {"ll": "hold-or", "allow": (0x08,)}))
    return out


def proc_cases(full):
    """Procedures with parameter sweeps, collisions, response timeouts (5.1, 5.2, 5.3)."""
    out = []
    upd = [(6, 0, 10), (6, 0, 3200), (3200, 0, 3200), (24, 499, 3200), (24, 0, 400), (40, 4, 400)]
    bad = [(5, 0, 400), (3201, 0, 3200), (24, 500, 3200), (24, 0, 9), (24, 0, 3201), (24, 10, 50), (40, 0, 10)]
    for p in upd + bad:
        legal = p in upd
        out.append(c(f"update/{p[0]}-{p[1]}-{p[2]}", "CON-9", "5.1.1; 4.5.1-4.5.2", "proc",
                     "new parameters applied at the instant; link holds" if legal else
                     "illegal parameters: link holds, or ends and the DUT advertises again",
                     plan=plan("periph", [(2 * S, "update", p), (2 * S, "att", (2,))]), secs=10 + p[0] * 2 // 1000,
                     judge={"hold": True} if legal else {"ll": "hold-or", "allow": "any", "readv": True}))
    for ws, wo in itertools.product((1, 2, 8) if not full else range(1, 9), (0, 1, 23) if not full else range(0, 33)):
        legal = ws <= 8 and wo <= 32  # new interval 40: WinSize 1..min(8, 39), WinOffset 0..40 (5.1.1)
        out.append(c(f"update/win{ws}-off{wo}", "CON-9", "5.1.1", "proc", "held on the new window",
                     plan=plan("periph", [(2 * S, "update", (40, 0, 400, ws, wo)), (2 * S, "att", (2,))]), secs=10,
                     judge={"hold": True} if legal else {"ll": "hold-or", "allow": "any", "readv": True}))
    for p in [(24, 24, 0, 300), (6, 3200, 0, 3200), (40, 24, 0, 300), (5, 24, 0, 300), (24, 24, 500, 3200), (24, 24, 0, 9)]:
        legal = p[0] <= p[1] and p[0] >= 6 and p[1] <= 3200 and p[2] <= 499 and 10 <= p[3] <= 3200 and p[3] * 10 > (1 + p[2]) * p[1] * 2.5
        out.append(c(f"param-req/{'-'.join(map(str, p))}", "CON-10", "5.1.7", "proc",
                     "LL_CONNECTION_PARAM_RSP or LL_REJECT_EXT_IND" if legal else
                     "invalid parameters: LL_REJECT_EXT_IND 0x1E (Invalid LL Parameters) (5.1.7.1)",
                     plan=plan("periph", [(2 * S, "param_req", p)]),
                     judge={"ll": "reply", "want": (0x10, 0x11, 0x07)} if legal else {"ll": "reply", "want": (0x11,), "code": 0x1E}))
    for n in (range(2, 38) if full else (2, 3, 9, 20, 36, 37)):
        m = (1 << n) - 1 if n % 2 else int("01" * 19, 2) & ((1 << 37) - 1) >> max(0, 37 - 2 * n)
        m = m if bin(m).count("1") == n else (1 << n) - 1
        out.append(c(f"chmap/{n}ch", "CON-16", "5.1.2", "proc", "DUT transmits only on the new channels after the instant",
                     plan=plan("periph", [(2 * S, "chmap", (m,)), (2 * S, "att", (5,))]),
                     judge={"hold": True, "chmap": m, "chmap_after": 3 * S}))
    for m in (0, 1, (1 << 37) | 3):
        out.append(c(f"chmap/illegal-{m:x}", "CON-16", "5.1.2; 2.4.2.2", "proc", "illegal map: holds, or ends and the DUT advertises again",
                     plan=plan("periph", [(2 * S, "chmap", (m,)), (2 * S, "att", (2,))]), judge={"ll": "hold-or", "allow": "any", "readv": True}))
    # DLE (5.1.9, 4.5.10): legal requests answered with legal values
    for ro, rt, to, tt in itertools.product(*(((27, 251), (328, 2120, 17040), (27, 251), (328, 17040)) if not full else
                                              ((26, 27, 28, 251, 252), (327, 328, 2120, 17040, 17041), (27, 251), (328, 17040)))):
        legal = 27 <= ro <= 251 and 328 <= rt <= 17040
        args = b"".join(v.to_bytes(2, "little") for v in (ro, rt, to, tt)).hex()
        out.append(c(f"dle/{ro}-{rt}-{to}-{tt}", "CON-11", "5.1.9; 4.5.10", "proc",
                     "LL_LENGTH_RSP with legal values (or LL_UNKNOWN_RSP)" if legal else "illegal: holds, or ends and the DUT advertises again",
                     plan=plan("periph", [(2 * S, "ctrl", (0x14, args)), (1 * S, "att", (2,))]),
                     judge={"ll": "reply", "want": (0x15, 0x07), "dle": True} if legal else {"ll": "hold-or", "allow": "any", "readv": True}))
    for tx, rx in itertools.product(range(8) if full else (0, 1, 2, 4, 7), range(8) if full else (1, 3)):
        out.append(c(f"phy-req/tx{tx}-rx{rx}", "R-PROC-1", "5.1.10", "proc", "LL_PHY_RSP, LL_UNKNOWN_RSP or LL_REJECT_EXT_IND",
                     plan=plan("periph", [(2 * S, "ctrl", (0x16, f"{tx:02x}{rx:02x}"))]),
                     judge={"ll": "reply", "want": (0x17, 0x07, 0x11)}))
        out.append(c(f"phy-update/m{tx}-s{rx}", "R-PROC-1", "5.1.10", "proc", "PHY change to 2M/Coded on air", hook="peer-phy"))
    for bit in (range(64) if full else (0, 5, 14, 63)):
        out.append(c(f"feature/bit{bit}", "CON-5", "5.1.4", "proc", "LL_FEATURE_RSP", plan=plan("periph", [
            (2 * S, "ctrl", (0x08, (1 << bit).to_bytes(8, "little").hex()))]), judge={"ll": "reply", "want": (0x09,)}))
    for code in (range(256) if full else (0x00, 0x05, 0x13, 0xFF)):
        out.append(c(f"terminate/0x{code:02x}", "CON-7", "5.1.6", "proc", "acknowledged; DUT silent on the link after",
                     plan=plan("periph", [(2 * S, "ctrl", (0x02, f"{code:02x}"))]), judge={"ll": "terminated"}))
    out.append(c("enc/req-no-ltk", "ENC-1", "5.1.3.1", "proc", "no LTK: LL_REJECT_EXT_IND/LL_REJECT_IND 0x06 (after LL_ENC_RSP "
                 "or instead of it); link holds", plan=plan("periph", [(2 * S, "ctrl", (0x03, "00" * 22)), (2 * S, "att", (2,))]),
                 judge={"ll": "reply", "want": (0x0D, 0x11), "code": 0x06}))
    # 5.2: procedure response timeout. The peer swallows one control opcode; the procedure stalls; 40 s later 0x22.
    for op, why, steps in ((0x05, "START_ENC_REQ from the DUT never answered", [(1 * S, "pair", ())]),
                           (0x17, "the peer's PHY_REQ answered, no LL_PHY_UPDATE_IND sent", [(1 * S, "ctrl", (0x16, "0101"))]),
                           (0x10, "LL_CONNECTION_PARAM_RSP answered, no LL_CONNECTION_UPDATE_IND", [(1 * S, "ctrl", (0x0F, VALID[0x0F]))]),
                           (0x08, "DUT's LL_FEATURE_REQ never answered", []), (0x0C, "DUT's LL_VERSION_IND never answered", []),
                           (0x14, "DUT's LL_LENGTH_REQ never answered", []), (0x0F, "DUT's LL_CONNECTION_PARAM_REQ never answered", [])):
        out.append(c(f"prto/{op:02x}", "R-PROC-1", "5.2", "prto", f"{why}: DUT ends the link 0x22 40 s after its PDU",
                     plan=plan("periph", steps, swallow=[op]), secs=50,
                     judge={"ll": "prto", "op": op}))
    # 5.3 collisions: the peer starts two procedures in the same event
    procs = {"update": ("update", (40, 0, 400)), "param": ("param_req", (24, 24, 0, 300)), "chmap": ("chmap", (0x1FFFFFFF,)),
             "phy": ("ctrl", (0x16, "0101")), "dle": ("ctrl", (0x14, VALID[0x14])), "feat": ("ctrl", (0x08, VALID[0x08])),
             "ping": ("ctrl", (0x12, "")), "enc": ("pair", ())}
    for a, b in itertools.permutations(procs, 2) if full else (("update", "chmap"), ("chmap", "update"), ("param", "update"),
                                                               ("phy", "update"), ("dle", "ping")):
        out.append(c(f"collide/{a}+{b}", "CON-13", "5.3; 5.1", "collide",
                     "the peer breaks 5.3 (two procedures at once): any outcome, but the DUT recovers and advertises again",
                     plan=plan("periph", [(2 * S, *procs[a]), (1, *procs[b]), (2 * S, "att", (2,))]), secs=10,
                     judge={"ll": "hold-or", "allow": "any", "readv": True}))
    return out


def air_cases(full):
    """SN/NESN/MD (4.5.9, 4.5.6), CRC windows (3.1.1, 4.5.2), late central packets (4.5.7), adv/scan PDUs (hooks)."""
    out = []
    att = "04ff00ff00"  # ATT Find Information 0xFF..0xFF: its response ("att-rsp 255") is told apart from the att step's
    for sn, nesn, md, rep in itertools.product((0, 1), (0, 1), (0, 1), (1, 2, 3) if full else (1, 2)):
        h = 2 | nesn << 2 | sn << 3 | md << 4
        out.append(c(f"seq/sn{sn}-nesn{nesn}-md{md}-x{rep}", "CON-3", "4.5.9; 4.5.6", "seq",
                     "a repeat with an old SN is acked and not delivered twice; MD never stalls the link; link holds",
                     plan=plan("periph", [(2 * S, "pdu", (f"{h:02x}05{att}", True))] + [(30 * MS, "pdu", (f"{h:02x}05{att}", True))] * (rep - 1) +
                               [(1 * S, "att", (2,))]), judge={"hold": True, "sn": True}))
    for llid in (0,):
        out.append(c("seq/llid0", "CON-13", "2.4", "seq", "reserved LLID ignored; link holds",
                     plan=plan("periph", [(2 * S, "pdu", ("0005" + att,)), (1 * S, "att", (2,))]), judge={"hold": True}))
    for ln in ((28, 100, 251, 255) if full else (28, 251)):  # longer than the 27 octets in force before a length update
        out.append(c(f"seq/len{ln}-before-dle", "CON-13", "4.5.10", "seq", "dropped or accepted; link holds",
                     plan=plan("periph", [(2 * S, "pdu", (f"02{ln:02x}" + "00" * ln,)), (1 * S, "att", (2,))]), judge={"hold": True}))
    for d, frac in itertools.product(FM.DIRS, (.25, .5, .9, 1.1, 2) if full else (.5, 1.1)):
        r = {"kind": "corrupt", "probability": 1.0, "from": 4, "to": round(4 + frac * IDLE / S, 3)} | FM.DIRS[d]
        out.append(c(f"crc/{d}/{int(frac * 100)}pctTO", "R-PKT-2", "3.1.1; 4.5.2", "crc",
                     "every CRC bad for < timeout: link holds" if frac < 1 else "bad CRC past the timeout: holds or 0x08, then the DUT advertises again",
                     plan=plan("periph", [(5 * S + int(frac * IDLE), "att", (2,))] if frac < 1 else [(9 * S, "att", (1,))]),
                     imp=FM.imp_yaml(rules=[r]), secs=16,
                     judge={"mute": frac} if frac < 1 else {"ll": "hold-or", "allow": (0x08,), "readv": True}))
    for dly in ((1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048) if full else (2, 16, 64, 1024)):
        out.append(c(f"late/central+{dly}us", "R-CLK-3", "4.5.7; 4.2.4", "timing",
                     "answered (within 16 us + window widening)" if dly <= 16 else "answered or missed and retransmitted; link holds",
                     plan=plan("periph", [(3 * S, "att", (5,))]), secs=8,
                     imp=FM.imp_yaml(faults=[{"action": "delay", "sender": PE, "adv": "false", "nth": 60, "delay_us": dly}]),
                     judge={"ll": "late", "nth": 60, "must": dly <= 16}))
    for t in ("tifs-148", "tifs-152", "anchor-early-16"):
        out.append(c(f"late/{t}", "R-TIM-1", "4.1.1; 4.5.7", "timing", "edge of T_IFS / window", hook="peer-timing"))
    # advertising channel: every PDU type x length x TxAdd/RxAdd towards a scanning/initiating DUT (2.3, 4.4.3, Table 4.4)
    for typ, ln, tx, rx in itertools.product(range(16), (0, 6, 37, 38, 255) if full else (6, 37), (0, 1), (0, 1)):
        out.append(c(f"adv/type{typ}-len{ln}-tx{tx}-rx{rx}", "R-PKT-7", "2.3; 4.4.3.7", "adv",
                     "legal PDUs reported to the host (or connected to), illegal ones ignored; no crash", role="central",
                     hook="raw-adv"))
    for what in ("ext-adv", "ext-connectable", "periodic", "aux-chain"):
        out.append(c(f"adv/{what}", "ADV-6", "4.4.2; 4.4.5", "adv", "scanning DUT follows the chain", role="central", hook="raw-adv"))
    for what in ("scan-req", "aux-scan-req", "scan-req-wrong-adva"):
        out.append(c(f"scan/{what}", "SCN-1", "4.4.2.4", "adv", "SCAN_RSP T_IFS after a SCAN_REQ to the DUT only", hook="scan-req"))
    return out


def generate(full):
    return ctrl_cases(full) + connect_cases(full) + proc_cases(full) + air_cases(full)


# ---------------------------------------------------------------- judging (peer events + air log only)
def after(r, t0):
    return [(t, o, p) for t, o, p in FM.dut_ops(r) if t > t0]


def judge(case, log, fr, rc):
    j = case["judge"]
    if j.get("chmap") is not None and j.get("hold"):
        v = _fm_judge(case, log, fr, rc)
        if v[0] != C.P:
            return v
        r = C.Run(log, fr)
        t0 = j.get("chmap_after", 0) + min(r.at("connect 1") or [0])
        chs = {p[5] for pk in r.links.values() for e in C.events(pk) if e[0][0] > t0 for p in r.dut_side(e) if p[5] is not None}
        off = sorted(ch for ch in chs if not j["chmap"] >> ch & 1)
        return (C.F, f"DUT used channels {off} outside the map") if off else (C.P, f"{len(chs)} channels, all in the map")
    if "ll" not in j:
        return _fm_judge(case, log, fr, rc)
    if rc not in (0, 1) or "Traceback" in log:
        return C.F, f"sim exited {rc}" + (", peer script error" if "Traceback" in log else "")
    r = C.Run(log, fr, dut_central=case["role"] == "central")
    if any(w.startswith("peer-error") for _, w in r.ev):
        return "skip (peer: refused)", next(w for _, w in r.ev if w.startswith("peer-error"))
    if not r.at("connect 1"):
        if j["ll"] == "illegal-connect":
            ind = [p[0] for p in r.adv if p[2][0] & 0xF == 5]
            if not ind:  # the peer never sent the CONNECT_IND: no stimulus, not a DUT verdict
                return C.NR, "no CONNECT_IND on air"
            readv = [p[0] for p in r.adv if ind and p[0] > ind[0] + 50 * MS and p[2][0] & 0xF in (0, 1, 2, 6)]
            return (C.P, "no link; advertising again") if readv else (C.F, "DUT neither answered nor advertised again")
        return C.NR, "peer never connected"
    dis = [(t, w) for t, w in r.ev if w.startswith("disconnect")]
    do = [t for t, w in r.ev if w.startswith("do ") and not w.startswith("do att")]  # the stimulus, not the follow-up ATT
    t0 = do[-1] if do else 0
    k = j["ll"]
    if k == "illegal-connect":
        return (C.P, "held") if not dis else (C.P, f"ended {dis[0][1]}")
    if k == "hold-or":
        bad = [w for _, w in dis if j["allow"] != "any" and not any(f"0x{a:02x}" in w for a in j["allow"]) and not r.at("do disconnect")]
        if bad:
            return C.F, f"link lost: {bad[0]}"
        if dis and j.get("readv"):
            v = FM.readv(r, dis[0][0])
            return v if v[0] != C.P else (C.P, f"{dis[0][1]}, {v[1]}")
        return C.P, dis[0][1] if dis else "held"
    if k == "end":
        if j["len"] == 0:  # 2.4: a zero-length control PDU is malformed and carries no MIC: no MIC claim made
            return (C.P, dis[0][1] if dis else "held") if not dis or "0x08" not in dis[0][1] else (C.F, "0x08: DUT went silent")
        want = f"0x{j['reason']:02x}"
        if not dis:
            return C.F, f"link held: a PDU failing the MIC must end it with {want}"
        return (C.P, dis[0][1]) if want in dis[0][1] else (C.F, f"ended {dis[0][1]}, want {want}")
    if k == "reply":
        got = [(o, p) for _, o, p in after(r, -1 if j.get("any_time") else t0 - 1) if o in j["want"]]  # 5.1.5: one VERSION_IND per link
        if not got:
            if dis and dis[0][0] < t0 + 1 * S:
                return C.F, f"no reply; link ended {dis[0][1]}"
            return C.F, f"no reply in {[hex(o) for o in j['want']]} (DUT sent {[hex(o) for _, o, _ in after(r, t0 - 1)][:6]})"
        o, p = got[0]
        if j.get("unknown") is not None and (len(p[2]) < 4 or p[2][3] != j["unknown"]):
            return C.F, f"LL_UNKNOWN_RSP UnknownType {p[2][3:4].hex()} != {j['unknown']:02x}"
        if j.get("code") is not None and o in (0x0D, 0x11):
            code = p[2][4] if o == 0x11 and len(p[2]) > 4 else p[2][3] if len(p[2]) > 3 else None
            if code != j["code"]:
                return C.F, f"reject code 0x{code or 0:02x}, want 0x{j['code']:02x}"
        if j.get("dle") and o == 0x15:
            v = [int.from_bytes(p[2][i:i + 2], "little") for i in (3, 5, 7, 9)]
            if not (27 <= v[0] <= 251 and 328 <= v[1] <= 17040 and 27 <= v[2] <= 251 and 328 <= v[3] <= 17040):
                return C.F, f"illegal LL_LENGTH_RSP values {v}"
        if dis and not r.at("do disconnect") and "0x08" in dis[0][1]:
            return C.F, f"replied 0x{o:02x}, then link lost {dis[0][1]}"
        return C.P, f"replied 0x{o:02x}"
    if k == "terminated":
        aa = next(iter(r.links))
        ack = [p[0] for e in C.events(r.links[aa]) if e[0][0] > t0 for p in r.dut_side(e)]
        late = [t for t in ack if t > (ack[0] if ack else t0) + 200 * MS]
        return (C.F, f"DUT still answering {(late[-1] - t0) / 1e3:.0f} ms after LL_TERMINATE_IND") if late else \
            (C.P, "silent after the ack")
    if k == "late":  # 4.5.7: one central packet late by d; every central packet from 1 s on must still get its T_IFS answer
        fs = C.frames(fr)
        cen = [p for p in fs if p[1] != C.ADV_AA and p[4] == PE and p[0] > 1 * S]
        dut = [q[0] for q in fs if q[1] != C.ADV_AA and q[4] != PE]
        miss = [p[0] for p in cen if not any(0 < t - p[0] - C.air_us(p[3]) < 160 for t in dut[:])]
        if dis and not r.at("do disconnect"):
            return C.F, f"link lost: {dis[0][1]}"
        if j["must"] and miss:
            return C.F, f"{len(miss)} central packets unanswered, first at {miss[0]} us"
        return C.P, f"{len(cen) - len(miss)}/{len(cen)} central packets answered"
    if k == "prto":
        mine = [t for t, o, _ in after(r, 0) if o == j["op"]]  # the DUT PDU that leaves the procedure waiting on the peer
        sw = r.at(f"swallow 0x{j['op']:02x}")
        start = (sw or mine or [None])[0]
        if start is None:
            return C.NR, f"DUT never sent 0x{j['op']:02x}"
        if not dis:
            return C.F, "link held past 40 s with the procedure stalled"
        dt = (dis[0][0] - start) / S
        if "0x22" not in dis[0][1]:
            return C.F, f"ended {dis[0][1]} after {dt:.1f} s, want 0x22"
        return (C.P, f"0x22 after {dt:.2f} s") if 39.9 <= dt <= 41.5 else (C.F, f"0x22 after {dt:.2f} s, want 40 s")
    return C.F, f"unknown judge {k}"


_fm_judge = FM.judge


def selftest():
    assert pdu(0x0C, 5, "0effff0000") == "03060c0effff0000" and pdu(0xFE, 0) == "0301fe"
    ids = [x["id"] for x in generate(True)]
    assert len(ids) == len(set(ids)), "case ids must be unique"
    q = generate(False)
    assert all(x["hook"] or x["plan"] for x in q) and {x["role"] for x in q} == {"periph", "central"}


def main():
    selftest()
    ap = FM.argparse.ArgumentParser(description=__doc__, formatter_class=FM.argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--quick", action="store_true")
    g.add_argument("--full", action="store_true")
    ap.add_argument("--role", default="periph", choices=("periph", "central"))
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--only")
    ap.add_argument("--control")
    ap.add_argument("--out")
    ap.add_argument("--chip", default="esp32c3")
    ap.add_argument("elf", nargs="?")
    a = ap.parse_args()
    cases = [x for x in generate(a.full) if (x["role"] == a.role or x["hook"]) and x["id"].startswith(f"LL/{a.only or ''}")]
    if a.list:
        for x in cases:
            print(x["id"], x["req"], x["spec"], f"skip (peer: {x['hook']})" if x["hook"] else "run", "--", x["expect"], sep="\t")
        print(f"{len(cases)} cases, {sum(not x['hook'] for x in cases)} runnable", file=sys.stderr)
        return
    FM.judge, FM.HOOKS, FM.generate = judge, HOOKS, lambda full: cases
    sys.argv = [sys.argv[0], "--full" if a.full else "--quick", *(["--control", a.control] if a.control else []),
                *(["--out", a.out] if a.out else []), "--chip", a.chip, a.elf]
    FM.main()  # same runner, summary.md and cases.csv; FM.selftest checks the ids of these cases too


if __name__ == "__main__":
    main()
