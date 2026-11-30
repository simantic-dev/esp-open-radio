#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Host-side unit tests (no ESP-IDF needed): hci.c command parsing, conn.c LL procedures.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
cc -std=c11 -Wall -Wextra -Werror -Istub -I../../components/blecore/include test_hci.c ../../components/blecore/hci.c -o "$out/t" && "$out/t"
# conn.c talks to registers through blecore_rd/wr: build a copy that includes the host stub instead
sed 's|#include "blecore_regs.h"|#include "host_regs.h"|' ../../components/blecore/conn.c > "$out/conn.c"
# the default image's configuration first (no -D flags), then the variants it can be built with
for f in "" "-DBLECORE_MD_POLICY=1" "-DBLECORE_PHY_2M"; do
    cc -std=c11 -Wall -Wextra -Werror -Wno-int-to-pointer-cast $f -Istub -I../../components/blecore -I../../components/blecore/include test_conn.c "$out/conn.c" -o "$out/c" && "$out/c"
done
cc -std=c11 -Wall -Wextra -Werror -I../../components/blecore/include test_priv.c -o "$out/p" && "$out/p"
cc -std=c11 -Wall -Wextra -Werror -Istub -I../../components/blecore/include test_rx.c -o "$out/r" && "$out/r"
cc -std=c11 -Wall -Wextra -Werror -Istub -I../../components/blecore/include test_adv.c -o "$out/a" && "$out/a"
