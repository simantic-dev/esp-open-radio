#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Silicon soak: tools/soak_sil.sh <first-run-number> <runs-per-config>
# 8 configurations (interval 7.5/15/30/50 ms x encryption on/off) of tools/bench-central built with BENCH_ITVL=6|12|24|40 BENCH_ENC=0|1 BENCH_ADV=0
# (images soak-i<itvl>-e<enc>.bin in $OUT), against the default non-trace nimble-peripheral ($OUT/c3-default.bin). One summary line per run in $SUM.
#   OUT   image directory   LOGS  serial log directory   CAP  a script `cap.py <port> <secs> <file>` that resets the board and records its console
#   PY    python with esptool and pyserial   C3PORT / S3PORT   serial ports
OUT=${OUT:?}; L=${LOGS:?}; C=${CAP:?}; E=${PY:-python3}; C3PORT=${C3PORT:-$C3PORT}; S3PORT=${S3PORT:-$S3PORT}
n=$1; per=$2; SUM=${SUM:-soak-sil.log}; O=$OUT
$E -m esptool --chip esp32c3 -p $C3PORT -b 460800 write_flash 0x0 $O/c3-default.bin >/dev/null 2>&1
for cfg in ${CFGS:-i6-e1 i12-e1 i24-e1 i40-e1 i6-e0 i12-e0 i24-e0 i40-e0}; do
  $E -m esptool --chip esp32s3 -p $S3PORT -b 460800 write_flash 0x0 $O/soak-$cfg.bin >/dev/null 2>&1
  for i in $(seq $per); do
    secs=${SECS_E1:-150}; case $cfg in *e0) secs=${SECS_E0:-120};; esac   # SECS_E1 / SECS_E0: capture seconds with / without encryption (a full run is 107 s / 93 s)
    $E $C $C3PORT $secs $L/run$n-c3.log & sleep 1; $E $C $S3PORT $secs $L/run$n-s3.log & wait
    s=$L/run$n-s3.log; r=PASS; why=""
    for tok in "LINK LOST" "MISMATCH" "NOT encrypted" "Guru Meditation" "abort()" "bad=[1-9]"; do grep -aq "$tok" $s && { r=FAIL; why="$why [$tok]"; }; done
    grep -aq "RESULT final: reads ok=3 bad=0" $s || { r=FAIL; why="$why [no final]"; }
    grep -aq "RESULT tput-dle: 60 of 60" $s || { r=FAIL; why="$why [tput-dle not 60]"; }   # E134: exactly 60 of 60, a duplicate is a failure
    case $cfg in *e1) grep -aq "RESULT privacy: reads ok=5 bad=0" $s || { r=FAIL; why="$why [no privacy]"; }; grep -aq "RESULT tput-enc: 60 of 60" $s || { r=FAIL; why="$why [tput-enc not 60]"; };; esac
    echo "run$n $cfg $r$why $(grep -a 'bench cfg' $s | head -1 | sed 's/\x1b\[[0-9;]*m//g' | cut -c1-70)" >> $SUM
    n=$((n+1))
  done
done
echo DONE >> $SUM
