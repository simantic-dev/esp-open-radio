#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Minimal nRF Sniffer for BLE client -- no Wireshark needed.

Speaks the sniffer firmware's SLIP-framed UART protocol directly, asks it to
scan continuously, and prints advertising PDUs. Enough to answer the only
question that matters at the bench: did a real advertisement go out on the air.
"""
import sys, time, struct

SLIP_START, SLIP_END, SLIP_ESC = 0xAB, 0xBC, 0xCD
ESC_START, ESC_END, ESC_ESC = 0xAC, 0xBD, 0xCE

REQ_FOLLOW, EVENT_PACKET_ADV_PDU, REQ_SCAN_CONT = 0x00, 0x02, 0x07
PING_REQ, PING_RESP, GO_IDLE = 0x0D, 0x0E, 0xFE

PDU_TYPE = {0:"ADV_IND",1:"ADV_DIRECT_IND",2:"ADV_NONCONN_IND",3:"SCAN_REQ",
            4:"SCAN_RSP",5:"CONNECT_IND",6:"ADV_SCAN_IND",7:"ADV_EXT_IND"}

def slip_encode(payload):
    out = bytearray([SLIP_START])
    for b in payload:
        if b == SLIP_START: out += bytes([SLIP_ESC, ESC_START])
        elif b == SLIP_END: out += bytes([SLIP_ESC, ESC_END])
        elif b == SLIP_ESC: out += bytes([SLIP_ESC, ESC_ESC])
        else: out.append(b)
    out.append(SLIP_END)
    return bytes(out)

class Sniffer:
    def __init__(self, port, baud=1000000):
        import serial
        self.s = serial.Serial(port, baud, timeout=0.1)
        self.counter = 0
        self.buf = bytearray()
        self.in_pkt = False
        self.esc = False

    def send(self, pid, payload=b''):
        self.counter = (self.counter + 1) & 0xFFFF
        hdr = struct.pack('<BBBHB', 6, len(payload), 1, self.counter, pid)
        self.s.write(slip_encode(hdr + payload))

    def read_packets(self):
        """Yield SLIP-decoded frames from whatever bytes are available."""
        data = self.s.read(4096)
        for b in data:
            if self.esc:
                self.buf.append({ESC_START:SLIP_START, ESC_END:SLIP_END,
                                 ESC_ESC:SLIP_ESC}.get(b, b))
                self.esc = False
            elif b == SLIP_START:
                self.in_pkt, self.buf = True, bytearray()
            elif b == SLIP_END:
                if self.in_pkt and self.buf:
                    yield bytes(self.buf)
                self.in_pkt = False
            elif b == SLIP_ESC and self.in_pkt:
                self.esc = True
            elif self.in_pkt:
                self.buf.append(b)

def parse_adv(payload):
    """Sniffer BLE header, then access address + PDU."""
    if len(payload) < 10: return None
    hlen = payload[0]
    flags, chan, rssi = payload[1], payload[2], payload[3]
    body = payload[hlen:]
    if len(body) < 6: return None
    aa = struct.unpack('<I', body[0:4])[0]
    pdu_type = body[4] & 0x0F
    txadd = (body[4] >> 6) & 1
    plen = body[5]
    # The PDU header is three bytes here -- type/flags, length, then one more --
    # verified by locating a known AdvA in the raw frame rather than assumed.
    rest = body[7:7+plen]
    adv_addr = rest[0:6][::-1] if len(rest) >= 6 else b''
    adv_data = rest[6:] if len(rest) > 6 else b''
    return dict(chan=chan, rssi=-rssi, aa=aa, ptype=pdu_type, txadd=txadd,
                addr=':'.join('%02x' % x for x in adv_addr), data=adv_data)

def decode_ad(data):
    out, i = [], 0
    while i < len(data):
        ln = data[i]
        if ln == 0 or i + ln >= len(data) + 1: break
        t = data[i+1]; v = data[i+2:i+1+ln]
        if t == 0x09 or t == 0x08:
            out.append('name=%r' % v.decode('utf-8', 'replace'))
        elif t == 0x01:
            out.append('flags=0x%02x' % (v[0] if v else 0))
        else:
            out.append('type0x%02x=%s' % (t, v.hex()))
        i += 1 + ln
    return ' '.join(out)

def main():
    if len(sys.argv) > 1 and sys.argv[1] in ("-h", "--help"):
        print(__doc__.strip())
        print("usage: sniff.py PORT [SECS=10] [FILTER]")
        return
    if len(sys.argv) < 2:
        sys.exit("usage: sniff.py PORT [SECS=10] [FILTER]")
    port = sys.argv[1]
    secs = float(sys.argv[2]) if len(sys.argv) > 2 else 10
    want = sys.argv[3].lower() if len(sys.argv) > 3 else None

    sn = Sniffer(port)
    time.sleep(0.3)
    sn.send(GO_IDLE); time.sleep(0.2)
    sn.send(PING_REQ); time.sleep(0.3)

    alive = False
    for f in sn.read_packets():
        if len(f) >= 6 and f[5] == PING_RESP: alive = True
    print('sniffer responds to PING:', alive)

    sn.send(REQ_SCAN_CONT)
    print('scanning %g s%s ...' % (secs, (' for %s' % want) if want else ''))

    seen, hits, total = {}, 0, 0
    t0 = time.time()
    while time.time() - t0 < secs:
        for f in sn.read_packets():
            if len(f) < 6 or f[5] != EVENT_PACKET_ADV_PDU: continue
            p = parse_adv(f[6:])
            if not p: continue
            total += 1
            ad = decode_ad(p['data'])
            key = p['addr']
            if p['ptype'] == 7:   # extended advertising: no AdvA at a fixed place; print the PDU payload as it is
                key, ad = 'ext', 'payload=' + ''.join(reversed(key.split(':'))) + p['data'].hex()
            seen[key] = seen.get(key, 0) + 1
            if want and want not in ad.lower() and want not in key.lower():
                continue
            hits += 1
            print('  %7.3fs ch%-2d %4d dBm  AA=%08x  %-15s %s  %s'
                  % (time.time() - t0, p['chan'], p['rssi'], p['aa'],
                     PDU_TYPE.get(p['ptype'], '?'), p['addr'], ad))
    sn.send(GO_IDLE)
    print('--- %d adv PDUs from %d distinct addresses; %d matched ---'
          % (total, len(seen), hits))

if __name__ == "__main__": main()
