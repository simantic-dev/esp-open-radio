#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Sim soak: tools/soak_sim.sh <config e.g. i6-e1> <runs> <suffix>: loops a copy of the simulator's fixture repository openble-bench fixture on the simulator with one S3 variant
# (soak-<config>.bin from tools/bench-central, BENCH_ADV=0) and the default non-trace peripheral ($OUT/c3-default.bin). One PASS/FAIL line per run in $SUM.
#   SF the simulator's fixture repository checkout   SIM simulator binary   OUT image directory   C3ROM / S3ROM raw mask ROMs (scripts/esp_rom_bin.py)   TMP scratch directory
SF=${SF:?}; SIM=${SIM:?}; O=${OUT:?}; T=${TMP:-/tmp}; C3ROM=${C3ROM:?}; S3ROM=${S3ROM:?}; SUMF=${SUM:-soak-sim.log}
cfg=$1; runs=$2; d=$SF/tests/esp/esp32c3/m12-soak-$cfg$3
mkdir -p $d; cp $SF/tests/esp/esp32c3/openble-bench/{periph.board,central.board} $d/
python3 $SF/scripts/esp32c3_build_image.py --rom $C3ROM --flash $O/c3-default.bin -o $d/periph.elf >/dev/null
python3 $SF/scripts/esp32s3_build_image.py --rom $S3ROM --flash $O/soak-$cfg.bin -o $d/central.elf >/dev/null
python3 - $SF/tests/esp/esp32c3/openble-bench/test.yaml $d/test.yaml $cfg <<'PY'
import sys
src,dst,cfg=sys.argv[1:4]
drop=("encryption:","encrypted:","long-write-enc","tput-enc","re-encryption","re-encrypted","privacy:") if cfg.endswith("e0") else ()
out=[l for l in open(src) if not any(("RESULT "+k) in l for k in drop)]
open(dst,"w").write("".join(out).replace("timeout: 200","timeout: 500"))
PY
cd $SF
for i in $(seq $runs); do
  python3 scripts/run_smoke.py $SIM --engine pyrite tests/esp/esp32c3/m12-soak-$cfg$3 2>&1 | sed 's/\x1b\[[0-9;]*m//g' > $T/sim-soak-$cfg$3.last
  if grep -aq "1/1 passed" $T/sim-soak-$cfg$3.last; then echo "$cfg PASS" >> $SUMF
  else echo "$cfg FAIL $(grep -a 'expected but missing\|unexpected\|sim exited' $T/sim-soak-$cfg$3.last | head -2 | tr '\n' ' ' | cut -c1-200)" >> $SUMF; cp $T/sim-soak-$cfg$3.last $T/sim-soak-fail-$cfg$3-$i.log; fi
done
echo "$cfg DONE" >> $SUMF
