#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Reset boards, then log their consoles and a Pico 2 W Wi-Fi sniffer side by side, host-timestamped.

usage: air_cap.py OUTDIR SECONDS [--sniffer PORT CHANNEL] NAME=PORT ...
Writes OUTDIR/NAME.log per board and OUTDIR/sniffer.log ("F <ch> <rssi> <len> <hex>" lines, see the sniffer README).
"""
import pathlib, sys, threading, time

a = sys.argv[1:]
if a and a[0] in ("-h", "--help"):
    print(__doc__.strip())
    sys.exit(0)
if len(a) < 2:
    sys.exit("usage: air_cap.py OUTDIR SECONDS [--sniffer PORT CHANNEL] NAME=PORT ...")
import serial
out, dur = pathlib.Path(a[0]), float(a[1]); a = a[2:]
out.mkdir(parents=True, exist_ok=True)
sn = None
if a and a[0] == "--sniffer":
    sn, ch, a = a[1], int(a[2]), a[3:]
t0, stop = time.monotonic(), False


def pump(name, s):
    with open(out / f"{name}.log", "w") as f:
        while not stop:
            l = s.readline()
            if l:
                f.write(f"{time.monotonic() - t0:9.3f} {l.decode(errors='replace').rstrip()}\n")


th = []
if sn:
    s = serial.Serial(sn, 115200, timeout=0.2)
    s.write(b"C %d\n" % ch)
    th.append(threading.Thread(target=pump, args=("sniffer", s)))
for nv in a:
    n, p = nv.split("=")
    s = serial.Serial(p, 115200, timeout=0.2)
    s.dtr, s.rts = False, True; time.sleep(0.1); s.rts = False  # reset pulse (UART bridge and USB serial/JTAG)
    th.append(threading.Thread(target=pump, args=(n, s)))
for t in th: t.start()
time.sleep(dur); stop = True
for t in th: t.join()
