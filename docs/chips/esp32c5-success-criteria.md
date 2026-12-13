# ESP32-C5 open controller: success criteria

The acceptance bar for the future open ESP32-C5 BLE controller firmware. It is written before any C5 firmware exists,
from the spec, Espressif's public C5 documents and the stock ESP-IDF controller run as a black-box control. Requirements
and their sources: [esp32c5-ble-controller-requirements.md](esp32c5-ble-controller-requirements.md). Tests:
`tools/conformance_c5.py`, `tools/ll_brute.py --chip esp32c5`, `tools/fault_matrix.py --chip esp32c5`; coverage:
[../test-coverage-c5.md](../test-coverage-c5.md).

A model run is not silicon evidence. Every level below has a simulator gate and a silicon gate; a level is met only when
both are.

## Rules for judging

1. **The verdict is the test's, not the firmware author's.** Rows are judged from the air log and the peer's events (and
   the H4 bytes on UART1 for HCI rows). No row reads firmware state or console output.
2. **Stock is the control.** Run the same suite with `--control` on the matching stock image (docs/reference/stock-idf/,
   `tools/reference_images.sh OUT c5`). A row the stock controller also fails is `control-fails`: it does not block a level,
   but it is listed, and the firmware may not use it to excuse a different failure.
3. **No tuning.** A row's expected value may change only when the spec text, an Espressif C5 document or a silicon
   measurement says it was wrong, with the citation in the commit. Never to make a run pass.
4. **Feature claims bind.** A feature bit the firmware sets in LL_FEATURE_RSP or LE Read Local Supported Features must
   have its procedure working (the conditional C5-LL rows judge exactly that). Clearing a bit is allowed only for a
   feature the requirements list as optional for C5 (`C5 claim: no` or `experimental`).
5. **Skips are not passes.** `skip (peer)`, `skip (no HCI)` and `skip (model)` rows are open until the simulator or the
   bench can run them; a level that needs one is not met until it runs.

## Level 0: boots and advertises (simulator)

- conformance_c5 on the firmware's bleprph-equivalent image: ADV-1, ADV-2, ADV-3, ADV-4 pass.
- No `Guru Meditation`, `abort` or watchdog reset in 60 s of virtual time.

## Level 1: stock NimBLE peripheral works (simulator)

The firmware links under unmodified ESP-IDF v6.1.1 NimBLE `bleprph` (controller replaced, host untouched).

- conformance_c5: every row that passes on the stock control passes (CON-*, ENC-*, CLK-2, C5-ID-*, C5-FEAT-*, C5-LL-*).
- C5-ID-1 VersNr 0x0E and C5-ID-2 CompId 0x02E5: a different CompId is allowed only if the project registers its own;
  then the row's expected value changes in the same commit, with the reason.
- ll_brute `--quick --chip esp32c5`: zero FAIL rows that pass on the control.
- fault_matrix `--quick --chip esp32c5`: zero FAIL rows that pass on the control.
- No row regresses between two consecutive firmware commits (CI keeps the last table).

## Level 2: the C5 feature set (simulator)

- Every MUST_CLAIM feature (requirements, table R-FEAT) is claimed and its rows pass: 2M and Coded PHY (C5-LL-5,
  C5-LL-6, plus the PHY-update cases once simulator issue 5382 lands), DLE with Coded times (C5-LL-4), PAST recipient (C5-LL-11).
- Extended advertising (multi_adv-equivalent image): C5-EXT-1..3 and ADV-6 pass on every set.
- Periodic advertising (periodic_adv-equivalent image): C5-PER-1 passes.
- Central role (blecent-equivalent image): INI-1..5 pass once the peer can advertise the blecent service UUID
  (simulator issue 5497).
- HCI over UART (hci_uart-equivalent image): HCI-1..21 and C5-HCI-1..11 pass once the simulated UART reaches the
  controller (simulator issue 5384 and the C5 issue filed with this suite).

## Level 3: silicon

The same images on an ESP32-C5 devkit, with antenna, against an nRF52840 sniffer and a phone or nRF Connect for Desktop
(the method of docs/silicon-test-plan.md, C5 board):

- Level 1 and 2 rows that a sniffer can judge (ADV-*, CON-1..8, CON-11, CON-14, C5-EXT-*, C5-PER-1, C5-ID-*, C5-FEAT-*)
  agree with the simulator verdict.
- 30 min connected to a phone at the phone's default interval, and 30 min at 7.5 ms, with no disconnect.
- Pairing (Just Works and LE Secure Connections) with a phone, reconnect with stored keys.
- 2M and Coded PHY each held 5 min with a phone or nRF52840 central that supports them.
- The same rows on the stock C5 image are recorded as the silicon control; the timing figures C3 measured
  (docs/measured-behaviour.md) are NOT C5 figures and must be re-measured, never copied.

## Out of scope for the first release

ISO (CIS/BIS), Channel Sounding, PAwR, CTE / direction finding, LE Power Control and Connection Subrating: Espressif
lists them as unsupported, experimental or default-off for C5 (requirements, section "Optional"). The firmware must
answer their LL PDUs with LL_UNKNOWN_RSP while it does not claim them (C5-LL-8, -9, -10, -12).
