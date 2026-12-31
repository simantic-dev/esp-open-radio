#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Confirms no vendor BT controller code made it into the final binary -- map-file
# inspection only, never opens the vendor libraries' contents (see
# CONTRIBUTING.md).
#
# The boundary (README, "What open means here"): the link layer is ours; the PHY
# and RF bring-up -- libphy.a and libbtbb.a -- are the vendor's, called through
# their published API. So:
#   - libbtdm_app.a, libble_app.a, libbt.a(bt.c.obj), esp_bt_controller_*: forbidden, always.
#   - libbtbb.a members: allowed only when the linker pulled them in to satisfy a
#     reference from libphy.a (measured 2026-09-11: libphy.a(phy_tx_gain.o) needs
#     bt_txdc_cal); a reference from anywhere else is our code calling the
#     baseband helper directly, which is forbidden.
#
# Usage: tools/verify_no_bt_link.sh path/to/build/<app>.map
set -euo pipefail

MAP="${1:-build/regprobe.map}"
case "$MAP" in *.map) ;; *) echo "expected a linker map file, got: $MAP" >&2; exit 2 ;; esac
if [ ! -f "$MAP" ]; then
    echo "map file not found: $MAP (run 'idf.py build' first)" >&2
    exit 1
fi

# IDF's bt component archive (libbt.a) also holds the public NimBLE host; only
# its controller glue member (controller/<chip>/bt.c -> bt.c.obj) is vendor controller.
FORBIDDEN='libbtdm_app\.a\(|libble_app\.a\(|libbt\.a\(bt\.c\.obj\)|esp_bt_controller_(init|enable)'
if grep -Eq "$FORBIDDEN" "$MAP"; then
    echo "FAIL: vendor BT controller code linked into $MAP:" >&2
    grep -En "$FORBIDDEN" "$MAP" | head -20 >&2
    exit 1
fi

# "Archive member included to satisfy reference by file (symbol)": the member
# line is followed by the referrer line. Every libbtbb.a member must be referred
# to by libphy.a only.
bad=$(awk '/^Archive member included/{p=1;next} /^Discarded input sections|^Allocating common symbols|^Memory Configuration/{p=0}
           p && /libbtbb\.a\(/ {m=$0; getline r; if (r !~ /libphy\.a\(/) print m " <- " r}' "$MAP")
if [ -n "$bad" ]; then
    echo "FAIL: libbtbb.a members referenced from outside libphy.a in $MAP:" >&2
    echo "$bad" >&2
    exit 1
fi

echo "OK: no vendor BT controller code in $MAP (libbtbb.a members, if any, are referenced by libphy.a only)"
