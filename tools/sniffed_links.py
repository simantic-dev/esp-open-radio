#!/usr/bin/env python3
"""Per-link table of a follow capture (tools/sniff_follow.py / sniffed_stress.py): what each CONNECT_IND to the DUT looked like and whether the DUT answered.
usage: sniffed_links.py --dut-addr AA:BB:.. CAP.jsonl [...]   |   --selftest
Columns: t (s, sniffer clock from the first frame), advertising channel of the CONNECT_IND, interval/WinSize/WinOffset (1.25 ms units), hop, ChSel bit,
anchor = first master PDU after the CONNECT_IND (us after its end; the window opens 1250 us + WinOffset after the end), ans0 = the DUT answered the first master PDU heard,
dut_pdus = DUT frames heard on the link, events = connection events with a master PDU heard. A link with dut_pdus 0 and events > 0 is #153."""
import argparse, collections, os, sys
sys.path.insert(0, os.path.dirname(__file__))
import sniffed_judge as sj

def rows(ev, dut):
    t0 = ev[0]["t"] if ev else 0
    out = []
    for ci, d in sj.links(ev, dut):
        m = [e for e in d if e["dir"] == "M>S"]; s = [e for e in d if e["dir"] == "S>M"]
        m0 = m[0] if m else None   # the sniffer's event counter starts at 1 on most links, so "the first master PDU" stands for connection event 0
        s0 = next((e for e in s if m0 and e["ev_ctr"] == m0["ev_ctr"]), None)
        out.append(dict(t=(ci["t"] - t0) / 1e6, chan=ci["chan"], itvl=ci["interval"], ws=ci["win_size"], wo=ci["win_off"], hop=ci["hop"], chsel=ci["hdr"] >> 5 & 1,
                        lat=ci["latency"], to=ci["timeout"], anchor=(m0["t"] - ci["t"] - sj.air(34)) if m0 else None, ans0=bool(s0), dut_pdus=len(s),
                        events=len({e["ev_ctr"] for e in m}), last_ev=max([e["ev_ctr"] for e in m] or [0])))
    return out

def table(rs):
    h = "%8s %4s %5s %3s %4s %3s %5s %8s %5s %8s %6s %7s" % ("t_s", "chan", "itvl", "ws", "wo", "hop", "chsel", "anchor", "ans0", "dut_pdus", "events", "last_ev")
    return "\n".join([h] + ["%8.2f %4d %5d %3d %4d %3d %5d %8s %5s %8d %6d %7d" % (r["t"], r["chan"], r["itvl"], r["ws"], r["wo"], r["hop"], r["chsel"], r["anchor"], r["ans0"], r["dut_pdus"], r["events"], r["last_ev"]) for r in rs])

def selftest():
    ci = dict(event="adv", type=5, len=34, crc_ok=True, adva="aa:bb:cc:dd:ee:ff", t=1000, chan=38, hdr=37, conn_aa="12345678", interval=24, win_size=2, win_off=0, hop=9, latency=0, timeout=400)
    d = lambda t, dr, c: dict(event="data", crc_ok=True, t=t, dir=dr, ev_ctr=c, aa="12345678")
    r = rows([ci, d(3000, "M>S", 0), d(3300, "S>M", 0)], "aa:bb:cc:dd:ee:ff")
    assert r[0]["ans0"] and r[0]["chan"] == 38 and r[0]["chsel"] == 1
    assert not rows([ci, d(3000, "M>S", 0), d(33000, "M>S", 1)], "aa:bb:cc:dd:ee:ff")[0]["ans0"]
    print("selftest ok")

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("--dut-addr"); ap.add_argument("caps", nargs="*"); ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest: selftest(); sys.exit()
    for p in a.caps:
        rs = rows(sj.load(p), a.dut_addr)
        print("==", os.path.basename(p), len(rs), "links;", "no answer at all on", sum(1 for r in rs if not r["dut_pdus"]), "; chan", dict(collections.Counter(r["chan"] for r in rs)))
        print(table(rs))
