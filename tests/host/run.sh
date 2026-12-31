#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Host-side unit tests (no ESP-IDF needed): hci.c command parsing, conn.c LL procedures.
set -euo pipefail   # compile and run on separate lines: in `cc && run`, set -e ignores a failed cc
cd "$(dirname "$0")"
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
cc -std=c11 -Wall -Wextra -Werror -Istub -I../../components/blecore/include test_hci.c ../../components/blecore/hci.c -o "$out/t"
"$out/t"
# conn.c talks to registers through blecore_rd/wr: build a copy that includes the host stub instead
sed 's|#include "blecore_regs.h"|#include "host_regs.h"|' ../../components/blecore/conn.c > "$out/conn.c"
# the default image's configuration first (no -D flags), then the variants it can be built with
for f in "" "-DBLECORE_MD_POLICY=1" "-DBLECORE_PHY_2M"; do
    cc -std=c11 -Wall -Wextra -Werror -Wno-int-to-pointer-cast $f -Istub -I../../components/blecore -I../../components/blecore/include test_conn.c "$out/conn.c" -o "$out/c"
    "$out/c"
done
cc -std=c11 -Wall -Wextra -Werror -I../../components/blecore/include test_priv.c -o "$out/p"
"$out/p"
cc -std=c11 -Wall -Wextra -Werror -Istub -I../../components/blecore/include test_rx.c -o "$out/r"
"$out/r"
cc -std=c11 -Wall -Wextra -Werror -Istub -I../../components/blecore/include test_adv.c -o "$out/a"
"$out/a"
cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -fsanitize=address,undefined -I../../fw/openwifi/main -Istub test_sta.c ../../fw/openwifi/main/sta.c ../../fw/openwifi/main/wpa.c -o "$out/w"
"$out/w"
cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -fsanitize=address,undefined -I../../fw/openwifi/main -Istub test_ap.c ../../fw/openwifi/main/ap.c ../../fw/openwifi/main/sta.c ../../fw/openwifi/main/wpa.c -o "$out/ap"
"$out/ap"
# the report tools on a simulator that refuses every scenario: each row must read skip (model), none FAIL or not-reached
printf '#!/bin/sh\necho "Error: machine dut: the platform has no radio yet"\nexit 1\n' > "$out/sim"; chmod +x "$out/sim"; touch "$out/x.elf"
for t in "conformance_c5.py --chip esp32c6" "ll_brute.py --quick" "fault_matrix.py --quick"; do
    SIM="$out/sim" GITHUB_STEP_SUMMARY= python3 ../../tools/$t --out "$out/o" "$out/x.elf" > "$out/t.txt" 2>/dev/null
    { grep -q "skip (model)" "$out/t.txt" && ! grep -qE "FAIL|not-reached" "$out/t.txt"; } || { echo "$t: a refused scenario is not skip (model)"; exit 1; }
done
echo "refused-simulator check passed"
python3 ../../tools/sim_split.py --selftest
# The map check must reject the controller archive used on newer chips.
printf '%s\n' 'Archive member included to satisfy reference by file (symbol)' \
    'libexample.a(example.o)' > "$out/clean.map"
../../tools/verify_no_bt_link.sh "$out/clean.map"
printf '%s\n' 'libble_app.a(controller.o)' > "$out/vendor.map"
if ../../tools/verify_no_bt_link.sh "$out/vendor.map"; then
    echo "vendor controller archive was not rejected" >&2
    exit 1
fi
echo "vendor controller archive check passed"
# nothing that should not be published: captures hold only our own boards, and no file names a home directory
python3 ../../tools/pcap_filter.py --check ../../docs/reference/pcap/*.pcap
! git -C ../.. grep -nIE '/Use[r]s/[A-Za-z]|/ho[m]e/[a-z]+/' -- . || { echo "a tracked file names a home directory"; exit 1; }
echo "publish check passed"
