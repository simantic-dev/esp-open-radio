#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# The only gate: build the controller image and boot it in the simulator.
# Regression check on our own code, not evidence about silicon (CONTRIBUTING.md).
# Needs: ESP-IDF activated (IDF_PATH), the `sim` simulator on PATH (or SIM=...).
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP="${APP:-$here/examples/nimble-peripheral}"
SIM="${SIM:-sim}"
OUT="${OUT:-$(mktemp -d)}"
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH unset: activate ESP-IDF first"; exit 2; }
command -v "$SIM" >/dev/null || { echo "no simulator '$SIM'"; exit 2; }

echo "==> build $APP"
( cd "$APP" && python "$IDF_PATH/tools/idf.py" set-target esp32c3 >/dev/null && python "$IDF_PATH/tools/idf.py" build >/dev/null )
map="$(ls "$APP"/build/*.map | head -1)"; elf="${map%.map}.elf"

echo "==> no vendor BT controller in the image"
"$here/tools/verify_no_bt_link.sh" "$map"

echo "==> controller defaults are in the image (KEEP_PARITY, DROP_BADRX_LEN)"
flags_ok() { python3 - "$1/build/compile_commands.json" <<'PY'
import json, sys
c = [e for e in json.load(open(sys.argv[1])) if e["file"].endswith("blecore/conn.c")][0]["command"]
sys.exit(0 if "BLECORE_KEEP_PARITY=1" in c and "BLECORE_DROP_BADRX_LEN=1" in c else 1)
PY
}
flags_ok "$APP" || { echo "FAIL: $APP was built without the controller defaults"; exit 1; }

echo "==> build examples/blehr (stock Espressif example on the open controller)"
BH="$here/examples/blehr"
( cd "$BH" && python "$IDF_PATH/tools/idf.py" set-target esp32c3 >/dev/null && python "$IDF_PATH/tools/idf.py" build >/dev/null )
"$here/tools/verify_no_bt_link.sh" "$(ls "$BH"/build/*.map | head -1)"
flags_ok "$BH" || { echo "FAIL: blehr was built without the controller defaults"; exit 1; }

echo "==> boot in the simulator"
"$SIM" ESP32-C3 run --elf "$elf" --timeout "${TIMEOUT:-20}" --ascii --only-messages \
       --output "$OUT/console.txt" >/dev/null 2>&1 || true
# main.c prints "adv_start <rc>" after the host syncs and calls ble_gap_adv_start
if grep -aq '^adv_start 0' "$OUT/console.txt"; then
    echo "OK: host synced and advertising on the open controller ($OUT/console.txt)"
else
    echo "FAIL: no 'adv_start 0'. console tail:"; tail -25 "$OUT/console.txt"; exit 1
fi
