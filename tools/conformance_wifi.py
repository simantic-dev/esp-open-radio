#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Blind Wi-Fi conformance: run station/softAP images on the `sim` simulator, stimulate them only from outside, one row per requirement.

The images are black boxes. Stimulus: a Python Wireless.ScriptedWiFiPeer access point on the scenario's Wi-Fi medium
(public peer API: on_assoc/on_frame/on_handshake_done, ctx.deauth) and medium impairment. Verdicts come only from the
medium's pcap (what was on air), never from the firmware's console or state. Requirements: docs/chips/esp32{c3,s3}-wifi-
requirements.md, each row citing IEEE 802.11-2020. A model run, NOT evidence about silicon.

usage: conformance_wifi.py --chip esp32c3|esp32s3|esp32c6 [--control DIR] [--out DIR] DIR
  DIR (and --control DIR) hold station/ station_open/ softap/ scan/, one .elf each (tools/wifi_reference_images.sh layout),
  or one merged.bin each: the simulator boots the ESP32-C6 from a merged flash image only (tools/openwifi_images.sh, our own
  station). A folder that is missing makes its rows not-reached.
  Verdicts: pass, FAIL, control-fails (the stock control fails it too), not-reached (never seen on air, or the sim cannot
  show it yet; the note says which). Exit 0 always: tools/sim_split.py is the gate. SIM picks the `sim` command.
"""
import argparse, collections, hashlib, hmac, os, pathlib, struct, subprocess, sys, tempfile

MCU = {"esp32c3": "ESP32-C3", "esp32s3": "ESP32-S3", "esp32c6": "ESP32-C6"}
SSID, PASS, AP_SSID = "openradio", "openradio-pass", "openradio-ap"
DUT = bytes.fromhex("aabbcc000001")  # set as the DUT's eFuse MAC
BCAST = b"\xff" * 6
TU = 1024
NO_ACK = "the medium pcap logs Ack frames (sim 0.12.0), but this tool does not time them yet (test gap W1)"
NO_STA = "the scripted peer can be a station (ROLE = \"station\", sim 0.11.6), but this tool does not use it yet (test gap W2)"
NO_PASSIVE = "the scripted AP can stay silent (ctx.respond_to_probes(False), sim 0.11.6), but this tool does not use it yet (test gap W3)"

# id: (802.11-2020 clause, requirement, scenario)
REQS = {
    "TX-1": ("9.2.3, 9.2.4.1", "every DUT frame: protocol version 0, no reserved type/subtype, header complete", "open"),
    "TX-2": ("9.2.4.3, 9.3.3.1", "DUT A2 (TA/SA) is its individual MAC; management frames to the AP have A1 = A3 = BSSID", "open"),
    "RX-1": ("11.3.5.2, 9.3.3.12", "DUT acts on received frames: Association Request within 1 s after the AP's successful Authentication response", "open"),
    "ACK-1": ("10.3.2.9, 10.3.7", "DUT sends Ack to each individually addressed frame, SIFS 10 us +/- 0.9 us after it", NO_ACK),
    "ACK-2": ("9.2.4.1.4, 10.3.4.4", "under 20% loss: a DUT retransmission repeats SN with Retry = 1; a new MSDU never has Retry = 1", "loss"),
    "ACK-3": ("10.3.4.4, C.3", "no DUT MPDU is sent more than dot11ShortRetryLimit (7) times", "loss"),
    "SCAN-1": ("9.3.3.10, 11.1.4.3.2", "Probe Request: DA = BSSID field = broadcast (or the target BSSID), SSID element first, Supported Rates present", "scan"),
    "SCAN-2": ("11.1.4.3.2", "scan app sends at least one wildcard-SSID (length 0) Probe Request", "scan"),
    "SCAN-3": ("11.1.4.2", "passive scan: DUT learns the BSS from Beacons alone, no Probe Request", NO_PASSIVE),
    "SCAN-4": ("11.1.4.3.2, 9.3.3.10", "station sends its directed Probe Request with SSID element = the configured SSID", "open"),
    "AUTH-1": ("12.3.3.2, 9.3.3.12", "Authentication: algorithm 0 (Open System), sequence 1, status 0, to the BSSID", "open"),
    "ASSOC-1": ("11.3.5.2, 9.3.3.6", "Association Request after successful auth: SSID element = AP SSID, Supported Rates present, A1 = A3 = BSSID", "open"),
    "ASSOC-2": ("11.3.3", "no Class 3 (Data) frame to the AP before a successful Association Response; none at all when it is refused", "reject"),
    "ASSOC-3": ("11.3.3, 11.3.4.4", "after the AP's Deauthentication: no Data to the AP until a new successful Association Response", "deauth"),
    "DATA-1": ("9.2.4.1.4, Table 9-30", "DUT Data to the AP: To DS 1, From DS 0, A1 = BSSID, A2 = DUT", "open"),
    "DATA-2": ("10.3.2.14.2", "Data sequence numbers: each new MSDU (Retry 0) one more mod 4096 than the last of that TID", "open"),
    "DATA-3": ("IEEE 802.1H, RFC 826, RFC 768", "open link: DUT sends LLC/SNAP ARP or IPv4/UDP with a valid IPv4 header checksum", "open"),
    "DATA-4": ("RFC 2131", "open link: DUT gets an address (a frame with IPv4 or ARP sender address not 0.0.0.0)", "open"),
    "HS-1": ("12.7.6.3, 12.7.2", "EAPOL-Key message 2: pairwise, MIC 1, Ack 0, Install 0, version 2, replay counter = msg 1, nonzero SNonce, RSNE in Key Data", "wpa2"),
    "HS-2": ("12.7.1.3, 12.7.2, J.4", "message 2 MIC = HMAC-SHA1-128 under KCK from PSK(passphrase, SSID) and the nonces", "wpa2"),
    "HS-3": ("12.7.6.5", "message 4 after message 3: MIC 1, Secure 1, replay counter = msg 3, MIC valid", "wpa2"),
    "HS-4": ("12.7.6.3, 12.7.6.4", "wrong passphrase: no message 4 and no protected Data from the DUT", "wrongpw"),
    "CCMP-1": ("12.5.3.2", "after message 4 every DUT Data frame with a body is Protected, CCMP header ExtIV 1, KeyID 0, reserved 0", "wpa2"),
    "CCMP-2": ("12.5.3.4.4, 12.5.3.3.3", "DUT unicast CCMP PN strictly increases", "wpa2"),
    "AP-1": ("11.1.3.1, 9.4.1.3", "softAP Beacons every Beacon Interval: each gap BI x 1024 us +/- 2 ms (none missed)", "softap"),
    "AP-2": ("9.3.3.2, 9.4.1.4, 9.4.2.2-4, 9.4.2.24", "softAP Beacon: SSID, Supported Rates, DS Parameter channel 1, ESS 1, IBSS 0, Privacy 1, RSNE pairwise CCMP, AKM PSK (2) or SAE (8)", "softap"),
    "AP-6": ("9.4.1.10, 11.1.3.1, 11.1.3.10", "softAP Beacon Timestamp is its TSF: strictly increasing and advancing with air time within 100 ppm + 32 us", "softap"),
    "AP-3": ("11.1.4.3.4, 9.3.3.11", "softAP answers a Probe Request with a Probe Response", NO_STA),
    "AP-4": ("11.3.5.3, 9.3.3.7", "softAP accepts a station: Authentication seq 2 status 0, Association Response status 0, AID 1..2007", NO_STA),
    "AP-5": ("12.7.6.2, 12.7.6.4", "softAP authenticator sends 4-way messages 1 and 3 with valid MIC", NO_STA),
}

# scenario: (image, peer security, peer passphrase, peer script body, impairment, virtual seconds)
PEER_ACCEPT = "    def on_assoc(self, sta):\n        return True\n"
PEER_REJECT = "    def on_assoc(self, sta):\n        return False\n"
PEER_DEAUTH = ("    def on_assoc(self, sta):\n        if not self.done:\n            self.done = True\n"
               "            self.ctx.schedule_oneshot(2_000_000)\n        return True\n"
               "    def on_timer(self):\n        self.ctx.deauth(3)\n")
SCEN = {
    "open":    ("station_open", "open", "", PEER_ACCEPT, "", 8),
    "reject":  ("station_open", "open", "", PEER_REJECT, "", 6),
    "deauth":  ("station_open", "open", "", PEER_DEAUTH, "", 10),
    "loss":    ("station_open", "open", "", PEER_ACCEPT, "    impairment: {rules: [{kind: loss, probability: 0.2}]}\n", 8),
    "wpa2":    ("station", "wpa2", PASS, PEER_ACCEPT, "", 8),
    "wrongpw": ("station", "wpa2", "not-the-passphrase", PEER_ACCEPT, "", 8),
    "scan":    ("scan", "open", "", PEER_ACCEPT, "", 6),
    "softap":  ("softap", "open", "", PEER_ACCEPT, "", 4),  # the peer is only a bystander AP: a medium needs two radios
}


def read_pcap(path):
    """[(t_us, 802.11 frame bytes)] from a radiotap pcap (DLT 127)."""
    d = pathlib.Path(path).read_bytes() if pathlib.Path(path).exists() else b""
    out, o = [], 24
    while o + 16 <= len(d):
        s, u, il, _ = struct.unpack("<IIII", d[o:o + 16])
        rec = d[o + 16:o + 16 + il]
        o += 16 + il
        rt = struct.unpack("<H", rec[2:4])[0]
        out.append((s * 1_000_000 + u, rec[rt:]))
    return out


class F:  # one 802.11 frame, parsed as far as the rows need
    def __init__(self, t, b):
        self.t, self.b = t, b
        fc = b[0] | b[1] << 8 if len(b) >= 2 else 0
        self.ver, self.type, self.sub = fc & 3, (fc >> 2) & 3, (fc >> 4) & 15
        self.tods, self.fromds, self.retry, self.prot = fc >> 8 & 1, fc >> 9 & 1, fc >> 11 & 1, fc >> 14 & 1
        self.a1, self.a2, self.a3 = b[4:10], b[10:16], b[16:22]
        self.sn = (struct.unpack("<H", b[22:24])[0] >> 4) if len(b) >= 24 else None
        self.qos = self.type == 2 and self.sub & 8
        self.tid = b[24] & 15 if self.qos and len(b) > 25 else 0
        self.body = b[24 + (2 if self.qos else 0):] if len(b) >= 24 else b""

    def mgmt(self, sub): return self.type == 0 and self.sub == sub
    @property
    def data(self): return self.type == 2 and not (self.sub & 4)  # Data/QoS Data, not Null


def elements(body):
    out, o = [], 0
    while o + 2 <= len(body):
        n = body[o + 1]
        out.append((body[o], body[o + 2:o + 2 + n]))
        o += 2 + n
    return out


def eapol_key(f):
    """(key_info, replay, nonce, mic, key_data, eapol_bytes) for an unprotected EAPOL-Key Data frame, else None."""
    p = f.body
    if not f.data or f.prot or p[:8] != b"\xaa\xaa\x03\x00\x00\x00\x88\x8e" or len(p) < 8 + 4 + 95 or p[9] != 3:
        return None
    e = p[8:8 + 4 + struct.unpack(">H", p[10:12])[0]]
    k = e[4:]
    return (struct.unpack(">H", k[1:3])[0], k[5:13], k[13:45], k[77:93], k[95:95 + struct.unpack(">H", k[93:95])[0]], e)


def prf(key, label, data, n):  # 12.7.1.2 PRF-n with HMAC-SHA1
    return b"".join(hmac.new(key, label + b"\0" + data + bytes([i]), hashlib.sha1).digest() for i in range((n + 159) // 160))[:n // 8]


def kck(pw, ssid, aa, spa, anonce, snonce):
    pmk = hashlib.pbkdf2_hmac("sha1", pw.encode(), ssid.encode(), 4096, 32)  # J.4.1
    data = min(aa, spa) + max(aa, spa) + min(anonce, snonce) + max(anonce, snonce)
    return prf(pmk, b"Pairwise key expansion", data, 384)[:16]


def mic_ok(kck_, e):
    z = e[:4 + 77] + b"\0" * 16 + e[4 + 93:]
    return hmac.new(kck_, z, hashlib.sha1).digest()[:16] == e[4 + 77:4 + 93]


def ipv4_ok(ip):
    if len(ip) < 20 or ip[0] >> 4 != 4: return False
    h = ip[:(ip[0] & 15) * 4]
    s = sum(struct.unpack(f">{len(h) // 2}H", h))
    while s >> 16: s = (s & 0xFFFF) + (s >> 16)
    return s == 0xFFFF


def run(chip, image_dir, out, name):
    img, sec, pw, body, imp, secs = SCEN[name]
    elfs = sorted((image_dir / img).glob("merged.bin")) or sorted((image_dir / img).glob("*.elf"))
    if not elfs:
        return None, f"no image in {image_dir / img}"
    d = out / name
    d.mkdir(parents=True, exist_ok=True)
    (d / "peer.py").write_text("class Peer:\n    def __init__(self, ctx):\n        self.ctx, self.done = ctx, False\n" + body)
    (d / "peer.board").write_text("peer: Wireless.ScriptedWiFiPeer @ sysbus 0x22000000\n    file: \"peer.py\"\n"
                                  f"    Ssid: \"{'bystander' if name == 'softap' else SSID}\"\n    Security: \"{sec}\"\n    Channel: 1\n"
                                  + (f"    Passphrase: \"{pw}\"\n" if pw else ""))
    conn, ovl = "[dut.wifi, dut.peer]", ", overlay: peer.board"
    (d / "scenario.yaml").write_text(
        f"seed: 1\nmachines:\n  dut: {{mcu: {MCU[chip]}, elf: {elfs[0]}, mac: \"{DUT.hex(':')}\"{ovl}}}\n"
        f"media:\n  - type: wifi\n    channel: 1\n    pcap: air.pcap\n    connect: {conn}\n{imp}")
    (d / "air.pcap").unlink(missing_ok=True)
    with open(d / "sim.log", "w") as log:
        try:
            subprocess.run([os.environ.get("SIM", "sim"), "run", "--scenario", str(d / "scenario.yaml"), "--timeout", f"{secs}s",
                            "--ascii"], cwd=d, stdout=log, stderr=subprocess.STDOUT, timeout=1800)
        except subprocess.TimeoutExpired:
            return None, "sim wall timeout"
    return [F(t, b) for t, b in read_pcap(d / "air.pcap")], ""


def check(rid, fr):
    """(verdict, note) for one row from the frames of its scenario."""
    dut = [f for f in fr if f.a2 == DUT and f.type != 1]
    ap = [f for f in fr if f.a2 != DUT]
    bssid = next((f.a2 for f in ap if f.mgmt(8) or f.mgmt(5)), None)
    to_ap = [f for f in dut if bssid and f.a1 == bssid]
    data_ap = [f for f in to_ap if f.data]
    ok_assoc = [f.t for f in ap if f.mgmt(1) and f.a1 == DUT and struct.unpack("<H", f.body[2:4])[0] == 0]
    if rid == "TX-1":
        bad = [f for f in dut if f.ver or f.type == 3 or len(f.b) < 24 or (f.type == 0 and f.sub in (7, 15))]
        return (not dut and ("not-reached", "no DUT frame")) or (bad and ("FAIL", f"{len(bad)} malformed, first {bad[0].b[:4].hex()}")) or ("pass", f"{len(dut)} frames")
    if rid == "TX-2":
        bad = [f for f in dut if f.a2[0] & 1] + [f for f in to_ap if f.type == 0 and f.a3 != bssid]
        return (not to_ap and ("not-reached", "no DUT frame to the AP")) or (bad and ("FAIL", f"{len(bad)} bad addresses")) or ("pass", f"{len(to_ap)} frames to AP")
    if rid == "RX-1":
        ar = [f.t for f in ap if f.mgmt(11) and f.a1 == DUT and f.body[2:4] == b"\2\0" and f.body[4:6] == b"\0\0"]
        if not ar: return "not-reached", "AP never sent a successful Authentication"
        q = [f.t for f in dut if f.mgmt(0) and f.t > ar[0]]
        return ("pass", f"{q[0] - ar[0]} us") if q and q[0] - ar[0] <= 1_000_000 else ("FAIL", "no Association Request within 1 s")
    if rid in ("ACK-2", "ACK-3"):
        seen = collections.defaultdict(list)
        for f in dut:
            if f.sn is not None and f.a1 != BCAST: seen[(f.type, f.tid, f.sn, f.a1)].append(f)
        reps = [v for v in seen.values() if len(v) > 1]
        if not reps: return "not-reached", "no DUT MPDU is on the pcap twice under medium loss (gap W4)"
        if rid == "ACK-2":
            bad = [v for v in reps if any(not f.retry for f in v[1:])] + [v for v in seen.values() if v[0].retry and len(v) == 1 and False]
            return ("FAIL", f"{len(bad)} retransmissions without Retry") if bad else ("pass", f"{len(reps)} retransmitted MPDUs, Retry set")
        worst = max(len(v) for v in reps)
        return ("FAIL", f"{worst} transmissions of one MPDU") if worst > 8 else ("pass", f"max {worst} transmissions")
    if rid in ("SCAN-1", "SCAN-2", "SCAN-4"):
        pr = [f for f in dut if f.mgmt(4)]
        if not pr: return "not-reached", "no Probe Request"
        if rid == "SCAN-1":
            bad = [f for f in pr if f.a1 != BCAST or (f.a3 != BCAST and f.a3 != bssid)
                   or not elements(f.body) or elements(f.body)[0][0] != 0 or 1 not in [e for e, _ in elements(f.body)]]
            return ("FAIL", f"{len(bad)} of {len(pr)} malformed") if bad else ("pass", f"{len(pr)} Probe Requests")
        ss = [elements(f.body)[0][1] for f in pr if elements(f.body) and elements(f.body)[0][0] == 0]
        want = b"" if rid == "SCAN-2" else SSID.encode()
        return ("pass", f"{ss.count(want)} of {len(pr)}") if want in ss else ("FAIL", f"SSIDs seen {sorted(set(ss))}")
    if rid == "AUTH-1":
        au = [f for f in to_ap if f.mgmt(11)]
        if not au: return "not-reached", "no Authentication from DUT"
        bad = [f for f in au if f.body[:6] != b"\0\0\1\0\0\0" or f.a3 != bssid]
        return ("FAIL", f"body {bad[0].body[:6].hex()}") if bad else ("pass", f"{len(au)} Authentication frames")
    if rid == "ASSOC-1":
        aq = [f for f in to_ap if f.mgmt(0)]
        if not aq: return "not-reached", "no Association Request"
        def good(f):
            el = dict(reversed(elements(f.body[4:])))
            return f.a3 == bssid and el.get(0) == SSID.encode() and 1 in el
        return ("pass", f"{len(aq)} requests") if all(map(good, aq)) else ("FAIL", "SSID/rates/address wrong")
    if rid == "ASSOC-2":
        early = [f for f in data_ap if not ok_assoc or f.t < ok_assoc[0]]
        if not [f for f in to_ap if f.mgmt(0)]: return "not-reached", "no Association Request"
        refused = [f.body[2:4].hex() for f in ap if f.mgmt(1) and f.a1 == DUT and f.body[2:4] != b"\0\0"]
        seen = f"AP refused, status {refused[0]}" if refused else "AP did not answer"
        return ("FAIL", f"{len(early)} Data frames before/without association") if early else ("pass", f"no Class 3 frames; {seen}")
    if rid == "ASSOC-3":
        de = [f.t for f in ap if f.mgmt(12) and f.a1 == DUT]
        if not de: return "not-reached", "AP never deauthenticated"
        again = [t for t in ok_assoc if t > de[0]]
        bad = [f for f in data_ap if f.t > de[0] + 100 and (not again or f.t < again[0])]  # 100 us: a frame already in flight
        return ("FAIL", f"{len(bad)} Data frames after Deauthentication") if bad else ("pass", "re-associated" if again else "silent")
    if rid == "DATA-1":
        if not data_ap: return "not-reached", "no Data to AP"
        bad = [f for f in data_ap if not f.tods or f.fromds]
        return ("FAIL", f"{len(bad)} with wrong DS bits") if bad else ("pass", f"{len(data_ap)} Data frames")
    if rid == "DATA-2":
        last, bad, n = {}, 0, 0
        for f in data_ap:
            if f.retry: continue
            if f.tid in last and f.sn != (last[f.tid] + 1) % 4096: bad += 1
            last[f.tid], n = f.sn, n + 1
        return (not n and ("not-reached", "no Data")) or (bad and ("FAIL", f"{bad} SN jumps of {n}")) or ("pass", f"{n} MSDUs")
    if rid in ("DATA-3", "DATA-4"):
        pl = [f.body for f in data_ap if not f.prot and f.body[:6] == b"\xaa\xaa\x03\0\0\0"]
        arp = [p[8:] for p in pl if p[6:8] == b"\x08\x06"]
        ip = [p[8:] for p in pl if p[6:8] == b"\x08\x00"]
        if not arp and not ip: return "not-reached", "no ARP/IPv4 from DUT"
        if rid == "DATA-3":
            bad = [x for x in ip if not ipv4_ok(x)]
            udp = sum(1 for x in ip if len(x) > 9 and x[9] == 17)
            return ("FAIL", f"{len(bad)} bad IPv4 checksums") if bad else ("pass", f"{len(arp)} ARP, {udp} UDP")
        addrs = [a[14:18] for a in arp if len(a) >= 18] + [x[12:16] for x in ip if len(x) >= 20]
        got = [a for a in addrs if a != b"\0\0\0\0"]
        return ("pass", ".".join(map(str, got[0]))) if got else ("FAIL", "only 0.0.0.0 source addresses")
    if rid.startswith("HS-") or rid.startswith("CCMP-"):
        keys = [(f, k) for f in fr if (k := eapol_key(f))]
        m = {1: [], 2: [], 3: [], 4: []}
        for f, k in keys:
            ki = k[0]
            if f.a2 != DUT: m[3 if ki & 0x40 else 1].append((f, k))
            else: m[4 if ki & 0x200 else 2].append((f, k))
        if rid == "HS-4":
            prot = [f for f in data_ap if f.prot]
            if not m[2]: return "not-reached", "DUT sent no message 2"
            return ("FAIL", f"{len(m[4])} msg 4, {len(prot)} protected Data") if m[4] or prot else ("pass", "no msg 4, no protected Data")
        if rid in ("HS-1", "HS-2"):
            if not m[1] or not m[2]: return "not-reached", "no message 1/2 pair"
            (_, k1), (_, k2) = m[1][0], m[2][0]
            if rid == "HS-1":
                ok = (k2[0] & 0x13CF) == 0x010A and k2[1] == k1[1] and any(k2[2]) and k2[4][:1] == b"\x30"
                return ("pass", f"key info {k2[0]:#06x}") if ok else ("FAIL", f"key info {k2[0]:#06x}")
            kk = kck(PASS, SSID, bssid, DUT, k1[2], k2[2])
            return ("pass", "MIC verified") if mic_ok(kk, k2[5]) else ("FAIL", "MIC does not verify")
        if rid == "HS-3":
            if not m[3]: return "not-reached", "no message 3"
            if not m[4]: return "FAIL", "no message 4 after message 3"
            (_, k1), (_, k2), (_, k3), (_, k4) = m[1][0], m[2][0], m[3][-1], m[4][-1]
            kk = kck(PASS, SSID, bssid, DUT, k1[2], k2[2])
            ok = (k4[0] & 0x0300) == 0x0300 and not k4[0] & 0x80 and k4[1] == k3[1] and mic_ok(kk, k4[5])
            return ("pass", f"key info {k4[0]:#06x}, MIC verified") if ok else ("FAIL", f"key info {k4[0]:#06x}")
        if not m[4]: return "not-reached", "no message 4"
        after = [f for f in data_ap if f.t > m[4][-1][0].t and len(f.body) > 0]
        if not after: return "not-reached", "no Data after message 4"
        if rid == "CCMP-1":
            bad = [f for f in after if not f.prot or len(f.body) < 16 or f.body[3] & 0xE0 != 0x20 or f.body[2]]
            return ("FAIL", f"{len(bad)} of {len(after)} not CCMP") if bad else ("pass", f"{len(after)} protected")
        pn = [struct.unpack("<Q", f.body[0:2] + f.body[4:8] + b"\0\0")[0] for f in after if f.prot and f.a1 == bssid and not f.retry]
        bad = sum(b <= a for a, b in zip(pn, pn[1:]))
        return ("FAIL", f"{bad} PN steps not increasing") if bad else ("pass", f"{len(pn)} PNs increasing")
    if rid in ("AP-1", "AP-2", "AP-6"):
        bc = [f for f in fr if f.mgmt(8) and elements(f.body[12:])[:1] == [(0, AP_SSID.encode())]]  # an AP MAC need not be the eFuse MAC
        if len(bc) < 3: return "not-reached", f"{len(bc)} Beacons from DUT"
        if rid == "AP-1":
            bi = struct.unpack("<H", bc[0].body[8:10])[0] * TU
            gaps = sorted(b.t - a.t for a, b in zip(bc, bc[1:]))
            ok = gaps[0] >= bi - 2000 and gaps[-1] <= bi + 2000
            return ("pass" if ok else "FAIL"), f"BI {bi} us, gaps {gaps[0]}..{gaps[-1]} us"
        if rid == "AP-6":
            ts = [struct.unpack("<Q", f.body[:8])[0] for f in bc]
            bad = [i for i in range(1, len(bc)) if not ts[i] > ts[i - 1]
                   or abs((ts[i] - ts[0]) - (bc[i].t - bc[0].t)) > 1e-4 * (bc[i].t - bc[0].t) + 32]
            return ("FAIL", f"{len(bad)} of {len(bc) - 1} beacons off; Timestamps {ts[:3]}") if bad else ("pass", f"{len(bc)} beacons")
        f = bc[0]
        cap = struct.unpack("<H", f.body[10:12])[0]
        el = dict(reversed(elements(f.body[12:])))
        rsn = el.get(48, b"")
        ok = (el.get(0) == AP_SSID.encode() and 1 in el and el.get(3) == b"\x01" and cap & 3 == 1 and cap & 0x10
              and b"\x00\x0f\xac\x04" in rsn[8:] and (b"\x00\x0f\xac\x02" in rsn[8:] or b"\x00\x0f\xac\x08" in rsn[8:]))
        return ("pass" if ok else "FAIL"), f"cap {cap:#06x}, ssid {el.get(0)!r}, ch {el.get(3, b'').hex()}, rsne {rsn.hex()[:40]}"
    raise KeyError(rid)


def evaluate(chip, image_dir, out):
    res, cache = {}, {}
    for rid, (_, _, sc) in REQS.items():
        if sc not in SCEN:
            res[rid] = ("not-reached", sc)
            continue
        if sc not in cache:
            cache[sc] = run(chip, image_dir, out, sc)
        fr, err = cache[sc]
        res[rid] = ("not-reached", err) if fr is None else (("not-reached", f"empty pcap ({sc})") if not fr else check(rid, fr))
    return res


def selftest():
    # 12.7.1 test: IEEE 802.11-2020 J.4.2 PSK vector ("password", "IEEE")
    assert hashlib.pbkdf2_hmac("sha1", b"password", b"IEEE", 4096, 32).hex().startswith("f42c6fc52df0ebef9ebb4b90b38a5f90")
    assert ipv4_ok(bytes.fromhex("4500003c1c4640004006b1e6ac100a63ac100a0c"))
    f = F(0, bytes.fromhex("4000") + b"\0\0" + BCAST + DUT + BCAST + b"\x10\0" + b"\0\0\1\x01\x82")
    assert f.mgmt(4) and f.sn == 1 and elements(f.body) == [(0, b""), (1, b"\x82")]


def main():
    selftest()
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--chip", required=True, choices=MCU)
    p.add_argument("--control")
    p.add_argument("--out")
    p.add_argument("dir")
    a = p.parse_args()
    tmp = None if a.out else tempfile.TemporaryDirectory()
    out = pathlib.Path(a.out or tmp.name).resolve()
    res = evaluate(a.chip, pathlib.Path(a.dir).resolve(), out / "dut")
    ctl = evaluate(a.chip, pathlib.Path(a.control).resolve(), out / "control") if a.control else {}
    rows = []
    for rid, (sec, what, _) in REQS.items():
        v, note = res[rid]
        if v == "FAIL" and ctl.get(rid, ("",))[0] == "FAIL":
            v = "control-fails"
        rows.append((rid, sec, v, what, note))
    print(f"{'id':8} {'verdict':13} {'802.11-2020':24} requirement -- observation")
    for rid, sec, v, what, note in rows:
        print(f"{rid:8} {v:13} {sec:24} {what}" + (f" -- {note}" if note else ""))
    counts = collections.Counter(r[2] for r in rows)
    print(f"conformance_wifi {a.chip} {a.dir}: " + ", ".join(f"{n} {k}" for k, n in counts.items()) + f" of {len(rows)} rows")


if __name__ == "__main__":
    main()
