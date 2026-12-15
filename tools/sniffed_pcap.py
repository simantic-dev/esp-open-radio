#!/usr/bin/env python3
"""sniff_follow.py JSONL capture -> pcap (LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR = 256) for Wireshark.
usage: sniffed_pcap.py IN.jsonl OUT.pcap [--all]
Only packets of the boards in docs/reference/pcap/devices.txt are written (tools/pcap_filter.py), so a capture does not
publish the neighbours' devices. --all writes everything: for local use, never for a file that gets committed.
The sniffer does not deliver the CRC: three zero octets stand in for it, flagged as checked + valid when the sniffer said the CRC was good.
Time stamps are the sniffer's own microsecond clock (it wraps every 71 minutes; unwrapped here), not wall time."""
import json, struct, sys
import pcap_filter

ours = None if "--all" in sys.argv else pcap_filter.devices()

rf = lambda ch: 0 if ch == 37 else 12 if ch == 38 else 39 if ch == 39 else ch + 1 if ch <= 10 else ch + 2   # logical channel -> RF channel (Core 6.0 Vol 6 B 1.4.1)
base, last, n = 0, None, 0
with open(sys.argv[1]) as f, open(sys.argv[2], "wb") as o:
    o.write(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 256))
    for l in f:
        e = json.loads(l)
        if "pl" not in e or "ts_us" not in e: continue
        if last is not None and e["ts_us"] < last - (1 << 31): base += 1 << 32
        last = e["ts_us"]; t = e["ts_us"] + base
        pdu = bytes.fromhex(e["aa"])[::-1] + bytes([e["hdr"], e["len"]]) + bytes.fromhex(e["pl"]) + bytes(3)
        if ours is not None and not pcap_filter.keep(pdu[:-3], ours): continue
        flags = 0x0001 | 0x0002 | 0x0400 | (0x0800 if e["crc_ok"] else 0)
        pkt = struct.pack("<BbbBIH", rf(e["chan"]), e["rssi"], 0, 0, 0, flags) + pdu
        o.write(struct.pack("<IIII", t // 1000000, t % 1000000, len(pkt), len(pkt)) + pkt); n += 1
print(n, "packets")
