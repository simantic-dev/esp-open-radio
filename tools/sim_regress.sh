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
# L3 and L5 are NOT checked, and both for reasons that are model gaps rather
# than firmware faults -- see the KNOWN DIVERGENCES section below.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ws="$(cd "$here/.." && pwd)"

SIM="${SIM:-$ws/simantic-cli/src/Simantic.Cli/bin/Release/net10.0/sim}"
ROM="${ROM:-$HOME/.sim_cache/roms/esp32c3-rom.bin}"
REPL="$here/sim/esp32c3-openble.repl"
APP="$here/fw/selftest"
OUT="${OUT:-$(mktemp -d)}"

[ -x "$SIM" ]  || { echo "no simulator at $SIM (build simantic-cli, or set SIM)"; exit 2; }
[ -f "$ROM" ]  || { echo "no C3 mask ROM at $ROM (set ROM)"; exit 2; }

# idf.py is a SHELL FUNCTION from the IDF activate script, so it does not exist
# inside a script even when the calling shell has it. Invoke the real thing.
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- source the ESP-IDF activate script first"; exit 2; }
idf() { python "$IDF_PATH/tools/idf.py" "$@"; }

# The simulator has no analog radio model, so the PHY stage must be compiled out
# or the run wedges instead of failing. This is the only build difference.
export OPENBLE_SKIP_PHY=1

echo "==> building $APP (OPENBLE_SKIP_PHY=1)"
( cd "$APP" && idf build >/dev/null )

echo "==> the image must contain no vendor BT controller"
"$here/tools/verify_no_bt_link.sh" "$APP/build/selftest.elf"

echo "==> packing a bootable image"
( cd "$APP" && idf merge-bin -o "$OUT/merged.bin" >/dev/null )
python3 "$ws/mcu-lib/scripts/esp32c3_build_image.py" \
        --rom "$ROM" --flash "$OUT/merged.bin" --out "$OUT/boot.elf" >/dev/null

echo "==> running under the simulator"
"$SIM" --repl "$REPL" --elf "$OUT/boot.elf" \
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
# KNOWN DIVERGENCES -- model bugs, recorded rather than worked around.
#
# Per the firewall, when a measurement and the model disagree the MEASUREMENT
# wins and the model has the bug. Both of these were found the first time this
# script ran, which is the entire point of having it.
#
#   1. VERSION reads 0x09001b00 BEFORE bring-up. On silicon it reads
#      0x00000000 until the BT power domain is powered and de-isolated -- that
#      gating is the whole of L0 and the model is not enforcing it. A firmware
#      that forgot to power the domain would pass here and fail on the bench.
#
#   2. The BASETIMECNT capture handshake never self-clears, so
#      blecore_time_now() spins to its bound and L3 cannot run. On silicon the
#      bit clears well inside the bound. This is why L3 is not checked above.
#
# Neither is a reason to change the firmware. Fixing them belongs in the model,
# and until then this script deliberately checks less than it could.
# ---------------------------------------------------------------------------
