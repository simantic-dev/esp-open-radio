#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Build the ESP32-C5 or C6 Bluetooth images that CI runs in the simulator. No simulator needed here.
# The C6 needs ESP-IDF v5.4.4 activated, the C5 v6.1.1 (docs/chips.md).
# usage: gen2_images.sh OUTDIR esp32c5|esp32c6  ->  OUTDIR/<chip>/open.bin  examples/nimble-peripheral on our controller
#                                                   OUTDIR/<chip>/ctl.bin   ESP-IDF's bleprph on Espressif's: the control
# Each is a merged flash image: the simulator boots these chips from flash, not from an ELF.
# For the C5 it also needs the boot ROM: tools/c5_sim_image.py.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
[ $# = 2 ] || { echo "usage: gen2_images.sh OUTDIR esp32c5|esp32c6"; exit 2; }
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- activate ESP-IDF first"; exit 2; }
mkdir -p "$1/$2"; out="$(cd "$1/$2" && pwd)"
# BLECORE_POLL_US: see tools/sim_images.sh
build() {  # name app-dir
    python "$IDF_PATH/tools/idf.py" -C "$2" -B "$out/build-$1" -DSDKCONFIG="$out/$1.sdkconfig" -DIDF_TARGET="$chip" -DCMAKE_C_FLAGS=-DBLECORE_POLL_US=5 build > "$out/$1.log" 2>&1 \
        || { tail -40 "$out/$1.log"; exit 1; }
    ( cd "$out/build-$1" && python -m esptool --chip "$chip" merge_bin --fill-flash-size 2MB -o "$out/$1.bin" @flash_args > /dev/null )
    echo "$1: $out/$1.bin"
}
chip="$2"
build open "$here/examples/nimble-peripheral"
"$here/tools/verify_no_bt_link.sh" "$out"/build-open/nimble-peripheral.map
! grep -q 'libble_app\.a(' "$out"/build-open/nimble-peripheral.map || { echo "Espressif's controller (libble_app) is in our image"; exit 1; }
build ctl "$IDF_PATH/examples/bluetooth/nimble/bleprph"
