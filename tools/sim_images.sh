#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Build the images tools/sim_faults.py and tools/conformance.py run. Needs ESP-IDF v5.4.4 activated; no simulator.
# SKIP_EXISTING=1 leaves an image alone when OUTDIR already holds its ELF (CI restores unchanged images from its cache).
# GATT_ONLY=1 builds just the C3 public control, protected variant and reader.
# usage: sim_images.sh OUTDIR  ->  OUTDIR/periph/nimble-peripheral.elf  OUTDIR/cent/sim_central_exerciser.elf
#                                OUTDIR/protected and OUTDIR/reader for tools/gatt_access.py
#                                OUTDIR/periph-s3/nimble-peripheral.elf (the same example for the ESP32-S3: same BLE core)
#                                OUTDIR/cent-open/sim_central_exerciser.elf (the same central on our controller: tools/sim_central_link.py)
#                                OUTDIR/ctl/bleprph.elf (stock IDF bleprph on Espressif's controller: the control of tools/conformance.py)
#                                OUTDIR/trouble/trouble-peripheral.elf (TrouBLE Rust host on blecore; needs cargo + riscv32imc-unknown-none-elf)
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
[ $# = 1 ] || { echo "usage: sim_images.sh OUTDIR"; exit 2; }
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- activate ESP-IDF first"; exit 2; }
mkdir -p "$1"; out="$(cd "$1" && pwd)"
# BLECORE_POLL_US: pauses in our controller's wait loops that make the simulator about twice as fast; not for boards (ctrl.c)
build() {  # app-dir name [target]
    if [ -n "${SKIP_EXISTING:-}" ] && ls "$out/$2"/*.elf >/dev/null 2>&1; then echo "have $2: not rebuilt (SKIP_EXISTING)"; return; fi
    ( cd "$1" \
        && python "$IDF_PATH/tools/idf.py" -B "$out/$2" -DSDKCONFIG="$out/$2.sdkconfig" set-target "${3:-esp32c3}" >/dev/null \
        && python "$IDF_PATH/tools/idf.py" -B "$out/$2" -DSDKCONFIG="$out/$2.sdkconfig" -DCMAKE_C_FLAGS=-DBLECORE_POLL_US=5 build >/dev/null )
}
build "$here/examples/nimble-peripheral" periph
"$here/tools/verify_no_bt_link.sh" "$out"/periph/*.map
EXTRA_CFLAGS=-DOPENBLE_PROTECTED_READ=1 build "$here/examples/nimble-peripheral" protected
"$here/tools/verify_no_bt_link.sh" "$out"/protected/*.map
EXTRA_CFLAGS=-DOPENBLE_PROTECTED_READ=1 build "$here/tools/sim_central_exerciser" reader
if [ "${GATT_ONLY:-}" = 1 ]; then exit 0; fi
build "$here/examples/nimble-peripheral" periph-s3 esp32s3
"$here/tools/verify_no_bt_link.sh" "$out"/periph-s3/*.map
build "$here/tools/sim_central_exerciser" cent
OPENBLE=1 build "$here/tools/sim_central_exerciser" cent-open
"$here/tools/verify_no_bt_link.sh" "$out"/cent-open/*.map
build "$IDF_PATH/examples/bluetooth/nimble/bleprph" ctl
if command -v cargo >/dev/null; then build "$here/examples/trouble-peripheral" trouble; else echo "no cargo: skipping the TrouBLE image"; fi
