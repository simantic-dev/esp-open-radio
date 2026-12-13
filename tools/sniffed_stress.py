#!/usr/bin/env python3
"""Sniffed run of a tools/bench/c6_central bench mode (BENCH_MODE 1 stress, 2 traffic, 3 probes) against a DUT.
usage: sniffed_stress.py --dut-port P --c6-port P --sniffer P --addr AA:BB:.. --secs N --out PREFIX [--dut-reset-every S] [--follow ADDR]
  PREFIX.jsonl  sniff_follow.py capture of the whole run     PREFIX.log  C6 and DUT consoles ([+s] = host receive time)
The C6 must already run the mode (build.sh with BENCH_MODE set). The DUT is reset (RTS pulse) at the start and then every
--dut-reset-every seconds (0 = never); each reset is marked '<<DUT RESET>>' in the DUT log. Judge with tools/sniffed_links.py."""
import argparse, os, signal, subprocess, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import silicon_conformance as sc

ap = argparse.ArgumentParser()
ap.add_argument("--dut-port", required=True); ap.add_argument("--c6-port", required=True); ap.add_argument("--sniffer", required=True)
ap.add_argument("--addr", required=True); ap.add_argument("--secs", type=int, required=True); ap.add_argument("--out", required=True)
ap.add_argument("--dut-reset-every", type=int, default=0)
a = ap.parse_args()
dut, c6 = sc.Port(a.dut_port, "DUT"), sc.Port(a.c6_port, "C6")
sn = subprocess.Popen([sys.executable, os.path.join(os.path.dirname(__file__), "sniff_follow.py"), a.sniffer, a.addr, str(a.secs + 30), a.out + ".jsonl"],
                      stdout=open(a.out + ".sniff.txt", "w"), stderr=subprocess.STDOUT)
time.sleep(6)
dut.mark("<<DUT RESET>>"); sc.reset(dut.s); time.sleep(2); c6.mark("<<C6 RESET>>"); sc.reset(c6.s)   # the C6 starts its mode after the DUT advertises
t_end, t_rst = time.monotonic() + a.secs, time.monotonic()
while time.monotonic() < t_end:
    time.sleep(1)
    if a.dut_reset_every and time.monotonic() - t_rst >= a.dut_reset_every:
        dut.mark("<<DUT RESET>>"); sc.reset(dut.s); t_rst = time.monotonic()
sn.send_signal(signal.SIGTERM); sn.wait(60)
t0 = min([x[0] for x in dut.lines + c6.lines] or [0])
with open(a.out + ".log", "w") as f:
    f.write("----- C6 central console (verbatim; [+s] = host receive time) -----\n")
    f.writelines("[+%8.3f] %s\n" % (t - t0, l) for t, l in c6.lines)
    f.write("----- DUT console -----\n")
    f.writelines("[+%8.3f] %s\n" % (t - t0, l) for t, l in dut.lines)
print(a.out, "c6 lines", len(c6.lines), "dut lines", len(dut.lines))
dut.stop = c6.stop = True
