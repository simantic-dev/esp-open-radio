#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: sim_frames_to_capture.py REC_DIR/frame.jsonl OUT.jsonl [MASTER_MACHINE]
Turns the BLE frames of a simulator `--record` run into the capture format of tools/sniff_follow.py, so
tools/spec_check.py can judge the simulator's air exactly as it judges the sniffer's.
The simulator has no lost frames and no CRC, so every frame is crc_ok and the packet counter is consecutive.
A frame is AA(4) + LL header + length + payload; the master is the machine named MASTER_MACHINE (default cent).
Under an impairment the log also holds a `direction: dropped` record at the receiver; a master frame so lost is left out
(the slave never saw its NESN, so a rule about the slave's answer could not be judged), a slave frame so lost is kept.
A new connection event starts at a channel change or a gap over 1 ms. Frames after LL_START_ENC_REQ are marked
encrypted and carry no decoded ATT/LL fields."""
import json, sys

LL = {0: "CONNECTION_UPDATE_IND", 1: "CHANNEL_MAP_IND", 2: "TERMINATE_IND", 3: "ENC_REQ", 4: "ENC_RSP", 5: "START_ENC_REQ",
      6: "START_ENC_RSP", 20: "LENGTH_REQ", 21: "LENGTH_RSP", 22: "PHY_REQ", 23: "PHY_RSP", 24: "PHY_UPDATE_IND"}
ATT = {1: "ERROR_RSP", 2: "MTU_REQ", 3: "MTU_RSP", 8: "READ_BY_TYPE_REQ", 9: "READ_BY_TYPE_RSP", 0x0a: "READ_REQ", 0x0b: "READ_RSP",
       0x12: "WRITE_REQ", 0x13: "WRITE_RSP", 0x16: "PREPARE_WRITE_REQ", 0x17: "PREPARE_WRITE_RSP", 0x18: "EXEC_WRITE_REQ",
       0x19: "EXEC_WRITE_RSP", 0x1b: "NOTIFY", 0x52: "WRITE_CMD"}

def main():
    src, out = sys.argv[1], sys.argv[2]
    master = sys.argv[3] if len(sys.argv) > 3 else 'cent'
    frames = [json.loads(l) for l in open(src)]
    frames = [f for f in frames if f.get('protocol') == 'ble']
    lost = set()   # id() of the master frames the slave never received
    sent = [f for f in frames if f.get('direction') != 'dropped']
    for d in frames:
        if d.get('direction') == 'dropped' and d['machine'] != master:
            for f in reversed(sent):
                if f['t'] < d['t'] - 0.001: break
                if f['t'] <= d['t'] and f['machine'] == master and f['data'] == d['data']: lost.add(id(f)); break
    pc = ev = 0; last_chan = last_t = None; enc = False
    with open(out, 'w') as fo:
        for f in sent:
            if id(f) in lost: pc += 1; continue
            b = bytes.fromhex(f['data']); t_us = round(f['t'] * 1e6)
            if f['pdu'] == 'CONNECT_IND':
                fo.write(json.dumps(dict(event='adv', type=5, crc_ok=True, pc=pc)) + '\n'); pc += 1; enc = False; last_chan = last_t = None; continue
            if f['pdu'] != 'DATA': continue
            h, ln, pl = b[4], b[5], b[6:6 + b[5]]
            is_m = f['machine'] == master
            if is_m and (f['channel'] != last_chan or (last_t is not None and t_us - last_t > 1000)): ev += 1
            last_chan, last_t = f['channel'], t_us
            r = dict(event='data', pc=pc & 0xffff, chan=f['channel'], ev_ctr=ev, ts_us=t_us & 0xffffffff, crc_ok=True,
                     dir='M>S' if is_m else 'S>M', enc=enc, llid=h & 3, nesn=(h >> 2) & 1, sn=(h >> 3) & 1, md=(h >> 4) & 1, len=ln)
            pc += 1
            if not enc:
                if h & 3 == 3 and pl:
                    r['ll_ctrl'] = LL.get(pl[0], '0x%02x' % pl[0]); r['ll_data'] = pl[1:].hex()
                    if pl[0] == 5: enc = True
                elif h & 3 == 2 and len(pl) >= 5 and pl[2] | pl[3] << 8 == 4:
                    r['att'] = ATT.get(pl[4], '0x%02x' % pl[4]); r['att_data'] = pl[5:].hex()
            fo.write(json.dumps(r) + '\n')

if __name__ == '__main__': main()
