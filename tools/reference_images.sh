#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Build the stock Espressif reference images tools/ll_brute.py judges itself against: unmodified ESP-IDF examples on
# Espressif's own controller, ESP32-C3 (or TARGET, e.g. esp32s3). Needs ESP-IDF v5.4.4 activated; no simulator. The ELFs stay out of the repo
# (Espressif controller blob); this script plus docs/reference/README.md record exactly how each one was made.
# usage: reference_images.sh OUTDIR [TARGET]  ->  OUTDIR/<name>/<app>.elf and OUTDIR/<name>.sdkconfig, for every name below
set -euo pipefail
[ $# -ge 1 ] && [ $# -le 2 ] || { echo "usage: reference_images.sh OUTDIR [esp32c3|esp32s3]"; exit 2; }
target="${2:-esp32c3}"
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- activate ESP-IDF first"; exit 2; }
mkdir -p "$1"; out="$(cd "$1" && pwd)"
ex="$IDF_PATH/examples/bluetooth"
build() {  # name app-dir [extra sdkconfig line...]
    local name="$1" app="$2"; shift 2
    local extra="$out/$name.defaults"; printf '%s\n' "$@" > "$extra"
    local defs="$app/sdkconfig.defaults"; [ -f "$app/sdkconfig.defaults.$target" ] && defs="$defs;$app/sdkconfig.defaults.$target"
    ( cd "$app" && python "$IDF_PATH/tools/idf.py" -B "$out/$name" -DSDKCONFIG="$out/$name.sdkconfig" \
        -DSDKCONFIG_DEFAULTS="$defs;$extra" set-target "$target" >/dev/null \
      && python "$IDF_PATH/tools/idf.py" -B "$out/$name" -DSDKCONFIG="$out/$name.sdkconfig" \
        -DSDKCONFIG_DEFAULTS="$defs;$extra" build >/dev/null )
    echo "$name: $(ls "$out/$name"/*.elf)"
}
build bleprph      "$ex/nimble/bleprph"           # legacy advertising peripheral, pairing/encryption, DLE+PHY answered by the controller
build multi_adv    "$ex/nimble/ble_multi_adv"     # extended advertising sets (legacy, connectable ext, scannable ext, non-conn ext)
build periodic_adv "$ex/nimble/ble_periodic_adv"  # extended + periodic advertising
build blecent      "$ex/nimble/blecent"           # scanner + initiator: DUT in the central role
build phy_prph     "$ex/nimble/ble_phy/phy_prph"  # 1M/2M/Coded peripheral (ext adv on Coded)
# controller only, H4 over UART1 at the 115200 8N1 no flow control the test bed's HCI host speaks; code unmodified
build hci_uart     "$ex/hci/controller_hci_uart_esp32c3_and_esp32s3" \
    CONFIG_EXAMPLE_HCI_UART_BAUDRATE=115200 CONFIG_EXAMPLE_HCI_UART_FLOW_CTRL_ENABLE=n
git -C "$IDF_PATH" describe --tags --always > "$out/IDF_VERSION"
