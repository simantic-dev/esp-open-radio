#!/usr/bin/env bash
# Confirms no vendor BT/BLE code made it into the final binary — map-file
# inspection only, never opens the vendor libraries' contents (clean-room
# rule, see CONTRIBUTING.md).
#
# Usage: tools/verify_no_bt_link.sh [path/to/build/openble.map]
set -euo pipefail

MAP="${1:-build/openble.map}"

if [ ! -f "$MAP" ]; then
    echo "map file not found: $MAP (run 'idf.py build' first)" >&2
    exit 1
fi

# Any of these appearing means an object was actually *extracted* from a
# vendor BT/BLE archive and linked in, or a controller entry point is
# reachable — not just that the archive was present on the linker's search
# path (esp_phy's build unconditionally adds libbtbb.a/libphy.a to the link
# line; the linker only pulls in members that are referenced).
FORBIDDEN='libbtdm_app\.a\(|libbtbb\.a\(|libbt\.a\(|esp_bt_controller_(init|enable)'

if grep -Eq "$FORBIDDEN" "$MAP"; then
    echo "FAIL: vendor BT/BLE code linked into $MAP:" >&2
    grep -En "$FORBIDDEN" "$MAP" >&2
    exit 1
fi

echo "OK: no vendor BT/BLE archive members or controller symbols linked into $MAP"
