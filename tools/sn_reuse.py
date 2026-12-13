#!/usr/bin/env python3
"""Find every place where the DUT's PDU was not acknowledged and its next PDU is not a retransmission (Core Spec Vol 6 Part B 4.5.9), with the frames around it.
usage: sn_reuse.py CAP.jsonl [...] [--context 3]   |   --selftest
Same evaluation rule as tools/spec_check.py R1 (every frame involved heard, packet counter consecutive, CRC good). Prints, per capture, how many unacknowledged
DUT PDUs were evaluated split by kind (empty / non-empty), how many were answered with a new PDU under the same SN or with a changed one, and the frame sequence of each."""
import collections, os, sys
sys.path.insert(0, os.path.dirname(__file__))
import spec_check as sc

kind = lambda e: "empty" if e["len"] == 0 else ("ATT" if e.get("att") else "LL" if e.get("ll_ctrl") else "data")
fmt = lambda e: "pc %d ev %d %s %s sn%d nesn%d len%d %s" % (e["pc"], e["ev_ctr"], e["dir"], e.get("chan", "?"), e["sn"], e["nesn"], e["len"], e.get("att") or e.get("ll_ctrl") or "")

def scan(frames):
    """-> (counts {(prev kind, outcome): n}, [(prev, m, e, context frames)])"""
    cnt = collections.Counter(); hits = []
    prev_s = prev_m = None; idx = {}
    for i, e in enumerate(frames):
        if e["event"] == "conn": prev_s = prev_m = None; continue
        if not e["crc_ok"]:
            prev_s = None; prev_m = None if e["dir"] == "M>S" else prev_m; continue
        if e["dir"] == "M>S": prev_m = e; continue
        m = prev_m
        if m and ((e["pc"] - m["pc"]) & 0xffff) == 1 and m["ev_ctr"] == e["ev_ctr"] and prev_s and ((m["pc"] - prev_s["pc"]) & 0xffff) == 1 and ((m["ev_ctr"] - prev_s["ev_ctr"]) & 0xffff) <= 1:
            if m["nesn"] == prev_s["sn"]:
                same_sn = e["sn"] == prev_s["sn"]; same = sc.content(e) == sc.content(prev_s)
                out = "retransmitted" if same_sn and same else "same SN, other content" if same_sn else "new SN"
                cnt[(kind(prev_s), out)] += 1
                if out != "retransmitted": hits.append((prev_s, m, e, frames[max(0, i - 6):i + 3]))
            else:
                cnt[(kind(prev_s), "acked")] += 1
        prev_s = e
    return cnt, hits

def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    tot = collections.Counter()
    for p in args:
        cnt, hits = scan(sc.load(p)); tot.update(cnt)
        print("==", os.path.basename(p), dict(sorted(cnt.items())))
        for prev, m, e, ctx in hits:
            print("  not acked:", fmt(prev), "| master:", fmt(m), "| next DUT:", fmt(e))
            print("    context:", " ; ".join("%s sn%d nesn%d len%d" % (x["dir"], x["sn"], x["nesn"], x["len"]) if x["event"] == "data" else "conn" for x in ctx))
    print("TOTAL", dict(sorted(tot.items())))

def selftest():
    d = lambda pc, dr, sn, nesn, ln, ev, **k: dict(event="data", crc_ok=True, pc=pc, dir=dr, sn=sn, nesn=nesn, len=ln, ev_ctr=ev, **k)
    f = [d(1, "S>M", 0, 0, 0, 1), d(2, "M>S", 0, 0, 0, 2), d(3, "S>M", 0, 0, 22, 2, att="READ_RSP", att_data="0b00")]   # not acked (NESN 0 == SN 0), new data under SN 0
    c, h = scan([d(0, "M>S", 0, 0, 0, 1)] + [dict(x, pc=x["pc"] + 1) for x in f[:1]] + [dict(f[1], pc=3, ev_ctr=1), dict(f[2], pc=4, ev_ctr=1)])
    assert c[("empty", "same SN, other content")] == 1 and len(h) == 1, (c, h)
    print("selftest ok")

if __name__ == "__main__":
    selftest() if "--selftest" in sys.argv else main()
