# What runs in the simulator, and what does not

CI runs our firmware on the simulator. Every row of every suite is in one of two groups:

- **It runs.** It must pass. A failure turns CI red.
- **It does not run yet.** It is in the table below, with what is missing.

There is no third group. `tools/sim_split.py` reads this table: a row that does not pass and is not listed here fails the
job, and a line here that matches nothing fails it too. When a listed row starts to pass the job says so; delete the line,
and from then on the row must pass.

A pass here is not evidence about a chip. Boards are the authority: [`test-matrix.md`](test-matrix.md) compares the two.

## Runs: must pass

Counts from simulator 0.11.11. The current ones are in the summary of each CI run.

| Suite | What it runs | Rows that must pass |
|---|---|---|
| fault cases (`tools/sim_faults.py`) | our peripheral against a stock central with loss, corruption, clock drift, a silent peer; ESP32-C3 and S3 | 10 cases, 3 seeds each, per chip |
| [GATT read access](gatt-access.md) | C3 NimBLE peripheral, same reader against public and encryption-required builds | 3 connections per build, 2 reads per connection |
| phone sheet (`tools/phone/run.sh host`) | the phone test sheet from a host script; ESP32-C3, S3, C5 and C6 | 7 steps per chip |
| `conformance`, `conformance-s3`, `conformance-trouble` | Bluetooth Core requirements, one row each: C3, S3, and the C3 under the TrouBLE host | 26, 27, 21 |
| `conformance-esp32c6`, `conformance-esp32c5` | the same requirements plus the C5 and C6 rows, on our second-generation controller (`gen2.c`) | 38, 38 |
| `faults-esp32c6`, `faults-esp32c5` | the fault cases above with the C6 or C5 as the peripheral | 8 of 10 cases, 3 seeds each, per chip |
| `fault-matrix` | every link-layer procedure with a fault at each step (quick subset) | 110 of 334 |
| `ll-brute` | link-layer PDUs enumerated from the specification (quick tier) | 281 of 444 |
| `central` | our central (C3) against a stock peripheral, and against our own on the C3, S3, C5 and C6: connect, read, change the timing, pair, reconnect with the bond | 9 per peripheral |
| `ble-checks-esp32c3`, `ble-checks-esp32s3` | Bluetooth registers read back as on a board | 29, 201 |
| `wifi-checks-esp32c3`, `wifi-checks-esp32s3` | writable bits of the Wi-Fi MAC as on a board | 1, 1 |
| `wifi-conformance-esp32c3`, `wifi-conformance-esp32s3` | Espressif's Wi-Fi driver against 802.11 requirements | 34, 34 |
| `openwifi-esp32c6` | **our own** Wi-Fi station and access point (`fw/openwifi`) against the same requirements | 31 |

The fault cases match failures by symptom, not by row, so their open bugs are in `KNOWN` and `SIM_ISSUE` in
`tools/sim_faults.py`, under the same rule: anything not listed fails.

## Does not run yet

**Missing** says who has to act:

- `simulator`: the simulator cannot do it, or does it differently from a board.
- `test`: our test or test image does not reach it, or Espressif's controller fails the same case, so it judges nothing.
- `controller`: it runs and our controller fails it while Espressif's passes, or the feature is not implemented.

**Rows** are row ids or verdicts, with `*` as a wildcard.

<!-- sim_split.py reads the table between these markers -->
<!-- split:begin -->
| Suite | Rows | Missing | Why |
|---|---|---|---|
| conformance, conformance-s3, conformance-trouble | `HCI-*` | test | The image has no HCI port. Covered by the host tests (`tests/host`) |
| conformance, conformance-s3, conformance-trouble | `CON-13`, `CLK-1` | test | The simulator can now drive these (simulator issue 5382, closed); the rows are not written. `ll-brute` covers malformed PDUs |
| conformance, conformance-s3, conformance-trouble | `SCN-1`, `INI-*` | test | The image is a peripheral: it never scans or connects. Needs a run with a central image |
| conformance, conformance-s3, conformance-trouble | `ADV-6` | controller | Extended advertising is not implemented (#41) |
| conformance-s3 | `S3-1`, `S3-3`, `S3-4`, `S3-5` | controller | 2M and Coded PHY, extended and periodic advertising are not implemented (#41) |
| conformance-trouble | `CON-5`, `CON-11` | test | Neither side starts a feature exchange or a data length update with this image |
| conformance-trouble | `ENC-*` | test | The image does not pair (#60) |
| conformance-esp32c6, conformance-esp32c5 | `HCI-*` | test | The image has no HCI port. Covered by the host tests (`tests/host`) |
| conformance-esp32c6, conformance-esp32c5 | `C5-HCI-*` | simulator | The simulator cannot attach a scripted serial host to these two chips |
| conformance-esp32c6, conformance-esp32c5 | `CON-13`, `CLK-1` | test | The rows are not written, as on the C3 |
| conformance-esp32c6, conformance-esp32c5 | `SCN-1`, `INI-*` | test | The image is a peripheral: it never scans or connects. Needs a run with a central image |
| conformance-esp32c6, conformance-esp32c5 | `CON-14`, `C5-FEAT-1` | controller | Our controller does not claim 2M PHY, Coded PHY, channel selection algorithm #2 or periodic advertising sync transfer (#41) |
| conformance-esp32c6, conformance-esp32c5 | `C5-LL-5`, `C5-LL-6` | controller | It answers LL_PHY_REQ with LL_PHY_RSP although it does not claim 2M or Coded PHY; LL_UNKNOWN_RSP is due (#129, #130) |
| conformance-esp32c6, conformance-esp32c5 | `ADV-6`, `C5-EXT-*`, `C5-PER-1` | controller | Extended and periodic advertising are not implemented (#131) |
| conformance-esp32c6, conformance-esp32c5 | `C5-ID-1` | test | The row asks for the version Espressif's controller is qualified to. Ours reports 5.0 |
| faults-esp32c6, faults-esp32c5 | `ppm-*/ran` | simulator | The simulator models a clock error only on the C3 and S3 radio, so these cases do not start |
| faults-esp32c6, faults-esp32c5 | `loss-30.*/connects` | simulator | Now and then the stock central does not answer our advertising after a disconnect (#268). Keep this line when a run passes |
| fault-matrix | `skip (peer: pdu-relative)`, `skip (peer: peer-terminate-retx)`, `skip (peer: event-counter)` | simulator | The scripted central cannot fault the PDU after a matched one, resend LL_TERMINATE_IND, or read its event counter |
| fault-matrix, ll-brute | `skip (peer: scan-req)` | simulator | No scripted active scanner (simulator issue 5428) |
| fault-matrix | `skip (model)`, `skip (peer: peer-host)` | simulator | No power off or on during a run (simulator issue 5416) |
| fault-matrix | `LOSS/enc-start/loss10/*`, `LOSS/enc-start/loss30/*` | simulator | MIC failure or unfinished encryption under loss. The simulator resends a packet under a new sequence number where a board does not (simulator issue 4732, #30) |
| fault-matrix | `LOSS/enc-restart/*`, `PDU/enc-restart/*-LL_ENC_REQ/drop`, `PDU/enc-restart/*-LL_ENC_RSP/drop`, `PDU/enc-restart/*-LL_START_ENC_REQ/drop` | test | Encryption pause and restart does not finish even with no loss, on Espressif's controller either |
| fault-matrix | `LOSS/param-req/loss30/*`, `LOSS/phy-update/loss30/*`, `LOSS/length-update/loss30/*`, `LOSS/feature-exch/loss30/*`, `LOSS/ping/loss30/*`, `LOSS/data-md/loss10/*`, `LOSS/data-md/loss30/*`, `LOSS/data-md/corrupt30/*` | test | The run ends before the procedure finishes under this much loss |
| fault-matrix | `INST/channel-map/instant-past` | test | Espressif's controller fails it too |
| fault-matrix | `PDU/enc-start/0-LL_ENC_REQ/drop` | simulator | The same fault (simulator issue 4732, #30): our last pairing packet is acknowledged by the repeated LL_ENC_REQ, and the simulated radio sends it again as a new one, so the central ends the pairing (#223) |
| fault-matrix | `PDU/data-md/0-ATT request/drop` | controller | One response is sent twice after a lost request; may be the simulator's repeat of #30, not traced |
| ll-brute | `skip (peer: raw-adv)`, `skip (peer: peer-phy)` | simulator | The scripted peer cannot send raw advertising PDUs or change PHY (simulator issues 5497, 5498) |
| ll-brute | `skip (peer: peer-timing)` | test | The simulator can now shift one packet (simulator issue 5499, closed); the cases do not use it yet |
| ll-brute | `LL/prto/*` | test | Procedure response timeout: Espressif's controller fails or does not reach these either |
| ll-brute | `LL/seq/sn0-nesn?-md1-x?` | test | Espressif's controller fails these too |
| ll-brute | `LL/ctrl/periph/idle/03-ENC_REQ/len23`, `LL/ctrl/periph/idle/0f-CONNECTION_PARAM_REQ/len24`, `LL/ctrl/periph/idle/14-LENGTH_REQ/len9`, `LL/ctrl/periph/idle/16-PHY_REQ/len3` | controller | No reply to a control PDU that is one octet too long (#35) |
| ble-checks-esp32s3 | `* power-on` | simulator | The simulator starts with the Bluetooth core already out of reset |
| ble-checks-esp32s3 | `60008094 *`, `6002600c *`, `60026014 *`, `60026018 *`, `600c002c *` | simulator | Clock and power words differ from the board after bring-up |
| wifi-checks-esp32c3, wifi-checks-esp32s3 | `SLOT-*`, `RXL-1 *`, `INT-*` | simulator | Wi-Fi MAC transmit slots, receive list and interrupt words do not behave as on the board |
| wifi-conformance-esp32c3, wifi-conformance-esp32s3, openwifi-esp32c6 | `ACK-2`, `ACK-3` | simulator | The capture leaves out frames the medium lost, so copies cannot be counted |
| wifi-conformance-esp32c3, wifi-conformance-esp32s3, openwifi-esp32c6 | `ACK-5` | simulator | It delivers and acknowledges a scripted frame that is addressed to another station |
| openwifi-esp32c6 | `RX-3` | controller | A repeated frame is delivered twice when another traffic class came between (#175) |
| openwifi-esp32c6 | `ACK-4` | controller | A frame that gets no acknowledgement is not sent again (#151) |
| openwifi-esp32c6 | `AP-6` | test | 4 of 29 beacon timestamps are off by up to 100 us; Espressif's driver on the C6 misses the limit here too (3 of 31) |
<!-- split:end -->

Not in any suite: the S31 (no controller yet, #42), P7 to P10 of the phone sheet, and
everything `sim_faults.py` prints as `NOT TESTED`.
