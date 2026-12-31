#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# The phone test sheet (docs/test-matrix.md, P1-P6 and P13) against an image running in `sim`, from one of several
# surfaces. No board, no phone, no radio. Every surface runs the same steps and the same board-log rules.
#
#   host   a plain host script (tools/phone/host_sheet.py). Runs anywhere the simulator does.
#   ios    iOS CoreBluetooth in the iOS Simulator (tools/phone/ios_sheet.swift). macOS with Xcode.
#   android  Android's Bluetooth stack in a running Android Emulator (tools/phone/android/Sheet.java).
#
# In every surface the link layer facing the image is the simulator's scripted central, NOT a phone's. A pass says the
# image serves what that surface's Bluetooth API asks of it; it says nothing about a phone's connection parameters or
# timing, so release gates G4 and G5 still need phones.
#
# ios: ImpossiBLE (github.com/mickeyl/ImpossiBLE, MIT) swaps CoreBluetooth inside a Simulator process for a JSON
# socket (/tmp/impossible.sock, fixed by ImpossiBLE: one run at a time per Mac). peers/ble/impossible_provider.py from
# github.com/simantic-dev/examples serves that socket from the simulator's host-driven central.
#
# android: a Bumble device (tools/phone/android_bridge.py) joins the emulator's virtual radio, advertises what the image
# advertises and relays raw ATT to the simulator central (tools/phone/att_relay_peer.py), so Android's own stack does the
# GATT work. Needs a booted emulator (adb), ANDROID_HOME with build-tools and a platform, a JDK, and
# `pip install 'bumble[android]'` in the python3 on PATH.
#
# usage: tools/phone/run.sh host|ios|android APP.elf [OUTDIR]     e.g. build/sim/periph/nimble-peripheral.elf (tools/sim_images.sh)
# env:   SIM (default sim), MCU (default ESP32-C3), PHONE_IDLE_S (P6's idle, default 120),
#        IOS_DEVICE (simctl device, default the booted one or "iPhone 17")
set -euo pipefail
case "${1:-}" in host|ios|android) surface=$1; shift ;; *) sed -n '4,28p' "$0"; exit 2 ;; esac
[ $# -ge 1 ] || { sed -n '4,28p' "$0"; exit 2; }
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
elf="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
kind=elf; [ "${elf##*.}" != bin ] || kind=flash   # the C6 boots from a merged flash image (tools/gen2_images.sh)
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

if [ $surface = android ]; then
    bt="$(ls -d "$ANDROID_HOME"/build-tools/* | tail -1)"; jar="$(ls -d "$ANDROID_HOME"/platforms/android-* | tail -1)/android.jar"
    mkdir -p "$out/apk/classes"
    javac --release 17 -Xlint:-options -cp "$jar" -d "$out/apk/classes" "$here/android/Sheet.java"
    "$bt/d8" --lib "$jar" --min-api 33 --output "$out/apk" $(find "$out/apk/classes" -name '*.class')
    "$bt/aapt2" link --manifest "$here/android/AndroidManifest.xml" -I "$jar" -o "$out/apk/unsigned.apk"
    (cd "$out/apk" && zip -qj unsigned.apk classes.dex)
    "$bt/zipalign" -f 4 "$out/apk/unsigned.apk" "$out/apk/aligned.apk"
    [ -f "$cache/debug.keystore" ] || keytool -genkeypair -keystore "$cache/debug.keystore" -storepass android -keypass android \
        -alias debug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=throwaway debug" >/dev/null 2>&1
    "$bt/apksigner" sign --ks "$cache/debug.keystore" --ks-pass pass:android --out "$out/apk/sheet.apk" "$out/apk/aligned.apk"
    adb install -r "$out/apk/sheet.apk" >/dev/null
    for p in BLUETOOTH_SCAN BLUETOOTH_CONNECT; do adb shell pm grant openradio.sheet android.permission.$p; done
fi

peer="$peers/host_central.py"; [ $surface != android ] || peer="$here/att_relay_peer.py"
printf 'PORT = %s\nexec(compile(open("%s").read(), "peer.py", "exec"))\n' $PORT "$peer" >"$out/phone.py"
printf 'blepeer: Wireless.ScriptedBlePeer @ sysbus 0x21000000\n    file: "%s"\n' "$out/phone.py" >"$out/dut.board"
cat >"$out/scenario.yaml" <<Y
machines:
  dut:
    mcu: ${MCU:-ESP32-C3}
    $kind: $elf
    overlay: $out/dut.board
media:
  - type: ble
    connect: [dut.radio, dut.blepeer]
timeout: 1800
Y
pace=--real-time; [ $surface != host ] || pace=   # a phone OS runs on wall-clock time
"${SIM:-sim}" run --scenario "$out/scenario.yaml" $pace --ascii uart0 --only-messages >"$out/console.txt" 2>&1 &
pids=$!
trap 'kill $pids 2>/dev/null; wait 2>/dev/null; [ $surface != ios ] || rm -f /tmp/impossible.sock' EXIT
if [ $surface = host ]; then
    PYTHONPATH="$peers" python3 -u "$here/host_sheet.py" $PORT | tee "$out/sheet.txt"
elif [ $surface = android ]; then
    python3 -u "$here/android_bridge.py" $PORT OPENBLE-NIMBLE >"$out/bridge.txt" 2>&1 &
    pids="$pids $!"
    for _ in $(seq 150); do grep -q advertising "$out/bridge.txt" && break; sleep 0.2; done
    grep -q advertising "$out/bridge.txt" || { echo "the bridge did not start: $out/bridge.txt, $out/console.txt"; exit 1; }
    adb shell am instrument -w -r -e idle "${PHONE_IDLE_S:-120}" openradio.sheet/.Sheet |
        sed -n 's/^INSTRUMENTATION_STATUS: stream=//p' | tee "$out/sheet.txt"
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
n=$(grep -c 'gap: disconnect reason 0x213' "$out/console.txt" || true)   # P5: the image saw each of the 10 disconnects
[ "$n" -ge 10 ] || { echo "FAIL log: $n of 10 'gap: disconnect reason 0x213' (did the reconnects reach the image?)"; rc=1; }
if grep -E 'Guru Meditation|ASSERT|abort' "$out/console.txt"; then echo "FAIL log: the image crashed"; rc=1; fi
echo "logs: $out"
[ $rc = 0 ] && echo "PHONE SHEET ($surface): PASS" || echo "PHONE SHEET ($surface): FAIL"
exit $rc
