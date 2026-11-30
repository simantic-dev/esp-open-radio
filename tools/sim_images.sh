#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Build the images tools/sim_faults.py and tools/conformance.py run. Needs ESP-IDF v5.4.4 activated; no simulator.
# usage: sim_images.sh OUTDIR  ->  OUTDIR/periph/nimble-peripheral.elf  OUTDIR/cent/sim_central_exerciser.elf
#                                OUTDIR/ctl/bleprph.elf (stock IDF bleprph on Espressif's controller: the control of tools/conformance.py)
#                                OUTDIR/trouble/trouble-peripheral.elf (TrouBLE Rust host on blecore; needs cargo + riscv32imc-unknown-none-elf)
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
[ $# = 1 ] || { echo "usage: sim_images.sh OUTDIR"; exit 2; }
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- activate ESP-IDF first"; exit 2; }
mkdir -p "$1"; out="$(cd "$1" && pwd)"
build() {  # app-dir name
    ( cd "$1" \
        && python "$IDF_PATH/tools/idf.py" -B "$out/$2" -DSDKCONFIG="$out/$2.sdkconfig" set-target esp32c3 >/dev/null \
        && python "$IDF_PATH/tools/idf.py" -B "$out/$2" -DSDKCONFIG="$out/$2.sdkconfig" build >/dev/null )
}
build "$here/examples/nimble-peripheral" periph
"$here/tools/verify_no_bt_link.sh" "$out"/periph/*.map
build "$here/tools/sim_central_exerciser" cent
build "$IDF_PATH/examples/bluetooth/nimble/bleprph" ctl
build "$here/examples/trouble-peripheral" trouble
