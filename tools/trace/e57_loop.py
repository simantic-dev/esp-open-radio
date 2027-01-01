# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E57 loop: record the blob on the simulator -> regenerate the replay table -> build
both E57 arms -> flash one per C3 -> capture -> summarise.
Usage: e57_loop.py [--rom PATH] <the simulator esp32c3_bleprph binary> <C3 port for arm 1> <C3 port for arm 0>
Env: ESP32C3_ROM (or --rom), IDF_PATH (required), IDF_PYTHON (default sys.executable),
     EXTRA_CFLAGS is passed as an ENVIRONMENT variable (not -D)."""
import argparse, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(os.path.dirname(HERE))
ap = argparse.ArgumentParser(description="E57 simulator record -> replay table -> build -> flash -> capture loop.")
ap.add_argument("simbin", help="path to the simulator esp32c3_bleprph binary")
ap.add_argument("p1", help="C3 serial port for arm 1")
ap.add_argument("p0", help="C3 serial port for arm 0")
ap.add_argument("--rom", default=os.environ.get("ESP32C3_ROM"), help="path to esp32c3-rom.bin (default: $ESP32C3_ROM)")
args = ap.parse_args()
IDF = os.environ.get("IDF_PATH")
if not IDF: sys.exit("missing ESP-IDF path: set IDF_PATH (activate ESP-IDF first)")
if not args.rom: sys.exit("missing ESP32-C3 ROM path: pass --rom or set the ESP32C3_ROM environment variable")
PYV = os.environ.get("IDF_PYTHON", sys.executable)
T = os.environ.get("E55_DIR", "/tmp")
simbin, p1, p0 = args.simbin, args.p1, args.p0
env = dict(os.environ, PYRITE_BLE_ACCESS="1", PYRITE_UART_TS="1", ESP32C3_ROM=args.rom,
           ESP32C3_FLASH_IMAGE=f"{ROOT}/experiments/e55/merged-v0.bin")
def rec(tag, extra, cap):
    with open(f"{T}/e55_v0_{tag}_out.txt", "w") as o, open(f"{T}/e55_v0_{tag}_log.txt", "w") as e:
        subprocess.run([simbin, str(cap)], env=dict(env, **extra), stdout=o, stderr=e, timeout=900)
rec("p1", {}, 250_000_000)
sys.path.insert(0, HERE); os.environ["E55_DIR"] = T
from e55_run import window
lo, n = window(0); print(f"EM window 0x{lo:08x}:0x{n:x}")
rec("p2", {"PYRITE_ET_WATCH": f"{lo:x}:{n:x}"}, 800_000_000)
# third pass: every MMIO write outside the core window (baseband, RF, ...), then merge by timestamp
rec("p3", {"PYRITE_ET_WATCH": "60000000:d0000"}, 500_000_000)
lines = []
for tag in ("p2", "p3"):
    for l in open(f"{T}/e55_v0_{tag}_log.txt"):
        m = re.match(r"\[(acc|etw)\] (\d+) ", l)
        if not m or (tag == "p3" and m.group(1) == "acc"): continue
        lines.append((int(m.group(2)), l))
lines.sort(key=lambda x: x[0])
open(f"{T}/e55_v0_merged_log.txt", "w").writelines(l for t, l in lines)
ours = os.environ.get("OURS_MMIO_LOG", f"{T}/mmio_ours_log.txt")   # our firmware's MMIO recording, for the RF allow-list
print(subprocess.run([sys.executable, f"{HERE}/e57_table.py", f"{T}/e55_v0_merged_log.txt", f"{ROOT}/experiments/e57/main/e57_table.h", ours], capture_output=True, text=True).stdout)
def idf(arm, *args):
    e = dict(os.environ, IDF_PATH=IDF, IDF_TARGET="esp32c3", EXTRA_CFLAGS=f"-DE57_ARM={arm}")
    return subprocess.run([PYV, f"{IDF}/tools/idf.py", "-B", f"build-arm{arm}", *args], cwd=f"{ROOT}/experiments/e57", env=e, capture_output=True, text=True)
for arm in (0, 5):
    r = idf(arm, "build"); assert r.returncode == 0, r.stdout[-3000:]
    flags = set(re.findall(r"-DE57_ARM=(\d)", open(f"{ROOT}/experiments/e57/build-arm{arm}/compile_commands.json").read()))
    assert flags == {str(arm)}, flags
print("both arms built, flags verified")
procs = [subprocess.Popen([PYV, f"{IDF}/tools/idf.py", "-B", f"build-arm{a}", "-p", p, "flash"], cwd=f"{ROOT}/experiments/e57", env=dict(os.environ, IDF_PATH=IDF), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) for a, p in ((5, p1), (0, p0))]
for p in procs: assert p.wait() == 0
caps = [subprocess.Popen([PYV, f"{T}/cap.py", p, f"{ROOT}/experiments/e57/e57-arm{a}.txt", "2"]) for a, p in ((5, p1), (0, p0))]
for c in caps: c.wait()
for a in (5, 0):
    print(f"===== ARM {a} =====")
    for l in open(f"{ROOT}/experiments/e57/e57-arm{a}.txt", "rb").read().decode("utf-8", "replace").splitlines():
        if re.search(r"RESULT|ERRORTYPESTAT|entry after|burst:|^\s*\[", l): print(l)
