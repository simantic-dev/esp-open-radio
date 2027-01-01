#!/usr/bin/env python3
"""Run the BLE conformance requirements on silicon: C6 central (tools/bench/c6_central) vs a DUT, judged only from the C6 log
and the DUT serial log (no sniffer). Same requirement IDs as the sim runner (tools/conformance.py on test/c5-suite).

  python3 tools/silicon_conformance.py --dut c3 --dut-port PORT --c6-port PORT --runs 3 --raw out.txt
  python3 tools/silicon_conformance.py --selftest
The C6 must already run the central built for that DUT's address (tools/bench/c6_central/build.sh <addr> <port>).
Needs pyserial (the ESP-IDF python env has it). Ports are opened with DTR/RTS deasserted; boards are reset with an RTS pulse."""
import argparse, os, re, sys, time, threading, statistics

SUP_TO_MS = 4000  # the central's connSupervisionTimeout
NOBS = "not observable"
NR = "not reached"
HCI = ["Reset", "Read Local Version", "Read BD_ADDR", "LE Read Local Features", "LE Read Supported States", "LE Read FAL Size", "unsupported opcode",
       "Set Event Mask", "Read Local Features", "LE Clear FAL", "LE Add FAL", "LE Remove FAL", "LE Test End", "LE Rand", "LE Encrypt",
       "Read RSSI", "Read Tx Power", "LE Read Channel Map", "Disconnect", "Read Remote Version", "LE Read Remote Features"]
SNIFF = "needs raw air (sniffer)"


def parse_line(line):
    """'@@ step status k=v k=v' -> (step, status, {k: v}); None for any other line. The value of the last key may contain spaces."""
    m = re.match(r"@@ (\S+) (ok|fail|info) ?(.*)$", line.strip())
    if not m:
        return None
    kv = {}
    for k, v in re.findall(r"(\w+)=(.*?)(?= \w+=|$)", m.group(3)):
        kv[k] = v
    return m.group(1), m.group(2), kv


def adv_gaps(raw_line):
    m = re.match(r"@@ adv_gaps_us info (.*)$", raw_line.strip())
    return [int(x) for x in m.group(1).split(",") if x] if m else []


def judge(steps, dut, chip, gaps):
    """steps: step -> (status, kv) (last occurrence); dut: list of (t_s, text); returns {id: (verdict, observation)}."""
    R = {}
    g = lambda s: steps.get(s)
    ok = lambda s: g(s) and g(s)[0] == "ok"
    kv = lambda s: g(s)[1] if g(s) else {}

    def hold_row(rid, step, label):
        if not g(step):
            R[rid] = (NR, "sequence did not get there")
        elif ok(step):
            R[rid] = ("pass", label)
        else:
            R[rid] = ("FAIL", "link lost: " + str(kv(step)))
        return R[rid]

    sc = g("scan")
    n = int(kv("scan").get("reports", 0)) if sc else 0
    R["ADV-1"] = ("pass", f"{n} reports from the DUT address in 8 s (access address itself not observable)") if n >= 20 else ("FAIL" if sc else NR, f"{n} reports")
    fg = [x for x in gaps if x < 55000]
    if len(fg) >= 20:
        s = sorted(fg); lo, hi, med = s[0], s[-1], statistics.median(s)
        p5, p95 = s[len(s) // 20], s[-1 - len(s) // 20]
        bad = lo < 19000 or p95 - p5 > 13000
        R["ADV-2"] = ("FAIL" if bad else "pass", f"{len(fg)} same-channel gaps min {lo} median {int(med)} max {hi} us, p5..p95 {p5}..{p95} (host-timestamp based, jitter ~1 ms; advDelay constancy not separable from jitter)")
    else:
        R["ADV-2"] = (NR if not sc else "FAIL", f"only {len(fg)} usable gaps")
    R["ADV-3"] = (NOBS, "one report per event on the scanned channel only; " + SNIFF)
    t, l = kv("scan").get("adv_type"), kv("scan").get("adv_data_len")
    R["ADV-4"] = ("pass" if sc and t == "0" and int(l) <= 31 else ("FAIL" if sc else NR), f"C6 reported ADV_IND (type {t}), AdvData {l} octets; ChSel bit {SNIFF}")
    aw = g("adv_while_connected")
    R["ADV-5"] = ((("pass" if kv("adv_while_connected")["n"] == "0" else "FAIL"), f"{kv('adv_while_connected')['n']} DUT advertising reports seen by the C6 scanning during the 8 s link") if aw else (NR, "no link"))
    R["CON-1"] = (NOBS, "C6 reports the connection on its own CONNECT_IND; first-event answer " + SNIFF)
    R["CON-2"] = (NOBS, "T_IFS " + SNIFF)
    R["CON-3"] = (NOBS, "SN/NESN " + SNIFF)
    v = g("version")
    R["CON-4"] = ("pass", f"host read remote version at connect: {kv('version')}") if v else (NR, "no link")
    R["CON-5"] = ("pass", f"remote features read at connect: octets 0-3 {kv('features').get('octets0_3')}") if ok("features") else (NR, "no link")
    hold_row("CON-6", "hold", "link held 8 s, no disconnect")
    term_dut = [x for x in dut if "disconnect reason 0x213" in x[1]]
    if ok("terminate") and term_dut:
        R["CON-7"] = ("pass", f"C6 terminate acked, DUT logged disconnect reason 0x213 (remote user terminated); DUT silence afterwards {SNIFF}")
    else:
        R["CON-7"] = ("FAIL" if g("terminate") else NR, f"terminate={g('terminate')} DUT 0x213 lines={len(term_dut)}")
    if ok("reconnect") and ok("reconnect_hold"):
        R["CON-8"] = ("pass", f"DUT advertised again after terminate and accepted a second CONNECT_IND, held 3 s ({kv('reconnect').get('ms_since_terminate')} ms after terminate)")
    else:
        R["CON-8"] = ("FAIL" if g("reconnect") else NR, f"reconnect={g('reconnect')}")
    cu = kv("conn_update")
    if ok("conn_update") and cu.get("itvl") == "40" and ok("conn_update_hold"):
        R["CON-9"] = ("pass", "C6 requested 50 ms (40 x 1.25 ms): host reports itvl 40, link held 4 s after")
    else:
        R["CON-9"] = ("FAIL" if g("conn_update") else NR, f"conn_update={g('conn_update')} hold={g('conn_update_hold')}")
    R["CON-10"] = (NOBS, "which LL procedure the C6 controller used (UPDATE_IND vs PARAM_REQ) and the DUT's reply PDU " + SNIFF)
    dl = g("data_len")
    if dl and dl[0] == "ok":
        nums = [int(x) for x in re.findall(r"\d+", dl[1]["tx"] + " " + dl[1]["rx"])]
        tx, txt, rx, rxt = nums[0], nums[1], nums[2], nums[3]
        legal = 27 <= tx <= 251 and 27 <= rx <= 251 and 328 <= txt <= 17040 and 328 <= rxt <= 17040
        R["CON-11"] = ("pass" if legal else "FAIL", f"Data Length Change event tx {tx}/{txt} us rx {rx}/{rxt} us (effective values, not the PDU fields)")
    else:
        R["CON-11"] = ("FAIL" if dl else NR, f"data_len={dl}")
    for i, w in (("CON-12", "unknown-opcode LL_UNKNOWN_RSP"), ("CON-14", "CSA#2 sequence"), ("CON-18", "CSA#1 sequence"), ("CON-13", "malformed LL PDUs")):
        R[i] = (NOBS, w + " " + SNIFF)
    R["CON-15"] = (NOBS, "NimBLE cannot set WinOffset/WinSize; " + SNIFF)
    cm = g("chan_map_hold")
    R["CON-16"] = (("FAIL", f"link lost after channel map ch0-8: {kv('chan_map_hold')}") if cm and cm[0] == "fail" else
                   (NOBS, "C6 set channel map ch0-8 and the link held 8 s; DUT channel use and whether LL_CHANNEL_MAP_IND was sent " + SNIFF) if cm else (NR, "no link"))
    po = g("readvertise_seen")
    rst = [x for x in dut if re.search(r"disconnect reason", x[1])]
    # CON-17: t of the C6 reset is the marker line the driver put into the DUT log
    t_rst = next((x[0] for x in dut if x[1] == "<<C6 RESET>>"), None)
    d_after = [x for x in dut if t_rst is not None and x[0] > t_rst and "gap: disconnect reason" in x[1]]
    a_after = [x for x in dut if t_rst is not None and d_after and x[0] > d_after[0][0] and "advertise: stage" in x[1]]
    if t_rst is None:
        R["CON-17"] = (NR, "central never reached the reset point")
    elif not d_after:
        R["CON-17"] = ("FAIL", "DUT never logged a disconnect after the C6 reset")
    else:
        dt = (d_after[0][0] - t_rst) * 1000
        re_ok = bool(a_after) and bool(po and po[0] == "ok")
        R["CON-17"] = ("pass" if dt >= SUP_TO_MS - 100 and re_ok else "FAIL",
                       f"C6 reset -> DUT '{d_after[0][1].strip()}' after {dt:.0f} ms (connSupervisionTimeout {SUP_TO_MS} ms); DUT advertise restarted={bool(a_after)}; reconnect after silence={g('reconnect_after_silence')}")
    en = g("enc")
    R["ENC-1"] = (("pass" if en[0] == "ok" else "FAIL", f"just-works pairing + encryption start: {en[1]}") if en else (NR, "no link"))
    if en and en[0] == "ok":
        R["ENC-2"] = hold_row("ENC-2", "enc_hold", "encrypted link held 8 s, no disconnect (MIC failure would be 0x3d)")
    else:
        R["ENC-2"] = (NR, "no encryption")
    R["ENC-3"] = (NOBS, "packet loss cannot be injected on silicon")
    R["CLK-1"] = (NOBS, "DUT sleep clock cannot be changed on silicon")
    gr = g("gatt_read")
    for sid, st, label in (("GATT-1", "mtu", "MTU exchange"), ("GATT-3", "gatt_notify", "10 notifications of 20 octets")):
        R[sid] = ("pass" if ok(st) else "FAIL", f"{label}: {kv(st)}") if g(st) else (NR, "sequence did not get there")
    w = g("gatt_write")
    R["GATT-2"] = ((("pass" if ok("gatt_write") else "FAIL"), "write 20 and 200 octets with response and read back (last): " + str(kv("gatt_write"))) if w else (NR, "sequence did not get there"))
    R["CLK-2"] = (NOBS, f"central clock accuracy is fixed by the C6 crystal; {kv('gatt_read').get('ok', '?')}/20 ATT reads answered") if gr else (NR, "no link")
    for i, w in (("SCN-1", "active scanner"), ("INI-1", "initiator"), ("INI-2", "initiator"), ("INI-3", "initiator"), ("INI-4", "initiator"), ("INI-5", "initiator"), ("ADV-6", "extended advertising")):
        R[i] = (NR, f"{w}: the DUT firmware does not exercise it (same as sim)")
    for i, name in enumerate(HCI, 1):
        R[f"HCI-{i}"] = (NOBS, f"{name}: no HCI access to the DUT on silicon")
    if chip == "s3":
        f = kv("features").get("octets0_3", "")
        want = "f9:01:00"  # FeatureSet octets 1-3 (octet 0 is not in the sim row)
        R["S3-1"] = (("pass" if ":".join(f.split(":")[1:4]) == want else "FAIL") if f else NR, f"FeatureSet octets 0-3 {f}, want octets 1-3 = {want} (octets 4-7 not readable from the host)")
        vv = kv("version")
        R["S3-2"] = ((("pass" if vv.get("ver") == "9" and vv.get("comp") == "0x02e5" else "FAIL"), f"VersNr {vv.get('ver')} CompId {vv.get('comp')}") if v else (NR, "no link"))
        for i in ("S3-3", "S3-4", "S3-5"):
            R[i] = (NR, "extended/periodic advertising: not exercised by this DUT image (same as sim)")
    return R


ORDER = (["ADV-%d" % i for i in range(1, 6)] + ["CON-%d" % i for i in range(1, 19)] + ["ENC-1", "ENC-2", "ENC-3", "CLK-1", "CLK-2", "SCN-1"] +
         ["INI-%d" % i for i in range(1, 6)] + ["ADV-6"] + ["HCI-%d" % i for i in range(1, 22)] + ["GATT-%d" % i for i in range(1, 4)] + ["S3-%d" % i for i in range(1, 6)])


def table(R):
    rows = ["%-7s %-15s %s" % ("id", "verdict", "observation")]
    for i in ORDER:
        if i in R:
            rows.append("%-7s %-15s %s" % (i, R[i][0], R[i][1]))
    c = {}
    for v, _ in R.values():
        c[v] = c.get(v, 0) + 1
    rows.append("silicon %d rows: " % len(R) + ", ".join("%d %s" % (n, v) for v, n in sorted(c.items())))
    return "\n".join(rows)


def collect(lines):
    steps, gaps = {}, []
    for ln in lines:
        if ln.startswith("@@ adv_gaps_us"):
            gaps = adv_gaps(ln)
            continue
        p = parse_line(ln)
        if p:
            steps[p[0]] = (p[1], p[2])
    return steps, gaps


# ---------- hardware driver ----------
def reset(s):
    s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False


class Port:
    def __init__(self, path, name):
        import serial
        self.s = serial.Serial(path, 115200, dsrdtr=False, rtscts=False, timeout=0.2)
        self.s.dtr = False; self.s.rts = False
        self.name, self.lines, self.buf, self.t0, self.stop = name, [], b"", time.monotonic(), False
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while not self.stop:
            d = self.s.read(512)
            if not d:
                continue
            self.buf += d
            while b"\n" in self.buf:
                ln, self.buf = self.buf.split(b"\n", 1)
                self.lines.append((time.monotonic(), ln.decode(errors="replace").rstrip("\r")))

    def mark(self, text):
        self.lines.append((time.monotonic(), text))

    def wait(self, pat, timeout, start=0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            for t, l in self.lines[start:]:
                if re.search(pat, l):
                    return t
            time.sleep(0.2)
        return None


def one_run(dut, c6, chip):
    for p in (dut, c6):
        p.lines.clear()
    reset(dut.s); time.sleep(2.0); reset(c6.s)
    if not c6.wait(r"@@ (ready_for_reset|abort)", 150):
        return None, "central never finished phase 1"
    if c6.wait(r"@@ boot info post_reset", 0.1):   # stale phase flag: the board ran phase 2 first
        return None, "central started in phase 2 (stale flag), rerun"
    time.sleep(1.0)
    dut.mark("<<C6 RESET>>"); reset(c6.s)
    c6.wait(r"@@ done", 90, start=len(c6.lines) - 1)
    time.sleep(1.0)
    return None, ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--dut", choices=["c3", "s3"])
    ap.add_argument("--dut-port", default=os.environ.get("DUT_PORT"), help="DUT serial port (or set DUT_PORT)")
    ap.add_argument("--c6-port", default=os.environ.get("C6_PORT"), help="C6 central serial port (or set C6_PORT)")
    ap.add_argument("--runs", type=int, default=1)
    ap.add_argument("--raw", help="write the raw logs of every run here")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    missing = [f for f, v in (("--dut", a.dut), ("--dut-port (or DUT_PORT)", a.dut_port), ("--c6-port (or C6_PORT)", a.c6_port)) if not v]
    if missing:
        ap.error("missing required argument(s): " + ", ".join(missing))
    dut, c6 = Port(a.dut_port, "DUT"), Port(a.c6_port, "C6")
    raw = open(a.raw, "a") if a.raw else None
    for r in range(1, a.runs + 1):
        one_run(dut, c6, a.dut)
        t0 = min([x[0] for x in dut.lines + c6.lines] or [0])
        c6lines = [l for _, l in c6.lines]
        steps, gaps = collect(c6lines)
        R = judge(steps, [(t, l) for t, l in dut.lines], a.dut, gaps)
        out = "===== run %d: silicon conformance %s =====\n%s\n" % (r, a.dut, table(R))
        print(out)
        if raw:
            raw.write(out + "\n----- C6 central console, run %d (verbatim; [+s] = host receive time) -----\n" % r)
            raw.writelines("[+%8.3f] %s\n" % (t - t0, l) for t, l in c6.lines)
            raw.write("\n----- DUT console, run %d (verbatim; [+s] = host receive time; <<C6 RESET>> = driver marker) -----\n" % r)
            raw.writelines("[+%8.3f] %s\n" % (t - t0, l) for t, l in dut.lines)
            raw.write("\n"); raw.flush()
    dut.stop = c6.stop = True


def selftest():
    p = parse_line("@@ data_len ok tx=251/2120us rx=27/328us")
    assert p == ("data_len", "ok", {"tx": "251/2120us", "rx": "27/328us"}), p
    p = parse_line("@@ gatt_read ok ok=20 bad=0 name=OPENBLE X y")
    assert p[2]["name"] == "OPENBLE X y" and p[2]["ok"] == "20", p
    assert parse_line("I (12) NimBLE: foo") is None
    assert adv_gaps("@@ adv_gaps_us info 30000,31000,") == [30000, 31000]
    L = ["@@ scan ok reports=100 adv_type=0 adv_data_len=10 rssi=-40", "@@ adv_gaps_us info " + ",".join(str(30000 + 100 * (i % 50)) for i in range(60)),
         "@@ connect ok status=0 handle=1 ms=40", "@@ version ok ver=9 comp=0x02e5 sub=0x0001", "@@ features ok octets0_3=7f:f9:01:00",
         "@@ hold ok held_s=8", "@@ adv_while_connected info n=0 scanning=1", "@@ data_len ok tx=251/2120us rx=251/2120us",
         "@@ conn_update ok status=0 itvl=40", "@@ conn_update_hold ok held_s=4", "@@ enc ok status=0 encrypted=1", "@@ enc_hold ok held_s=8",
         "@@ terminate ok reason=0x16", "@@ reconnect ok status=0 ms_since_terminate=900", "@@ reconnect_hold ok held_s=3",
         "@@ readvertise_seen ok ms_after_boot=800"]
    steps, gaps = collect(L)
    dut = [(1.0, "<<C6 RESET>>"), (5.1, "gap: disconnect reason 0x208"), (5.2, "advertise: stage 0"), (0.5, "gap: disconnect reason 0x213")]
    R = judge(steps, dut, "s3", gaps)
    assert R["ADV-2"][0] == "pass" and R["CON-17"][0] == "pass" and R["CON-7"][0] == "pass", R
    assert R["S3-1"][0] == "pass" and R["S3-2"][0] == "pass" and R["CON-11"][0] == "pass"
    steps["data_len"] = ("ok", {"tx": "10/100us", "rx": "251/2120us"})
    assert judge(steps, dut, "c3", gaps)["CON-11"][0] == "FAIL" and "S3-1" not in judge(steps, dut, "c3", gaps)
    dut[1] = (3.0, "gap: disconnect reason 0x208")
    assert judge(steps, dut, "c3", gaps)["CON-17"][0] == "FAIL"
    assert len(table(R).splitlines()) > 50
    print("selftest ok")


if __name__ == "__main__":
    main()
