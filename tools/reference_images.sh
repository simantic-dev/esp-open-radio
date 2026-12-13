#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Build the stock Espressif reference images tools/ll_brute.py judges itself against: unmodified ESP-IDF examples on
# Espressif's own controller, ESP32-C3. Needs ESP-IDF v5.4.4 activated; no simulator. The ELFs stay out of the repo
# (Espressif controller blob); this script plus docs/reference/README.md record exactly how each one was made.
# With a second argument `c5`: ESP32-C5 images instead (ESP-IDF v6.1.1, the first line where these examples list C5 as
# supported; 5.4.x only builds C5 as a preview target), plus each build's bootloader/bootloader.elf. `c6`: the same
# examples and IDF for the ESP32-C6 (same controller generation and Kconfig names). `s3`: ESP32-S3 images with the C3's
# ESP-IDF v5.4.4 (the S3 control, docs/reference/stock-idf/esp32s3/).
# usage: reference_images.sh OUTDIR [c5|c6|s3]  ->  OUTDIR/<name>/<app>.elf and OUTDIR/<name>.sdkconfig, for every name below
set -euo pipefail
[ $# = 1 ] || [ "${2:-}" = c5 ] || [ "${2:-}" = c6 ] || [ "${2:-}" = s3 ] || { echo "usage: reference_images.sh OUTDIR [c5|c6|s3]"; exit 2; }
target=esp32c3; [ $# = 2 ] && target=esp32$2
[ -n "${IDF_PATH:-}" ] || { echo "IDF_PATH is unset -- activate ESP-IDF first"; exit 2; }
mkdir -p "$1"; out="$(cd "$1" && pwd)"
ex="$IDF_PATH/examples/bluetooth"
build() {  # name app-dir [extra sdkconfig line...]
    local name="$1" app="$2"; shift 2
    local extra="$out/$name.defaults"; printf '%s\n' "$@" > "$extra"
    local defs="$app/sdkconfig.defaults"; [ -f "$app/sdkconfig.defaults.$target" ] && defs="$defs;$app/sdkconfig.defaults.$target"
    ( cd "$app" && python "$IDF_PATH/tools/idf.py" -B "$out/$name" -DSDKCONFIG="$out/$name.sdkconfig" \
        -DSDKCONFIG_DEFAULTS="$defs;$extra" set-target $target >/dev/null \
      && python "$IDF_PATH/tools/idf.py" -B "$out/$name" -DSDKCONFIG="$out/$name.sdkconfig" \
        -DSDKCONFIG_DEFAULTS="$defs;$extra" build >/dev/null )
    echo "$name: $(ls "$out/$name"/*.elf)"
    [ $target = esp32c3 ] || echo "$name bootloader: $out/$name/bootloader/bootloader.elf"
}
if [ $target != esp32c3 ] && [ $target != esp32s3 ]; then
    build bleprph      "$ex/nimble/bleprph"
    build multi_adv    "$ex/nimble/ble_multi_adv"
    build periodic_adv "$ex/nimble/ble_periodic_adv"
    build periodic_sync "$ex/nimble/ble_periodic_sync"  # DUT synchronises to a periodic train (scanner side)
    build blecent      "$ex/nimble/blecent"
    build phy_prph     "$ex/nimble/ble_phy/phy_prph"
    build power_save   "$ex/nimble/power_save"           # light sleep between events: the C5 sleep-clock path
    # C5 controller family: HCI over UART comes from the controller's own HCI UART option, nimble/hci example
    build hci_uart     "$ex/nimble/hci" CONFIG_BT_LE_HCI_UART_FLOWCTRL=n
    git -C "$IDF_PATH" describe --tags --always > "$out/IDF_VERSION"; exit 0
fi
build bleprph      "$ex/nimble/bleprph"           # legacy advertising peripheral, pairing/encryption, DLE+PHY answered by the controller
build multi_adv    "$ex/nimble/ble_multi_adv"     # extended advertising sets (legacy, connectable ext, scannable ext, non-conn ext)
build periodic_adv "$ex/nimble/ble_periodic_adv"  # extended + periodic advertising
build blecent      "$ex/nimble/blecent"           # scanner + initiator: DUT in the central role
build phy_prph     "$ex/nimble/ble_phy/phy_prph"  # 1M/2M/Coded peripheral (ext adv on Coded)
# controller only, H4 over UART1 at the 115200 8N1 no flow control the test bed's HCI host speaks; code unmodified
build hci_uart     "$ex/hci/controller_hci_uart_esp32c3_and_esp32s3" \
    CONFIG_EXAMPLE_HCI_UART_BAUDRATE=115200 CONFIG_EXAMPLE_HCI_UART_FLOW_CTRL_ENABLE=n
git -C "$IDF_PATH" describe --tags --always > "$out/IDF_VERSION"
