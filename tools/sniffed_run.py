#!/usr/bin/env python3
"""Run tools/silicon_conformance.py's scripted C6 central against a DUT while the nRF Sniffer records the air.
usage: sniffed_run.py --dut c3|s3 --dut-port P --c6-port P --sniffer P --addr AA:BB:CC:DD:EE:FF --mode follow|scan --runs N (scan = camp on advertising channel 37) --out PREFIX
  PREFIX-<mode>-<k>.jsonl  one sniff_follow.py capture per run (follow: the connection; scan: advertising channels only)
  PREFIX-<mode>-<k>.log    the C6 central and DUT consoles of that run (verbatim, [+s] = host receive time)
Judge the captures with tools/sniffed_judge.py."""
import argparse, os, signal, subprocess, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import silicon_conformance as sc

ap = argparse.ArgumentParser()
ap.add_argument("--dut", required=True); ap.add_argument("--dut-port", required=True); ap.add_argument("--c6-port", required=True)
ap.add_argument("--sniffer", required=True); ap.add_argument("--addr", required=True); ap.add_argument("--mode", choices=["follow", "scan"], required=True)
ap.add_argument("--runs", type=int, default=1); ap.add_argument("--out", required=True)
a = ap.parse_args()
dut, c6 = sc.Port(a.dut_port, "DUT"), sc.Port(a.c6_port, "C6")
for k in range(1, a.runs + 1):
    base = f"{a.out}-{a.mode}-{k}"
    sn = subprocess.Popen([sys.executable, os.path.join(os.path.dirname(__file__), "sniff_follow.py"), a.sniffer,
                           a.addr if a.mode == "follow" else "scan:37", "400", base + ".jsonl"], stdout=open(base + ".sniff.txt", "w"), stderr=subprocess.STDOUT)
    time.sleep(6)   # prelude (idle, ping, scan, follow request) before the first reset
    sc.one_run(dut, c6, a.dut)
    time.sleep(2); sn.send_signal(signal.SIGTERM); sn.wait(30)
    t0 = min([x[0] for x in dut.lines + c6.lines] or [0])
    with open(base + ".log", "w") as f:
        f.write("----- C6 central console (verbatim; [+s] = host receive time) -----\n")
        f.writelines("[+%8.3f] %s\n" % (t - t0, l) for t, l in c6.lines)
        f.write("----- DUT console -----\n")
        f.writelines("[+%8.3f] %s\n" % (t - t0, l) for t, l in dut.lines)
    print(base, "c6 lines", len(c6.lines), "dut lines", len(dut.lines), "done" if c6.wait(r"@@ done", 0.1) else "NOT DONE", flush=True)
dut.stop = c6.stop = True
