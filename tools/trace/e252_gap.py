#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e252_gap.py SNIFFER_PORT ADDR [SECS] -- one advertiser as an nRF Sniffer hears it: packets, good CRCs and level per channel, and the
gap between the end of a SCAN_REQ to it and the start of its SCAN_RSP (150 us +- 2 in the Core specification, Vol 6 Part B 4.1.1).
Needs an active scanner in the room for the gap. The time stamps are the sniffer's, in us, of the start of each packet."""
import collections, statistics as st, struct, sys, time
sys.path.insert(0, __file__.rsplit("/", 2)[0])
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT, EVENT_PACKET_ADV_PDU, PDU_TYPE
want = bytes.fromhex(sys.argv[2].replace(":", ""))[::-1]; secs = float(sys.argv[3]) if len(sys.argv) > 3 else 12
sn = Sniffer(sys.argv[1]); time.sleep(0.3); sn.send(GO_IDLE); time.sleep(0.2); sn.send(0x17, bytes([3, 37, 38, 39])); time.sleep(0.1); sn.send(REQ_SCAN_CONT, b"\x01")   # 1: listen for scan responses too
lev, bad, gaps, last, end = collections.defaultdict(list), collections.Counter(), [], None, time.time() + secs
while time.time() < end:
    for f in sn.read_packets():
        if len(f) < 24 or f[5] != EVENT_PACKET_ADV_PDU: continue
        p = f[6:]; ok, ch, rssi, t = p[1] & 1, p[2], -p[3], struct.unpack("<I", p[6:10])[0]
        b = p[p[0]:]; typ, n, body = b[4] & 15, b[5], b[7:]
        if typ == 3 and ok and body[6:12] == want: last = (ch, t)
        elif body[:6] == want:
            k = PDU_TYPE.get(typ, typ), ch
            if ok: lev[k].append(rssi)
            else: bad[k] += 1
            if typ == 4 and last and last[0] == ch and 0 < t - last[1] < 1000: gaps.append(t - last[1] - 176)   # a SCAN_REQ is 22 octets at 1M
            last = None
sn.send(GO_IDLE)
for k in sorted(set(lev) | set(bad), key=str): v = lev[k]; print(f"{k[0]:9s} channel {k[1]}: {len(v)} good, {bad[k]} bad CRC" + (f", {min(v)} to {max(v)} dBm, median {st.median(v):.0f}" if v else ""))
print(f"SCAN_REQ to SCAN_RSP gap: {len(gaps)} seen" + (f", {min(gaps)} to {max(gaps)} us, median {st.median(gaps):.0f}" if gaps else ""))
