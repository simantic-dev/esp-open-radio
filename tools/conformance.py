#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Blind BLE controller conformance: run an ELF on the `sim` simulator, stimulate it only from outside, print one row per requirement.

The ELF is a black box. Stimulus: a simulator ScriptedBlePeer on the air (tools/conformance_peer.py, public peer API only) and,
if the ELF answers HCI on UART1, a scripted HCI host. Verdicts come only from what the peer saw and the `--frames` air log,
never from the firmware's console or internal state. Requirements: docs/chips/ble-core-6.0-controller-requirements.md; each
row cites the Core spec section it checks (Vol 6 Part B unless named). A model run, NOT evidence about silicon (CONTRIBUTING.md).

usage: conformance.py --chip esp32c3|esp32s3|esp32s31|esp32c5|esp32c6 [--control ELF] [--out DIR] [--seeds N] ELF
  --control  a stock Espressif-controller image of the same app: a row it fails is labelled control-fails
  Verdicts: pass, FAIL, control-fails, not-reached (the ELF never did that, e.g. a peripheral never scans),
            skip (peer) (the peer or air log cannot do it yet; simulator issue), skip (no HCI),
            skip (model) (the simulator refused the scenario or never ran the image; its own error line is the reason).
  Exit 0 always: tools/sim_split.py is the gate; SIM picks the `sim` command; GITHUB_STEP_SUMMARY gets the table if set.
"""
import argparse, concurrent.futures, os, pathlib, re, subprocess, sys, tempfile, time

HERE = pathlib.Path(__file__).resolve().parent
MCU = {"esp32c3": "ESP32-C3", "esp32s3": "ESP32-S3", "esp32s31": "ESP32-S31", "esp32c5": "ESP32-C5", "esp32c6": "ESP32-C6"}
PEER_GAP = "simulator issue 5382"
FRAMES_GAP = "simulator issue 5383"
ADV_AA, T_IFS = 0x8E89BED6, 150
DUT_PEER = "dut.peer"  # the scripted peer's --frames sender name (board part `peer:` on machine `dut`)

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
    "CON-12": ("2.4.2.8", "LL_UNKNOWN_RSP with UnknownType 0xFE to the unknown control opcode 0xFE", "unknown"),
    "CON-13": ("2.4, 2.4.2", "malformed / out-of-order LL control PDUs do not break the link", PEER_GAP),
    "CON-14": ("4.5.8.3", "CSA#2 channel sequence on the data channels (ChSel=1 both sides)", "csa2"),
    "CON-15": ("4.5.3, 4.5.4", "CONNECT_IND WinOffset 3, WinSize 4: link answered and held", "window"),
    "CON-16": ("5.1.2", "Channel Map Update to channels 0-8: DUT transmits only on them after the instant, link holds", "chmap"),
    "CON-17": ("4.5.2", "central falls silent: DUT does not drop the link (re-advertise) before connSupervisionTimeout", "silent"),
    "CON-18": ("4.5.8.2", "CSA#1 channel sequence on the data channels (hop 7, all 37 used)", "base"),
    "ENC-1": ("5.1.3.1", "Encryption Start: LL_ENC_REQ -> LL_ENC_RSP, LL_START_ENC_REQ from the peripheral", "enc"),
    "ENC-2": ("5.1.3, Vol 6 Part E 1", "encrypted link held 8 s with no MIC failure (0x3D)", "enc"),
    "ENC-3": ("Vol 6 Part E 1, 4.5.9", "encrypted link under 5% packet loss: no MIC failure (lost packets are retransmitted, not re-counted)", "enc-loss"),
    "CLK-1": ("4.2.2, 4.2.4", "DUT sleep clock +500 ppm: three connects in a row succeed and hold", PEER_GAP),
    "CLK-2": ("4.2.1", "central clock +50 ppm (the active-clock limit): link held, every ATT request answered", "clk"),
    "SCN-1": ("4.4.3.2", "active scanner: SCAN_REQ T_IFS after ADV_IND", "scan"),
    "INI-1": ("4.4.4, 4.1.1", "initiator: CONNECT_IND T_IFS after ADV_IND", "scan"),
    "INI-2": ("2.3.3.1", "CONNECT_IND fields legal: WinSize 1..min(8, Interval-1), WinOffset 0..Interval, Interval 6..3200", "scan"),
    "INI-3": ("4.5.3", "central's first packet inside the transmit window", "scan"),
    "INI-4": ("4.5.1, 4.2.1", "central anchors connInterval apart within 50 ppm + 2 us", "scan"),
    "INI-5": ("4.5.2", "central ends the link when the peripheral falls silent, not before 6 events and not after 32 s", "scan"),
    "ADV-6": ("4.1.2, 2.3.4", "extended advertising: AUX_ADV_IND starts >= T_MAFS 300 us after its ADV_EXT_IND ends", "base"),
    "HCI-1": ("Vol 4 Part E 7.3.2; Vol 4 Part E 7.7.14", "HCI_Reset -> Command Complete, status 0", "hci"),
    "HCI-2": ("Vol 4 Part E 7.4.1", "Read Local Version Information -> Command Complete, status 0", "hci"),
    "HCI-3": ("Vol 4 Part E 7.4.6", "Read BD_ADDR -> Command Complete, status 0", "hci"),
    "HCI-4": ("Vol 4 Part E 7.8.3", "LE Read Local Supported Features Page 0 -> Command Complete, status 0", "hci"),
    "HCI-5": ("Vol 4 Part E 7.8.27", "LE Read Supported States -> Command Complete, status 0", "hci"),
    "HCI-6": ("Vol 4 Part E 7.8.14", "LE Read Filter Accept List Size -> Command Complete, status 0", "hci"),
    "HCI-7": ("Vol 4 Part E 4.5", "unsupported opcode -> status 0x01 Unknown HCI Command", "hci"),
    "HCI-8": ("Vol 4 Part E 7.3.1", "Set Event Mask (default mask) -> Command Complete, status 0", "hci"),
    "HCI-9": ("Vol 4 Part E 7.4.3", "Read Local Supported Features -> Command Complete, status 0", "hci"),
    "HCI-10": ("Vol 4 Part E 7.8.15", "LE Clear Filter Accept List -> Command Complete, status 0", "hci"),
    "HCI-11": ("Vol 4 Part E 7.8.16", "LE Add Device To Filter Accept List -> Command Complete, status 0", "hci"),
    "HCI-12": ("Vol 4 Part E 7.8.17", "LE Remove Device From Filter Accept List (the added one) -> Command Complete, status 0", "hci"),
    "HCI-13": ("Vol 4 Part E 7.8.30", "LE Test End with no test running -> Command Complete (status 0 or 0x0C)", "hci"),
    "HCI-14": ("Vol 4 Part E 7.8.23", "LE Rand -> Command Complete, status 0", "hci"),
    "HCI-15": ("Vol 4 Part E 7.8.22", "LE Encrypt, FIPS-197 C.1 vector -> status 0 and the FIPS ciphertext", "hci"),
    "HCI-16": ("Vol 4 Part E 7.5.4; Vol 1 Part F 1.3", "Read RSSI on an unused handle -> status 0x02 Unknown Connection Identifier", "hci"),
    "HCI-17": ("Vol 4 Part E 7.3.35; Vol 1 Part F 1.3", "Read Transmit Power Level, unused handle -> status 0x02", "hci"),
    "HCI-18": ("Vol 4 Part E 7.8.20; Vol 1 Part F 1.3", "LE Read Channel Map, unused handle -> status 0x02", "hci"),
    "HCI-19": ("Vol 4 Part E 7.1.6; Vol 4 Part E 7.7.15; Vol 1 Part F 1.3", "Disconnect, unused handle -> Command Status 0x02", "hci"),
    "HCI-20": ("Vol 4 Part E 7.1.23; Vol 1 Part F 1.3", "Read Remote Version Information, unused handle -> Command Status 0x02", "hci"),
    "HCI-21": ("Vol 4 Part E 7.8.21; Vol 1 Part F 1.3", "LE Read Remote Features Page 0, unused handle -> Command Status 0x02", "hci"),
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
    "unknown":  ({"connects": 1, "steps": [(2 * S, "ctrl", (0xFE, "")), (1 * S, "att", (3,))]}, "", 8),
    "csa2":     ({"connects": 1, "attrs": {"chsel": True}, "steps": [(1 * S, "att", (10,))]}, "", 6),
    "window":   ({"connects": 1, "attrs": {"win_offset": 3, "win_size": 4}, "steps": [(2 * S, "att", (3,))]}, "", 8),
    "chmap":    ({"connects": 1, "steps": [(2 * S, "chmap", (0x1FF,)), (2 * S, "att", (5,))]}, "", 8),
    "silent":   ({"connects": 1, "steps": [(2 * S, "silent", ())]}, "", 12),  # default Timeout 400 = 4 s
    "clk":      ({"connects": 1, "attrs": {"clock_ppm": 50.0}, "steps": [(2 * S, "att", (20,))]}, "", 10),
}
TIMEOUT_US = 400 * 10 * MS  # conformance_peer default CONNECT_IND Timeout
NO_CONN = 0x0EFF  # a connection handle in range (Vol 4 Part E 5.4.2) that no link uses

H = NO_CONN.to_bytes(2, "little").hex()
FIPS_KEY, FIPS_PT = bytes(range(16)), bytes.fromhex("00112233445566778899aabbccddeeff")
FIPS_CT = bytes.fromhex("69c4e0d86a7b0430d8cdb78070b4c55a")  # FIPS-197 Appendix C.1
# (id, opcode, parameters hex, allowed status values); HCI carries the LE Encrypt key and data LSO first (7.8.22)
HCI_CMDS = [("HCI-1", 0x0C03, "", (0,)), ("HCI-2", 0x1001, "", (0,)), ("HCI-3", 0x1009, "", (0,)), ("HCI-4", 0x2003, "", (0,)),
            ("HCI-5", 0x201C, "", (0,)), ("HCI-6", 0x200F, "", (0,)), ("HCI-7", 0x20FF, "", (1,)),
            ("HCI-8", 0x0C01, "ffffffffff1f0000", (0,)), ("HCI-9", 0x1003, "", (0,)), ("HCI-10", 0x2010, "", (0,)),
            ("HCI-11", 0x2011, "00" + "665544332211", (0,)), ("HCI-12", 0x2012, "00" + "665544332211", (0,)),
            ("HCI-13", 0x201F, "", (0, 0x0C)), ("HCI-14", 0x2018, "", (0,)),
            ("HCI-15", 0x2017, FIPS_KEY[::-1].hex() + FIPS_PT[::-1].hex(), (0,)),
            ("HCI-16", 0x1405, H, (2,)), ("HCI-17", 0x0C2D, H + "00", (2,)), ("HCI-18", 0x2015, H, (2,)),
            ("HCI-19", 0x0406, H + "13", (2,)), ("HCI-20", 0x041D, H, (2,)), ("HCI-21", 0x2016, H, (2,))]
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
            op, prm = CMDS[self.i]; self.i += 1
            prm = bytes.fromhex(prm)
            self.ctx.send(bytes([1, op & 0xFF, op >> 8, len(prm)]) + prm)
            self.ctx.schedule_oneshot(300000)
"""


# ---------------------------------------------------------------- air log
def frames(text):
    """[(t_us, aa, pdu bytes after the AA (header first), full length incl. AA, sender or None, channel index or None)] from
    `--frames` BLE lines.
    sim >= simulator issue 5402 names the sender (from=machine.peripheral); older lines leave it None and sides go by position."""
    out = []
    for t, ch, frm, n, data in re.findall(r"\[([\d.]+)s\] \(ble\d*\) BLE Tx (?:ch=(\d+) phy=\S+ from=(\S+) )?len=(\d+) data=([0-9A-F ]+)", text):
        b = bytes.fromhex(data)
        if len(b) >= 6:
            out.append((round(float(t) * 1e6), int.from_bytes(b[:4], "little"), b[4:], int(n), frm or None, int(ch) if ch else None))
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
        if ev[0][4]:
            return [p for p in ev if p[4] != DUT_PEER]
        return ev[::2] if self.dut_central else ev[1::2]  # shortcut: packets alternate, a reply lost mid-event misattributes the rest

    def peer_side(self, ev):
        if ev[0][4]:
            return [p for p in ev if p[4] == DUT_PEER]
        return ev[1::2] if self.dut_central else ev[::2]


# ---------------------------------------------------------------- checks: each returns (verdict, note)
P, F, NR, SM = "pass", "FAIL", "not-reached", "skip (model)"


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


def chk_adv6(r):
    """4.1.2: an AUX_ADV_IND (ADV_EXT_IND type 7 on a secondary channel) starts >= T_MAFS after the primary ADV_EXT_IND ends."""
    if not r.adv or r.adv[0][5] is None:
        return NR, "air log has no channel numbers"
    gaps = [b[0] - a[0] - air_us(a[3]) for a, b in zip(r.adv, r.adv[1:])
            if a[2][0] & 0xF == 7 and a[5] >= 37 and b[2][0] & 0xF == 7 and b[5] < 37]
    if not gaps:
        return NR, "no ADV_EXT_IND -> AUX_ADV_IND pair (legacy advertising)"
    bad = [g for g in gaps if g < 300]
    return (F, f"{len(bad)}/{len(gaps)} AUX_ADV_IND {bad[0]} us after ADV_EXT_IND") if bad else (P, f"{len(gaps)} pairs, min {min(gaps)} us")


def chk_con12(r):
    t = r.at("do ctrl")
    if not t or not r.links:
        return NR, "no unknown opcode sent"
    aa = next(iter(r.links))
    rsp = [p for tt, o, p in ll_ops(r, aa, "dut") if tt > t[0] and o == 0x07]
    if not rsp:
        return F, "no LL_UNKNOWN_RSP"
    return (P, "") if len(rsp[0][2]) > 3 and rsp[0][2][3] == 0xFE else (F, f"LL_UNKNOWN_RSP UnknownType {rsp[0][2][3:4].hex()}")


def csa2(counter, aa, used):
    """4.5.8.3: channel for one event counter (all arithmetic 16 bit)."""
    chid = (aa >> 16) ^ (aa & 0xFFFF)
    perm = lambda v: int(f"{v >> 8:08b}"[::-1], 2) << 8 | int(f"{v & 0xFF:08b}"[::-1], 2)
    u = counter ^ chid
    for _ in range(3):
        u = (17 * perm(u) + chid) & 0xFFFF
    prn = u ^ chid
    ch = prn % 37
    return ch if ch in used else used[(len(used) * prn) >> 16]


def link_channels(r, aa_key, start=0):
    """[(event counter, channel of the DUT's packets)] for one link, counter from anchor spacing (no update on these links)."""
    ci = next(p for p in r.adv if p[0] == aa_key[0])
    iv = ind_fields(ci)[2] * 1250
    ev = events(r.links[aa_key])
    t0 = ev[0][0][0] if ev else 0
    return [(round((e[0][0] - t0) / iv), p[5]) for e in ev for p in r.dut_side(e) if e[0][0] >= start and p[5] is not None]


def chk_csa(r, two):
    if not r.links:
        return NR, "no connection"
    key = next(iter(r.links))
    ci = next(p for p in r.adv if p[0] == key[0])
    ind = [p for p in r.adv if p[2][0] & 0xF == 0]
    if two and not (ci[2][0] >> 5 & 1 and ind and ind[-1][2][0] >> 5 & 1):
        return NR, "ChSel not set by both sides: CSA#1 in use"
    if not two and ci[2][0] >> 5 & 1 and ind and ind[-1][2][0] >> 5 & 1:
        return NR, "ChSel set by both sides: CSA#2 in use"
    hop = ci[2][35] & 0x1F if len(ci[2]) > 35 else None
    got = link_channels(r, key)
    if not got:
        return NR, "no DUT packet with a channel number"
    if not two and hop is None:  # shortcut: hop is past the truncated CONNECT_IND in old air logs; peer default is 7
        hop = 7
    want = (lambda k: csa2(k, key[1], list(range(37)))) if two else (lambda k: hop * (k + 1) % 37)
    bad = [(k, c, want(k)) for k, c in got if c != want(k)]
    return (F, f"{len(bad)}/{len(got)} off, event {bad[0][0]} ch {bad[0][1]} want {bad[0][2]}") if bad else (P, f"{len(got)} packets")


def held(r):
    dis = [w for _, w in r.ev if w.startswith("disconnect")]
    return (F, "link lost: " + dis[0]) if dis else None


def chk_con15(r):
    v = chk_con1(r)
    return v if v[0] != P else held(r) or (P, "answered and held")


def chk_con16(r):
    t = r.at("do chmap")
    if not t or not r.links:
        return NR, "no Channel Map Update"
    key = next(iter(r.links))
    # shortcut: judged from 1 s after the update (past any instant the peer picks), not from the instant itself
    got = [c for _, c in link_channels(r, key, start=t[0] + S)]
    if not got:
        return held(r) or (F, "no DUT packet after the instant")
    bad = [c for c in got if c > 8]
    return (F, f"{len(bad)}/{len(got)} DUT packets on unmapped channels, e.g. {bad[0]}") if bad else held(r) or (P, f"{len(got)} packets")


def chk_con17(r):
    sil = r.at("do silent")
    if not sil or not r.links:
        return NR, "peer never went silent"
    key = next(iter(r.links))
    last = max(p[0] for p in r.links[key] if p[0] <= sil[0])
    readv = [p[0] for p in r.adv if p[0] > sil[0] and (p[2][0] & 0xF) in (0, 1, 2, 6, 7)]
    if not readv:
        return NR, "DUT never advertised again: loss of link not visible on air"
    gap = readv[0] - last
    # window widening lets the peripheral listen up to ~1 ms longer; earlier than Timeout minus 1 ms is a drop
    return (F, f"advertising {gap / 1e3:.1f} ms after the last central packet < timeout {TIMEOUT_US / 1e3:.0f} ms") \
        if gap < TIMEOUT_US - MS else (P, f"re-advertised {gap / 1e3:.1f} ms after the last central packet")


def chk_clk2(r):
    if not r.links:
        return NR, "no connection"
    n = sum(1 for _, w in r.ev if w.startswith("att-rsp"))
    return held(r) or ((P, f"{n} ATT responses") if n == 20 else (F, f"{n}/20 ATT responses"))


CHECKS = {"ADV-1": chk_adv1, "ADV-2": chk_adv2, "ADV-3": chk_adv3, "ADV-4": chk_adv4, "ADV-5": chk_adv5,
          "CON-1": chk_con1, "CON-2": chk_con2, "CON-3": chk_con3, "CON-4": chk_con4, "CON-5": chk_con5,
          "CON-6": chk_con6, "CON-7": chk_con7, "CON-8": chk_con8, "CON-9": chk_con9, "CON-10": chk_con10,
          "CON-11": chk_con11, "ENC-1": chk_enc1, "ENC-2": chk_enc2, "ENC-3": chk_enc2,
          "SCN-1": chk_scn1, "INI-1": chk_ini1, "INI-2": chk_ini2, "INI-3": chk_ini3, "INI-4": chk_ini4, "INI-5": chk_ini5,
          "ADV-6": chk_adv6, "CON-12": chk_con12, "CON-14": lambda r: chk_csa(r, True), "CON-15": chk_con15,
          "CON-16": chk_con16, "CON-17": chk_con17, "CON-18": lambda r: chk_csa(r, False), "CLK-2": chk_clk2}


def own_features(r):
    """(opcode, FeatureSet octets 1-7) of the first DUT LL_FEATURE_RSP / LL_PERIPHERAL_FEATURE_REQ: octets 1-7 are always the
    sender's own (5.1.4); octet 0 of a RSP is FeatureSet_USED, so it is not compared."""
    for aa in r.links:
        for _, op, p in ll_ops(r, aa, "dut"):
            if op in (0x09, 0x0E) and len(p[2]) >= 11:
                return op, p[2][4:11]
    return None


def chk_feat(r, want):
    if not r.links:
        return NR, "no connection"
    got = own_features(r)
    if not got:
        return NR, "the DUT sent no LL_FEATURE_RSP / LL_PERIPHERAL_FEATURE_REQ"
    return (P if got[1] == want else F), f"opcode 0x{got[0]:02x} octets 1-7 {got[1].hex(' ')} (want {want.hex(' ')})"


def chk_vers(r, vers, comp):
    for aa in r.links:
        for _, op, p in ll_ops(r, aa, "dut"):
            if op == 0x0C and len(p[2]) >= 6:
                v, c = p[2][3], p[2][4] | p[2][5] << 8
                return (P if (v, c) == (vers, comp) else F), f"VersNr 0x{v:02x} CompId 0x{c:04x}"
    return NR, "the DUT sent no LL_VERSION_IND" if r.links else "no connection"


def ext_hdr(p):
    """2.3.4 Common Extended Advertising Payload of a type-7 PDU: {"adi": (did, sid), "aux": (ch, unit_us, offset_us), "sync": bytes}."""
    b = p[2]
    if b[0] & 0xF != 7 or len(b) < 4 or not b[2] & 0x3F:
        return {}
    flags, i, out = b[3], 4, {}
    for bit, n, name in ((0, 6, "adva"), (1, 6, "targeta"), (2, 1, "cte"), (3, 2, "adi"), (4, 3, "aux"), (5, 18, "sync"), (6, 1, "txpower")):
        if flags >> bit & 1:
            f, i = b[i:i + n], i + n
            if len(f) < n:
                return out
            if name == "adi":
                out["adi"] = (f[0] | (f[1] & 0xF) << 8, f[1] >> 4)
            elif name == "aux":
                unit = 300 if f[0] & 0x80 else 30
                out["aux"] = (f[0] & 0x3F, unit, ((f[1] | f[2] << 8) & 0x1FFF) * unit)
            elif name == "sync":
                out["sync"] = f
    return out


def dut_ext(r):
    return [p for p in r.fr if p[4] != DUT_PEER and p[2][0] & 0xF == 7]


def chk_auxptr(r):
    """2.3.4.5: the auxiliary packet starts no earlier than Aux Offset and no later than Aux Offset + one Offset Unit after
    the start of the packet holding the AuxPtr, on the channel the AuxPtr names."""
    ext = [p for p in dut_ext(r) if p[1] == ADV_AA]
    pri = [(p, ext_hdr(p)["aux"]) for p in ext if p[5] is not None and p[5] >= 37 and "aux" in ext_hdr(p)]
    if not pri:
        return NR, "no ADV_EXT_IND with an AuxPtr from the DUT"
    bad, ok = [], 0
    for p, (ch, unit, off) in pri:
        hit = [q for q in ext if q[5] == ch and off <= q[0] - p[0] <= off + unit]
        if hit:
            ok += 1
        elif any(q[0] > p[0] + off + unit for q in r.fr):  # the log goes on past the window, so the packet was due
            bad.append(f"t={p[0]} ch{ch} +{off}us")
    return (F, f"{len(bad)}/{len(pri)} AuxPtr targets missing, first {bad[0]}") if bad else (P, f"{ok} AuxPtr targets found")


def chk_sets(r):
    """4.4.2.10: several advertising sets, each with its own SID in the ADI."""
    sids = {ext_hdr(p)["adi"][1] for p in dut_ext(r) if "adi" in ext_hdr(p)}
    if len(sids) < 2:
        return NR, f"SIDs seen {sorted(sids)} (one set or none: not a multi-set image)"
    return P, f"SIDs {sorted(sids)}"


def chk_periodic(r):
    """4.4.2.12, 2.3.4.6: SyncInfo names the train's AA and interval; AUX_SYNC_IND starts are whole intervals apart within the
    advertiser's sleep clock (+/-500 ppm + 16 us, 4.2.2)."""
    si = next((ext_hdr(p)["sync"] for p in dut_ext(r) if "sync" in ext_hdr(p)), None)
    if not si:
        return NR, "no SyncInfo from the DUT"
    iv, aa = (si[2] | si[3] << 8) * 1250, int.from_bytes(si[9:13], "little")
    ts = [p[0] for p in r.fr if p[1] == aa]
    if len(ts) < 3:
        return F, f"SyncInfo AA 0x{aa:08X} interval {iv} us but {len(ts)} packets on it"
    bad = [b - a for a, b in zip(ts, ts[1:]) if abs((b - a) - round((b - a) / iv) * iv) > (b - a) * 500e-6 + 16]
    return (F, f"{len(bad)} gaps off the {iv} us grid, first {bad[0]} us") if bad else (P, f"{len(ts)} AUX_SYNC_IND on 0x{aa:08X}, {iv} us")


# --chip rows beyond the shared table (added only for that chip, so other chips' output is unchanged):
# expected values come from silicon (docs/measured-behaviour.md) and the Assigned Numbers, never from a model run.
CHIP_REQS = {"esp32s3": {
    "S3-1": ("5.1.4, 2.4.2.10, 4.6", "own FeatureSet octets 1-7 = f9 01 00 00 00 00 00: 2M, Coded, ext + periodic adv, CSA#2, "
             "Power Class 1, Min Used Channels; no CTE / ISO / power control (S3 silicon: E109, S31-E5; R-FEAT-1, R-PHY-4)", "base"),
    "S3-2": ("5.1.5, 2.4.2.13", "LL_VERSION_IND VersNr 0x09 (Core 5.0, S3 silicon S31-E5), CompId 0x02E5 (Espressif, Assigned Numbers)", "base"),
    "S3-3": ("2.3.4.5, 2.3.4", "every AuxPtr of the DUT's ADV_EXT_IND is followed by its auxiliary packet on the named channel, "
             "inside [Aux Offset, Aux Offset + Offset Unit]", "base"),
    "S3-4": ("4.4.2.10", "advertising sets: two or more SIDs in the DUT's ADIs (multi-set image)", "base"),
    "S3-5": ("4.4.2.12, 2.3.4.6", "periodic advertising: AUX_SYNC_IND on the SyncInfo AA, whole intervals apart within 500 ppm + 16 us", "base"),
}}
CHIP_CHECKS = {"esp32s3": {"S3-1": lambda r: chk_feat(r, bytes.fromhex("f9010000000000")),
                           "S3-2": lambda r: chk_vers(r, 0x09, 0x02E5), "S3-3": chk_auxptr, "S3-4": chk_sets,
                           "S3-5": chk_periodic}}

def judge_hci(log):
    rx = bytes.fromhex("".join(re.findall(r"HCIRX ([0-9a-f]+)", log)))
    if not re.search(rb"\x04\x0e.\x01\x03\x0c", rx, re.S):
        return {c[0]: ("skip (no HCI)", "no Command Complete for HCI_Reset on UART1 (stock HCI image does not answer either: simulator issue 5384)") for c in HCI_CMDS}
    out = {}
    for i, op, _, want in HCI_CMDS:
        o = re.escape(op.to_bytes(2, "little"))
        cc = re.search(rb"\x04\x0e(.)\x01" + o + rb"(.)", rx, re.S)
        cs = re.search(rb"\x04\x0f\x04(.)\x01" + o, rx, re.S)
        st = (cc[2] if cc else cs[1])[0] if (cc or cs) else None
        out[i] = (P, "") if st in want else (F, "no answer" if st is None else f"status 0x{st:02x}")
        if out[i][0] == P and i == "HCI-15":  # return parameter: 16 octets of Encrypted_Data, LSO first
            got = rx[cc.end():cc.end() + 16][::-1]
            out[i] = (P, "FIPS-197 ciphertext") if got == FIPS_CT else (F, f"Encrypted_Data {got.hex()}, want {FIPS_CT.hex()}")
    return out


# ---------------------------------------------------------------- running
# Lock-step of the scripted peer and the DUT, in seconds: the BLE medium's own lookahead, so nothing arrives late. The default, 10 us, is up to a third slower.
QUANTUM = "0.000024"
JOBS = int(os.environ.get("JOBS") or 2)  # simulators at a time; each is one busy thread


def run_one(name, elf, mcu, out, seed):
    plan, imp, secs = SCEN[name]
    d = out / f"{name}.s{seed}"
    d.mkdir(parents=True, exist_ok=True)
    (d / "peer.py").write_text(f"PLAN = {plan!r}\n" + (HERE / "conformance_peer.py").read_text())
    (d / "dut.board").write_text(f'peer: Wireless.ScriptedBlePeer @ sysbus 0x21000000\n    file: "{d}/peer.py"\n'
                                 '')
    kind = "flash" if elf.suffix == ".bin" else "elf"  # the C5 and C6 boot from a merged flash image
    m = f"  dut: {{mcu: {mcu}, {kind}: {elf}, overlay: {d}/dut.board" + "}\n"
    (d / "s.yaml").write_text(f"machines:\n{m}media:\n  - type: ble\n    connect: [dut.radio, dut.peer]\n{imp}quantum: {QUANTUM}\nseed: {seed}\n")
    return sim(d, ["run", "--scenario", d / "s.yaml", "--timeout", str(secs), "--frames", d / "frames.txt", "--frames-only", "ble"])


def run_hci(elf, mcu, out):
    d = out / "hci"
    d.mkdir(parents=True, exist_ok=True)
    (d / "hci.py").write_text(HCI_PEER % ([(0x0C03, "")] * 2 + [(op, prm) for _, op, prm, _ in HCI_CMDS]))  # Reset twice more: a slow boot may miss one
    (d / "dut.board").write_text(f'hci: UART.ScriptedUartPeer @ uart1\n    file: "{d}/hci.py"\n    baudRate: 115200\n')
    return sim(d, [mcu, "run", "--elf", elf, "--board", d / "dut.board", "--timeout", "5"])


LOG_MAX = 64 << 20  # octets of simulator output kept: an image that never boots prints bus warnings by the gigabyte


def sim(d, args, exe=None):
    with open(d / "run.log", "w+", errors="replace") as out, tempfile.TemporaryFile("w+", errors="replace") as err:
        p = subprocess.Popen([exe or os.environ.get("SIM", "sim"), *args, "--output", d / "console.txt"], stdout=out, stderr=err)
        rc, t0 = None, time.monotonic()
        while rc is None:  # stopped at 900 s of wall time or LOG_MAX of output, so a runaway cannot fill memory or the disk
            try:
                rc = p.wait(timeout=1)
            except subprocess.TimeoutExpired:
                over = os.fstat(out.fileno()).st_size + os.fstat(err.fileno()).st_size > LOG_MAX
                if over or time.monotonic() - t0 > 900:
                    p.kill()
                    p.wait()
                    rc = "output limit" if over else "wall-clock timeout"
        err.seek(0)
        out.truncate(min(LOG_MAX, os.fstat(out.fileno()).st_size))
        out.seek(0, 2)
        out.write(err.read(LOG_MAX))  # run.log: stdout, then stderr
        out.seek(0)
        log = out.read()
    if "build error" in log:  # a broken test bed must not read as a DUT verdict
        sys.exit(f"{d}: the scenario does not build:\n{log[-600:]}")
    fr = (d / "frames.txt").read_text(errors="replace") if (d / "frames.txt").exists() else ""
    con = (d / "console.txt").read_text(errors="replace") if (d / "console.txt").exists() else ""
    return log, fr, model_gap(log, rc, con) or rc


def model_gap(log, rc, console):
    """(SM, the simulator's own words) when the simulator did not carry the run and the DUT printed nothing: it refused the
    scenario (`Error:` line, non-zero exit) or the run was stopped at the output or wall-clock limit. Else None. Whoever
    judges a run returns this in place of a verdict: it says nothing about the DUT."""
    if rc == 0 or console.strip():
        return None
    err = re.search(r"^Error: .*", log, re.M)
    return (SM, err[0][:300]) if err else (SM, f"no console output; {rc}") if isinstance(rc, str) else None


def evaluate(elf, chip, out, seeds):
    mcu = MCU[chip]
    jobs = {(n, 1 + 100 * k): None for n in SCEN for k in range(seeds if n.endswith("loss") else 1)}
    with concurrent.futures.ThreadPoolExecutor(JOBS) as ex:
        futs = {ex.submit(run_one, n, elf, mcu, out, s): (n, s) for n, s in jobs}
        hci = ex.submit(run_hci, elf, mcu, out)
        for f in futs:
            jobs[futs[f]] = f.result()
        hci_log, _, hci_rc = hci.result()
    res = judge_hci(hci_log)
    if isinstance(hci_rc, tuple):  # model_gap: the simulator did not carry the HCI run
        res = dict.fromkeys(res, hci_rc)
    for i, (_, _, src) in REQS.items():
        if i in res:
            continue
        if src in (PEER_GAP, FRAMES_GAP):
            res[i] = ("skip (peer)", src)
            continue
        verdicts = []
        for (n, s), (log, fr, rc) in jobs.items():
            if n != src:
                continue
            if isinstance(rc, tuple):  # model_gap
                verdicts.append(rc)
                continue
            if rc not in (0, 1) or "Traceback" in log:
                verdicts.append((F, f"{n}.s{s}: sim exited {rc}" + (", peer script error" if "Traceback" in log else "")))
                continue
            if "peer-error" in log:  # the peer refused its stimulus (sim without the peer hooks): test bed, not a DUT verdict
                verdicts.append((NR, f"{n}.s{s}: " + re.search(r"peer-error .*", log)[0]))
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
    assert frames(line(5, ind).replace("BLE Tx ", "BLE Tx ch=37 phy=1M from=dut.peer "))[0][4] == DUT_PEER
    ok = line(0, ind) + line(10000, pk(0, 0)) + line(10230, pk(0, 1)) + line(40000, pk(1, 1)) + line(40230, pk(1, 0))
    assert chk_con3(Run("", ok)) == (P, "2 exchanges") and chk_con2(Run("", ok))[0] == P
    assert chk_con3(Run("", ok.replace(line(40230, pk(1, 0)), line(40230, pk(0, 0)))))[0] == F  # acked but SN not advanced
    assert chk_con2(Run("", ok.replace("0.040230", "0.040240")))[0] == F  # T_IFS 160 us
    assert [csa2(k, 0x8E89BED6, list(range(37))) for k in (1, 2, 3)] == [20, 6, 21]  # Vol 6 Part C 3.1 sample data
    assert [csa2(k, 0x8E89BED6, [9, 10, 21, 22, 23, 33, 34, 35, 36]) for k in (6, 7, 8)] == [23, 9, 34]
    rsp = lambda b: ok.replace(line(10230, pk(0, 1)), line(10230, aa + bytes([7, len(b)]) + b))
    s3f = CHIP_CHECKS["esp32s3"]
    assert s3f["S3-1"](Run("", rsp(bytes.fromhex("09fff9010000000000"))))[0] == P  # octet 0 (FeatureSet_USED) not compared
    assert s3f["S3-1"](Run("", rsp(bytes.fromhex("09ffff010000000000"))))[0] == F  # bits 9/10 claimed
    assert s3f["S3-2"](Run("", rsp(bytes.fromhex("0c09e5021600"))))[0] == P and s3f["S3-2"](Run("", ok))[0] == NR
    tx = lambda t, ch, aa_, b: f"[dut] [{t / 1e6:.6f}s] (ble0) BLE Tx ch={ch} phy=1M from=dut.radio len={len(b) + 4} data={(aa_ + b).hex(' ').upper()}\n"
    eind = lambda sid: bytes([0x07, 9, 8, 0x18, 0x01, sid << 4, 5, 0x14, 0x00])  # ADI did 1 + AuxPtr ch 5, 30 us units, offset 20 -> 600 us
    adva = bytes.fromhex("D6BE898E")
    ext = tx(0, 37, adva, eind(1)) + tx(610, 5, adva, bytes([0x07, 1, 0])) + tx(2000, 37, adva, eind(2))
    assert chk_auxptr(Run("", ext + tx(9000, 38, adva, b"\x00\x00")))[0] == F  # the second AuxPtr's packet never came
    assert chk_auxptr(Run("", ext))[0] == P and chk_sets(Run("", ext)) == (P, "SIDs [1, 2]")
    si = bytes(2) + (80).to_bytes(2, "little") + bytes(5) + aa + bytes(5)  # SyncInfo: interval 80 x 1.25 ms on AA aa
    per = tx(0, 5, adva, bytes([0x07, 21, 20, 0x20]) + si) + "".join(tx(t, 9, aa, b"\x07\x00") for t in (1000, 101000, 301010))
    assert chk_periodic(Run("", per))[0] == P and chk_periodic(Run("", per + tx(350000, 9, aa, b"\x07\x00")))[0] == F
    new = lambda t, b: f"[dut] [{t / 1e6:.6f}s] (ble0) BLE Tx ch=3 phy=1M from=dut len={len(b)} data={b.hex(' ').upper()}\n"
    assert [f[:4] for f in frames(new(5, ind))] == [f[:4] for f in frames(line(5, ind))]  # the simulator main frame format parses like the old one
    md = line(0, ind) + line(10000, pk(0, 0)) + line(10230, pk(0, 1)) + line(10460, pk(1, 1)) + line(10690, pk(1, 0))
    assert [p[0] for e in events(Run("", md).links[(0, 0x50C3A64B)]) for p in Run("", md).dut_side(e)] == [10230, 10690]  # MD: two exchanges in one event
    with tempfile.TemporaryDirectory() as t:  # sim(): the log is stdout then stderr, the exit status is passed on
        assert sim(pathlib.Path(t), ["-c", "echo o; echo e >&2; exit 1"], "sh")[::2] == ("o\ne\n", 1)
    assert model_gap("x\nError: no radio\n", 1, "") == (SM, "Error: no radio") and model_gap("", "output limit", "")[0] == SM
    assert model_gap("Error: x\n", 1, "[dut] ESP-ROM") is None and model_gap("", 1, "") is None  # the DUT printed; a plain exit 1


def main():
    selftest()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--chip", required=True, choices=MCU)
    ap.add_argument("--control")
    ap.add_argument("--out")
    ap.add_argument("--seeds", type=int, default=int(os.environ.get("SEEDS", "3")))
    ap.add_argument("elf")
    a = ap.parse_args()
    REQS.update(CHIP_REQS.get(a.chip, {}))
    CHECKS.update(CHIP_CHECKS.get(a.chip, {}))
    tmp = None if a.out else tempfile.TemporaryDirectory()
    out = pathlib.Path(a.out or tmp.name).resolve()
    elf = pathlib.Path(a.elf).resolve()
    if not elf.is_file():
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
