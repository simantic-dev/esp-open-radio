#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Keep only our own boards in a BLE capture, so no bystander's device is published.
usage: pcap_filter.py FILE.pcap ...           filter in place
       pcap_filter.py --check FILE.pcap ...   exit 1 if a file holds a packet the filter would drop
The boards are listed in docs/reference/pcap/devices.txt. Advertising-channel packets are kept when every address
in them is on that list; data-channel packets belong to the followed link and are kept."""
import pathlib, struct, sys

ADV_AA = bytes.fromhex("d6be898e")
LIST = pathlib.Path(__file__).resolve().parent.parent / "docs/reference/pcap/devices.txt"


def devices(path=LIST):
    return {bytes.fromhex(l.split()[0].replace(":", ""))[::-1] for l in path.read_text().splitlines() if l.strip() and not l.startswith("#")}


def keep(pdu, ours):
    """pdu = access address (4) + header (2) + payload, as on air without the CRC."""
    if pdu[:4] != ADV_AA:
        return True
    t, pl = pdu[4] & 0x0F, pdu[6:]
    if t in (0, 2, 4, 6):   # ADV_IND, ADV_NONCONN_IND, SCAN_RSP, ADV_SCAN_IND: AdvA
        return pl[0:6] in ours
    if t in (1, 3, 5):      # ADV_DIRECT_IND, SCAN_REQ, CONNECT_IND: two addresses
        return pl[0:6] in ours and pl[6:12] in ours
    return any(a in pl for a in ours)   # extended advertising: only if it carries one of ours


def filtered(b, ours):
    assert b[:4] == b"\xd4\xc3\xb2\xa1" and struct.unpack("<I", b[20:24])[0] == 256, "not a LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR pcap"
    out, o = bytearray(b[:24]), 24
    while o + 16 <= len(b):
        n = struct.unpack("<I", b[o + 8:o + 12])[0]
        rec = b[o:o + 16 + n]; o += 16 + n
        if keep(rec[16 + 10:-3], ours):   # 10-octet pseudo-header before the PDU, 3 CRC octets after
            out += rec
    return bytes(out)


if __name__ == "__main__":
    a = sys.argv[1:]; check = a[:1] == ["--check"]; ours = devices(); bad = 0
    for f in a[check:]:
        p = pathlib.Path(f); b = p.read_bytes(); c = filtered(b, ours)
        if c != b:
            bad += 1
            if check: print(f"{f}: holds packets of a device not in {LIST.name}; run tools/pcap_filter.py on it")
            else: p.write_bytes(c)
    sys.exit(1 if check and bad else 0)
