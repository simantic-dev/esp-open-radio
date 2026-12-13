# ESP32-S3 open controller: acceptance bar

What a future open S3 link layer must show before it is called working. Requirements:
[esp32s3-ble-controller-requirements.md](esp32s3-ble-controller-requirements.md). Coverage: docs/test-coverage-s3.md.
Everything here runs on the `sim` simulator and is a model result, not silicon evidence; the silicon steps are listed at the end.

## How "expected" is defined

1. The expected outcome of every row is the spec text it cites (or, for S3-1/S3-2, the silicon measurement it names).
   No row is tuned to what any image does.
2. The **stock control** is the same ESP-IDF v5.4.4 example built for esp32s3 against Espressif's own controller
   (`tools/reference_images.sh OUT esp32s3`, configs in docs/reference/stock-idf/esp32s3/). It is passed with
   `--control`. It decides which rows are *judgeable*, never what the answer is:
   - control pass: the row is judgeable; the open firmware must pass it.
   - control FAIL with a listed reference deviation (docs/reference/stock-idf/README.md): the open firmware must pass
     or show the same deviation; the runner prints `control-fails` when both fail.
   - control not-reached / skip because of a simulator or peer gap: the row is **not judgeable yet**. The open firmware's
     result is reported but does not count for or against it until the gap closes and the control is rerun.
3. A suite result is valid only when every control row is explained (table in docs/reference/stock-idf/README.md,
   "ESP32-S3 control"). An unexplained control result blocks acceptance, whatever the open firmware does.

## Suites and images

| suite | command | DUT image (open firmware) | control |
|---|---|---|---|
| conformance | `tools/conformance.py --chip esp32s3 --control <stock> <open>` | peripheral, central, ext-adv, periodic-adv, HCI apps matching each stock example | the stock example of the same role |
| ll_brute quick | `tools/ll_brute.py --quick --chip esp32s3 [--role central] --control <stock> <open>` | peripheral (bleprph role), central (blecent role) | bleprph, blecent |
| fault_matrix quick | `tools/fault_matrix.py --quick --chip esp32s3 --control <stock> <open>` | peripheral | bleprph |
| full (overnight, should) | `--full` of ll_brute and fault_matrix | as above | as above |

## Pass thresholds

**Must** (all of these, on every judgeable row):

- conformance: 0 FAIL on rows citing R-PKT, R-TIM-1, R-CLK, R-CON, R-CSA, R-PROC-1..8, R-PROC-10, R-ENC, R-FEAT, R-PHY-3,
  R-EXT-1, R-EXT-3, R-ADV, and HCI-1..21 when the HCI image runs. ENC-3 and other `loss` rows over the default 3 seeds.
- S3-1 (FeatureSet octets 1-7 = `f9 01 00 00 00 00 00`) and S3-2 (VersNr 0x09): exact. Claiming a bit the S3 does not
  claim is a FAIL even if the procedure works: the future firmware is a drop-in for the S3 controller.
- ll_brute quick: 0 FAIL in families ctrl, proc, prto, seq, crc, terminate, phy-req, phy-update, dle; every opcode
  the S3 does not claim (CTE, PAST, SCA, CIS, power control, subrating, RFU) answered with LL_UNKNOWN_RSP (R-PROC-11).
- fault_matrix quick: 0 FAIL; the 0 % loss baseline of every procedure passes.
- No row the control passes may regress to FAIL or not-reached on the open image.

**Should** (reported, not blocking):

- ll_brute / fault_matrix `--full` at 8 seeds: <= 1 % FAIL per family, each FAIL filed.
- R-EXT-2 (4 sets), R-EXT-4 (periodic sync), R-EXT-5 (Coded primary), R-SCAN-2, R-PRIV-1, R-ACT-1 (10 activities),
  R-PROC-9: tests are still to be written or wait on peer hooks (simulator issue 5497 raw-adv, #5498 peer-phy, #5428 scan-req).
- Host-time cost recorded per run (instructions, wall) next to the stock control.

**Not judged in simulation** (silicon only): R-RF-*, R-TXP-1, R-COEX-1, R-LPC-1. See the end of this file.

## State of the control (2026-12-01, simulator main ece5430cb)

The stock S3 control is **not yet a usable oracle for connection rows**: the scripted peer does not start on an ESP32-S3
machine (simulator issue 5615), extended/periodic advertising is not on air (simulator issue 5617), the public address is all zero
(simulator issue 5616) and the HCI image is silent on UART1 (simulator issue 5384). Until those close, only the legacy advertising rows
(ADV-1..ADV-4) are judgeable. Row-by-row explanation: docs/reference/stock-idf/README.md.

## Silicon steps (after the simulator bar)

On a bench S3 with the open firmware, against a stock S3 central (`tools/bench-central`) and a sniffer:
connect / update / channel map / DLE 251 / 2M PHY / pairing + encrypted reads as E109-E113 did for the C3, 30 s each;
FeatureSet and LL_VERSION_IND read off the air; a 10-minute link with Wi-Fi iperf on the same S3 (R-COEX-1); current
draw with modem sleep on main XTAL and on a 32 kHz crystal (R-LPC-1).
