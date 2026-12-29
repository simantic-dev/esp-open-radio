#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Build our own Wi-Fi station (fw/openwifi, ESP32-C6) as the images tools/conformance_wifi.py --chip esp32c6 runs.
# Needs ESP-IDF v5.4.4 activated; no simulator. Network name, password and channel match conformance_wifi.py.
# The simulator boots the C6 from a merged flash image, not from the app ELF, so each folder gets a merged.bin.
# usage: openwifi_images.sh OUTDIR  ->  OUTDIR/station/merged.bin (WPA2)  OUTDIR/station_open/merged.bin
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
[ $# = 1 ] || { echo "usage: openwifi_images.sh OUTDIR"; exit 2; }
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- activate ESP-IDF first"; exit 2; }
mkdir -p "$1"; out="$(cd "$1" && pwd)"
build() {  # name [extra idf.py argument...]
    local name="$1"; shift
    ( cd "$here/fw/openwifi" && python "$IDF_PATH/tools/idf.py" -B "$out/$name" -DSDKCONFIG="$out/$name.sdkconfig" \
        -DIDF_TARGET=esp32c6 -DOPENWIFI_SIM=1 -DOPENWIFI_CHANNEL=1 "$@" build >/dev/null )
    ( cd "$out/$name" && python -m esptool --chip esp32c6 merge_bin -o merged.bin @flash_args >/dev/null )
    echo "$name: $out/$name/merged.bin"
}
build station '-DOPENWIFI_PASSWORD="openradio-pass"'
build station_open
