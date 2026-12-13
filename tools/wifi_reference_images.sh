#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Build the stock Wi-Fi control images tools/conformance_wifi.py judges itself against: unmodified ESP-IDF v5.4.4
# examples on Espressif's own Wi-Fi stack. Needs ESP-IDF activated; no simulator. The ELFs stay out of the repo
# (Espressif blobs); this script records exactly how each one was made. SSID/passphrase match conformance_wifi.py.
# usage: wifi_reference_images.sh OUTDIR esp32c3|esp32s3  ->  OUTDIR/<target>/<name>/<app>.elf
set -euo pipefail
[ $# -eq 2 ] || { echo "usage: wifi_reference_images.sh OUTDIR esp32c3|esp32s3"; exit 2; }
target="$2"
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- activate ESP-IDF first"; exit 2; }
mkdir -p "$1/$target"; out="$(cd "$1/$target" && pwd)"
ex="$IDF_PATH/examples/wifi"
build() {  # name app-dir [extra sdkconfig line...]
    local name="$1" app="$2"; shift 2
    local extra="$out/$name.defaults"; printf '%s\n' "$@" > "$extra"
    local defs="$app/sdkconfig.defaults"; [ -f "$defs" ] || defs=""
    ( cd "$app" && python "$IDF_PATH/tools/idf.py" -B "$out/$name" -DSDKCONFIG="$out/$name.sdkconfig" \
        -DSDKCONFIG_DEFAULTS="${defs:+$defs;}$extra" set-target "$target" >/dev/null \
      && python "$IDF_PATH/tools/idf.py" -B "$out/$name" -DSDKCONFIG="$out/$name.sdkconfig" \
        -DSDKCONFIG_DEFAULTS="${defs:+$defs;}$extra" build >/dev/null )
    echo "$name: $(ls "$out/$name"/*.elf)"
}
build station      "$ex/getting_started/station" 'CONFIG_ESP_WIFI_SSID="openradio"' 'CONFIG_ESP_WIFI_PASSWORD="openradio-pass"'
build station_open "$ex/getting_started/station" 'CONFIG_ESP_WIFI_SSID="openradio"' 'CONFIG_ESP_WIFI_PASSWORD=""' \
    CONFIG_ESP_WIFI_AUTH_OPEN=y
build softap       "$ex/getting_started/softAP"  'CONFIG_ESP_WIFI_SSID="openradio-ap"' 'CONFIG_ESP_WIFI_PASSWORD="openradio-pass"' \
    CONFIG_ESP_WIFI_CHANNEL=1
build scan         "$ex/scan"
git -C "$IDF_PATH" describe --tags --always > "$out/IDF_VERSION"
