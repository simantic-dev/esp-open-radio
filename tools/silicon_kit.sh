#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Build the four images the silicon test plan (docs/silicon-test-plan.md) flashes and write them,
# with the esptool commands, to an output directory. Run it where idf.py works, e.g.
#   docker run --rm -v "$HOME:$HOME" -w "$PWD" espressif/idf:v5.4.4 tools/silicon_kit.sh <outdir> [builddir]
# Images are the real-radio builds (no OPENBLE_SKIP_PHY). Build trees go to <builddir>
# (default <outdir>/build) and are removed afterwards.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
out="$(mkdir -p "${1:?usage: silicon_kit.sh <outdir> [builddir]}" && cd "$1" && pwd)"
bd="${2:-$out/build}"
unset OPENBLE_SKIP_PHY
declare -a APPS=(nimble-peripheral:examples/nimble-peripheral peripheral:examples/peripheral scan:examples/scan selftest:fw/selftest)
: > "$out/FLASH.txt"
{
  echo "# esp-open-radio silicon kit, source $(git -C "$here" rev-parse --short HEAD) ($(git -C "$here" rev-parse --abbrev-ref HEAD))"
  echo "# ESP32-C3 in download mode; replace PORT. Each image is a merged flash image written at 0x0."
  echo "# Run:  PORT=/dev/cu.usbmodemXXXX ; then any line below."
} >> "$out/FLASH.txt"
for a in "${APPS[@]}"; do
    name="${a%%:*}"; dir="$here/${a#*:}"; b="$bd/$name"
    echo "==> $name"
    ( cd "$dir"
      python "$IDF_PATH/tools/idf.py" -B "$b" -DSDKCONFIG="$b.sdkconfig" set-target esp32c3 >/dev/null
      python "$IDF_PATH/tools/idf.py" -B "$b" -DSDKCONFIG="$b.sdkconfig" build >/dev/null )
    "$here/tools/verify_no_bt_link.sh" "$b"/*.map
    ( cd "$b" && python -m esptool --chip esp32c3 merge_bin -o "$out/$name.bin" @flash_args >/dev/null )
    cp "$b"/*.elf "$out/$name.elf"
    echo "python -m esptool --chip esp32c3 -p \$PORT -b 460800 write_flash 0x0 $name.bin" >> "$out/FLASH.txt"
done
( cd "$out" && shasum -a 256 *.bin > SHA256SUMS )
rm -rf "$bd"
echo "kit written to $out"
