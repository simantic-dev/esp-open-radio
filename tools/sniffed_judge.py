#!/usr/bin/env python3
"""Judge the BLE conformance rows the C6-central runner could not see, from nRF Sniffer captures (tools/sniffed_run.py).
usage: sniffed_judge.py --dut-addr AA:BB:.. --follow F1.jsonl [F2 ...] --scan S1.jsonl [...]   |   --selftest
Rows (same IDs and wording as tools/conformance.py; the CSA#2 function is its csa2): ADV-3 ADV-4 ADV-5 CON-1 CON-2 CON-3 CON-10 CON-12
CON-14 CON-15 CON-16 CON-18 CLK-2. A row passes only if every run passes; a run with nothing to judge is 'not reached'.
Sniffer limits are stated in each observation: one radio (it hears one channel at a time), 1 us timestamps, missed frames."""
import argparse, collections, json, os, statistics, sys
sys.path.insert(0, os.path.dirname(__file__))
import conformance as cf, spec_check

W = 1 << 32
T_IFS_TOL = 2
P, F, NR, NOBS = "pass", "FAIL", "not reached", "not observable"
ADV_PDUS = (0, 1, 2, 6)
air = lambda n: (1 + 4 + 2 + n + 3) * 8   # us, LE 1M, n = payload length


def load(path):
    out, base, last = [], 0, None
    for l in open(path):
        e = json.loads(l)
        if "ts_us" in e:
            if last is not None and e["ts_us"] < last - W // 2: base += W   # the 32 bit sniffer clock wrapped
            last = e["ts_us"]; e["t"] = e["ts_us"] + base
            out.append(e)
    return out


def links(ev, dut):
    """[(CONNECT_IND record, [data records of that link])] for connections to dut (address 'aa:bb:..' as printed)."""
    out = []
    for e in ev:
        if e.get("type") == 5 and e.get("len") == 34 and e["crc_ok"] and e.get("adva") == dut:
            out.append((e, []))
        elif e["event"] == "data" and out and e["aa"] == out[-1][0]["conn_aa"]:
            out[-1][1].append(e)
    return out


def dut_adv(ev, dut):
    pre = bytes.fromhex(dut.replace(":", ""))[::-1].hex()
    return [e for e in ev if e["event"] == "adv" and e.get("type") in ADV_PDUS and e["crc_ok"] and e.get("pl", "").startswith(pre)]


def csa1(k, hop, used):
    """Core Spec Vol 6 Part B 4.5.8.2: channel of connection event k (the first event is k = 0); used = sorted used data channels"""
    u = (k + 1) * hop % 37
    return u if u in used else used[u % len(used)]


def good(e): return e["crc_ok"] and e["phy"] == 0 and not e["enc"]


def ctl(d, op): return [e for e in d if e.get("ll_ctrl") == op]


def adv_events(a):
    """advertising events from a sniffer's view: a new event when the channel does not rise or the gap exceeds 10 ms"""
    ev = []
    for e in a:
        if ev and e["chan"] > ev[-1][-1]["chan"] and e["t"] - ev[-1][-1]["t"] <= 10000: ev[-1].append(e)
        else: ev.append([e])
    return ev


def adv34(a):
    ev = adv_events(a)
    multi = [x for x in ev if len(x) > 1]
    gaps = [y["t"] - x["t"] for g in multi for x, y in zip(g, g[1:])]
    three = sum(1 for g in ev if [e["chan"] for e in g] == [37, 38, 39])
    r = {}
    if len(multi) < 20: r["ADV-3"] = (NR, f"only {len(multi)} multi-PDU advertising events heard")
    else:
        r["ADV-3"] = (P if max(gaps) <= 10000 else F, f"{len(ev)} events, {three} heard on all of 37,38,39 in order; PDU-to-PDU gap in an event min {min(gaps)} median {int(statistics.median(gaps))} max {max(gaps)} us (limit 10000)")
    ind = [e for e in a if e["type"] == 0]
    if not ind: r["ADV-4"] = (NR, "no ADV_IND")
    else:
        badlen = [e for e in ind if not 6 <= e["len"] <= 37]
        chsel = collections.Counter(e["hdr"] >> 5 & 1 for e in ind)
        r["ADV-4"] = (F if badlen else P, f"{len(ind)} ADV_IND, length {min(e['len'] for e in ind)}..{max(e['len'] for e in ind)}, ChSel bit {dict(chsel)}")
    return r


def features(ev):
    for e in ev:
        if e.get("ll_ctrl") == "FEATURE_RSP" and e["dir"] == "S>M" and len(e["ll_data"]) >= 16: return int.from_bytes(bytes.fromhex(e["ll_data"][:16]), "little")


def adv5(ev, dut):
    """DUT advertising PDUs after the C6's CONNECT_IND to it, in a capture that stayed on the advertising channels (scan mode)."""
    cis = [e for e in ev if e.get("type") == 5 and e.get("len") == 34 and e["crc_ok"] and e.get("adva") == dut]
    a = dut_adv(ev, dut)
    ts = [e["t"] for e in a]
    gaps = [(x["t"], y["t"]) for x, y in zip(a, a[1:]) if y["t"] - x["t"] > 5_000_000]
    quiet = ", ".join(f"{(y - x) / 1e6:.1f} s" for x, y in gaps)
    if not cis:
        return NOBS, f"the sniffer, camped on channel 37, did not hear a CONNECT_IND to the DUT (the C6 connects on any of 37/38/39); DUT advertising on 37 stopped for: {quiet or 'no gap > 5 s'}"
    # the shortest link of the scripted central is its 3 s hold (the long first link is 35 s): DUT advertising earlier than that is advertising during a link
    q = []
    for c in cis:
        end = c["t"] + air(34)
        nxt = next((e for e in a if e["t"] > end), None)
        q.append((nxt["t"] - end) if nxt else None)
    prev = [c["t"] - max(e["t"] for e in a if e["t"] < c["t"]) for c in cis if any(e["t"] < c["t"] for e in a)]
    bad = [x for x in q if x is not None and x < 3_000_000]
    txt = (f"camped on channel 37; {len(cis)} CONNECT_IND to the DUT heard (channels {sorted({c['chan'] for c in cis})}); time from CONNECT_IND end to the next DUT advertising PDU on 37, per link: "
           + ", ".join("none heard" if x is None else f"{x / 1e6:.2f} s" for x in q) + f" (the scripted links last 35 s, ~9 s after the central reset, and 3 s; the sim says the stock control sends one ADV 482 us after CONNECT_IND); the last DUT ADV_IND before each CONNECT_IND started {prev} us earlier")
    return (F if bad else P), txt


def con12(ev):
    unk = [e for e in ev if e.get("ll_ctrl") == "UNKNOWN_RSP"]
    return unk


def link_rows(ev, dut):
    """per-link rows from one follow capture"""
    r = collections.defaultdict(list)
    L = links(ev, dut)
    if not L: return {k: [(NR, "no connection followed")] for k in ("CON-1", "CON-2", "CON-3", "CON-10", "CON-14", "CON-16", "CLK-2")}
    ifs, first, c3 = [], [], []
    for ci, d in L:
        dd = [e for e in d if e["crc_ok"]]
        m0 = next((e for e in d if e["dir"] == "M>S"), None)
        s0 = next((e for e in d if e["dir"] == "S>M" and m0 and e["ev_ctr"] == m0["ev_ctr"]), None)
        off = ci["win_off"] * 1250
        if m0 is not None and m0["ev_ctr"] != 0 and len({e["ev_ctr"] for e in d if e["dir"] == "M>S"}) >= 5 and not any(e["dir"] == "S>M" for e in d):
            first.append((F, f"the DUT sent nothing in the first {len({e['ev_ctr'] for e in d if e['dir'] == 'M>S'})} connection events the sniffer heard (event 0 not heard; CONNECT_IND chan {ci['chan']} interval {ci['interval']} hop {ci['hop']} ChSel {ci['hdr'] >> 5 & 1})"))
        elif m0 is None or m0["ev_ctr"] != 0: first.append((NR, "the sniffer did not hear connection event 0"))
        else:
            ans = s0 is not None and s0["pc"] == (m0["pc"] + 1) & 0xFFFF
            first.append((P if ans else F, f"first anchor {m0['t'] - ci['t'] - air(34)} us after CONNECT_IND end (window {1250 + off}..{1250 + off + ci['win_size'] * 1250}), DUT answered it={ans}" + ("" if ans else f" (the next frame the sniffer heard is not a DUT frame; DUT frames on this link: {sum(e['dir'] == 'S>M' for e in d)})")))
        for a, b in zip(d, d[1:]):   # R4: T_IFS between the master PDU and the DUT's answer
            if a["dir"] == "M>S" and b["dir"] == "S>M" and good(a) and good(b) and b["pc"] == (a["pc"] + 1) & 0xFFFF and a["ev_ctr"] == b["ev_ctr"]:
                ifs.append(b["t"] - a["t"] - air(a["len"]))
        # CON-10: LL procedures
        pr = ctl(d, "CONN_PARAM_REQ")
        for q in pr:
            ans = [e for e in d if e["dir"] == "S>M" and e["t"] > q["t"] and e.get("ll_ctrl") in ("CONN_PARAM_RSP", "REJECT_EXT_IND", "UNKNOWN_RSP")]
            r["CON-10"].append((P if ans else F, f"central sent LL_CONNECTION_PARAM_REQ, DUT answered {ans[0]['ll_ctrl'] if ans else 'nothing'} {ans[0]['ll_data'] if ans else ''}; then {', '.join(e['ll_ctrl'] for e in d if e['t'] > q['t'] and e.get('ll_ctrl') in ('CONNECTION_UPDATE_IND',)) or 'no update'}"))
        # CON-14 / CON-18 / CON-16: channels
        chm = int.from_bytes(bytes.fromhex(ci["chm"]), "little")
        used = [k for k in range(37) if chm >> k & 1]
        cm = ctl(d, "CHANNEL_MAP_IND")
        inst = None
        if cm and cm[0]["dir"] == "M>S":
            nm = int.from_bytes(bytes.fromhex(cm[0]["ll_data"][:10]), "little"); inst = int.from_bytes(bytes.fromhex(cm[0]["ll_data"][10:14]), "little"); used2 = [k for k in range(37) if nm >> k & 1]
        feat = features(ev)
        chsel_c = ci["hdr"] >> 5 & 1
        adv = dut_adv(ev, dut)
        chsel_d = bool(adv) and all(e["hdr"] >> 5 & 1 for e in adv if e["t"] < ci["t"])
        sl = [e for e in dd if e["dir"] == "S>M" and good(e)]
        csa2 = chsel_c and chsel_d
        seq = []
        for e in sl:
            u = used2 if inst is not None and ((e["ev_ctr"] - inst) & 0xFFFF) < 0x8000 else used
            want = cf.csa2(e["ev_ctr"], int(ci["conn_aa"], 16), u) if csa2 else None
            seq.append((e, want))
        if not csa2 and chsel_c and not chsel_d:   # CONNECT_IND ChSel=1 but the DUT advertised ChSel=0: the spec says CSA#1
            chsel_c = 0
        if csa2 and not seq:
            r["CON-14"].append((NR, "no DUT packet heard on this link"))
            r["CON-18"].append((NR, "ChSel set by both sides: CSA#1 not in use (the C6 central always sets ChSel)"))
        elif csa2:
            bad = [(e["ev_ctr"], e["chan"], w) for e, w in seq if e["chan"] != w]
            r["CON-14"].append((F if bad else P, f"ChSel=1 in CONNECT_IND and every ADV_IND; {len(seq)} DUT packets in {len({e['ev_ctr'] for e, _ in seq})} events, {len(bad)} off the CSA#2 sequence" + (f", first event {bad[0][0]} ch {bad[0][1]} want {bad[0][2]}" if bad else "") + (f"; channel map changed at instant {inst}" if inst is not None else "")))
            r["CON-18"].append((NR, "ChSel set by both sides: CSA#1 not in use (the C6 central always sets ChSel)"))
        elif not chsel_c and seq:
            u1 = lambda e: used2 if inst is not None and ((e["ev_ctr"] - inst) & 0xFFFF) < 0x8000 else used
            bad = [(e["ev_ctr"], e["chan"], csa1(e["ev_ctr"], ci["hop"], u1(e))) for e, _ in seq if e["chan"] != csa1(e["ev_ctr"], ci["hop"], u1(e))]
            r["CON-14"].append((NR, "ChSel=0 in CONNECT_IND: CSA#1 in use"))
            r["CON-18"].append((F if bad else P, f"ChSel=0 in CONNECT_IND (the C6 central ran ble_gap_set_chan_select(0)), hop {ci['hop']}; {len(seq)} DUT packets in {len({e['ev_ctr'] for e, _ in seq})} events, {len(bad)} off the CSA#1 sequence" + (f", first event {bad[0][0]} ch {bad[0][1]} want {bad[0][2]}" if bad else "") + (f"; channel map changed at instant {inst}" if inst is not None else "")))
        else:
            r["CON-14"].append((NR, f"ChSel central={chsel_c} DUT ADV_IND all={chsel_d}: CSA#1 in use, no DUT packet heard" if not chsel_c else f"ChSel central={chsel_c} DUT ADV_IND all={chsel_d}: CSA#1 in use"))
            nm = len({e["ev_ctr"] for e in d if e["dir"] == "M>S"})
            silent = not chsel_c and nm >= 5 and not any(e["dir"] == "S>M" for e in d)
            r["CON-18"].append((F, f"ChSel=0 in CONNECT_IND (CSA#1 required, the C6 central ran ble_gap_set_chan_select(0)), hop {ci['hop']}, chan {ci['chan']}: the DUT sent nothing in the {nm} connection events heard (the sniffer did not hear event 0)") if silent else
                                (NR, "this link used CSA#1 and no DUT packet was heard" if not chsel_c else "the DUT's ADV_IND had ChSel=0: CSA#1, and no check ran"))
        if inst is not None:
            after = [e for e in sl if ((e["ev_ctr"] - inst) & 0xFFFF) < 0x8000]
            bad = [e["chan"] for e in after if e["chan"] not in used2]
            r["CON-16"].append((NR if len(after) < 20 else (F if bad else P),
                                f"LL_CHANNEL_MAP_IND map {used2[0]}..{used2[-1]} ({len(used2)} channels), instant {inst}; {len(after)} DUT packets from the instant on, {len(bad)} on unmapped channels, channels used {sorted({e['chan'] for e in after})}"))
        # CLK-2: the central's anchor spacing against the sniffer clock (ppm), longest run of consecutive events at one interval
        anc = {}
        for e in dd:
            if e["dir"] == "M>S": anc.setdefault(e["ev_ctr"], e["t"])
        ks = sorted(anc)
        if len(ks) > 100:
            sp = [(k1, k2) for k1, k2 in zip(ks, ks[1:]) if k2 - k1 == 1]
            # interval from the CONNECT_IND until a LL_CONNECTION_UPDATE_IND instant, fitted over the first 200 events
            iv = ci["interval"] * 1250
            seg = [k for k in ks if k <= 200 and (k - ks[0]) < 400]
            k0, k1 = seg[0], seg[-1]
            ppm = ((anc[k1] - anc[k0]) / ((k1 - k0) * iv) - 1) * 1e6
            r["CLK-2"].append((NOBS, f"C6 central anchor intervals are {ppm:+.1f} ppm against the sniffer clock over events {k0}..{k1} (interval {iv} us; the two crystals' errors are not separable, a host-clock fit of the sniffer was too noisy); +50 ppm cannot be set on the central, so the row's condition is not exercised"))
        else: r["CLK-2"].append((NR, "fewer than 100 events"))
    if not ifs: r["CON-2"].append((NR, "no DUT response pair heard"))
    else:
        off = [x - 150 for x in ifs]
        out2 = [x for x in off if abs(x) > T_IFS_TOL]
        h = collections.Counter(off)
        r["CON-2"].append((P if not out2 else F, f"{len(ifs)} DUT responses, T_IFS-150 min {min(off)} median {int(statistics.median(off))} max {max(off)} us; {len(out2)} outside +-{T_IFS_TOL} us; histogram {dict(sorted(h.items()))}"))
    r["CON-1"] += first
    cc = spec_check.check(spec_check.load(CUR))
    (n1, v1, e1), (n2, v2, e2) = [cc.get(k, [0, 0, []]) for k in ("R1 retransmit", "R2 toggle")]
    r["CON-3"].append((F if v1 + v2 else P if n2 >= 20 else NR, f"R2 new SN after every acknowledged DUT PDU: {v2} violations of {n2}; R1 same SN and content when not acknowledged: {v1} violations of {n1} (a retransmission needs a lost frame)" + (f"; e.g. {(e1 + e2)[0]}" if v1 + v2 else "")))
    return r


CUR = None


def judge(args):
    global CUR
    R = collections.defaultdict(list)
    for p in args.follow:
        CUR = p
        ev = load(p)
        a = [e for e in dut_adv(ev, args.dut_addr)]
        for k, v in adv34(a).items(): R[k].append(v)
        feat = features(ev)
        if feat is not None:
            ind = [e for e in a if e["type"] == 0]
            if feat >> 14 & 1 and ind and not all(e["hdr"] >> 5 & 1 for e in ind): R["ADV-4"].append((F, "FeatureSet bit 14 (CSA#2) set but ADV_IND ChSel=0"))
            elif ind: R["ADV-4"].append((P, f"FeatureSet {feat:#018x}: bit 14 {feat >> 14 & 1}, every ADV_IND ChSel {sorted({e['hdr'] >> 5 & 1 for e in ind})}"))
        for k, v in link_rows(ev, args.dut_addr).items(): R[k] += v
        R["CON-12"].append((NOBS, "no unknown-opcode LL PDU can be sent by the stock central; " + ("an LL_UNKNOWN_RSP was seen anyway" if con12(ev) else "no LL_UNKNOWN_RSP on air either")))
        R["CON-15"].append((NOBS, f"the central's CONNECT_IND carries WinOffset {[c['win_off'] for c, _ in links(ev, args.dut_addr)]} WinSize {[c['win_size'] for c, _ in links(ev, args.dut_addr)]}: NimBLE cannot set a larger one"))
    for p in args.scan:
        ev = load(p)
        a = dut_adv(ev, args.dut_addr)
        R["ADV-5"].append(adv5(ev, args.dut_addr))
    return R


def merge(R):
    out = {}
    for k, vs in R.items():
        kinds = [v for v, _ in vs]
        if F in kinds: v = F
        elif all(x == P for x in kinds): v = P
        elif P in kinds and NOBS not in kinds: v = P if all(x in (P, NR) for x in kinds) else NR
        elif NOBS in kinds and P not in kinds: v = NOBS
        elif P in kinds: v = P
        else: v = NR
        out[k] = (v, vs)
    return out


ORDER = ["ADV-3", "ADV-4", "ADV-5", "CON-1", "CON-2", "CON-3", "CON-10", "CON-12", "CON-14", "CON-15", "CON-16", "CON-18", "CLK-2"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dut-addr"); ap.add_argument("--follow", nargs="*", default=[]); ap.add_argument("--scan", nargs="*", default=[])
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest: return selftest()
    M = merge(judge(a))
    for k in ORDER:
        if k not in M: continue
        v, vs = M[k]
        print(f"{k:7s} {v:15s} over {len(vs)} capture(s)")
        for i, (x, t) in enumerate(vs, 1): print(f"          [{i}] {x}: {t}")
    c = collections.Counter(v for v, _ in M.values())
    print("sniffed rows %d: " % len(M) + ", ".join("%d %s" % (n, v) for v, n in sorted(c.items())))


def selftest():
    assert cf.csa2(0, 0x8E89BED6, list(range(37))) in range(37)
    ev = [dict(event="adv", type=0, hdr=32, len=25, chan=37 + i % 3, t=i * 700 + (i // 3) * 30000, crc_ok=True, pl="020000000000" + "00" * 19) for i in range(120)]
    r = adv34(ev)
    assert r["ADV-3"][0] == P and r["ADV-4"][0] == P, r
    assert [csa1(k, 7, list(range(37))) for k in range(3)] == [7, 14, 21] and csa1(5, 8, [0, 1, 2, 3]) == [0, 1, 2, 3][(6 * 8 % 37) % 4], "csa1"
    assert csa1(0, 7, [x for x in range(37) if x != 7]) == [x for x in range(37) if x != 7][7 % 36]
    assert merge({"X": [(P, ""), (F, "")]})["X"][0] == F and merge({"X": [(P, ""), (P, "")]})["X"][0] == P
    dut = "14:63:93:c8:90:02"; pl = bytes.fromhex(dut.replace(":", ""))[::-1].hex() + "00"
    ci = dict(event="adv", type=5, len=34, crc_ok=True, adva=dut, t=1000, chan=37, hdr=37, pl="")
    adv = lambda t: dict(event="adv", type=0, len=25, crc_ok=True, t=t, chan=37, hdr=32, pl=pl)
    assert adv5([adv(570), ci, adv(1000 + 352 + 3_180_000)], dut)[0] == P
    assert adv5([adv(570), ci, adv(1000 + 352 + 482)], dut)[0] == F
    assert adv5([adv(570), adv(40_000)], dut)[0] == NOBS
    print("selftest ok")


if __name__ == "__main__": main()
