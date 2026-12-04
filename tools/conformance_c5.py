#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""ESP32-C5 conformance: every tools/conformance.py row plus the C5 rows of docs/chips/esp32c5-ble-controller-requirements.md.
The same rows judge the other chips of this controller generation (--chip esp32c6, esp32s31); CHIPS holds what differs,
from docs/chips/<chip>-ble-controller-requirements.md. Row ids keep the C5- prefix on every chip.

Same black box, peer and air-log rules as conformance.py (this file only adds rows, scenarios and HCI commands to it, then
runs its main with --chip esp32c5). Expected values come from Core 6.0 and Espressif's public C5 docs, never from an
implementation; each row cites its source. A model run, NOT evidence about silicon.

usage: conformance_c5.py [--chip esp32c5|esp32c6|esp32s31] [--control ELF] [--out DIR] [--seeds N] ELF
  Rows of a feature the DUT does not claim (LL_FEATURE_RSP) expect LL_UNKNOWN_RSP (2.4.2.8), rows of a claimed feature
  expect the procedure's own response, so one suite judges any C5 build whatever its Kconfig.
"""
import argparse, pathlib, re, sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import conformance as C  # noqa: E402

S, P, F, NR = C.S, C.P, C.F, C.NR
ESPRESSIF = 0x02E5  # Bluetooth SIG Assigned Numbers, Company Identifiers: Espressif Systems
PEER_FEATS = "ff40000000000000"  # octet 0 all set so the DUT's reply octet 0 is its own set (4.6); CSA#2 (bit 14)

# Features the C5 controller must claim. Source: ESP-IDF v6.1.1 docs/en/api-guides/ble/ble-feature-support-status.rst,
# "supported" (not "experimental") rows for a SOC_ESP_NIMBLE_CONTROLLER chip with SOC_BLE_50_SUPPORTED and
# SOC_BLE_PERIODIC_ADV_ENH_SUPPORTED (components/soc/esp32c5/include/soc/soc_caps.h; the C6 and S31 soc_caps.h define the
# same three), mapped to Vol 6 Part B 4.6 bits.
# Over the air only bits Table 4.9 marks valid from controller to controller are judged; HCI judges all of them.
MUST_CLAIM = {0: "LE Encryption", 5: "Data Length Extension", 8: "LE 2M PHY", 11: "LE Coded PHY",
              14: "Channel Selection Algorithm #2", 24: "PAST Sender", 25: "PAST Recipient"}
MUST_CLAIM_HCI = MUST_CLAIM | {6: "LL Privacy", 7: "Extended Scanner Filter Policies", 12: "LE Extended Advertising",
                               13: "LE Periodic Advertising", 36: "Periodic Advertising ADI"}
# Per chip: c the name in the row text; ver, src where VersNr 0x0E comes from; no the FeatureSet bits the same status
# table lists as unsupported or in development for that chip's soc_caps.h; unsup the C5-FEAT-2 wording of `no`.
UNSUP = "Core 6.0 feature Espressif lists as unsupported or in development on "
CHIPS = {
    "esp32c5": dict(c="C5", ver="is qualified to Core 6.0 (Espressif ble-qualification, QDID Q331318)", src="QDID Q331318",
                    no=(28, 29, 30, 31, 42, 45, 46, 47, 48, 63),
                    unsup=UNSUP + "C5 (42 Decision-Based Adv Filtering, 45 ISOAL, 46-48 Channel Sounding, 63 LL Extended "
                    "Feature Set) and no ISO (28-31; SOC_BLE_ISO_SUPPORTED absent)"),
    "esp32c6": dict(c="C6", ver="is qualified to Core 6.0 (Espressif ble-qualification, QDID Q335877)", src="QDID Q335877",
                    no=(17, 18, 19, 20, 21, 22, 23, 28, 29, 30, 31, 42, 45, 46, 47, 48, 63),
                    unsup=UNSUP + "C6 (42 Decision-Based Adv Filtering, 45 ISOAL, 46-48 Channel Sounding, 63 LL Extended "
                    "Feature Set), no ISO (28-31; SOC_BLE_ISO_SUPPORTED absent) and no CTE (17-23; SOC_BLE_CTE_SUPPORTED absent)"),
    "esp32s31": dict(c="S31", ver="is not in Espressif's ble-qualification table; its stock controller sent 0x0E on silicon "
                     "(S31-E5, docs/chips/ble-core-6.0-controller-requirements.md)", src="S31-E13 on silicon",
                     no=(42, 46, 47, 48, 63),
                     unsup=UNSUP + "S31 (42 Decision-Based Adv Filtering, 46-48 Channel Sounding, 63 LL Extended Feature Set); "
                     "ISO and ISOAL (28-31, 45) are experimental there (SOC_BLE_ISO_SUPPORTED) and not judged"),
}
NOT_CLAIMED = CHIPS["esp32c5"]["no"]  # install() selects the chip

# (id, opcode, CtrData hex, feature bit that makes it supported (None = mandatory), replies the spec allows if supported)
PROBES = [
    ("C5-LL-1", 0x0C, "0effff0000", None, (0x0C,)),           # 5.1.5  LL_VERSION_IND (CompId 0xFFFF: SIG test value)
    ("C5-LL-2", 0x12, "", 4, (0x13,)),                         # 5.1.8  LL_PING_REQ -> LL_PING_RSP
    ("C5-LL-3", 0x14, "fb004808fb004808", 5, (0x15,)),         # 5.1.9  LL_LENGTH_REQ 251 octets / 2120 us
    ("C5-LL-4", 0x14, "fb009042fb009042", 5, (0x15,)),         # 5.1.9, 4.5.10  with Coded-PHY times 17040 us
    ("C5-LL-5", 0x16, "0202", 8, (0x17,)),                     # 5.1.10 LL_PHY_REQ 2M (peripheral answers LL_PHY_RSP)
    ("C5-LL-6", 0x16, "0404", 11, (0x17,)),                    # 5.1.10 LL_PHY_REQ Coded
    ("C5-LL-7", 0x1D, "00", 26, (0x1E,)),                      # 5.1.15 LL_CLOCK_ACCURACY_REQ -> RSP
    ("C5-LL-8", 0x23, "010000", 33, (0x24, 0x11)),             # 5.1.17 LL_POWER_CONTROL_REQ -> RSP (or LL_REJECT_EXT_IND)
    ("C5-LL-9", 0x1A, "14", 18, (0x1B, 0x11)),                 # 5.1.12 LL_CTE_REQ -> LL_CTE_RSP or LL_REJECT_EXT_IND
    ("C5-LL-10", 0x28, "010a0a", 39, ()),                      # 5.1.22 LL_CHANNEL_REPORTING_IND: no response PDU defined
    ("C5-LL-11", 0x1C, "0000" + "00" * 18 + "0000" + "0000" + "00" + "01" + "00" * 6 + "0000", 25, ()),  # 5.1.13 PAST IND
    ("C5-LL-12", 0x27, "0100" "0000" "0000" "0000" "9001", 37, ()),  # 5.1.19 LL_SUBRATE_IND from the central
]

REQS = {
    "C5-ID-1": ("2.4.2.13; Vol 0 Part D", "LL_VERSION_IND VersNr 0x0E (Core 6.0): ESP32-{c} {ver}", "c5-C5-LL-1"),
    "C5-ID-2": ("2.4.2.13", f"LL_VERSION_IND CompId 0x{ESPRESSIF:04X} (Espressif, SIG Assigned Numbers)", "c5-C5-LL-1"),
    "C5-FEAT-1": ("4.6; 5.1.4", "LL_FEATURE_RSP claims every feature Espressif lists as supported on {c}: "
                  + ", ".join(f"{b} {n}" for b, n in MUST_CLAIM.items()), "c5-C5-LL-1"),
    "C5-FEAT-2": ("4.6", "LL_FEATURE_RSP claims no {unsup}", "c5-C5-LL-1"),
    "C5-FEAT-3": ("4.6; 2.4.2.10", "LL_FEATURE_RSP sets no RFU bit (bits 49-62 of page 0)", "c5-C5-LL-1"),
    "C5-LL-1": ("5.1.5", "central's LL_VERSION_IND answered with exactly one LL_VERSION_IND", "c5-C5-LL-1"),
    "C5-LL-2": ("5.1.8; 2.4.2.8", "LL_PING_REQ -> LL_PING_RSP if bit 4 claimed, else LL_UNKNOWN_RSP", "c5-C5-LL-2"),
    "C5-LL-3": ("5.1.9; 2.4.2.21", "LL_LENGTH_REQ (251, 2120 us) -> LL_LENGTH_RSP with legal values (27..251, 328..17040 us)",
                "c5-C5-LL-3"),
    "C5-LL-4": ("5.1.9; 4.5.10", "LL_LENGTH_REQ with Coded times (17040 us) -> LL_LENGTH_RSP with legal values; MaxRxTime >= 2128 "
                "when Coded (bit 11) is claimed", "c5-C5-LL-4"),
    "C5-LL-5": ("5.1.10; 2.4.2.22", "LL_PHY_REQ 2M -> LL_PHY_RSP (TX/RX_PHYS non-zero, no RFU bit) if bit 8, else LL_UNKNOWN_RSP",
                "c5-C5-LL-5"),
    "C5-LL-6": ("5.1.10; 2.4.2.22", "LL_PHY_REQ Coded -> LL_PHY_RSP if bit 11, else LL_UNKNOWN_RSP", "c5-C5-LL-6"),
    "C5-LL-7": ("5.1.15; 2.4.2.8", "LL_CLOCK_ACCURACY_REQ -> LL_CLOCK_ACCURACY_RSP if bit 26, else LL_UNKNOWN_RSP", "c5-C5-LL-7"),
    "C5-LL-8": ("5.1.17; 2.4.2.8", "LL_POWER_CONTROL_REQ -> LL_POWER_CONTROL_RSP / LL_REJECT_EXT_IND if bit 33, else "
                "LL_UNKNOWN_RSP", "c5-C5-LL-8"),
    "C5-LL-9": ("5.1.12; 2.4.2.8", "LL_CTE_REQ -> LL_CTE_RSP / LL_REJECT_EXT_IND if bit 18 (CTE Response), else LL_UNKNOWN_RSP", "c5-C5-LL-9"),
    "C5-LL-10": ("5.1.22; 2.4.2.8", "LL_CHANNEL_REPORTING_IND: link holds if bit 39, else LL_UNKNOWN_RSP", "c5-C5-LL-10"),
    "C5-LL-11": ("5.1.13; 2.4.2.8", "LL_PERIODIC_SYNC_IND: link holds if bit 25, else LL_UNKNOWN_RSP", "c5-C5-LL-11"),
    "C5-LL-12": ("5.1.19; 2.4.2.8", "LL_SUBRATE_IND: link holds if bit 37, else LL_UNKNOWN_RSP", "c5-C5-LL-12"),
    "C5-EXT-1": ("2.3.4; 2.3.4.5", "ADV_EXT_IND on 37-39 carries an AuxPtr with ChannelIndex 0..36 and AUX PHY 1M/2M/Coded",
                 "base"),
    "C5-EXT-2": ("2.3.4.5; 4.4.2.4", "the AUX_ADV_IND starts no earlier than the AuxPtr offset says (Offset x Offset Units after "
                 "the start of the ADV_EXT_IND) and on the channel it names", "base"),
    "C5-EXT-3": ("2.3.4.5; Vol 6 Part A 2", "the AUX_ADV_IND is sent on the PHY its AuxPtr names (air log phy=)", "base"),
    "C5-PER-1": ("4.4.2.12; 2.3.4.6", "periodic advertising: AUX_SYNC_IND trains spaced by one interval (multiple of 1.25 ms, "
                 ">= 7.5 ms) within the sleep-clock bound (4.2.2, 500 ppm + 16 us)", "base"),
}
HCI = [  # (id, opcode, params, allowed status, spec, what)
    ("C5-HCI-1", 0x1002, "", (0,), "Vol 4 Part E 7.4.2", "Read Local Supported Commands -> status 0"),
    ("C5-HCI-2", 0x202F, "", (0,), "Vol 4 Part E 7.8.46", "LE Read Maximum Data Length -> status 0 (C.8, DLE claimed)"),
    ("C5-HCI-3", 0x2031, "000303", (0,), "Vol 4 Part E 7.8.48", "LE Set Default PHY 2M+Coded -> status 0 (C.11)"),
    ("C5-HCI-4", 0x203B, "", (0,), "Vol 4 Part E 7.8.58", "LE Read Number of Supported Advertising Sets -> status 0 (C.17)"),
    ("C5-HCI-5", 0x203A, "", (0,), "Vol 4 Part E 7.8.57", "LE Read Maximum Advertising Data Length -> status 0 (C.17)"),
    ("C5-HCI-6", 0x204A, "", (0,), "Vol 4 Part E 7.8.69", "LE Read Periodic Advertiser List Size -> status 0 (C.21)"),
    ("C5-HCI-7", 0x204B, "", (0,), "Vol 4 Part E 7.8.74", "LE Read Transmit Power -> status 0 (C.17)"),
    ("C5-HCI-8", 0x2060, "", (0, 1), "Vol 4 Part E 7.8.2", "LE Read Buffer Size v2 -> status 0 or 0x01 (v2 is C.47, ISO)"),
    ("C5-HCI-9", 0x2087, "", (1,), "Vol 4 Part E 7.8.143; 4.5", "LE Read All Local Supported Features -> 0x01 Unknown HCI "
     "Command: Espressif lists LL Extended Feature Set as in development (C.70 makes it mandatory only with bit 63)"),
]
REQS |= {i: (spec, what, "hci") for i, _, _, _, spec, what in HCI}
REQS |= {"C5-HCI-10": ("Vol 4 Part E 7.8.3; 4.6", "LE Read Local Supported Features Page 0 claims every Espressif-supported "
                       "{c} feature: " + ", ".join(f"{b} {n}" for b, n in MUST_CLAIM_HCI.items()) + "; none of {no}", "hci"),
         "C5-HCI-11": ("Vol 4 Part E 7.4.1", "Read Local Version Information: HCI_Version and LMP/LL version 0x0E (Core 6.0, "
                       "{src}), Company 0x02E5", "hci")}

SCEN = {f"c5-{i}": ({"connects": 1, "steps": [(1 * S, "ctrl", (0x08, PEER_FEATS)), (1 * S, "ctrl", (op, d)), (2 * S, "att", (3,))]},
                    "", 10) for i, op, d, _, _ in PROBES}


def peer_t(r, op):  # time the peer sent its first PDU with this opcode
    t = [tt for aa in r.links for tt, o, _ in C.ll_ops(r, aa, "peer") if o == op]
    return min(t) if t else None


def dut_ctrl(r):
    return [(t, o, p) for aa in r.links for t, o, p in C.ll_ops(r, aa, "dut")]


def chk_probe(pid, op, bit, ok):
    def chk(r):
        if not r.links:
            return NR, "no connection"
        t0 = peer_t(r, op)
        if t0 is None:
            return NR, f"probe 0x{op:02x} not on air"
        f = C.feature_bits(r)
        if bit is not None and f is None:
            return NR, "DUT FeatureSet unseen: expectation unknown"
        supported = bit is None or f >> bit & 1
        replies = [(t, o, p) for t, o, p in dut_ctrl(r) if t > t0]
        if op == 0x14:  # the reply to LL_LENGTH_REQ is LL_LENGTH_RSP itself; feature bit 5 decides which
            replies = [x for x in replies if x[1] in (0x15, 0x07)]
        else:
            replies = [x for x in replies if x[1] not in (0x14, 0x15)]  # DLE the DUT starts by itself is not a reply
        lost = r.at("disconnect")
        if not supported and op == 0x12 and any(o == 0x13 for _, o, _ in replies):
            return P, "LL_PING_RSP (bit 4 is not valid controller to controller, 4.6 Table 4.9)"
        if not supported:
            u = [p for _, o, p in replies if o == 0x07]
            if not u:
                return F, f"feature bit {bit} not claimed, no LL_UNKNOWN_RSP (got {[hex(o) for _, o, _ in replies[:3]]})"
            return (P, "LL_UNKNOWN_RSP") if len(u[0][2]) > 3 and u[0][2][3] == op else (F, f"UnknownType {u[0][2][3:4].hex()}")
        if lost and lost[0] > t0:
            return F, "link lost after the probe: " + [w for _, w in r.ev if w.startswith("disconnect")][0]
        if not ok:
            bad = [o for _, o, _ in replies if o == 0x07]
            return (F, "LL_UNKNOWN_RSP to a claimed feature") if bad else (P, "link held")
        got = [x for x in replies if x[1] in ok]
        if not got:
            return F, f"no {'/'.join(hex(o) for o in ok)} within the run (8 s; 5.2 allows 40 s): {[hex(o) for _, o, _ in replies[:3]]}"
        _, o, p = got[0]
        return judge_value(pid, o, p[2], f)
    return chk


def judge_value(pid, o, pdu, f):
    d = pdu[3:]
    if o == 0x15:
        v = [int.from_bytes(d[i:i + 2], "little") for i in (0, 2, 4, 6)]
        if not (27 <= v[0] <= 251 and 328 <= v[1] <= 17040 and 27 <= v[2] <= 251 and 328 <= v[3] <= 17040):
            return F, f"illegal LL_LENGTH_RSP {v}"
        if pid == "C5-LL-4" and f >> 11 & 1 and v[1] < 2128:
            return F, f"Coded claimed but MaxRxTime {v[1]} < 2128 us"
        return P, f"LL_LENGTH_RSP {v}"
    if o == 0x17:
        if len(d) < 2 or not d[0] or not d[1] or (d[0] | d[1]) & 0xF8:
            return F, f"LL_PHY_RSP TX/RX_PHYS {d[:2].hex()}"
        return P, f"LL_PHY_RSP tx 0x{d[0]:02x} rx 0x{d[1]:02x}"
    return P, f"0x{o:02x}"


def version(r):
    v = [p for _, o, p in dut_ctrl(r) if o == 0x0C]
    return v, (v[0][2][3:8] if v else None)


def chk_id(field):
    def chk(r):
        v, d = version(r)
        if not v:
            return NR, "DUT sent no LL_VERSION_IND"
        if field == "vers":
            return (P, "VersNr 0x0e") if d[0] == 0x0E else (F, f"VersNr 0x{d[0]:02x}")
        comp = int.from_bytes(d[1:3], "little")
        return (P, f"CompId 0x{comp:04x}") if comp == ESPRESSIF else (F, f"CompId 0x{comp:04x}")
    return chk


def chk_ll1(r):
    v, _ = version(r)
    return (NR, "DUT sent no LL_VERSION_IND") if not v else (F, f"{len(v)} LL_VERSION_IND") if len(v) > 1 else (P, "")


def chk_feat(kind):
    def chk(r):
        f = C.feature_bits(r)
        if f is None:
            return NR, "DUT FeatureSet unseen"
        if kind == 1:
            miss = [f"{b} {n}" for b, n in MUST_CLAIM.items() if not f >> b & 1]
            return (F, "missing " + ", ".join(miss)) if miss else (P, f"FeatureSet 0x{f:016x}")
        if kind == 2:
            extra = [b for b in NOT_CLAIMED if f >> b & 1]
            return (F, f"claims bits {extra}") if extra else (P, f"FeatureSet 0x{f:016x}")
        rfu = [b for b in range(49, 63) if f >> b & 1]
        return (F, f"RFU bits {rfu}") if rfu else (P, "")
    return chk


# ---------------------------------------------------------------- extended / periodic advertising (air log only)
FR = re.compile(r"\[([\d.]+)s\] \(ble\d*\) BLE Tx ch=(\d+) phy=(\S+) (?:from=\S+ )?len=\d+ data=([0-9A-F ]+)")
PHY = {0: "1M", 1: "2M", 2: "Coded"}


def air(raw):
    return [(round(float(t) * 1e6), int(ch), phy, bytes.fromhex(d)) for t, ch, phy, d in FR.findall(raw)]


def ext_hdr(b):
    """2.3.4: (AdvMode, {field: bytes}) of an extended advertising PDU (b = AA + header + payload)."""
    pl = b[6:6 + b[5]]
    if not pl:
        return None, {}
    n, flags, i, out = pl[0] & 0x3F, pl[1] if pl[0] & 0x3F else 0, 2, {}
    for bit, name, size in ((0, "AdvA", 6), (1, "TargetA", 6), (2, "CTEInfo", 1), (3, "ADI", 2), (4, "AuxPtr", 3),
                            (5, "SyncInfo", 18), (6, "TxPower", 1)):
        if flags >> bit & 1:
            out[name] = pl[i:i + size]
            i += size
    return pl[0] >> 6, out


def aux_ptr(f):
    v = int.from_bytes(f, "little")
    return v & 0x3F, (v >> 7) & 1, (v >> 8) & 0x1FFF, (v >> 21) & 7  # ChannelIndex, OffsetUnits, AuxOffset, AuxPHY


def ext_pairs(r):
    a = [x for x in air(r.raw) if int.from_bytes(x[3][:4], "little") == C.ADV_AA and x[3][4] & 0xF == 7]
    out = []
    for i, x in enumerate(a):
        if x[1] < 37:
            continue
        _, h = ext_hdr(x[3])
        if "AuxPtr" in h:
            nxt = next((y for y in a[i + 1:] if y[1] < 37), None)
            out.append((x, aux_ptr(h["AuxPtr"]), nxt))
    return out


def chk_ext(n):
    def chk(r):
        if not getattr(r, "raw", "") or not air(r.raw):
            return NR, "air log has no channel/PHY fields"
        pairs = ext_pairs(r)
        if not pairs:
            return NR, "no ADV_EXT_IND with AuxPtr (legacy advertising)"
        bad = []
        for x, (ch, units, off, phy), nxt in pairs:
            if n == 1 and (ch > 36 or phy > 2):
                bad.append(f"AuxPtr ch {ch} phy {phy}")
            if n == 2 and nxt:
                at = x[0] + off * (300 if units else 30)
                if nxt[1] != ch or nxt[0] < at:
                    bad.append(f"AUX on ch {nxt[1]} at +{nxt[0] - x[0]} us, AuxPtr ch {ch} +{at - x[0]} us")
            if n == 3 and nxt and nxt[2] != PHY.get(phy):
                bad.append(f"AUX sent on {nxt[2]}, AuxPtr says {PHY.get(phy)}")
        return (F, f"{len(bad)}/{len(pairs)}: {bad[0]}") if bad else (P, f"{len(pairs)} ADV_EXT_IND")
    return chk


def chk_per1(r):
    if not getattr(r, "raw", ""):
        return NR, "air log has no channel/PHY fields"
    a = air(r.raw)
    sync = [x for x in a if int.from_bytes(x[3][:4], "little") == C.ADV_AA and x[3][4] & 0xF == 7 and x[1] < 37
            and "SyncInfo" in ext_hdr(x[3])[1]]
    if not sync:
        return NR, "no AUX_ADV_IND with SyncInfo (no periodic advertising)"
    si = ext_hdr(sync[0][3])[1]["SyncInfo"]
    itvl = int.from_bytes(si[2:4], "little") * 1250
    paa = int.from_bytes(si[9:13], "little")
    t = [x[0] for x in a if int.from_bytes(x[3][:4], "little") == paa]
    if itvl < 7500:
        return F, f"SyncInfo interval {itvl} us < 7.5 ms"
    if len(t) < 3:
        return NR, f"{len(t)} AUX_SYNC_IND on the periodic access address"
    bad = [b - a_ for a_, b in zip(t, t[1:]) if abs((b - a_) - itvl * round((b - a_) / itvl)) > itvl * 500e-6 + 16]
    return (F, f"{len(bad)} spacings off the {itvl} us grid, e.g. {bad[0]} us") if bad else (P, f"{len(t)} AUX_SYNC_IND, {itvl} us")


CHECKS = {"C5-ID-1": chk_id("vers"), "C5-ID-2": chk_id("comp"), "C5-FEAT-1": chk_feat(1), "C5-FEAT-2": chk_feat(2),
          "C5-FEAT-3": chk_feat(3), "C5-EXT-1": chk_ext(1), "C5-EXT-2": chk_ext(2), "C5-EXT-3": chk_ext(3), "C5-PER-1": chk_per1}
CHECKS |= {i: chk_probe(i, op, bit, ok) for i, op, _, bit, ok in PROBES}
CHECKS["C5-LL-1"] = chk_ll1


def judge_hci_c5(rx):
    """Return-parameter rows on top of conformance.judge_hci's status rows (rx: the H4 bytes the DUT sent)."""
    out = {}
    m = re.search(rb"\x04\x0e\x0c\x01\x03\x20\x00(.{8})", rx, re.S)  # 7.8.3: LE_Features, 8 octets
    if m:
        f = int.from_bytes(m[1], "little")
        miss = [b for b in MUST_CLAIM_HCI if not f >> b & 1]
        extra = [b for b in NOT_CLAIMED if f >> b & 1]
        out["C5-HCI-10"] = (F, f"0x{f:016x}: missing {miss}, extra {extra}") if miss or extra else (P, f"0x{f:016x}")
    m = re.search(rb"\x04\x0e\x0c\x01\x01\x10\x00(.{8})", rx, re.S)  # 7.4.1: HCI_Ver, HCI_Subver(2), LMP_Ver, Company(2), LMP_Subver(2)
    if m:
        d = m[1]
        ok = d[0] == 0x0E and d[3] == 0x0E and int.from_bytes(d[4:6], "little") == ESPRESSIF
        out["C5-HCI-11"] = (P if ok else F, f"HCI 0x{d[0]:02x} LL 0x{d[3]:02x} company 0x{int.from_bytes(d[4:6], 'little'):04x}")
    return out


def judge_hci(log):
    res = _judge_hci(log)
    rx = bytes.fromhex("".join(re.findall(r"HCIRX ([0-9a-f]+)", log)))
    extra = judge_hci_c5(rx)
    skip = next(iter(res.values()))
    for i in ("C5-HCI-10", "C5-HCI-11"):
        res[i] = extra.get(i, skip if skip[0].startswith("skip") else (F, "no Command Complete with return parameters"))
    return res


_judge_hci = C.judge_hci


class Run(C.Run):  # keeps the raw air log: the EXT/PER rows need the PHY field that C.frames drops
    def __init__(self, log, fr, dut_central=False):
        super().__init__(log, fr, dut_central)
        self.raw = fr


def selftest():
    ptr = (5 | 1 << 7 | 100 << 8 | 1 << 21).to_bytes(3, "little")
    pdu = bytes.fromhex("D6BE898E") + bytes([0x07, 5, 4, 0x10]) + ptr
    assert ext_hdr(pdu)[1]["AuxPtr"] == ptr and aux_ptr(ptr) == (5, 1, 100, 1)
    assert set(CHECKS) == set(REQS) - {i for i, *_ in HCI} - {"C5-HCI-10", "C5-HCI-11"}
    rx = bytes.fromhex("040e0c01032000" + (1 | 1 << 5 | 1 << 8).to_bytes(8, "little").hex())
    assert judge_hci_c5(rx)["C5-HCI-10"][0] == F
    for chip, c in CHIPS.items():  # every row text formats for every chip; the C5 wording is the one its tables were made with
        text = {i: w.format(**c) for i, (_, w, _) in REQS.items()}
        assert chip != "esp32c5" or text["C5-ID-1"].endswith("ESP32-C5 is qualified to Core 6.0 (Espressif ble-qualification, QDID Q331318)")
        assert str(c["no"]) in text["C5-HCI-10"] and not set(c["no"]) & set(MUST_CLAIM_HCI)


def install(chip="esp32c5"):
    """Add the C5 rows to conformance.py's tables (this process only), worded and bounded for this chip."""
    global NOT_CLAIMED
    NOT_CLAIMED = CHIPS[chip]["no"]
    C.REQS |= {i: (sec, what.format(**CHIPS[chip]), src) for i, (sec, what, src) in REQS.items()}
    C.SCEN |= SCEN
    C.CHECKS |= CHECKS
    C.HCI_CMDS = C.HCI_CMDS + [(i, op, prm, ok) for i, op, prm, ok, _, _ in HCI]
    C.Run = Run
    C.judge_hci = judge_hci


if __name__ == "__main__":
    selftest()
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("--chip", default="esp32c5", choices=CHIPS)
    a, rest = ap.parse_known_args()
    install(a.chip)
    sys.argv[1:] = ["--chip", a.chip, *rest]
    C.main()
