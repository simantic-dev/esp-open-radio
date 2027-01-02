# Documentation map

Start with the first five. Everything else is reference or record.

## Read these

| Document | What it gives you |
|---|---|
| [`architecture.md`](architecture.md) | How a BLE controller works and how this one is built |
| [`status.md`](status.md) | What works, what does not, and the evidence for each claim |
| [`chips.md`](chips.md) | Which chips share a controller generation and how much work transfers |
| [`porting.md`](porting.md) | How to add a role or a chip |
| [`simulator.md`](simulator.md) | What runs in the simulator, what does not yet and what is missing. CI enforces it |
| [`test-matrix.md`](test-matrix.md) | What the simulator covers, what boards cover, and a phone test sheet you can run |
| [`good-first-issues.md`](good-first-issues.md) | Small places to start |

## Diagrams and measurements

[ESP32-C6 receive path](open-phy-register-map.md#610-receive-path) links the hardware blocks to the register writes and packet checks.

[See the controller diagrams and eight-page overview](visuals/), including the C3 event scheduler and the C5 radio experiment.

## Reference

| Document | What it is |
|---|---|
| [`open-phy-register-map.md`](open-phy-register-map.md) | Radio register reference for the C3, S3, C6, C5 and S31, with links to the measurement records |
| [S3 sample order and frequency sign](open-phy-register-map.md#557-sample-order-and-frequency-sign) | How to decode the two signed fields and interpret a tone offset |
| [`rw-ble-public-map.md`](rw-ble-public-map.md), [`rw-ble-registers.md`](rw-ble-registers.md) | The BLE core's registers, from public documentation |
| [`open-phy-calibration.md`](open-phy-calibration.md) | Where the radio's calibration lives, by register |
| [`chips/esp32c5.md`](chips/esp32c5.md), [`chips/esp32c6.md`](chips/esp32c6.md) | Full Bluetooth register manuals of the ESP32-C5 and the ESP32-C6 |
| [`chips/`](chips/) | Per-chip requirements and success criteria |
| [`test-coverage.md`](test-coverage.md) and its `-s3`, `-c5`, `-wifi` siblings | Which specification requirements the tests cover |
| [`ble-learned.md`](ble-learned.md), [`wifi-learned.md`](wifi-learned.md) | Facts the boards taught us, and the simulator test that pins each |
| [`simulator-model-spec.md`](simulator-model-spec.md), [`peers.md`](peers.md) | What the simulator's model and test peers must do |

## Record

| Document | What it is |
|---|---|
| [`measured-behaviour.md`](measured-behaviour.md) | The experiment log: every experiment, its raw observation and its conclusion |
| [`reference/`](reference/) | Raw captures the log cites |
| [`blob-trace.md`](blob-trace.md) | Traces of the vendor controller in the simulator (hypotheses, not claims) |
| [`provenance-gen2.md`](provenance-gen2.md) | How each fact about the C5, C6 and S31 was learned |
| [Radio research notes](radio-research-notes.md) ([PDF](radio-research-notes.pdf)) | Radio experiments, hypotheses, bench results, corrections and an index to the measurement log |
| [Analog register readback](analog-readback.md) | Block 0x63 address aliases on C3, S3, C5 and C6, plus block 0x62 code retention on C3, S3 and C6 |
| [`experiment-queue.md`](experiment-queue.md), [`silicon-test-plan.md`](silicon-test-plan.md) | Planned experiments and the silicon test plan |
| [`probe-output-format.md`](probe-output-format.md), [`ble-4.0-checklist.md`](ble-4.0-checklist.md), [`prior-hypotheses.md`](prior-hypotheses.md) | Smaller notes |
