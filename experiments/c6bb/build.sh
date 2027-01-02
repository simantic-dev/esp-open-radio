#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Use the ESP-IDF v5.4.4 toolchain. No SDK startup or linked libraries.
set -eu
cd "$(dirname "$0")/../.."
out=build/c6bb
mkdir -p "$out"
build() {
    local source="$1" symbol="$2" name="$3" elf="$out/$1-$3.elf"
    riscv32-esp-elf-gcc -march=rv32imac_zicsr -mabi=ilp32 -mno-relax -Os -ffreestanding \
        -fno-builtin -nostdlib -Wall -Wextra -Werror "-D$symbol=0x$name" \
        -Wl,-Ttext=0x40800000,-e,probe,-Map="$out/$source-$name.map" -o "$elf" "experiments/c6bb/$source.c"
    test -z "$(riscv32-esp-elf-nm -u "$elf")"
    shasum -a 256 "$elf"
}
for name in 60c0 20c0 40c0 6040 6080 62c0 64c0 164c0 264c0; do
    build probe CLOCK_CASE "$name"
done
for name in 03 07 0d 0e 0f 1f 27 67 6f 64 e4 e7 102 103 106 107 10e 10f 11f 31e 31f 71f 71e; do
    build channel CHANNEL_CASE "$name"
done
for name in 252000 152000 52000 250000 212000 2d2000 2f2000 232000 270000 72000 172000 272000; do
    build request REQUEST_CASE "$name"
done
for name in 0 1 2 3 4 5 6 7 a b; do
    build window WINDOW_CASE "$name"
done
