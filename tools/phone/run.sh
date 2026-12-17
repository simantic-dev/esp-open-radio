#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# The phone test sheet (docs/test-matrix.md, P1-P6 and P13) against an image running in `sim`, from one of several
# surfaces. No board, no phone, no radio. Every surface runs the same steps and the same board-log rules.
#
#   host   a plain host script (tools/phone/host_sheet.py). Runs anywhere the simulator does.
#   ios    iOS CoreBluetooth in the iOS Simulator (tools/phone/ios_sheet.swift). macOS with Xcode.
#
# In every surface the link layer facing the image is the simulator's scripted central, NOT a phone's. A pass says the
# image serves what that surface's Bluetooth API asks of it; it says nothing about a phone's connection parameters or
# timing, so release gates G4 and G5 still need phones.
#
# ios: ImpossiBLE (github.com/mickeyl/ImpossiBLE, MIT) swaps CoreBluetooth inside a Simulator process for a JSON
# socket (/tmp/impossible.sock, fixed by ImpossiBLE: one run at a time per Mac). peers/ble/impossible_provider.py from
# github.com/simantic-dev/examples serves that socket from the simulator's host-driven central.
#
# usage: tools/phone/run.sh host|ios APP.elf [OUTDIR]     e.g. build/sim/periph/nimble-peripheral.elf (tools/sim_images.sh)
# env:   SIM (default sim), MCU (default ESP32-C3), PHONE_IDLE_S (P6's idle, default 120),
#        IOS_DEVICE (simctl device, default the booted one or "iPhone 17")
set -euo pipefail
case "${1:-}" in host|ios) surface=$1; shift ;; *) sed -n '4,22p' "$0"; exit 2 ;; esac
[ $# -ge 1 ] || { sed -n '4,22p' "$0"; exit 2; }
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
elf="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
out="${2:-$(mktemp -d)}"; mkdir -p "$out"; out="$(cd "$out" && pwd)"
cache="${XDG_CACHE_HOME:-$HOME/.cache}/esp-open-radio-phone"
IMPOSSIBLE_REV=79f7b576cf3c9af511236f427c27326817aaff87   # 3.1.0: the shim and the provider speak this version's messages
PORT=9551

fetch() {  # repo dir [rev]
    [ -d "$2/.git" ] || git clone -q "$1" "$2"
    git -C "$2" fetch -q origin; git -C "$2" checkout -q --detach "${3:-origin/HEAD}"
}
fetch https://github.com/simantic-dev/examples "$cache/examples"
peers="$cache/examples/peers/ble"

if [ $surface = ios ]; then
    [ -S /tmp/impossible.sock ] && { echo "/tmp/impossible.sock exists: quit ImpossiBLE-Mac or the other run first"; exit 2; }
    fetch https://github.com/mickeyl/ImpossiBLE "$cache/ImpossiBLE" $IMPOSSIBLE_REV
    sdk="$(xcrun --sdk iphonesimulator --show-sdk-path)"
    xcrun clang -dynamiclib -fobjc-arc -fmodules -O2 -target arm64-apple-ios14.0-simulator -isysroot "$sdk" \
        -I"$cache/ImpossiBLE/Sources/ImpossiBLE/include" -I"$cache/ImpossiBLE/Sources/ImpossiBLE" "$cache"/ImpossiBLE/Sources/ImpossiBLE/*.m \
        -framework Foundation -framework CoreBluetooth -o "$out/shim.dylib"
    codesign --force --sign - "$out/shim.dylib" 2>/dev/null
    xcrun --sdk iphonesimulator swiftc -O -target arm64-apple-ios17.0-simulator "$here/ios_sheet.swift" -o "$out/ios_sheet"
    dev="${IOS_DEVICE:-$(xcrun simctl list devices booted | sed -n 's/.*(\([0-9A-F-]\{36\}\)) (Booted).*/\1/p' | head -1)}"
    dev="${dev:-iPhone 17}"
    xcrun simctl bootstatus "$dev" -b >/dev/null
fi

printf 'PORT = %s\nexec(compile(open("%s").read(), "host_central.py", "exec"))\n' $PORT "$peers/host_central.py" >"$out/phone.py"
printf 'blepeer: Wireless.ScriptedBlePeer @ sysbus 0x21000000\n    file: "%s"\n' "$out/phone.py" >"$out/dut.board"
cat >"$out/scenario.yaml" <<Y
machines:
  dut:
    mcu: ${MCU:-ESP32-C3}
    elf: $elf
    overlay: $out/dut.board
media:
  - type: ble
    connect: [dut.radio, dut.blepeer]
timeout: 1800
Y
pace=; [ $surface = ios ] && pace=--real-time   # a phone OS runs on wall-clock time
"${SIM:-sim}" run --scenario "$out/scenario.yaml" $pace --ascii --only-messages >"$out/console.txt" 2>&1 &
pids=$!
trap 'kill $pids 2>/dev/null; wait 2>/dev/null; [ $surface != ios ] || rm -f /tmp/impossible.sock' EXIT
if [ $surface = host ]; then
    PYTHONPATH="$peers" python3 -u "$here/host_sheet.py" $PORT | tee "$out/sheet.txt"
else
    PYTHONPATH="$peers" python3 -u "$peers/impossible_provider.py" --port $PORT >"$out/provider.txt" 2>&1 &
    pids="$pids $!"
    for _ in $(seq 100); do [ -S /tmp/impossible.sock ] && break; sleep 0.2; done
    [ -S /tmp/impossible.sock ] || { echo "the provider did not start: $out/provider.txt, $out/console.txt"; exit 1; }
    SIMCTL_CHILD_DYLD_INSERT_LIBRARIES="$out/shim.dylib" SIMCTL_CHILD_PHONE_IDLE_S="${PHONE_IDLE_S:-120}" \
        xcrun simctl spawn "$dev" "$out/ios_sheet" 2>/dev/null | tee "$out/sheet.txt"
fi

rc=0
[ "$(grep -c '^STEP .* PASS' "$out/sheet.txt")" = 7 ] || rc=1
# the board-log half of the sheet's pass rules
grep -q 'gap: connect status 0' "$out/console.txt" || { echo "FAIL log: no 'gap: connect status 0'"; rc=1; }
grep -q 'notify task done' "$out/console.txt" || { echo "FAIL log: no 'notify task done'"; rc=1; }
if grep -E 'Guru Meditation|ASSERT|abort' "$out/console.txt"; then echo "FAIL log: the image crashed"; rc=1; fi
echo "logs: $out"
[ $rc = 0 ] && echo "PHONE SHEET ($surface): PASS" || echo "PHONE SHEET ($surface): FAIL"
exit $rc
