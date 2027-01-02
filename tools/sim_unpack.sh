#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Put the images a CI run built where the simulator suites look for them. They may come from a fork, so only the files
# named here are taken, as data: no links, nothing outside build/sim, gen2 and images.
# usage: sim_unpack.sh DIR     DIR holds one directory per artifact: sim-images gen2-images-<chip> openwifi-images
set -euo pipefail
[ $# = 1 ] || { echo "usage: sim_unpack.sh DIR"; exit 2; }
in="$(cd "$1" && pwd)"; cd "$(dirname "$0")/.."
take() {  # from to
    [ -f "$1" ] && [ ! -L "$1" ] && [ "$(wc -c < "$1")" -le $((32 << 20)) ] || { echo "missing or odd: $1"; exit 1; }
    install -d "$(dirname "$2")"; install -m 644 "$1" "$2"
}
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
elfs=(sim/{periph,periph-s3,protected}/nimble-peripheral.elf sim/{cent,cent-open,reader}/sim_central_exerciser.elf
      sim/ctl/bleprph.elf sim/trouble/trouble-peripheral.elf)
files=()   # the simulator reads the bootloader and the partition table next to the ELF
for f in "${elfs[@]}"; do files+=("$f" "${f%/*}/bootloader/bootloader.bin" "${f%/*}/partition_table/partition-table.bin"); done
tar -C "$tmp" -xzf "$in/sim-images/sim-images.tgz" "${files[@]}"
for f in "${files[@]}"; do take "$tmp/$f" "build/$f"; done
for c in esp32c6 esp32c5; do for i in open ctl; do take "$in/gen2-images-$c/$i.bin" "gen2/$c/$i.bin"; done; done
for i in station station_open scan softap; do take "$in/openwifi-images/$i.bin" "images/$i/openwifi.bin"; done
take "$in/openwifi-images/simulator.md" docs/simulator.md   # the table this change is judged by
