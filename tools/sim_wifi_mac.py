#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Does the simulator's Wi-Fi MAC register block behave like the chip's? Runs fw/poke built with -DPOKE_AUTO=1 (it surveys the
block by itself at boot) on `sim` and compares the console with the silicon captures in docs/reference.

A check of a model against measurements, NOT evidence about silicon (CONTRIBUTING.md). Only the simulator's console is used.

usage: sim_wifi_mac.py SIM CHIP IMAGE [OUTDIR]     CHIP: esp32c3 esp32s3 esp32c6 esp32c5 esp32s31
  IMAGE  fw/poke for that chip, in the form `sim` loads for it (app ELF with its bootloader beside it, or a ROM-wrapped image)
Two comparisons, one line each, then the offsets that differ:
  MASKS   writable bits of each of the 1024 words (silicon: phy_poke.py masks from the host). Running timer words are left out.
  FOLLOW  every word zeroed, then each written all ones alone: which other words change, and to what (silicon: fw_poke.py follow)
Exit 0 if MASKS is identical. FOLLOW is a score only: the silicon side is one capture, taken with another procedure (no mask
pass first), and holds counts and bits that set by themselves beside the effects of the write. It needs the on-chip survey run
twice per board before it can be a pass condition. The C3 is compared with the S3's table: its block was not measured.
The S31 has MASKS only: its silicon follow capture (E191) used another procedure. `sim` needs ESP32S31_ROM set for it."""
import pathlib, re, subprocess, sys, tempfile

REF = pathlib.Path(__file__).resolve().parent.parent / "docs/reference"
CHIPS = {   # simulator model, silicon masks, silicon follow, running timer words (left out of FOLLOW)
    "esp32c3": ("ESP32-C3", "e204-s3-wifi-mac-masks.txt", "e206-s3-fw-wifi-mac-follow.txt", (0xd4c,)),
    "esp32s3": ("ESP32-S3", "e204-s3-wifi-mac-masks.txt", "e206-s3-fw-wifi-mac-follow.txt", (0xd4c,)),
    "esp32c6": ("ESP32-C6", "e203-c6-wifi-mac-masks.txt", "e206-c6-fw-wifi-mac-follow.txt", (0xe20,)),
    "esp32c5": ("ESP32-C5", "e202-c5-wifi-mac-masks.txt", "e206-c5-fw-wifi-mac-follow.txt", (0xe28,)),
    "esp32s31": ("esp32s31", "e189-s31-wifi-mac.txt", None, ()),
}

def effects(text, tag, timer):
    """{written offset: {changed offset: value after}} from `<tag> +0xNNN <- ffffffff: +0xNNN before->after; ...` lines."""
    out = {}
    for m in re.finditer(tag + r" \+(0x[0-9a-f]+) <- ffffffff: ?(.*)", text):
        d = {int(k, 16): v for k, v in re.findall(r"\+(0x[0-9a-f]+) [0-9a-f]{8}->([0-9a-f]{8})", m.group(2))}
        d = {k: v for k, v in d.items() if k not in timer}
        if d: out[int(m.group(1), 16)] = d
    return out

if __name__ == "__main__":
    if len(sys.argv) < 4: sys.exit(__doc__)
    sim, chip, image = sys.argv[1:4]; mcu, fmask, ffollow, timer = CHIPS[chip]
    out = pathlib.Path(sys.argv[4] if len(sys.argv) > 4 else tempfile.mkdtemp()); out.mkdir(parents=True, exist_ok=True)
    con = out / f"{chip}.console.txt"
    subprocess.run([sim, mcu, "run", "--elf", image, "--timeout", "60", "--ascii", "--output", str(con)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    text = con.read_text(errors="replace") if con.exists() else ""
    if "K done" not in text: sys.exit(f"{chip}: the survey did not finish; console in {con}")
    sim_m = {int(a, 16): int(b, 16) for a, b in re.findall(r"K \+(0x[0-9a-f]+) writable ([0-9a-f]{8})", text)}
    ref = (REF / fmask).read_text()
    sil_m = {int(a, 16): int(b, 16) for a, b in re.findall(r"^\+(0x[0-9a-f]+) writable ([0-9a-f]{8})", ref, re.M)}
    sil_m.update({int(a, 16) & 0xfff: int(b, 16) for a, b in re.findall(r"^MASK ([0-9a-f]{8}) .* writable ([0-9a-f]{8})", ref, re.M) if int(b, 16)})   # the S31 capture's form
    timer += tuple(int(a, 16) for a in re.findall(r"^LIVE \+(0x[0-9a-f]+)", ref, re.M))
    bad_m = sorted(o for o in set(sim_m) | set(sil_m) if o not in timer and sim_m.get(o, 0) != sil_m.get(o, 0))
    print(f"{chip} MASKS  silicon {len(sil_m)} writable words, sim {len(sim_m)}; words that differ: {len(bad_m)} of 1024")
    for o in bad_m[:12]: print(f"    +{o:#05x} silicon {sil_m.get(o, 0):08x} sim {sim_m.get(o, 0):08x}")
    sim_f, sil_f = (effects(text, "F", timer), effects((REF / ffollow).read_text(), "WRITE", timer)) if ffollow else ({}, {})
    bad_f = sorted(o for o in set(sim_f) | set(sil_f) if sim_f.get(o) != sil_f.get(o))
    print(f"{chip} FOLLOW silicon {len(sil_f)} writes with an effect, sim {len(sim_f)}; writes that differ: {len(bad_f)} (score only)" if ffollow else f"{chip} FOLLOW not compared")
    fmt = lambda d: "; ".join(f"+{k:#05x}={v}" for k, v in sorted(d.items())) if d else "nothing"
    for o in bad_f[:12]: print(f"    +{o:#05x} silicon: {fmt(sil_f.get(o))} | sim: {fmt(sim_f.get(o))}")
    print(f"{chip} {'PASS' if not bad_m else 'FAIL'}   console: {con}")
    sys.exit(1 if bad_m else 0)
