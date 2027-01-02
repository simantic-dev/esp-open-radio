# SPDX-License-Identifier: MIT
"""Passive nRF Sniffer cross-check for the C6 receiver's software CRC."""
import argparse
import sys
import time
from collections import Counter
from pathlib import Path

from bench import crc24


def observe(payload, totals):
    # tools/sniff_follow.py: sniffer header, AA, two header bytes, pad, data, CRC.
    if len(payload) < 10 or payload[0] < 10 or payload[2] not in totals:
        return
    body = payload[payload[0]:]
    if len(body) < 7 or body[:4] != bytes.fromhex("d6be898e") or body[4] & 15 not in (0, 1, 2, 6):
        return
    if not 6 <= body[5] <= 37 or len(body) != body[5] + 10:
        return
    pdu = body[4:6] + body[7:-3]
    # The C6 puts the first received bit in bit 23. Reverse bits within each octet.
    received = int("".join(f"{x:08b}"[::-1] for x in body[-3:]), 2)
    hw = bool(payload[1] & 1)
    sw = crc24(pdu) == received
    counts = totals[payload[2]]
    counts["frames"] += 1
    counts["both"] += hw and sw
    counts["sniffer_only"] += hw and not sw
    counts["software_only"] += sw and not hw
    if hw and sw:
        counts["wrong_seed"] += crc24(pdu, seed=0x555554) == received
        counts["mutated"] += crc24(pdu[:-1] + bytes([pdu[-1] ^ 1])) == received


def synchronize(sn, ping, response):
    # Reports from an earlier scan can precede the reply, even after GO_IDLE.
    sn.send(ping)
    deadline = time.monotonic() + 4
    while time.monotonic() < deadline:
        if any(len(f) >= 6 and f[5] == response for f in sn.read_packets()):
            return
    raise RuntimeError("no sniffer ping response")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="idle nRF Sniffer for Bluetooth LE serial port")
    args = parser.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
    import sniff

    totals = {ch: Counter() for ch in (37, 38, 39)}
    sn = sniff.Sniffer(args.port)
    try:
        time.sleep(0.3)
        sn.send(sniff.REQ_SCAN_CONT, b"\x00")
        try:
            synchronize(sn, sniff.PING_REQ, sniff.PING_RESP)
            deadline = time.monotonic() + 6
            while time.monotonic() < deadline:
                for frame in sn.read_packets():
                    if len(frame) >= 6 and frame[5] == sniff.EVENT_PACKET_ADV_PDU:
                        observe(frame[6:], totals)
        finally:
            sn.send(sniff.GO_IDLE)
            sn.s.flush()
    finally:
        sn.s.close()
    fields = ("frames", "both", "sniffer_only", "software_only", "mutated", "wrong_seed")
    print("channel", *fields)
    for ch, counts in totals.items():
        print(ch, *(counts[f] for f in fields))
    if not any(c["both"] for c in totals.values()):
        raise SystemExit("no verified advertisements")
    if any(c[f] for c in totals.values() for f in fields[2:]):
        raise SystemExit("CRC disagreement or failed negative control")


if __name__ == "__main__":
    main()
