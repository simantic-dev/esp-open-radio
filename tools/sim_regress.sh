#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# The sim gate: our default nimble-peripheral image against the stock ESP32-S3 central (tools/bench-central) on the
# the simulator, as the simulator's fixture repository fixture tests/esp/esp32c3/openble-bench (periph.elf is the image built here,
# central.elf and the expectations are the fixture's own). Then the fault cases of E173 (tools/sim_faults.py): the same
# peripheral against tools/sim_central_exerciser, with the open bugs listed there as known failures.
#
# WHAT THIS IS FOR, AND WHAT IT IS NOT FOR. A regression test on OUR firmware: if a change breaks the staged run
# (reads, connection update, data length, channel map, encryption, throughput, privacy) this catches it with no
# hardware attached. It is NOT evidence about silicon -- every claim in docs/measured-behaviour.md comes from a devkit.
# The fixture does not assert the stages the model cannot do (see its test.yaml); those are silicon-only.
#
# See CONTRIBUTING.md, "The simulator firewall": firmware from this repo may RUN on the simulator; nobody here may READ
# the BLE model's source. A failure here is a regression in our code, or a model gap to report as observed behaviour.
#
#   SF   the simulator's fixture repository checkout        (required)
#   SIM  the `sim` command            (default: `sim` on the PATH; 0.10.11 or newer, `sim update` installs it)
#   IMG  a merged flash image to use instead of building one (e.g. from tools/silicon_kit.sh)
#   IDF_PATH  ESP-IDF v5.4.4, sourced
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SF="${SF:?set SF to a checkout of the simulator fixture repository}"
SIM="${SIM:-sim}"
FIX="$SF/tests/esp/esp32c3/openble-bench"
OUT="$(mktemp -d)"; RUN="$SF/tests/esp/esp32c3/openble-bench-regress"   # a scratch copy next to the fixtures
trap 'rm -rf "$OUT" "$RUN"' EXIT

command -v "$SIM" >/dev/null || { echo "no simulator '$SIM' (install sim and put it on the PATH, or set SIM)"; exit 2; }
SIM="$(command -v "$SIM")"   # run_smoke.py wants a path, not a command name
[ -d "$FIX" ] || { echo "no fixture at $FIX (set SF to a checkout of the simulator's fixture repository)"; exit 2; }

echo "==> host tests"
"$here/tests/host/run.sh"

if [ -z "${IMG:-}" ]; then
    [ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- source the ESP-IDF activate script, or give IMG"; exit 2; }
    echo "==> building the default (non-trace) nimble-peripheral"
    ( cd "$here/examples/nimble-peripheral" \
        && python "$IDF_PATH/tools/idf.py" -B "$OUT/build" -DSDKCONFIG="$OUT/sdkconfig" set-target esp32c3 >/dev/null \
        && python "$IDF_PATH/tools/idf.py" -B "$OUT/build" -DSDKCONFIG="$OUT/sdkconfig" build >/dev/null )
    echo "==> the image must contain no vendor BT controller"
    "$here/tools/verify_no_bt_link.sh" "$OUT"/build/*.map
    ( cd "$OUT/build" && python -m esptool --chip esp32c3 merge_bin -o "$OUT/merged.bin" @flash_args >/dev/null )
    IMG="$OUT/merged.bin"
fi

echo "==> wrapping it for the simulator and running the fixture"
python3 "$SF/scripts/esp_rom_bin.py" "$SF/third-party/esp-rom/esp32c3_rom.elf" "$OUT/esp32c3-rom.bin"
mkdir -p "$RUN" && cp "$FIX"/test.yaml "$FIX"/central.elf "$FIX"/*.board "$RUN"/
python3 "$SF/scripts/esp32c3_build_image.py" --rom "$OUT/esp32c3-rom.bin" --flash "$IMG" -o "$RUN/periph.elf" >/dev/null
( cd "$SF" && python3 scripts/run_smoke.py "$SIM" --engine pyrite "tests/esp/esp32c3/openble-bench-regress" )

[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- the fault cases build their own images"; exit 2; }
echo "==> fault cases"
"$here/tools/sim_images.sh" "$OUT/img"
SIM="$SIM" "$here/tools/sim_faults.py" "$OUT/img/periph/nimble-peripheral.elf" "$OUT/img/cent/sim_central_exerciser.elf"
