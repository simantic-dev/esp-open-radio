#!/usr/bin/env bash
# Run fw/selftest under the simulator and check the layers that are modelled.
#
# WHAT THIS IS FOR, AND WHAT IT IS NOT FOR. This is a regression test on OUR
# firmware: if a refactor breaks bring-up or the Exchange Memory layer, this
# catches it with no hardware attached. It is NOT evidence about silicon. The
# simulator is downstream of somebody's understanding of the hardware, so
# passing here means our code did not change behaviour -- nothing more. Every
# claim in docs/measured-behaviour.md must come from a devkit.
#
# See CONTRIBUTING.md, "The simulator firewall": firmware from this repo may RUN
# on the simulator; nobody here may READ the BLE model's source, because its own
# header records that its register decode came from disassembling libbtdm_app.a.
#
# Layers checked: L0 (core out of reset) and L1 (EM allocated and mapped).
# L3 and L5 also print PASS under the simulator but are not gated here; L4 (the
# scheduler) is not exercised. See the KNOWN DIVERGENCES section below.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

SIM="${SIM:-sim}"   # the simulator; replaces the retired Renode simantic-cli
APP="$here/fw/selftest"
OUT="${OUT:-$(mktemp -d)}"

command -v "$SIM" >/dev/null 2>&1 || { echo "no simulator '$SIM' (install the simulator, or set SIM)"; exit 2; }

# idf.py is a SHELL FUNCTION from the IDF activate script, so it does not exist
# inside a script even when the calling shell has it. Invoke the real thing.
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- source the ESP-IDF activate script first"; exit 2; }
idf() { python "$IDF_PATH/tools/idf.py" "$@"; }

# the simulator lets the PHY stage (L5) run, so no OPENBLE_SKIP_PHY build is needed.
echo "==> building $APP"
( cd "$APP" && idf build >/dev/null )

echo "==> the image must contain no vendor BT controller"
"$here/tools/verify_no_bt_link.sh" "$APP/build/selftest.map"

echo "==> running under the simulator"
"$SIM" ESP32-C3 run --elf "$APP/build/selftest.elf" \
       --timeout "${TIMEOUT:-20}" --ascii --only-messages \
       --output "$OUT/console.txt" >/dev/null 2>&1 || true

fail=0
for layer in L0 L1; do
    if grep -aq "\[$layer\].*PASS" "$OUT/console.txt"; then
        echo "    $layer PASS"
    else
        echo "    $layer FAIL"
        fail=1
    fi
done

if [ "$fail" -ne 0 ]; then
    echo
    echo "console tail:"
    tail -25 "$OUT/console.txt" || true
    echo
    echo "REGRESSION: a layer that used to run under the simulator no longer does."
    exit 1
fi

echo "OK: L0 and L1 run under the simulator"
echo "    console: $OUT/console.txt"

# ---------------------------------------------------------------------------
# KNOWN DIVERGENCES -- simulator vs. firmware, recorded rather than worked around.
#
# Per the firewall, when a measurement and the model disagree the MEASUREMENT
# wins and the model has the bug. The simulator model's source has NOT been read.
#
#   1. VERSION reads 0x00000000 before bring-up and 0x09001b00 after clocks,
#      matching the bench, so the old simantic-cli divergence (version readable
#      before the BT domain is powered) does not reproduce under the simulator.
#
#   2. L3 and L5 print PASS under the simulator (old lane: L3 spun, L5 was compiled
#      out). They are not gated yet: the simulator's timing is virtual, so the L3
#      +-2% tolerance says nothing about silicon.
#
#   3. examples/scan under the simulator: the core never reports RX (rx-irq 0,
#      reports 0, intraw stuck at 0x801); examples/peripheral gets one
#      advertising event with status 0x1a and stops. No peer exists to be
#      scanned or to scan us, so this is not asserted either way.
#
# None of these is a reason to change the firmware.
# ---------------------------------------------------------------------------
