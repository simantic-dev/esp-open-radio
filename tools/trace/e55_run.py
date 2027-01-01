# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E55: run the instrumented advertiser variants under the simulator and record BLE register/EM accesses.

Usage: e55_run.py [--rom PATH] [VARIANT ...]
Env: PYRITE_BLEPRPH (simulator esp32c3_bleprph binary), ESP32C3_ROM (or --rom), E55_DIR (default /tmp)."""
import argparse, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
FW = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "experiments", "e55")
T = os.environ.get("E55_DIR", "/tmp")
def _require_sim():
    py = os.environ.get("PYRITE_BLEPRPH")   # path to the simulator esp32c3_bleprph example binary (optional simulator, not needed for the firmware)
    if not py: sys.exit("missing simulator binary: set the PYRITE_BLEPRPH environment variable")
    return py
def _require_rom(rom=None):
    rom = rom or os.environ.get("ESP32C3_ROM")
    if not rom: sys.exit("missing ESP32-C3 ROM path: pass --rom or set the ESP32C3_ROM environment variable")
    return rom
def run(v, env_extra, cap, tag, rom=None):
    py = _require_sim(); rom = _require_rom(rom)
    env = dict(os.environ, PYRITE_BLE_ACCESS="1", PYRITE_UART_TS="1", ESP32C3_ROM=rom,
               ESP32C3_FLASH_IMAGE=f"{FW}/merged-v{v}.bin", **env_extra)
    with open(f"{T}/e55_v{v}_{tag}_out.txt","w") as o, open(f"{T}/e55_v{v}_{tag}_log.txt","w") as e:
        subprocess.run([py, str(cap)], env=env, stdout=o, stderr=e, timeout=900)
def window(v):
    lo=None; hi=0
    for l in open(f"{os.environ.get('E55_DIR', T)}/e55_v{v}_p1_log.txt"):
        m=re.search(r'W 0x(2[0-9A-F]{2}) = 0x([0-9A-F]{8})', l)
        if not m: continue
        reg=int(m.group(1),16); val=int(m.group(2),16)
        if not ((0x204<=reg<=0x2c0) or (0x2e0<=reg<=0x2fc)) or (val&0x3ffff)==0: continue
        ram=((val&0x3ffff)<<2)|0x3fc00000
        lo=ram if lo is None else min(lo,ram); hi=max(hi,ram+1024)
    return lo, hi-lo
def one(v, rom=None):
    run(v, {}, 250_000_000, "p1", rom=rom)
    lo, n = window(v)
    run(v, {"PYRITE_ET_WATCH": f"{lo:x}:{n:x}"}, 800_000_000, "p2", rom=rom)
    log=open(f"{T}/e55_v{v}_p2_log.txt").read()
    return v, lo, n, log.count("[acc]"), log.count("[etw]"), log.count("[ble-tap]")
if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Run E55 instrumented advertiser variants under the simulator.")
    ap.add_argument("--rom", default=os.environ.get("ESP32C3_ROM"), help="path to esp32c3-rom.bin (default: $ESP32C3_ROM)")
    ap.add_argument("variants", nargs="*", type=int, help="variant numbers to run (default: 0..6)")
    args = ap.parse_args()
    _require_sim(); rom = _require_rom(args.rom)
    vs = args.variants or [0,1,2,3,4,5,6]
    with ThreadPoolExecutor(4) as ex:
        for r in ex.map(lambda v: one(v, rom=rom), vs): print("v%d window 0x%08x:0x%x  acc %d  etw %d  taps %d" % r, flush=True)
