#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Our central on the simulator: two simulated ESP32-C3. `cent` runs OUR experiments/einit (scan, then initiate, then the master of
# components/blecore/master.c); `periph` runs Espressif's stock NimBLE bleprph on the vendor controller (the simulator's fixture repository image
# ble-pair-sc/bleprph-sc-sim.elf, advertising "nimble-bleprph" connectably, BT address 02:b2:00:00:00:12). One run, recorded, then judged
# from the recorded frames only (tools/sim_frames_to_capture.py, tools/spec_check.py) and the two consoles.
#
# WHAT THIS IS FOR, AND WHAT IT IS NOT FOR. A regression run of OUR code against a model. It is NOT evidence about silicon: every claim in
# docs/measured-behaviour.md comes from a devkit, and E167 lists where the model differs from what the devkit did. As of E167 the run stops
# at the first master event (the model gives the master no usable transmit window), so this script reports what happens; it does not assert a
# pass. See CONTRIBUTING.md, "The simulator firewall": run firmware here, do not read the BLE model's source.
#
#   SF      the simulator's fixture repository checkout          (required)
#   SIM     the `sim` command              (default: `sim` on the PATH; 0.10.11 or newer, `sim update` installs it; E167 used 0.10.8, build 64f89c38)
#   IDF_PATH  ESP-IDF v5.4.4, sourced, unless CENT_ELF is given
#   CENT_ELF  a prebuilt simulator image of experiments/einit (reused across runs, e.g. in a sweep)
#   PERIPH_ELF  the stock peripheral image (default: $SF/tests/esp/esp32c3/ble-pair-sc/bleprph-sc-sim.elf)
#   LOSS    per-frame loss probability on the BLE medium, 0..1, an `impairment: rules: kind: loss` (default 0)   SEED  scenario seed (default 1)
#   TIMEOUT virtual seconds (default 40)     OUT  keep the recording and logs here (default: a temp dir, removed at exit)
# Prints one RESULT line.  Usage: tools/sim_central.sh
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SF="${SF:?set SF to a checkout of the simulator fixture repository}"
SIM="${SIM:-sim}"
PERIPH_ELF="${PERIPH_ELF:-$SF/tests/esp/esp32c3/ble-pair-sc/bleprph-sc-sim.elf}"
LOSS="${LOSS:-0}"; SEED="${SEED:-1}"; TIMEOUT="${TIMEOUT:-40}"
if [ -n "${OUT:-}" ]; then mkdir -p "$OUT"; else OUT="$(mktemp -d)"; trap 'rm -rf "${OUT:?}"' EXIT; fi

command -v "$SIM" >/dev/null || { echo "no simulator '$SIM' (install sim and put it on the PATH, or set SIM)"; exit 2; }
SIM="$(command -v "$SIM")"   # run_smoke.py wants a path, not a command name
[ -f "$PERIPH_ELF" ] || { echo "no stock peripheral image at $PERIPH_ELF (set SF or PERIPH_ELF)"; exit 2; }

if [ -z "${CENT_ELF:-}" ]; then
    [ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- source the ESP-IDF activate script, or give CENT_ELF"; exit 2; }
    ( cd "$here/experiments/einit" \
        && python "$IDF_PATH/tools/idf.py" -B "$OUT/build" -DSDKCONFIG="$OUT/sdkconfig" -DSDKCONFIG_DEFAULTS=sdkconfig.defaults \
             '-DCMAKE_C_FLAGS=-DTARGET=\"nimble-bleprph\"' set-target esp32c3 >/dev/null \
        && python "$IDF_PATH/tools/idf.py" -B "$OUT/build" -DSDKCONFIG="$OUT/sdkconfig" build >/dev/null )
    ( cd "$OUT/build" && python -m esptool --chip esp32c3 merge_bin -o "$OUT/einit.bin" @flash_args >/dev/null )
    python3 "$SF/scripts/esp_rom_bin.py" "$SF/third-party/esp-rom/esp32c3_rom.elf" "$OUT/rom.bin" >/dev/null
    python3 "$SF/scripts/esp32c3_build_image.py" --rom "$OUT/rom.bin" --flash "$OUT/einit.bin" -o "$OUT/einit.elf" >/dev/null
    CENT_ELF="$OUT/einit.elf"
fi

printf '// distinct factory MACs\nefuse:\n    MacAddress: "02:b2:00:00:00:10"\n' > "$OUT/periph.board"
printf '// distinct factory MACs\nefuse:\n    MacAddress: "02:b2:00:00:00:30"\n' > "$OUT/cent.board"
IMP=""
[ "$LOSS" != "0" ] && IMP=$'    impairment:\n      rules:\n        - kind: loss\n          probability: '"$LOSS"$'\n'
cat > "$OUT/scenario.yaml" <<YAML
machines:
  periph: {mcu: ESP32-C3, elf: $PERIPH_ELF, overlay: $OUT/periph.board}
  cent:   {mcu: ESP32-C3, elf: $CENT_ELF, overlay: $OUT/cent.board}
media:
  - type: ble
    connect: [periph.radio, cent.radio]
${IMP}seed: $SEED
YAML

rm -rf "${OUT:?}/rec"
set +e
"$SIM" run --scenario "$OUT/scenario.yaml" --ascii --only-messages --timeout "$TIMEOUT" --record "$OUT/rec" --output "$OUT/uart.txt" >"$OUT/sim.log" 2>&1
rc=$?
set -e
sed 's/\x1b\[[0-9;]*m//g' "$OUT/uart.txt" | awk '!s[$0]++' > "$OUT/console.txt"

python3 "$here/tools/sim_frames_to_capture.py" "$OUT/rec/frame.jsonl" "$OUT/capture.jsonl" cent >/dev/null 2>&1 || true
python3 - "$OUT" "$rc" "$LOSS" "$SEED" "$here" <<'PY'
import json, sys, re, subprocess, os
out, rc, loss, seed, here = sys.argv[1:6]
fr = [json.loads(l) for l in open(out + "/rec/frame.jsonl")]
ble = [f for f in fr if f.get("protocol") == "ble"]
sent = [f for f in ble if f.get("direction") != "dropped"]
cent = [f for f in sent if f["machine"] == "cent"]
ci = [f for f in cent if f.get("pdu") == "CONNECT_IND"]
data = [f for f in sent if f.get("pdu") == "DATA" or (f.get("channel", 99) < 37)]
dropped = sum(1 for f in ble if f.get("direction") == "dropped")
con = open(out + "/console.txt", errors="replace").read()
def has(s): return int(s in con)
wo = ""
if ci:
    d = bytes.fromhex(ci[0]["data"]); wo = int.from_bytes(d[26:28], "little") if len(d) >= 28 else ""
m = re.search(r"\[cent\] MASTER events (\d+) with rx (\d+)", con)
sc = subprocess.run([sys.executable, here + "/tools/spec_check.py", out + "/capture.jsonl"], capture_output=True, text=True).stdout.strip().splitlines()[-1:] if os.path.exists(out + "/capture.jsonl") else []
print("RESULT sim_rc=%s loss=%s seed=%s connect_ind=%d on_air_winoffset=%s data_frames=%d dropped=%d phyA_target=%d "
      "periph_reattempt_0x3e=%d master_started=%d master_events=%s guru=%d spec_check=%s" % (
      rc, loss, seed, len(ci), wo, len(data), dropped, has("] target 02:b2:00:00:00:12"), has("Reattempt advertising; reason: 0x3e"),
      0 if "start FAILED" in con or "EINIT no CONNECT_IND" in con else int(bool(m)), m.group(1) + "/rx" + m.group(2) if m else "-",
      has("Guru Meditation"), sc[0].strip() if sc else "n/a"))
PY
