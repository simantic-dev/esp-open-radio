#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Blind BLE controller conformance: run an ELF on the `sim` simulator, stimulate it only from outside, print one row per requirement.

The ELF is a black box. Stimulus: a simulator ScriptedBlePeer on the air (tools/conformance_peer.py, public peer API only) and,
if the ELF answers HCI on UART1, a scripted HCI host. Verdicts come only from what the peer saw and the `--frames` air log,
never from the firmware's console or internal state. Requirements: docs/chips/ble-core-6.0-controller-requirements.md; each
row cites the Core spec section it checks (Vol 6 Part B unless named). A model run, NOT evidence about silicon (CONTRIBUTING.md).

usage: conformance.py --chip esp32c3|esp32s3|esp32s31 [--control ELF] [--out DIR] [--seeds N] ELF
  --control  a stock Espressif-controller image of the same app: a row it fails is labelled control-fails
  Verdicts: pass, FAIL, control-fails, not-reached (the ELF never did that, e.g. a peripheral never scans),
            skip (peer) (the peer or air log cannot do it yet; simulator issue), skip (no HCI), skip (model) (chip not runnable).
  Exit 0 always (report-only); SIM picks the `sim` command; GITHUB_STEP_SUMMARY gets the table if set.
"""
import argparse, concurrent.futures, os, pathlib, re, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent
MCU = {"esp32c3": "ESP32-C3", "esp32s3": "ESP32-S3", "esp32s31": None}
MODEL_GAP = "simulator issue 5361 (S31 IDF images do not boot)"
PEER_GAP = "simulator issue 5382"
FRAMES_GAP = "simulator issue 5383"
ADV_AA, T_IFS = 0x8E89BED6, 150

# id: (spec section, what is checked, scenario that exercises it or a skip reason)
REQS = {
    "ADV-1": ("2.1.2, 2.3", "advertising PDUs on the advertising access address 0x8E89BED6", "base"),
    "ADV-2": ("4.4.2.2.1", "advertising events advInterval + advDelay apart: interval >= 20 ms, advDelay 0..10 ms and not constant", "base"),
    "ADV-3": ("4.4.2.1", "PDUs of one advertising event at most 10 ms apart", "base"),
    "ADV-4": ("2.3.1.1, 4.6.14", "ADV_IND well formed (AdvA, 6..37 octets); ChSel=1 when FeatureSet bit 14 is set", "base"),
    "ADV-5": ("4.4.2", "advertiser leaves the Advertising state on a CONNECT_IND to it: no advertising PDU until the link ends", "base"),
    "CON-1": ("4.5.5", "peripheral answers in the first connection event", "base"),
    "CON-2": ("4.1.1", "T_IFS 150 us +/- 2 us on every response the DUT sends", "base"),
    "CON-3": ("4.5.9", "SN/NESN: DUT acknowledges every new central packet and retransmits only when not acknowledged", "base"),
    "CON-4": ("5.1.5", "Version Exchange: at most one LL_VERSION_IND per connection, answered if the central sent one", "base"),
    "CON-5": ("5.1.4", "Feature Exchange completes (LL_FEATURE_REQ -> RSP, or LL_PERIPHERAL_FEATURE_REQ -> RSP)", "base"),
    "CON-6": ("4.5.2", "unimpaired link held 8 s: no disconnect, no response gap longer than the supervision timeout", "base"),
    "CON-7": ("5.1.6", "ACL Termination: LL_TERMINATE_IND acknowledged, DUT silent on that access address afterwards", "base"),
    "CON-8": ("4.5.4, 4.5.5", "a second CONNECT_IND after the first link ends is answered (new link)", "base"),
    "CON-9": ("5.1.1", "Connection Update: DUT follows the new interval after the instant and the link survives", "update"),
    "CON-10": ("5.1.7, 5.2", "Connection Parameters Request: answered with LL_CONNECTION_PARAM_RSP, LL_REJECT_EXT_IND or LL_UNKNOWN_RSP", "update"),
    "CON-11": ("4.5.10, 5.1.9", "Data Length Update PDUs carry legal values (27..251 octets, 328..17040 us)", "base"),
    "CON-12": ("2.4.2.8", "LL_UNKNOWN_RSP to an unknown control opcode", PEER_GAP),
    "CON-13": ("2.4, 2.4.2", "malformed / out-of-order LL control PDUs do not break the link", PEER_GAP),
    "CON-14": ("4.5.8.3", "CSA#2 channel sequence on the data channels", FRAMES_GAP),
    "CON-15": ("4.5.3, 4.5.4", "first packet anywhere in a chosen transmit window (WinOffset/WinSize > minimum)", PEER_GAP),
    "CON-16": ("5.1.2", "Channel Map Update followed at the instant", PEER_GAP),
    "CON-17": ("4.5.2", "peripheral supervision timeout when the central falls silent", PEER_GAP),
    "ENC-1": ("5.1.3.1", "Encryption Start: LL_ENC_REQ -> LL_ENC_RSP, LL_START_ENC_REQ from the peripheral", "enc"),
    "ENC-2": ("5.1.3, Vol 6 Part E 1", "encrypted link held 8 s with no MIC failure (0x3D)", "enc"),
    "ENC-3": ("Vol 6 Part E 1, 4.5.9", "encrypted link under 5% packet loss: no MIC failure (lost packets are retransmitted, not re-counted)", "enc-loss"),
    "CLK-1": ("4.2.2, 4.2.4", "DUT sleep clock +500 ppm: three connects in a row succeed and hold", PEER_GAP),
    "CLK-2": ("4.2.1", "peer active clock offset (ppm) is tolerated", PEER_GAP),
    "SCN-1": ("4.4.3.2", "active scanner: SCAN_REQ T_IFS after ADV_IND", "scan"),
    "INI-1": ("4.4.4, 4.1.1", "initiator: CONNECT_IND T_IFS after ADV_IND", "scan"),
    "INI-2": ("2.3.3.1", "CONNECT_IND fields legal: WinSize 1..min(8, Interval-1), WinOffset 0..Interval, Interval 6..3200", "scan"),
    "INI-3": ("4.5.3", "central's first packet inside the transmit window", "scan"),
    "INI-4": ("4.5.1, 4.2.1", "central anchors connInterval apart within 50 ppm + 2 us", "scan"),
    "INI-5": ("4.5.2", "central ends the link when the peripheral falls silent, not before 6 events and not after 32 s", "scan"),
    "HCI-1": ("Vol 4 Part E 7.3.2", "HCI_Reset -> Command Complete, status 0", "hci"),
    "HCI-2": ("Vol 4 Part E 7.4.1", "Read Local Version Information -> Command Complete, status 0", "hci"),
    "HCI-3": ("Vol 4 Part E 7.4.6", "Read BD_ADDR -> Command Complete, status 0", "hci"),
    "HCI-4": ("Vol 4 Part E 7.8.3", "LE Read Local Supported Features Page 0 -> Command Complete, status 0", "hci"),
    "HCI-5": ("Vol 4 Part E 7.8.27", "LE Read Supported States -> Command Complete, status 0", "hci"),
    "HCI-6": ("Vol 4 Part E 7.8.14", "LE Read Filter Accept List Size -> Command Complete, status 0", "hci"),
    "HCI-7": ("Vol 4 Part E 4.5", "unsupported opcode -> status 0x01 Unknown HCI Command", "hci"),
}

S, MS = 1_000_000, 1000
# scenario: (peer plan, impairment yaml, virtual seconds)
SCEN = {
    "base":     ({"connects": 2, "watch_us": 2 * S, "steps": [(8 * S, "disconnect", ())]}, "", 16),
    "update":   ({"connects": 1, "steps": [(2 * S, "update", (40, 0, 200)), (3 * S, "param_req", (24, 24, 0, 300))]}, "", 12),
    "enc":      ({"connects": 1, "steps": [(1 * S, "pair", ())]}, "", 10),
    "enc-loss": ({"connects": 1, "steps": [(1 * S, "pair", ())]},
                 "    impairment:\n      rules:\n        - kind: loss\n          probability: 0.05\n          from: 4\n", 20),  # after encryption: SMP itself under loss is not this row
    "scan":     ({"connects": 0, "steps": [(3 * S, "silent", ())]}, "", 45),
}

HCI_CMDS = [("HCI-1", 0x0C03), ("HCI-2", 0x1001), ("HCI-3", 0x1009), ("HCI-4", 0x2003), ("HCI-5", 0x201C),
            ("HCI-6", 0x200F), ("HCI-7", 0x20FF)]
HCI_PEER = """
CMDS = %r
class Peer:
    def __init__(self, ctx):
        self.ctx, self.got, self.i = ctx, bytearray(), 0
        ctx.schedule_oneshot(1500000)
    def on_byte(self, b):
        self.got.append(b)
    def on_timer(self):
        if self.got:
            self.ctx.info("HCIRX " + bytes(self.got).hex()); self.got.clear()
        if self.i < len(CMDS):
            op = CMDS[self.i]; self.i += 1
            self.ctx.send(bytes([1, op & 0xFF, op >> 8, 0]))
            self.ctx.schedule_oneshot(300000)
"""


# ---------------------------------------------------------------- air log
def frames(text):
    """[(t_us, aa, pdu bytes after the AA (header first), full length incl. AA)] from `--frames` BLE lines."""
    out = []
    for t, n, data in re.findall(r"\[([\d.]+)s\] \(ble\d*\) BLE Tx (?:ch=\d+ phy=\S+ from=\S+ )?len=(\d+) data=([0-9A-F ]+)", text):
        b = bytes.fromhex(data)
        if len(b) >= 6:
            out.append((round(float(t) * 1e6), int.from_bytes(b[:4], "little"), b[4:], int(n)))
    return out


def air_us(n):  # 1M PHY: preamble 1 + (AA + header + payload) n + CRC 3 octets.  shortcut: assumes LE 1M, upgrade when frames name the PHY
    return (1 + n + 3) * 8


def events(pkts, gap=T_IFS + 300):
    """Split one access address's packets into connection events (a new event when the air was quiet for > T_IFS + margin)."""
    ev = []
    for p in pkts:
        if ev and p[0] - (ev[-1][-1][0] + air_us(ev[-1][-1][3])) < gap:
            ev[-1].append(p)
        else:
            ev.append([p])
    return ev


def ctrl(p):  # LL control opcode, or None (LLID 3 = control; meaningful only before encryption)
    return p[2][2] if (p[2][0] & 3) == 3 and p[2][1] and len(p[2]) > 2 else None


class Run:
    def __init__(self, log, fr, dut_central=False):
        self.log, self.fr = log, frames(fr)
        self.ev = [(int(t), w) for t, w in re.findall(r"\[peer\] EV (\d+) (.*)", log)]
        self.adv = [p for p in self.fr if p[1] == ADV_AA]
        # one entry per CONNECT_IND: its packets until the next CONNECT_IND (a peer may reuse an access address)
        self.links, cur = {}, None
        for p in self.fr:
            if p[1] == ADV_AA and p[2][0] & 0xF == 5 and len(p[2]) >= 20:
                cur = (p[0], int.from_bytes(p[2][14:18], "little"))
                self.links[cur] = []
            elif cur and p[1] == cur[1]:
                self.links[cur].append(p)
        self.dut_central = dut_central

    def at(self, what):
        return [t for t, w in self.ev if w.startswith(what)]

    def dut_side(self, ev):  # packets the DUT sent in one connection event
        return ev[::2] if self.dut_central else ev[1::2]  # shortcut: packets alternate, a reply lost mid-event misattributes the rest

    def peer_side(self, ev):
        return ev[1::2] if self.dut_central else ev[::2]


# ---------------------------------------------------------------- checks: each returns (verdict, note)
P, F, NR = "pass", "FAIL", "not-reached"


def adv_events(r):
    dut = [p for p in r.adv if (p[2][0] & 0xF) in (0, 1, 2, 6, 7)]
    return events(dut, gap=10 * MS + 1)


def chk_adv1(r):
    if not r.adv:
        return NR, "no advertising PDU on air"
    return P, f"{len(r.adv)} advertising-channel PDUs"


def chk_adv2(r):
    starts = [e[0][0] for e in adv_events(r)]
    first_conn = min([t for t, w in r.ev if w.startswith("connect")] or [1e18])
    d = [b - a for a, b in zip(starts, starts[1:]) if b < first_conn]
    if len(d) < 4:
        return NR, f"{len(d) + 1} advertising events before the first connect (need 5)"
    lo, hi = min(d), max(d)
    if lo < 20 * MS:
        return F, f"events {lo} us apart < 20 ms"
    if hi - lo > 10 * MS + 10:
        return F, f"spread {hi - lo} us > advDelay 10 ms (ignoring missed events)"
    if hi == lo:
        return F, "advDelay constant: not pseudo-random"
    return P, f"{len(d)} gaps {lo}..{hi} us"


def chk_adv3(r):
    ev = adv_events(r)
    if not ev:
        return NR, "no advertising event"
    bad = [e for e in ev if any(b[0] - a[0] > 10 * MS for a, b in zip(e, e[1:]))]
    return (F, f"{len(bad)} events with PDUs > 10 ms apart") if bad else (P, f"{len(ev)} events")


def feature_bits(r):
    for pkts in r.links.values():
        for e in events(pkts):
            for p in r.dut_side(e):
                if ctrl(p) in (0x08, 0x09, 0x0E) and len(p[2]) >= 11:
                    return int.from_bytes(p[2][3:11], "little")
    return None


def chk_adv4(r):
    ind = [p for p in r.adv if p[2][0] & 0xF == 0]
    if not ind:
        return NR, "no ADV_IND (legacy connectable) seen"
    bad = [p for p in ind if not 6 <= p[2][1] <= 37]
    if bad:
        return F, f"ADV_IND length {bad[0][2][1]}"
    feats = feature_bits(r)
    if feats is not None and feats >> 14 & 1 and not all(p[2][0] >> 5 & 1 for p in ind):
        return F, "FeatureSet bit 14 (CSA#2) set but ADV_IND ChSel=0"
    return P, f"{len(ind)} ADV_IND" + ("" if feats is not None else ", FeatureSet unseen: ChSel not judged")


def chk_adv5(r):
    conn = [p for p in r.adv if p[2][0] & 0xF == 5]
    if not conn or not r.links:
        return NR, "no CONNECT_IND"
    key, pk = first_link(r)
    t0 = key[0] + air_us(conn[0][3])  # end of the CONNECT_IND
    end = pk[-1][0] if pk else t0
    late = [p for p in r.adv if t0 < p[0] < end and (p[2][0] & 0xF) in (0, 1, 2, 6, 7)]
    return (F, f"{len(late)} advertising PDUs after CONNECT_IND, first {late[0][0] - t0} us after it ended") if late else (P, "")


def first_link(r):
    return next(iter(r.links.items()), (None, []))


def chk_con1(r):
    aa, pk = first_link(r)
    if not pk:
        return NR, "no connection"
    e = events(pk)[0]
    return (P, "") if r.dut_side(e) else (F, "first connection event unanswered")


def chk_con2(r):
    bad, n = [], 0
    for pk in r.links.values():
        for e in events(pk):
            for a, b in zip(e, e[1:]):
                if b in r.dut_side(e):
                    n += 1
                    ifs = b[0] - a[0] - air_us(a[3])
                    if abs(ifs - T_IFS) > 2:
                        bad.append(ifs)
    if not n:
        return NR, "no DUT response in a connection"
    return (F, f"{len(bad)}/{n} responses off, e.g. T_IFS {bad[0]} us") if bad else (P, f"{n} responses")


def chk_con3(r):
    """4.5.9: the peripheral's NESN is the next SN it expects from the central; its SN moves on only once the central's NESN
    acknowledged its last packet. Judged on unimpaired runs, so every packet sent was received."""
    if r.dut_central:
        return NR, "SN/NESN judged for a DUT peripheral only"  # shortcut: add the mirror when a central ELF is validated
    n, bad = 0, []
    for pk in r.links.values():
        exp_c, last = 0, None  # next new central SN; the DUT's last SN
        for e in events(pk):
            for cen, per in zip(e[0::2], e[1::2]):
                csn, cnesn = cen[2][0] >> 3 & 1, cen[2][0] >> 2 & 1
                if csn == exp_c:
                    exp_c ^= 1
                want = None if last is None else (last ^ 1 if cnesn != last else last)
                psn, pnesn = per[2][0] >> 3 & 1, per[2][0] >> 2 & 1
                n += 1
                if pnesn != exp_c:
                    bad.append(f"t={per[0]} us NESN={pnesn}")
                if want is not None and psn != want:
                    bad.append(f"t={per[0]} us SN={psn}, expected {want}")
                last = psn
    if not n:
        return NR, "no connection traffic"
    return (F, f"{len(bad)}/{n}: {bad[0]}") if bad else (P, f"{n} exchanges")


def ll_ops(r, aa, side):
    out = []
    for e in events(r.links[aa]):
        for p in (r.dut_side(e) if side == "dut" else r.peer_side(e)):
            op = ctrl(p)
            if op is not None:
                out.append((p[0], op, p))
    return out


def chk_con4(r):
    if not r.links:
        return NR, "no connection"
    for aa in r.links:
        d = [o for _, o, _ in ll_ops(r, aa, "dut")]
        if d.count(0x0C) > 1:
            return F, "more than one LL_VERSION_IND in a connection"
        if 0x0C in [o for _, o, _ in ll_ops(r, aa, "peer")] and 0x0C not in d:
            return F, "central's LL_VERSION_IND not answered"
    return P, ""


def chk_con5(r):
    if not r.links:
        return NR, "no connection"
    aa = next(iter(r.links))
    d, c = [o for _, o, _ in ll_ops(r, aa, "dut")], [o for _, o, _ in ll_ops(r, aa, "peer")]
    if 0x08 in c and 0x09 not in d:
        return F, "LL_FEATURE_REQ not answered"
    if 0x0E in d or 0x08 in c:
        return P, ""
    return NR, "no feature exchange started by either side"


def chk_con6(r):
    con, dis = r.at("connect 1"), r.at("disconnect")
    if not con:
        return NR, "no connection"
    planned = r.at("do disconnect")
    if dis and (not planned or dis[0] < planned[0]):
        return F, f"link lost after {(dis[0] - con[0]) / 1e6:.2f} s: {r.ev[[t for t, _ in r.ev].index(dis[0])][1]}"
    return P, ""


def chk_con7(r):
    planned = r.at("do disconnect")
    if not planned or not r.links:
        return NR, "no termination"
    aa = next(iter(r.links))
    term = [(t, p) for t, o, p in ll_ops(r, aa, "peer") if o == 0x02]
    if not term:
        return NR, "no LL_TERMINATE_IND on air"
    t0 = term[0][0]
    after = [p for e in events(r.links[aa]) for p in r.dut_side(e) if p[0] > t0]
    if not after:
        return F, "LL_TERMINATE_IND never acknowledged"
    if after[-1][0] - t0 > 40 * MS * 10:
        return F, f"DUT still on the old access address {(after[-1][0] - t0) / 1000:.0f} ms later"
    return P, ""


def chk_con8(r):
    if len(r.at("connect")) < 2:
        return NR, "no second CONNECT_IND sent"
    keys = list(r.links)
    if len(keys) < 2 or not any(r.dut_side(e) for e in events(r.links[keys[1]])):
        return F, "second link never answered"
    return P, ""


def chk_con9(r):
    upd = r.at("do update")
    if not upd or not r.links:
        return NR, "no Connection Update"
    aa = next(iter(r.links))
    ind = [p for t, o, p in ll_ops(r, aa, "peer") if o == 0x00]
    if not ind:
        return NR, "no LL_CONNECTION_UPDATE_IND on air"
    if r.at("disconnect"):
        return F, "link lost after the update: " + [w for _, w in r.ev if w.startswith("disconnect")][0]
    p = ind[0][2]
    if len(p) < 14:
        return NR, "update PDU truncated"
    itvl = int.from_bytes(p[6:8], "little") * 1250  # hdr 2, opcode, WinSize, WinOffset 2, Interval 2
    # shortcut: judged from 1 s after the update PDU (past any sane instant) to the next update, not from the instant itself
    stop = ind[1][0] if len(ind) > 1 else 1e18
    ev = [e for e in events(r.links[aa]) if ind[0][0] + S < e[0][0] < stop and r.dut_side(e)]
    gaps = [b[0][0] - a[0][0] for a, b in zip(ev, ev[1:])]
    if not gaps:
        return F, "no answered event after the instant"
    if min(gaps) < itvl - 100:
        return F, f"DUT answers events {min(gaps)} us apart, new interval {itvl} us"
    return P, f"new interval {itvl} us held"


def chk_con10(r):
    if not r.at("do param_req") or not r.links:
        return NR, "no Connection Parameters Request"
    aa = next(iter(r.links))
    t = r.at("do param_req")[0]
    ans = [o for tt, o, _ in ll_ops(r, aa, "dut") if tt > t and o in (0x10, 0x11, 0x07)]
    if not ans:
        return F, "LL_CONNECTION_PARAM_REQ not answered"
    return P, {0x10: "LL_CONNECTION_PARAM_RSP", 0x11: "LL_REJECT_EXT_IND", 0x07: "LL_UNKNOWN_RSP"}[ans[0]]


def chk_con11(r):
    seen = []
    for aa in r.links:
        for _, o, p in ll_ops(r, aa, "dut"):
            if o in (0x14, 0x15) and len(p[2]) >= 11:
                v = [int.from_bytes(p[2][i:i + 2], "little") for i in (3, 5, 7, 9)]
                seen.append(v)
                if not (27 <= v[0] <= 251 and 328 <= v[1] <= 17040 and 27 <= v[2] <= 251 and 328 <= v[3] <= 17040):
                    return F, f"illegal LL_LENGTH values {v}"
    return (P, f"{len(seen)} LL_LENGTH PDUs") if seen else (NR, "DUT sent no LL_LENGTH_REQ/RSP")


def chk_enc1(r):
    if not r.at("do pair") or not r.links:
        return NR, "no pairing"
    aa = next(iter(r.links))
    c = [o for _, o, _ in ll_ops(r, aa, "peer")]
    d = [o for _, o, _ in ll_ops(r, aa, "dut")]
    if 0x03 not in c:
        return NR, "peer sent no LL_ENC_REQ (pairing did not reach encryption)"
    if 0x04 not in d:
        return F, "LL_ENC_REQ not answered with LL_ENC_RSP"
    if 0x05 not in d and not r.at("encrypted"):
        return F, "no LL_START_ENC_REQ from the peripheral"
    return (P, "") if r.at("encrypted") else (F, "peer never saw the link encrypted")


def chk_enc2(r):
    if not r.at("encrypted"):
        return NR, "link never encrypted"
    dis = [w for _, w in r.ev if w.startswith("disconnect")]
    if dis:
        return F, dis[0] + (" (MIC failure)" if "0x3d" in dis[0] else "")
    return P, ""


def scan_pairs(r, typ):
    out = []
    for a, b in zip(r.adv, r.adv[1:]):
        if a[2][0] & 0xF == 0 and b[2][0] & 0xF == typ:
            out.append(b[0] - a[0] - air_us(a[3]))
    return out


def chk_scn1(r):
    ifs = scan_pairs(r, 3)
    if not ifs:
        return NR, "DUT sent no SCAN_REQ"
    bad = [x for x in ifs if abs(x - T_IFS) > 2]
    return (F, f"T_IFS {bad[0]} us") if bad else (P, f"{len(ifs)} SCAN_REQ")


def conn_ind(r):
    return [p for p in r.adv if p[2][0] & 0xF == 5]


def chk_ini1(r):
    ifs = scan_pairs(r, 5)
    if not ifs:
        return NR, "DUT sent no CONNECT_IND"
    return (F, f"T_IFS {ifs[0]} us") if abs(ifs[0] - T_IFS) > 2 else (P, "")


def ind_fields(p):
    b = p[2]
    return b[21], int.from_bytes(b[22:24], "little"), int.from_bytes(b[24:26], "little")  # WinSize, WinOffset, Interval


def chk_ini2(r):
    ci = conn_ind(r)
    if not ci:
        return NR, "DUT sent no CONNECT_IND"
    ws, wo, iv = ind_fields(ci[0])
    if not (6 <= iv <= 3200 and 1 <= ws <= min(8, iv - 1) and wo <= iv):
        return F, f"WinSize {ws} WinOffset {wo} Interval {iv}"
    return P, f"WinSize {ws} WinOffset {wo} Interval {iv} (Timeout not in the truncated air log)"


def chk_ini3(r):
    ci = conn_ind(r)
    if not ci or not r.links:
        return NR, "DUT sent no CONNECT_IND"
    ws, wo, iv = ind_fields(ci[0])
    end = ci[0][0] + air_us(ci[0][3])
    pk = r.links.get((ci[0][0], int.from_bytes(ci[0][2][14:18], "little")))
    if not pk:
        return F, "no packet on the new access address"
    lo = end + 1250 + wo * 1250
    t = pk[0][0]
    return (P, "") if lo <= t <= lo + ws * 1250 else (F, f"first packet {t - lo} us from the window start")


def chk_ini4(r):
    ci = conn_ind(r)
    if not ci or not r.links:
        return NR, "DUT sent no CONNECT_IND"
    iv = ind_fields(ci[0])[2] * 1250
    st = [e[0][0] for e in events(r.links[(ci[0][0], int.from_bytes(ci[0][2][14:18], "little"))])]
    d = [(b - a) / round((b - a) / iv) - iv for a, b in zip(st, st[1:]) if round((b - a) / iv)]
    bad = [x for x in d if abs(x) > iv * 50e-6 + 2]
    return (F, f"anchor error {bad[0]:.1f} us") if bad else (P, f"{len(d)} anchors")


def chk_ini5(r):
    sil = r.at("do silent")
    if not sil:
        return NR, "peer never connected as a peripheral"
    ci = conn_ind(r)
    st = [e[0][0] for e in events(r.links[(ci[0][0], int.from_bytes(ci[0][2][14:18], "little"))])]
    iv = ind_fields(ci[0])[2] * 1250
    last = max(st) - sil[0]
    if last < 6 * iv:
        return F, f"central gave up {last} us after silence (< 6 intervals)"
    if last > 32 * S:
        return F, f"central still polling {last / 1e6:.1f} s after silence"
    return P, f"ended {last / 1e6:.2f} s after silence"


CHECKS = {"ADV-1": chk_adv1, "ADV-2": chk_adv2, "ADV-3": chk_adv3, "ADV-4": chk_adv4, "ADV-5": chk_adv5,
          "CON-1": chk_con1, "CON-2": chk_con2, "CON-3": chk_con3, "CON-4": chk_con4, "CON-5": chk_con5,
          "CON-6": chk_con6, "CON-7": chk_con7, "CON-8": chk_con8, "CON-9": chk_con9, "CON-10": chk_con10,
          "CON-11": chk_con11, "ENC-1": chk_enc1, "ENC-2": chk_enc2, "ENC-3": chk_enc2,
          "SCN-1": chk_scn1, "INI-1": chk_ini1, "INI-2": chk_ini2, "INI-3": chk_ini3, "INI-4": chk_ini4, "INI-5": chk_ini5}


def judge_hci(log):
    rx = bytes.fromhex("".join(re.findall(r"HCIRX ([0-9a-f]+)", log)))
    if not re.search(rb"\x04\x0e.\x01\x03\x0c", rx, re.S):
        return {i: ("skip (no HCI)", "no Command Complete for HCI_Reset on UART1 (stock HCI image does not answer either: simulator issue 5384)") for i, _ in HCI_CMDS}
    out = {}
    for i, op in HCI_CMDS:
        lo, hi = op & 0xFF, op >> 8
        cc = re.search(rb"\x04\x0e.\x01" + re.escape(bytes([lo, hi])) + rb"(.)", rx, re.S)
        cs = re.search(rb"\x04\x0f\x04(.)\x01" + re.escape(bytes([lo, hi])), rx, re.S)
        st = (cc or cs).group(1)[0] if (cc or cs) else None
        want = 0x01 if i == "HCI-7" else 0x00
        out[i] = (P, "") if st == want else (F, "no answer" if st is None else f"status 0x{st:02x}")
    return out


# ---------------------------------------------------------------- running
def run_one(name, elf, mcu, out, seed):
    plan, imp, secs = SCEN[name]
    d = out / f"{name}.s{seed}"
    d.mkdir(parents=True, exist_ok=True)
    (d / "peer.py").write_text(f"PLAN = {plan!r}\n" + (HERE / "conformance_peer.py").read_text())
    (d / "dut.board").write_text(f'peer: Wireless.ScriptedBlePeer @ sysbus 0x21000000\n    file: "{d}/peer.py"\n'
                                 '')
    m = f"  dut: {{mcu: {mcu}, elf: {elf}, overlay: {d}/dut.board" + "}\n"
    (d / "s.yaml").write_text(f"machines:\n{m}media:\n  - type: ble\n    connect: [dut.radio, dut.peer]\n{imp}seed: {seed}\n")
    return sim(d, ["run", "--scenario", d / "s.yaml", "--timeout", str(secs), "--frames", d / "frames.txt", "--frames-only", "ble"])


def run_hci(elf, mcu, out):
    d = out / "hci"
    d.mkdir(parents=True, exist_ok=True)
    (d / "hci.py").write_text(HCI_PEER % ([0x0C03] * 2 + [op for _, op in HCI_CMDS]))  # Reset twice more: a slow boot may miss one
    (d / "dut.board").write_text(f'hci: UART.ScriptedUartPeer @ uart1\n    file: "{d}/hci.py"\n    baudRate: 115200\n')
    return sim(d, [mcu, "run", "--elf", elf, "--board", d / "dut.board", "--timeout", "5"])


def sim(d, args):
    try:
        p = subprocess.run([os.environ.get("SIM", "sim"), *args, "--output", d / "console.txt"],
                           capture_output=True, text=True, timeout=900)
        log, rc = p.stdout + p.stderr, p.returncode
    except subprocess.TimeoutExpired as e:
        log, rc = (e.stdout or b"").decode(errors="replace"), "wall-clock timeout"
    (d / "run.log").write_text(log)
    if "build error" in log:  # a broken test bed must not read as a DUT verdict
        sys.exit(f"{d}: the scenario does not build:\n{log[-600:]}")
    fr = (d / "frames.txt").read_text(errors="replace") if (d / "frames.txt").exists() else ""
    return log, fr, rc


def evaluate(elf, chip, out, seeds):
    mcu = MCU[chip]
    if mcu is None:
        return {i: ("skip (model)", MODEL_GAP) for i in REQS}
    jobs = {(n, 1 + 100 * k): None for n in SCEN for k in range(seeds if n.endswith("loss") else 1)}
    with concurrent.futures.ThreadPoolExecutor(2) as ex:  # at most two simulators at a time
        futs = {ex.submit(run_one, n, elf, mcu, out, s): (n, s) for n, s in jobs}
        hci = ex.submit(run_hci, elf, mcu, out)
        for f in futs:
            jobs[futs[f]] = f.result()
        hci_log = hci.result()[0]
    res = judge_hci(hci_log)
    for i, (_, _, src) in REQS.items():
        if i in res:
            continue
        if src.startswith("simantic-dev/"):
            res[i] = ("skip (peer)", src)
            continue
        verdicts = []
        for (n, s), (log, fr, rc) in jobs.items():
            if n != src:
                continue
            if rc not in (0, 1) or "Traceback" in log:
                verdicts.append((F, f"{n}.s{s}: sim exited {rc}" + (", peer script error" if "Traceback" in log else "")))
                continue
            v = CHECKS[i](Run(log, fr, dut_central=(n == "scan")))
            verdicts.append((v[0], f"{n}.s{s}: {v[1]}" if len(jobs) > len(SCEN) and n.endswith("loss") else v[1]))
        fails = [v for v in verdicts if v[0] == F]
        res[i] = fails[0] if fails else next((v for v in verdicts if v[0] == P), verdicts[0])
        if len(verdicts) > 1:
            res[i] = (res[i][0], f"{sum(v[0] == F for v in verdicts)}/{len(verdicts)} seeds fail; " + res[i][1])
    return res


def selftest():
    line = lambda t, b: f"[dut] [{t / 1e6:.6f}s] (ble0) BLE Tx len={len(b)} data={b.hex(' ').upper()}\n"
    aa = bytes.fromhex("4BA6C350")
    ind = bytes.fromhex("D6BE898E") + bytes([0x05, 34]) + bytes(12) + aa + bytes(16)
    pk = lambda sn, nesn: aa + bytes([1 | nesn << 2 | sn << 3, 0])
    assert air_us(6) == 80 and frames(line(5, ind))[0][:2] == (5, ADV_AA)
    ok = line(0, ind) + line(10000, pk(0, 0)) + line(10230, pk(0, 1)) + line(40000, pk(1, 1)) + line(40230, pk(1, 0))
    assert chk_con3(Run("", ok)) == (P, "2 exchanges") and chk_con2(Run("", ok))[0] == P
    assert chk_con3(Run("", ok.replace(line(40230, pk(1, 0)), line(40230, pk(0, 0)))))[0] == F  # acked but SN not advanced
    assert chk_con2(Run("", ok.replace("0.040230", "0.040240")))[0] == F  # T_IFS 160 us
    new = lambda t, b: f"[dut] [{t / 1e6:.6f}s] (ble0) BLE Tx ch=3 phy=1M from=dut len={len(b)} data={b.hex(' ').upper()}\n"
    assert frames(new(5, ind)) == frames(line(5, ind))  # the simulator main frame format parses like the old one
    md = line(0, ind) + line(10000, pk(0, 0)) + line(10230, pk(0, 1)) + line(10460, pk(1, 1)) + line(10690, pk(1, 0))
    assert [p[0] for e in events(Run("", md).links[(0, 0x50C3A64B)]) for p in Run("", md).dut_side(e)] == [10230, 10690]  # MD: two exchanges in one event


def main():
    selftest()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--chip", required=True, choices=MCU)
    ap.add_argument("--control")
    ap.add_argument("--out")
    ap.add_argument("--seeds", type=int, default=int(os.environ.get("SEEDS", "3")))
    ap.add_argument("elf")
    a = ap.parse_args()
    tmp = None if a.out else tempfile.TemporaryDirectory()
    out = pathlib.Path(a.out or tmp.name).resolve()
    elf = pathlib.Path(a.elf).resolve()
    if MCU[a.chip] and not elf.is_file():
        sys.exit(f"no such image: {elf}")
    res = evaluate(elf, a.chip, out / "dut", a.seeds)
    ctl = evaluate(pathlib.Path(a.control).resolve(), a.chip, out / "control", a.seeds) if a.control else {}
    rows = []
    for i, (sec, what, _) in REQS.items():
        v, note = res[i]
        if v == F and ctl.get(i, ("",))[0] == F:
            v = "control-fails"
        rows.append((i, sec, v, what, note))
    w = max(len(r[2]) for r in rows)
    print(f"{'id':7} {'verdict':{w}} {'spec (Vol 6 Part B unless named)':24} requirement -- observation")
    for i, sec, v, what, note in rows:
        print(f"{i:7} {v:{w}} {sec:24} {what}" + (f" -- {note}" if note else ""))
    counts = {k: sum(r[2] == k for r in rows) for k in dict.fromkeys(r[2] for r in rows)}
    total = f"conformance {a.chip} {elf.name}: " + ", ".join(f"{n} {k}" for k, n in counts.items()) + f" of {len(rows)} rows"
    print(total)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        md = [f"### BLE conformance ({a.chip}, {elf.name})", total, "", "| id | verdict | spec | requirement | observation |",
              "|---|---|---|---|---|"] + [f"| {i} | {v} | {s} | {w_} | {n} |" for i, s, v, w_, n in rows]
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
            f.write("\n".join(md) + "\n")


if __name__ == "__main__":
    main()
