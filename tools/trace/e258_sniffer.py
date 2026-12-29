#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""e258_sniffer.py CHIP SNIFFER_PORT -- does another vendor's receiver decode our coded packets: an ADV_EXT_IND (Core specification Vol 6 Part B 2.3.4.1, data
information and pointer fields only, set id ours) on channel 37 from CHIP in each mode; the nRF Sniffer listens on channel 37 for 1M or for coded advertising.
Counts are frames with a good CRC that hold our payload, with the sniffer's own PHY field (flags bits 6:4)."""
import collections, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from pair import *
from sniff import Sniffer, GO_IDLE, REQ_SCAN_CONT
d = Node(sys.argv[1], 0x8e89bed6, 0x555555); PDU = bytes([7, 7, 6, 0x18, 0xe5, 0xa5, 0x25, 0x20, 0x00]); d.load(PDU)
sn = Sniffer(sys.argv[2]); sn.s.timeout = 0; time.sleep(0.2)
for m, pre, name in ((3, 0, "1M"), (4, 1, "2M"), (5, 3, "coded S=8"), (6, 3, "coded S=2"), (5, 0, "S=8 with the preamble field at 0")):
    for flag, listens in ((0, "1M"), (4, "coded")):
        sn.send(GO_IDLE); time.sleep(0.1); sn.send(0x17, bytes([1, 37])); time.sleep(0.1); sn.send(REQ_SCAN_CONT, bytes([flag])); time.sleep(0.2)
        d.mac(37, ((0x510, 0x330 | m), (0x514, 0x60800108 | pre << 24))); d.send(300, 5000); end = time.time() + 1.8; c = collections.Counter(); sn.s.read(sn.s.in_waiting)
        while time.time() < end:
            for x in (sn.read_packets() if sn.s.in_waiting else ()):
                if len(x) > 16 and PDU[2:] in bytes(x) and x[7] & 1: c[f"PHY field {x[7] >> 4 & 7}"] += 1
        d.done(); print(f"{d.chip} sends {name:34s} sniffer listens {listens:5s}: {dict(c) or 0} of 300", flush=True)
sn.send(GO_IDLE)
