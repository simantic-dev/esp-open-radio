#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Pre-flight for the hardware lane: builds this app and boots it under `sim`
# to confirm it reaches app_main and completes the probe list, so a broken
# build is never the reason a flash cycle on real hardware was wasted.
#
# This only proves the image boots and runs under the emulator — it says
# nothing about what any probed address means on real silicon (see
# CONTRIBUTING.md / the project's clean-room rule). It is an execution-
# substrate check, not an oracle for register behaviour.
#
# Usage: tools/sim_smoke_test.sh
set -euo pipefail

cd "$(dirname "$0")/.."

# The activation script's `idf.py` is a shell function, not a PATH entry, so
# it isn't visible to this script's own process even after sourcing it in an
# interactive shell. Fall back to invoking it via $IDF_PATH, which *is* an
# exported env var once activated.
if command -v idf.py >/dev/null 2>&1; then
    IDF_PY=(idf.py)
elif [ -n "${IDF_PATH:-}" ] && [ -f "$IDF_PATH/tools/idf.py" ]; then
    IDF_PY=(python "$IDF_PATH/tools/idf.py")
else
    echo "idf.py not available — activate ESP-IDF first, e.g.:" >&2
    echo "  . ~/.espressif/tools/activate_idf_v5.4.4.sh" >&2
    exit 1
fi

if ! command -v sim >/dev/null 2>&1; then
    echo "sim not on PATH" >&2
    exit 1
fi

echo "==> idf.py build"
"${IDF_PY[@]}" build

echo "==> verifying no vendor BT/BLE code linked in"
tools/verify_no_bt_link.sh build/openble.map

echo "==> idf.py merge-bin"
"${IDF_PY[@]}" merge-bin -o merged.bin

OUT="$(mktemp)"
trap 'rm -f "$OUT"' EXIT

echo "==> sim --mcu ESP32-C3 --flash build/merged.bin"
sim --mcu ESP32-C3 --flash build/merged.bin --timeout 15 --ascii --only-messages --output "$OUT"

if ! grep -q "openble: app_main" "$OUT"; then
    echo "FAIL: app_main was not reached under sim" >&2
    cat "$OUT" >&2
    exit 1
fi

if ! grep -q "^PROBE_DONE" "$OUT"; then
    echo "FAIL: regprobe_run() did not finish (PROBE_DONE line missing)" >&2
    cat "$OUT" >&2
    exit 1
fi

echo "OK: app_main reached, probe list completed"
grep -E "^PROBE" "$OUT"
