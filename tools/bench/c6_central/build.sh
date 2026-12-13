#!/bin/sh
# usage: build.sh <DUT BLE address> [flash port]   (needs ". ~/esp/esp-idf-v5.4.4/export.sh")
set -e
cd "$(dirname "$0")"
export PEER_ADDR="$1"
rm -rf build sdkconfig
idf.py set-target esp32c6 >/dev/null
idf.py build
[ -n "$2" ] && idf.py -p "$2" flash
