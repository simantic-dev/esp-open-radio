#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Follow one advertiser with the nRF Sniffer and decode the connection.
usage: sniff_follow.py PORT ADDR[|public|random] SECS OUT.jsonl   (ADDR 'scan' = no follow: advertising channels only, with timestamps; 'scan:37' = stay on that one advertising channel)
SIGTERM ends the capture early (the file is complete). Every record carries pl = the PDU payload hex.
Protocol per Nordic's public SnifferAPI (Packet.py): REQ_FOLLOW payload = 6 address
bytes (display order) + 1 addr-type byte + 1 flags byte; data events are id 0x06,
ADV events 0x02; header: hlen,flags(crc=1,dir=2 master->slave,enc=4),chan,rssi,
event counter(2), timestamp us(4), then AA, LL header, len, 1 pad byte, payload."""
import json, signal, struct, sys, time, collections
sys.path.insert(0, __import__('os').path.dirname(__file__))
SS, SE, SX = 0xAB, 0xBC, 0xCD
REQ_FOLLOW, ADV, DATA, PING_REQ, GO_IDLE, REQ_SCAN_CONT = 0x00, 0x02, 0x06, 0x0D, 0xFE, 0x07
LL = {0:"CONNECTION_UPDATE_IND",1:"CHANNEL_MAP_IND",2:"TERMINATE_IND",3:"ENC_REQ",4:"ENC_RSP",
      5:"START_ENC_REQ",6:"START_ENC_RSP",7:"UNKNOWN_RSP",8:"FEATURE_REQ",9:"FEATURE_RSP",
      10:"PAUSE_ENC_REQ",11:"PAUSE_ENC_RSP",12:"VERSION_IND",13:"REJECT_IND",
      14:"PERIPHERAL_FEATURE_REQ",15:"CONN_PARAM_REQ",16:"CONN_PARAM_RSP",17:"REJECT_EXT_IND",
      18:"PING_REQ",19:"PING_RSP",20:"LENGTH_REQ",21:"LENGTH_RSP",22:"PHY_REQ",23:"PHY_RSP",
      24:"PHY_UPDATE_IND",25:"MIN_USED_CHANNELS_IND"}
ATT = {1:"ERROR_RSP",2:"MTU_REQ",3:"MTU_RSP",4:"FIND_INFO_REQ",5:"FIND_INFO_RSP",
       6:"FIND_BY_TYPE_REQ",7:"FIND_BY_TYPE_RSP",8:"READ_BY_TYPE_REQ",9:"READ_BY_TYPE_RSP",
       0x0a:"READ_REQ",0x0b:"READ_RSP",0x10:"READ_BY_GROUP_REQ",0x11:"READ_BY_GROUP_RSP",
       0x12:"WRITE_REQ",0x13:"WRITE_RSP",0x1b:"NOTIFY",0x1d:"INDICATE",0x1e:"CONFIRM",0x52:"WRITE_CMD"}

def enc(p):
    o = bytearray([SS])
    for b in p:
        o += {SS:bytes([SX,0xAC]),SE:bytes([SX,0xBD]),SX:bytes([SX,0xCE])}.get(b, bytes([b]))
    return bytes(o + bytes([SE]))

def frames(ser, st):
    for b in ser.read(4096):
        if st['esc']:
            st['buf'].append({0xAC:SS,0xBD:SE,0xCE:SX}.get(b,b)); st['esc']=False
        elif b == SS: st['in'], st['buf'] = True, bytearray()
        elif b == SE:
            if st['in'] and st['buf']: yield bytes(st['buf'])
            st['in'] = False
        elif b == SX and st['in']: st['esc'] = True
        elif st['in']: st['buf'].append(b)

def decode(f):
    if len(f) < 6: return None
    if f[5] not in (ADV, DATA): return {'event': f[5], 'raw': f.hex()}
    flags = f[7]
    r = dict(event='adv' if f[5] == ADV else 'data', pc=struct.unpack('<H', f[3:5])[0], chan=f[8], rssi=-f[9], ev_ctr=struct.unpack('<H', f[10:12])[0],
             ts_us=struct.unpack('<I', f[12:16])[0], crc_ok=bool(flags & 1),
             dir='M>S' if flags & 2 else 'S>M', enc=bool(flags & 4), phy=(flags >> 4) & 7,
             aa='%08x' % struct.unpack('<I', f[16:20])[0])
    if len(f) < 23: return r
    h, ln = f[20], f[21]; pl = f[23:23+ln]; r['hdr'] = h; r['pl'] = pl.hex()
    if r['event'] == 'adv':
        r['type'] = h & 15; r['len'] = ln
        if r['type'] == 5 and len(pl) >= 34:  # CONNECT_IND
            r['init'] = pl[5::-1].hex(':'); r['adva'] = pl[11:5:-1].hex(':')
            r['conn_aa'] = '%08x' % struct.unpack('<I', pl[12:16])[0]
            r['crc_init'] = pl[16:19].hex(); r['win_size'], r['win_off'], r['interval'], r['latency'], r['timeout'] = struct.unpack('<BHHHH', pl[19:28])
            r['chm'] = pl[28:33].hex(); r['hop'] = pl[33] & 31; r['sca'] = pl[33] >> 5
        return r
    r.update(llid=h & 3, nesn=(h >> 2) & 1, sn=(h >> 3) & 1, md=(h >> 4) & 1, len=ln)
    # sniffer flag layout: header byte is LLID|NESN<<2|SN<<3|MD<<4 (BLE spec bit order)
    if h & 3 == 3 and pl and not r['enc']:
        r['ll_ctrl'] = LL.get(pl[0], '0x%02x' % pl[0]); r['ll_data'] = pl[1:].hex()
    elif h & 3 in (1, 2) and ln and not r['enc'] and h & 3 == 2 and len(pl) >= 5:
        cid = struct.unpack('<H', pl[2:4])[0]; r['cid'] = cid
        if cid == 4: r['att'] = ATT.get(pl[4], '0x%02x' % pl[4]); r['att_data'] = pl[5:].hex()
    return r

def main():
    if len(sys.argv) > 1 and sys.argv[1] in ('-h', '--help'):
        print(__doc__.strip())
        return
    if len(sys.argv) < 5:
        sys.exit("usage: sniff_follow.py PORT ADDR[|public|random] SECS OUT.jsonl")
    import serial
    port, adv, secs, out = sys.argv[1], sys.argv[2], float(sys.argv[3]), sys.argv[4]
    a, _, t = adv.partition('|'); atype = 1 if t == 'random' else 0
    ser = serial.Serial(port, 1000000, timeout=0.1); st = dict(esc=False, buf=bytearray(), **{'in': False}); cnt = [0]
    def send(pid, pl=b''):
        cnt[0] += 1
        ser.write(enc(struct.pack('<BBBHB', 6, len(pl), 1, cnt[0], pid) + pl))
    send(GO_IDLE); time.sleep(0.2); send(PING_REQ); time.sleep(0.3); list(frames(ser, st))
    send(0x17, bytes([1, int(a[5:])]) if a.startswith('scan:') else bytes([3, 37, 38, 39]))   # SET_ADV_CHANNEL_HOP_SEQ (Nordic SnifferAPI Packet.py)
    send(REQ_SCAN_CONT, b'\x00'); send(0x0C, bytes(16))  # same prelude as Nordic's extcap: scan, TK, then follow
    t1 = time.time()
    while time.time() - t1 < 2: list(frames(ser, st))
    if not a.startswith('scan'): send(REQ_FOLLOW, bytes.fromhex(a.replace(':', '')) + bytes([atype, 0]))
    stop = []; signal.signal(signal.SIGTERM, lambda *_: stop.append(1))
    t0 = time.time(); ev = []; last = t0
    with open(out, 'w') as fo:
        while time.time() - t0 < secs and not stop:
            if not a.startswith('scan') and time.time() - last > 4:   # the sniffer stays locked on a connection that died (the central gives up after 6 events); follow again
                send(GO_IDLE); time.sleep(0.05); send(0x17, bytes([3, 37, 38, 39])); send(REQ_SCAN_CONT, b'\x00'); send(REQ_FOLLOW, bytes.fromhex(a.replace(':', '')) + bytes([atype, 0])); last = time.time()
            for f in frames(ser, st):
                d = decode(f)
                if d is None: continue
                if d.get('event') in ('adv', 'data'): last = time.time()
                d['host_t'] = round(time.time() - t0, 4); ev.append(d); fo.write(json.dumps(d) + '\n')
            fo.flush()
    send(GO_IDLE); ser.close()
    summary(ev)

def summary(ev):
    data = [e for e in ev if e.get('event') == 'data']
    conn = [e for e in ev if e.get('type') == 5]
    print('frames=%d data_pdus=%d connect_ind=%d crc_bad=%d' % (len(ev), len(data), len(conn), sum(not e.get('crc_ok', True) for e in ev)))
    for c in conn: print('CONNECT_IND', {k: v for k, v in c.items() if k not in ('event',)})
    evs = collections.defaultdict(list)
    for e in data: evs[e['ev_ctr']].append(e)
    if evs:
        ks = sorted(evs); first = {k: min(x['ts_us'] for x in evs[k]) for k in ks}
        gaps = [first[b] - first[a] for a, b in zip(ks, ks[1:]) if b == a + 1]
        print('connection events=%d, PDUs/event: %s' % (len(ks), dict(collections.Counter(len(evs[k]) for k in ks))))
        if gaps: print('inter-event spacing us: min %d median %d max %d' % (min(gaps), sorted(gaps)[len(gaps)//2], max(gaps)))
    retx = 0; last = {}
    for e in data:
        if e['crc_ok'] and e['dir'] in last and last[e['dir']] == (e['sn'], e['len'], e['llid']) and e['len']: retx += 1
        if e['crc_ok']: last[e['dir']] = (e['sn'], e['len'], e['llid'])
    print('probable retransmissions (same SN repeated, non-empty):', retx)
    print('LL control:', dict(collections.Counter((e['dir'], e['ll_ctrl']) for e in data if 'll_ctrl' in e)))
    print('ATT:', dict(collections.Counter((e['dir'], e['att']) for e in data if 'att' in e)))

if __name__ == '__main__': main()
