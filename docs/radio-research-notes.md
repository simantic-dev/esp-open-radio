# ESP32 Radio Research Notes

**Experiments, hypotheses and corrections for the C3, S3, C6, C5 and S31**

Companion to the [radio register reference](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md). The first five sections summarise open questions. Parts A to I preserve the experiment record. Part J indexes the merged measurement log. Part K adds six S3 and C6 board studies.

## Guide to the experiment record

Start with a chip below for detailed experiments. Part J links to the full measurement log, from the first C3 boot through E272. The opening summaries explain how a question becomes a register entry.

| Part | Contents |
|---|---|
| [A. Evidence and C3 questions](#a-evidence-and-c3-questions) | Board revisions, confidence labels, BLE core names and ten unresolved C3 questions. |
| [B. S3 samples and analog blocks](#b-s3-samples-and-analog-blocks) | Capture lanes, frequency sign, tuning, block roles and candidate circuit functions. |
| [C. S3 receiver and cold start](#c-s3-receiver-and-cold-start) | Receiver corrections, RF gain, converter output, carrier searches and the measurements behind each stage. |
| [D. S3 limits and bench verification](#d-s3-limits-and-bench-verification) | The interrupted sweep, capture procedures, two-board method, counts, file inventory and unresolved questions. |
| [E. C6 analog bus and synthesiser](#e-c6-analog-bus-and-synthesiser) | Host access, power and reset order, dependencies, search behavior, carrier measurements and transmit levels. |
| [F. C6 verification and state changes](#f-c6-verification-and-state-changes) | Host example, bench controls, receiver energy, corrected write coverage and the S3 comparison. |
| [G. C5 power and link layer](#g-c5-power-and-link-layer) | Two power states, Bluetooth block assignments, packet timing, scan responses, connection events and RF level tests. |
| [H. S31 analog and MAC tests](#h-s31-analog-and-mac-tests) | Forced codes, thresholds, address windows, transmit slots, reception, register couplings and sample capture. |
| [I. Tools and sources](#i-tools-and-sources) | Host and firmware commands, examples, reading a result, attribution and revision history. |
| [J. Measurement log index](#j-measurement-log-index) | 322 linked passages in the merged lab notebook, including corrections and unnumbered work. |
| [K. S3 and C6 board studies](#k-s3-and-c6-board-studies) | Receiver phase, capture history, trigger modes, synthesiser search, RAM startup and write clock. |

### Reading historical results

Parts A–I keep the section and table numbers from the [research manuscript](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md). References to an omitted register listing or appendix use those numbers. The [register reference](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md) gives current field definitions. Each part links to the original passages and the numbered board experiments. The [raw data](https://github.com/simantic-dev/esp-open-radio/tree/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference) remain in the repository.

The records describe the firmware, board and controls used at the time. The S3 timeout example and the C6 bus instructions include the corrections in the register reference. A label such as `GUESS` or `INFERRED` marks a proposed explanation. A negative result applies to the state and measurement resolution listed. Later corrections are called out next to the affected results.

> [!WARNING]
> **Read before using the examples.** Some writes stopped the processor or left the synthesiser unresponsive. In particular, avoid setting S3 `0x61.5` bit [4] (E272). Archived sweeps describe past tests. Use the current register reference for access limits and recovery information.

## How a finding enters the register reference

A repeatable observation can support a register entry while its explanation stays open. Treat hypotheses and proposed interpretations as `INFERRED`. Reserve `MEASURED` for repeatable effects observed on hardware.

1. **State the hypothesis here.** Name the chip, register and field. Link the observation that suggested it. Describe a result that would distinguish the hypothesis from another explanation.
2. **Run the experiment on hardware.** Follow the [project controls](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/CONTRIBUTING.md#an-instrument-certifies-itself-and-every-comparison-ships-its-null). Record silicon revision, starting state, firmware, the changed input, the control without that change and repeated results. Keep simulator results separate.
3. **Link the evidence.** Add the experiment number, procedure, observations and conclusion to the [measurement log](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#the-rule-for-adding-to-this-document). Link the raw readout or capture in [docs/reference](https://github.com/simantic-dev/esp-open-radio/tree/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/reference). Mark only repeatable effects `MEASURED`.
4. **Update the reference and this note together.** Give the field, tested conditions, observed effect and experiment link in the register table or its evidence index. In these notes, link the experiment, raw data and table. If the result contradicts the hypothesis, record the correction. Leave any untested mechanism open.

### Worked example • ESP32-C5 scan response timing

The [earlier interpretation](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/open-phy-register-map.md?plain=1#L4844-L4846) proposed `BTMAC+0x654[14:10]` for the interval between a scan request and its response. Two measurements distinguish the timing intervals.

| Experiment | Field | MEASURED on ESP32-C5 rev v1.0 |
|---|---|---|
| [E215](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8734) · [Probe readings](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/reference/e215-c5-probes.txt#L166-L171) | `+0x654[14:10]` | Each count adds 4 µs from the start command to Ready. |
| [E252](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L10277) · [Sniffer readings](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/reference/e252-c5-sniffer.txt#L116-L118) | `+0x650[9:0]` | From SCAN_REQ end to SCAN_RSP start, 142 gave 147–149 µs over 58 responses. At 144 the interval was 150–151 µs over 19 responses. |

**Resolved.** [C5 Table 4-13](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/chips/esp32c5.md?plain=1#L496-L504) records the two scan response settings. The [start delay](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/chips/esp32c5.md?plain=1#L327) has its own entry. These readings alone do not establish a formula for every setting.

## 1. ESP32-C5 • Bluetooth link layer

The C5 has two adjacent Bluetooth blocks. The MAC at `0x600A1000` accepts packet commands. The baseband at `0x600A2000` has separate reset controls. Offsets below refer to the MAC.

### How does a packet start the next operation?

| Observed chain setting at `+0x200` | Measured behavior |
|---|---|
| `0x03` during the last packet | The sequence stops when the packet ends. |
| `0x07` during reception | A received packet triggers a transmission. |
| `0x07` before transmission | The packet repeats. |
| `0x0B` before transmission | Reception follows transmission. |

**INFERRED.** After disable, bit 2 may select a transmit start and bit 3 a receive start. The combinations support that reading. They leave open how either bit behaves without the two low bits set. To test each assignment, hold the other bits fixed and compare the next event with and without that bit. Table 7-25 lists the tested combinations.

### What does the packet timer count?

| Field | Observation in E215 | Proposed interpretation |
|---|---|---|
| `+0x514[25:24]` | Relative to 0, setting 1 delays both Address and End by 8 µs. Setting 3 adds 2 µs. Setting 2 gives the original timing. | Preamble format |
| `+0x518[15:8]` | End moves 8 µs later per count. | Fixed payload byte count |
| `+0x518[7:0]` | With length `0x25` and field value `0x20`, End occurs after the header. | Maximum permitted length |

Timing alone leaves the transmitted bit pattern unresolved. An independent decode at each setting would distinguish a changed packet from a delay inside the MAC.

**Records** · [E215](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8734) · [E218](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8944) · [E252](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L10277) · [Earlier C5 field assignments](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4882-L5004)

## 2. ESP32-S3 • Oscillator and receiver

### Why does the tuning range move after startup?

The same board returned different coarse codes depending on its starting state. The cold-start column gives the search output. The last column gives the range of codes over which a carrier locked after PHY initialization. All codes are hexadecimal with the upper bit excluded.

| Cold-start target | Held code | Initialized carrier | Locked code range |
|---|---|---|---|
| 2437.5 MHz | `7F`, the search ceiling | 2437 MHz | `38` to `52` |
| 2475 MHz | `6B` | 2475 MHz | `22` to `37` |

**INFERRED.** Another control outside blocks `0x62` and `0x63` shifts the oscillator range during initialization. A different comparison ratio in the search could also explain the shift. The cold-start reading alone cannot establish the oscillator frequency or lock.

### What produces the 30 MHz tuning interval?

With the fractional contribution disabled, the measured carriers were 2430 MHz and 2460 MHz on the two channels tested. The 30 MHz spacing is three quarters of the 40 MHz crystal frequency.

**INFERRED.** An internal oscillator could run at four thirds of the carrier frequency, with a divider producing the observed RF output. Only the carrier was measured. The same spacing can arise from other clock arrangements.

### Which circuits change the samples?

| Measured effect | Working interpretation | Remaining question |
|---|---|---|
| `0x64.5[4]` and `0x64.8[2]` each drop the reported index to zero and flatten the noise spectrum. | Each controls a receive stage. | Which stage changes, and where does the remaining noise enter? |
| Bits in `0x65` affect the received samples. Five bits in register 0 suppress the transmitted tone. | The block supplies clocks to both converters. | Does either converter clock change directly? |
| Inverting the 32 bits of `0x67` registers 28–31 individually changes the measured packet level by less than 1 dB. | The four bytes could correct carrier leakage or I/Q imbalance. | Do the carrier leakage and image level change? A packet-level reading cannot resolve this. |

**Records** · [E246](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L9805) · [E247](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L9905) · [E249](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L10095) · [Cold-start readback](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-synth-cold.txt#L8-L14) · [RF block notes](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L700-L707)

## 3. ESP32-C6 • Frequency and gain

### Does the oscillator code set the carrier directly?

At a 2432 MHz target, every fourth coarse code from `A4` through `B8` kept the measured carrier within 0.3 kHz of the target. The behavior changed outside that range.

| `0x62.1` code | Carrier error | State |
|---|---|---|
| `9C` | 14.2 MHz high | Unlocked |
| `A0` | 8.0 MHz high | Unlocked |
| `A4` through `B8`, every fourth code | At most 0.3 kHz | Locked |
| `BC` | 9.4 MHz low | Unlocked |

**INFERRED.** The code changes the oscillator's coarse setting and the loop compensates while it can lock. The first two readings suggest about 1.6 MHz per code in that region. Applying this slope inside the locked range would give an incorrect carrier prediction.

### Do the RF and baseband clocks share a trim?

Changing individual bits 0, 1 and 2 of `0x61.7` moved the carrier by 0.6, 1.4 and 3.5 kHz respectively. The synthesiser register readbacks stayed the same.

**INFERRED.** These bits adjust a reference shared by the radio and baseband clocks. A corresponding shift in the baseband clock would support this reading. That frequency was not measured.

### Which transmit stage is affected?

Six bits of `0x6B` changed transmitted tone level by at least 2 dB. The receive measurement showed no change for those bits. The published power control is named `XPD_TXRF_I2C`.

**INFERRED.** The block contains gain or bias adjustments for a transmit amplifier. The observations narrow the effect to transmission under the tested conditions. They leave the specific stage and mechanism open.

> **Scope.** The lock interval belongs to this board at the measured operating point. It does not establish a reset range or a tuning rule for the C5.

**Records** · [E247](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L9905) · [E271](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L10623) · [Carrier measurements](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L3721-L3732) · [Block observations](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L3110-L3118)

## 4. ESP32-C5 and S31 • Analog controls

### C5 • What changes on select 5 after cycling power?

The E182 zero reads depend on the starting state. In [two ROM sessions](reference/c5-selects.txt) on one C5 v1.0, we scanned IDs `0x60`–`0x6F` at offsets 0–15 before changing power. On select 5 only `0x68` returned data distinct from `FF`. Select 4 returned `FF` for `0x68`. Select 12 returned zeros throughout the scans.

Run [c5_selects.py](../tools/trace/c5_selects.py) with the port, then again with the port and `reverse`. Both runs rewrote `FF800000` unchanged, then held a lower power word for at least 2 ms before restoring `FF800000`. The forward run used `04000000` and the reverse run used `7F800000` (bit 31 alone cleared). Both lost the repeating `0x68` pattern. A prior application may affect entry state. These reads establish neither reset defaults nor write aliases.

After each cycle we inverted and restored 16 front-end clock and reset bits individually, reversing order on the second pass. Across 32 toggles and 32 restores, `0x62` offsets 0–15 stayed zero on selects 5 and 12. Block `0x63` offsets 4–5 read `66 67` before and after every sample. The probe made no analog byte writes. The follow-up below restores access. Reproducing the entry state and identifying the RF function remain open in [#213](https://github.com/simantic-dev/esp-open-radio/issues/213).

**C5 v1.0 follow-up.** Run each probe below in a separate ROM session with `PORT`, then with `PORT reverse`. Each resets the board and uses no external GPIO. Entry may retain application state. Restoring a target byte does not restore all dependent bytes.

- [Power isolation](../tools/trace/c5_power.py) ([log](reference/c5-power.txt)). In both orders, cycling bit 24 cleared then restored a response on `0x6E`, and bit 28 did the same on `0x6B`. Bit 31 was always last. The extended runs covered every bit at `0x63` offsets 0–7 after cycling bit 31. All 128 changes held. Neither `0x68` offsets 0–7 nor the control at `0x60` offset 0 responded on select 5. The first three bytes of `0x62` stayed zero on selects 5 and 12.
- [Write test](../tools/trace/c5_window.py) ([log](reference/c5-window.txt)). Across both orders, 80 of 128 single-bit changes held at `0x68`. The first eight bytes matched offsets 32–39 after each change. Only the offset 0 bit 4 trial in each order left a different eight-byte row after restoring the target. Section 7.2.2 of the [register map](open-phy-register-map.md#722-block-0x68-select-5-write-effects) gives the values. A repeatable response from a fresh power-on still needs verification.
- [Offset 0 trigger](../tools/trace/c5_trigger.py) ([log](reference/c5-trigger.txt)). With offset 7 set to each value from `00` to `0F`, writing `20 → 30` at offset 0 produced matching pairs at offsets 2–3 in 12 of 16 cases across two orders. The other four differed by one count in one byte. With offset 6 bit 6 set and offset 7 at `08`, all 32 paired trials returned `1F 1F` despite changes to the low five bits of offsets 5 and 6. An earlier effect at offset 4 bit 0 failed to repeat in the extended runs. Its function remains open.
- [Recovery search](../tools/trace/c5_recover.py) ([log](reference/c5-recover.txt)). Back-to-back host writes and two power-up orders left select 5 at zero. We skipped variable offsets 9–13, including offset 12 which varied across cycles. Of 152 bits tested twice at `0x63`, only offset 19 bits 0 and 1 changed the sampled select 5 or 12 responses.
- [Select scans](../tools/trace/c5_routes.py) ([log](reference/c5-routes.txt)). After cycling bit 31, writing `11`, `12` or `13` to offset 19 enabled `0x68`, `0x65` or both. We checked IDs `60`–`6F` on both selects with full power, then checked the two windows with only bits 31 and 26 set. All 128 code trials on `0x65` reproduced the offset 3 behavior in [Section 7.2.4](open-phy-register-map.md#724-block-0x65-select-12).
- [C5 passive listener after power removal](../experiments/c5listen/README.md#listening-after-power-removal) ([log](reference/c5-cold-listen.txt)). The first RAM image after a separate power cut confirmed the USB reload results with reset reason `01` in both ROM and RAM. With TXRF off and no PHY startup call, bit 28 at `0x600A001C` let a channel request reach DONE. In receive windows DONE was high at READY and END and low after disable. With bit 29 added it could remain high after disable. The requested channel appeared at BTBB +0x06C, while the first READY sample in each group still showed `66 67` at `0x63` offsets 4–5. No packet was decoded.
- [C5 bit 29 during passive reception](../experiments/c5listen/README.md#bit-29-during-passive-reception) ([log](reference/c5-transition.txt)). Normal controls verified 408 packets after PHY startup and 410 across a USB reload. Setting bit 29 suppressed address matches in both runs. On channel 39 the analog pair stayed equal from before RX to READY even during successful reception.
- [C5 channel-control bit 26](../experiments/c5listen/README.md#channel-control-bit-26). At RX power `EC000000`, alternating `50000000` and `54000000` at `0x600A001C` gave 0 and 329 verified advertisements in 480 windows each [after prior PHY startup](reference/c5-rx-channel.txt). [After power removal](reference/c5-rx-cold-pair.txt), neither word gave a match. The [power series](reference/c5-rx-power.txt) separates cycling analog power from removing board power.
- [C5 signed receive offset](../experiments/c5listen/OFFSET.md). The [channel readback](reference/c5-channel-offset.txt) at `0x600A0020[14:8]` followed the BTMAC input plus the signed correction at `0x600A001C[27:24]` modulo 128. [Compensation on the board](reference/c5-channel-sum.txt) restored packet reception with bit 26 clear after PHY startup. The [manual request and clock controls](reference/c5-channel-request.txt) did not move the analog marker before PHY startup.
- [C5 front-end clock and channel controls](../experiments/c5listen/GAIN.md) ([log](reference/c5-rx-gain.txt)). After PHY startup, clearing the FE ADC clock stopped address matches in 240 windows. The channel sum and analog reference checks still passed. Writing only `0x180` to `0x600A0034` reproduced the channel 39 analog change but gave no verified packets. [After power removal](../experiments/c5listen/GAIN.md#power-on-and-two-usb-reloads), the same word gave no change. Both manual markers held at READY across 792 follow-up windows.
- [C5 channel memory and timing](../experiments/c5listen/TIMING.md). Without PHY startup, [explicit I²C1 bursts](reference/c5-rx-memory.txt) changed the low byte through all 64 slots. Staging a pair gave the requested value at READY in 1,440/1,440 windows and zero matches. The selector at `0x600AF038[0]` exposed 832 independently tested bytes on a four-byte stride. [Timing measurements](reference/c5-rx-timing.txt) separate hardware request delays from direct software reads.

| Known C5 block | Select | Required power bit | First four bytes powered | Unpowered |
|---|---|---|---|---|
| `0x63` | 4 | 31 | `1B AB 01 96` | `00 00 00 00` |
| `0x6B` | 3 | 28 | `00 02 36 BB` | `00 00 00 00` |

These readings were taken with `PERIF_I2C_RSTB` [26] high. A known block can read zero when unpowered. To identify a silent select, a repeatable change with a specific control would provide stronger evidence than the idle byte.

### S31 • Does the three-level result close a feedback loop?

In block `0x62`, register 12 bits [3:2] report 0, 1 or 2. The transitions depend on the forced code and the settings of other fields. Three output registers can each report an internal result or a value selected by software.

**INFERRED.** The three outputs hold calibration results, and the three-level field indicates which direction to adjust a code. A threshold crossing alone cannot establish that hardware uses the field in a feedback loop.

| Observation | What remains open |
|---|---|
| The threshold changed between E187 and E188. | Which settings reproduce the transition across starts? |
| Register 7 changed between consecutive reads under one control setting. | Does the live value track a search, a clock or another process? |

**Records** · [E182](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8049) · [E187](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8136) · [E188](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8153) · [C5 readback](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md#721-readback-after-switching-power) · [S31 notes](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5462-L5506)

## 5. Wi-Fi and Bluetooth • Unassigned fields

### S31 • Is the transmit slot waiting for a frame length?

| Slot 0 `+0xCFC[11:0]` | Observed result after the trigger |
|---|---|
| Zero | The status bit and interrupt bit 19 assert immediately. |
| Nonzero | Neither asserts immediately. One second later the status is still clear and interrupt bit 26 is set. |

**INFERRED.** The low twelve bits encode frame length. The observation separates zero from nonzero. It gives no byte count. The sniffer detected no frame from the board. To verify a length field, compare decoded frame sizes at two nonzero values with the same buffer.

### S31 • Does the receiver use a descriptor list?

Writing `+0x304` changes all 32 bits of `+0x300` to match. Setting `+0xC00[4]` clears the latter. A RAM buffer remained unchanged in the single-bit reception tests.

**INFERRED.** The pair holds the base and current addresses of a receive list. A copy operation between two registers also fits the observed reads. Evidence of a buffer write and pointer advance would help distinguish these explanations.

### C3 and S3 • Which names carry over from the public layout?

The Bluetooth core at `0x60031000` returns version `0x09001B00` at `+0x004` on both chips. An earlier public layout puts core control at `+0x000` and configuration at `+0x008`. The names `RWBLECNTL` and `RWBLECONF` are tentative on this version.

The C3 and S3 also differ at RF offsets `+0x3FC`, `+0x7FC`, `+0xB84` and `+0xFFC`. The values resemble revision stamps. Their encoding and purpose remain unverified.

> **Reading the notes.** Each hypothesis describes a possible mechanism. Use the [register reference](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md) for measured fields and access conditions. The [earlier manuscript](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md) preserves the longer reasoning, including interpretations since revised.

**Records** · [E181](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8029) · [E195](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8249) · [E196](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8264) · [E197](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md?plain=1#L8277) · [Bluetooth layout](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L324-L339) · [RF comparison](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L521-L538)

## A. Evidence and C3 questions

Board revisions, confidence labels, BLE core names and ten unresolved C3 questions.

**Experiments** · [E176](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L7948) · [E178](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L7960) · [E179](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L7990) · [E180](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8011)

**Manuscript** · [Lines 42–53](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L42-L53) · [Lines 80–118](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L80-L118) · [Lines 324–340](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L324-L340) · [Lines 429–448](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L429-L448)

**Table 1-1: Chips, boards and coverage**

| Chip | Board measured | Silicon revision | Coverage in this revision |
|---|---|---|---|
| ESP32-C3 | QFN32 devkit | v0.4 | analog bus, power controls, defaults, writable bits, memory-mapped radio pages, Bluetooth LE baseband core |
| ESP32-S3 | QFN56 devkit | v0.2 | Bluetooth LE baseband, sample capture, analog blocks, synthesiser and receiver corrections (5.6) |
| ESP32-C6 | QFN40 devkit | v0.2 | nine analog blocks, reset values and synthesiser (6.6), Bluetooth registers and Wi-Fi MAC |
| ESP32-C5 | devkit | v1.0 | analog bus, power controls and readback of three RF blocks (7.2.1), Wi-Fi MAC, Bluetooth MAC, baseband and timer (7.6) |
| ESP32-S31 | Korvo-1 V1.1 | v0.0 | analog bus, power controls, writable bits, modem window layout, Bluetooth MAC (link layer core), Wi-Fi MAC block |

The tables describe specific boards and silicon revisions. Individual experiments list their test conditions. Results can vary across boards.

### 2.3 How it was measured

Everything in this document comes from three sources:

1. **Published names.** Register and field names in capitals are from ESP-IDF's public headers.
2. **Our own reads and writes on our own boards.** Most of it from a host computer over USB with the chip in download
   mode and no firmware running (`tools/phy_poke.py`); the rest from firmware written for this project. Section 9 shows
   the tools and the exact commands.

3. **Addresses claimed by the ESP-SDR project** (ESPARGOS/esp-sdr) for the sample capture engine of the S3 and S31, each
   tested by our own writes (E223, E224).

No register here was found by disassembling a vendor binary. The samples of the capture engine were taken with the vendor's
receive test running, and the sections say so.

### 2.4 What this document is not

It is not a description of the vendor's calibration algorithm, and it does not yet say what most bits mean. It records
behaviour: reachability, reset state, writability. Each chapter ends with the open items for that chip.

### 3. Conventions

**Table 3-1: Terms and confidence tags**

| Term | Meaning |
|---|---|
| `0x62`, block 0x62 | an analog block, by its address on the internal analog bus |
| select bit | the bit that routes the analog master to one block |
| Default | the value after the block's power control is switched off and on |
| Writable bits | the mask that held `ff` and then `00` when written from the host |
| MEASURED | observed on the board named in section 1 |
| INFERRED | concluded from measurements or from published names, not observed directly |
| GUESS | an interpretation that has not been tested |
| NOT MEASURED | open; nothing should be assumed |
| HW QUIRK | a measured behaviour a reader would not expect |
| E176, E178 ... E210 | entries in the project's measurement log (Section 10) |

Addresses and register values are hexadecimal with a `0x` prefix; byte dumps are plain hexadecimal bytes. Bits are written `[msb:lsb]` or `[n]`; bit 0 is the least significant. Every table is numbered by chapter.

### C3 controller identification

### 4.4 Bluetooth LE baseband core

The link layer hardware on the ESP32-C3 is a baseband core at `0x60031000`. It is not driven a packet at a time. Software describes a radio event in shared memory and gives the core a start time. The core runs the event (transmit, receive, access-address match, CRC, whitening) and raises an interrupt. The ESP32-S3 rev v0.2 carries the same core at the same address (measured for the controller, not re-measured for this document).

The register layout below `+0x0B0` follows the RivieraWaves RW-BLE core as documented in public datasheets of other licensees of that core. `docs/rw-ble-registers.md` in the repository transcribes it at bitfield level. Everything marked MEASURED was established on the ESP32-C3 by project firmware and differs from, or is absent from, those datasheets.

#### 4.4.1 Identification and control

**Table 4-11: Identification and control registers**

| Offset | Register | Access | Description | Confidence |
|---|---|---|---|---|
| `+0x000` | `RWBLECNTL` | R/W | Core control (public layout) | INFERRED |
| `+0x004` | `VERSION` | RO | Reads `0x09001B00` on the C3 and the S3. The documented parts report an older type | MEASURED |
| `+0x008` | `RWBLECONF` | RO | Configuration (public layout) | INFERRED |
| `+0x060` | `ERRORTYPESTAT` | RO | Error status. Measured: bits [4] and [22] on an exchange-memory access error; bit [21] then bit [9] when an event reaches the air with an unmapped memory block | MEASURED (bit behaviour) |

> [!NOTE]
> The open items below describe the original C3 tests. The write that stopped the board in E176 was never isolated in that test.

### 4.5 Open items

> [!WARNING]
> A pulse froze the board (E176). It is an open item.

**Table 4-18: Open items**

| Item | Block | Open question | Evidence |
|---|---|---|---|
| 1 | Memory-mapped radio words | Writes to any word: which bits of the front-end and RF words are writable, and what they do. Nothing has been written there by this project |  |
| 2 | Front-end words `+0x104` / `+0x110` | They look like an indirect port (a command word and a busy or data word). What it addresses is unknown |  |
| 3 | Block 0x62 | What makes the synthesiser act on a new setting, and what status registers 5, 6, 7 and 12 report |  |
| 4 | Blocks 0x65 and 0x67 | Read only so far. The purpose of 0x65 is unknown |  |
| 5 | Block 0x67, RF and baseband words | Registers 32 to 63 of block 0x67, and what the RF and baseband words do: they have cold values here and nothing else |  |
| 6 | `0x60011000`, `0x60033000`, `0x60035000` | Cold values only. Which of these belong to the radio and which to the link layer's core is not sorted |  |
| 7 | All | Behaviour under a running radio. Everything here is at rest: no transmit, no receive, no channel change, no temperature change, one board |  |
| 8 | BLE core from the host | What download mode lacks for `0x60031000` to answer |  |
| 9 |  | The pulse that froze the board | E176 |
| 10 | Baseband core | Registers `+0x0F0`, `+0x32C`, `+0x38C`, and every register above `+0x0B0` not listed in 4.4 |  |

## B. S3 samples and analog blocks

Capture lanes, frequency sign, tuning, block roles and candidate circuit functions.

**Experiments** · [E181](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8029) · [E208](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8518) · [E210](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8590) · [E225](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9167) · [E244](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9644) · [E246](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9821) · [E247](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9938)

**Manuscript** · [Lines 521–544](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L521-L544) · [Lines 592–615](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L592-L615) · [Lines 646–870](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L646-L870) · [Lines 906–1320](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L906-L1320)

> [!NOTE]
> The words called dates or revision stamps in the original comparisons are identified by offset and value only. Their encoding has not been verified.

### 5.3 Memory-mapped blocks

#### 5.3.1 Pages and comparison with the ESP32-C3

**Table 5-4: Memory-mapped pages, ESP32-S3 against ESP32-C3**

| Page | Description | Non-zero words, S3 | Non-zero words, C3 | Same address | Same value |
|---|---|---|---|---|---|
| `0x60006000` | Front end (repeats every `0x200`) | 41 | 41 | 41 | 41 |
| `0x6001C000` | RF | 193 | 193 | 193 | 163 |
| `0x6001D000` | Not identified | 35 | 34 | 34 | 29 |
| `0x60011000` | Bluetooth baseband | 552 | 552 | 552 | 536 |
| `0x60033000` | Wi-Fi MAC (Section 5.5) | 76 | 78 | 76 | 75 |
| `0x60035000` | Not identified | 52 | 56 | 52 | 44 |
| `0x60005000` | Not identified | 0 | 0 | none | none |

The words at the end of each quarter of the RF page (`+0x3FC`, `+0x7FC`, `+0xB84`, `+0xFFC`) and `0x6001D3FC` differ
between the chips and look like revision stamps (GUESS).

> [!NOTE]
> The S3 column is from power-on (E210). The C3 column was read after an application and a chip reset. On the S3 such a
> reset leaves application state in 18 words (`0x6001C050`, `0x6001D090`, four in `0x60033000`, twelve in
> `0x60035000`), so the C3 counts for the last two pages may include a few such words.

#### 5.5.2 Transmit slots and interrupts

**Table 5-6: Transmit slot, interrupt and counter registers (host measurements)**

| Function | Offset / Register | Description | Confidence | Evidence |
|---|---|---|---|---|
| Transmit slot n (0..7) | two words `+0xCCC`, `+0xCD0`, each + 8 × n | Masks `0xFF3FFFFF`, `0xFFFFFFFF` | MEASURED | E204 |
| Slot trigger | bit [21] of `+0xCD0` + 8 × n | Sets bit 23 − n of `+0xCA8`; bits 0 to 29 each tried alone | MEASURED | E204 |
| Slot status and clear | `+0xCA8` bits [23:16], clear `+0xCA4` | `+0xCAC` does not clear | MEASURED | E204 |
| Interrupt group | raw `+0xC38`, enable `+0xC34`, masked `+0xC3C`, clear `+0xC40` | `0x1FA8FFFF` writable; bit [19] raised by a slot trigger; `+0xC30` has the same mask and did not gate the masked word | MEASURED | E204 |
| Other raw-interrupt sources | `+0xC50` (bit [3]), trigger of slot 1 (bit [26]) | Function unknown | MEASURED | E204 |
| Running counter | `+0xD4C` | Changes between two reads | MEASURED | E204 |

The transmit-slot and interrupt layout is older than that of the C6 and matches neither it nor the original-ESP32 offsets
published by esp32-open-mac. The receive side does match the ESP32. The following are at the ESP32 offsets on the S3 and
C3 (blob MMIO scan; on the C3, esp32-open-mac with only the base address changed receives beacons in the simulator):

- the RX descriptor list base/next/last at `+0x088`/`+0x08C`/`+0x090` (the C6 has them 4 lower);
- the `+0x084` reload strobe;
- the address filters at `+0x000`/`+0x040`, with masks at `+0x020`/`+0x024` (enable bit [16]) and ACK enable `+0x064`.

The mechanism (trigger bit [21], interrupt bit [19], reversed status bits, write-one-to-clear neighbours) is the same on
all four chips measured.

> [!NOTE]
> The [early lane assignment](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L1961-L1968) used I and Q as physical labels. [E247](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9938) establishes the sign of the chosen decoding order. Section 5.5.7 explains what the experiment can distinguish.

#### 5.5.6 Sample capture

The Wi-Fi MAC block can write a run of words into a bank of internal RAM. It runs in download mode with no firmware (E223);
with no radio path on, every word it writes is zero. With the vendor receive test running the words are receiver samples
(E225).

**Table 5-8: Sample capture registers**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| Wi-Fi MAC `+0xD5C` | [14:0] | Number of words to write. 0: writes the whole bank and does not complete | MEASURED |
| | [16:15] | Rate: 0 = 80, 1 = 40, 2 and 3 = 16 words per microsecond | MEASURED |
| | [18] | Set by the hardware when the count is reached. Not writable | MEASURED |
| | [19] | Trigger: written 1 then 0 | MEASURED |
| | [28], [30] | Either set: the trigger writes nothing | MEASURED |
| | [31] | Enable: clear, nothing is written | MEASURED |
| Wi-Fi MAC `+0xD60` | [14:0] | Write index: the number of words written. Read only; 0 once the control word is 0 | MEASURED |
| `0x600C101C` `SENSITIVE_INTERNAL_SRAM_USAGE_3_REG` | [0] | `INTERNAL_SRAM_MAC_DUMP_USAGE`: hands `0x3FCB0000` to the capture | MEASURED |
| | [1] | Hands `0x3FCC0000` to the capture | MEASURED |
| | [2] | Hands `0x3FCD0000` to the capture. Stops the ROM loader | MEASURED |
| | [3] | Stops the ROM loader. Bank `0x3FCE0000` | INFERRED |
| Wi-Fi MAC `+0xD90` | [5:0], [11:6], [17:12], [23:18] | Byte lane written to byte 0, 1, 2, 3 of each word, one of 64 each | MEASURED |
| Sample word, lanes 0, 1, 2, 3 | [9:0], [19:10] | Two signed 10-bit fields. Our tools call them I and Q in that order (Section 5.5.7) | MEASURED (values), names by convention |
| | [27:20] | Steps with the signal level: the gain index | INFERRED |

> [!WARNING]
> **HW QUIRK.** While a bank is handed over, the CPU does not read that RAM. Clear the bit before reading the capture.

#### 5.5.7 Sample order and frequency sign

With `0x60033D90` set to `0x000C2040`, sign-extend bits [9:0] and [19:10] separately. Call them
`lo` and `hi`. The `g` command treats `lo` as I and `hi` as Q. Its complex sample is `z = lo + j*hi`.

With this convention, a tone below the receiver centre gives a positive offset. In E247 the S3
on channel 6 measured a channel 5 tone at +5019.78 kHz and a channel 7 tone at -4979.46 kHz
(medians of ten captures each, Table 5-39). The difference from 5 MHz includes crystal error.

Swapping the fields gives `hi + j*lo = j*conj(z)`. Power is unchanged. Frequency offsets and
phase differences reverse sign. The measurements establish the sign for this decoding order.
They do not identify which physical mixer drives each field. The placement of the capture tap
after the 20 MHz channel filter is inferred (E225).

### 5.6 Analog side: every analog, front-end and RF register, and what each bit does to a running receiver

This section covers E244, E246, E247, E248, E249, E269, E270 and E272. Sections 5.1 to 5.3 are the earlier host measurements (E181, E208 to E210).

**Table 5-8a: The analog side in plain words.** One row per block. MEASURED means the role follows from an effect
measured on air; PUBLISHED that ESP-IDF names it; GUESS that it is our reading of the evidence and nothing measured
separates it from another reading. The last three columns count the block's writable bits: those with an effect in at
least one on-air test (the receiver's samples, E246; the carrier's frequency and level, E247; the level of a sent
packet, E247; the vendor's transmitted tone, E249), those tested with none, and those not tested. The tests ran on
top of the vendor's bring-up, one bit at a time. Counted by [`tools/trace/e268_tables.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e268_tables.py) from the raw files.

| Block | What it does | How sure | Evidence | Effect | None seen in the state tested | Not tested |
|---|---|---|---|---|---|---|
| `0x62` | Synthesiser: the oscillator. Its enable, its coarse tuning code, the search that finds the code | MEASURED | carrier moves 1.45 MHz a code and vanishes without the enable (5.6.3.6); the code follows our target from a cold start (5.6.6.8) | 9 | 63 | 0 |
| `0x63` | Synthesiser: the divider that sets the frequency. A 16-bit fraction and a whole part, in units of 30 MHz | MEASURED | every bit of the word moves the carrier by its binary weight, to 0.1 kHz (5.6.3.6) | 27 | 21 | 0 |
| `0x64` | Receive chain between antenna and converter: amplifier, mixer, filter. Which bit belongs to which stage is not separated | GUESS for the stages; MEASURED that it is receive only | 7 bits change received samples, none changes a transmitted tone; power bit named `RFRX_PBUS_PU` (5.6.4.1) | 7 | 73 | 0 |
| `0x65` | Clocks of the two converters, receive and transmit | GUESS, well supported | 7 bits change received samples; 5 bits of register 0 take the transmitted tone away; power bit named `CKGEN_I2C_PU` (5.6.4.2, 5.6.6.8) | 7 | 17 | 0 |
| `0x67` | Tables and trims: three tables of sixteen entries looked up by the receive gain index, and a few mode bits used by receive and transmit | MEASURED for entry 4 of the third table and for five bits; GUESS for the rest of the tables | one entry acts at the gain index that selects it (5.6.6.7); `0x67.0` [6], `0x67.2` [3], [5] cost a sent packet 11 dB or more (5.6.4.4) | 8 | 448 | 0 |
| `0x6A` | Bias and references for the radio blocks | GUESS, well supported | 14 bits change received samples, `0x6A.1` [3] takes the transmitted tone away, two bits reach the synthesiser's status at rest (5.6.5.4, 5.6.3.3) | 14 | 36 | 0 |
| `0x6B` | Transmit amplifier chain: gain and bias trims | MEASURED that it is transmit only; GUESS which stage | 18 bits move a sent packet's level by 1 to 3.7 dB, none changes received samples; power bit named `TXRF_I2C_PU` (5.6.4.4) | 18 | 70 | 0 |
| `0x61` | Low-power bias and the brown-out detector | PUBLISHED | `regi2c_lp_bias.h`, `regi2c_brownout.h`; 5 bits change received samples; three registers hold a bit that stops the chip (5.6.5.1) | 5 | 51 | 0 |
| `0x66` | System PLL: the 480 MHz clock of the digital side, and the divider that clocks the receive converter | PUBLISHED | `regi2c_bbpll.h`; `RSTB_DIV_ADC` stops the converter, `BBADC_INPUT_SHORT` shorts its input (5.6.5.2, 5.6.6.7) | 8 | 64 | 0 |
| `0x69` | SAR converters (the ADC pins) and the temperature sensor. Not part of the radio | PUBLISHED | `regi2c_saradc.h`; no bit acts on the receiver or on a tone | 0 | 72 | 0 |
| `0x6D` | Regulators of the digital supplies | PUBLISHED | `regi2c_dig_reg.h`; no bit acts on the receiver or on a tone; one register holds a bit that stops the chip | 0 | 92 | 0 |
| all eleven | | | | 103 | 1007 | 0 |
| Front end, `0x60006000` | Digital side of both paths: receive DC and I/Q corrections and level, the transmit baseband's level fields, the test tone, and the port that switches transmit | MEASURED | 48 bits change received samples (5.6.6.1); 40 move the transmitted tone (5.6.6.8) | | | |
| RF page, `0x6001C000` | Receive gain control: the gain index and what it is looked up in | MEASURED for the index, GUESS for the tables | 17 bits change received samples, most through the gain index (5.6.6.6); none moves a transmitted tone | | | |
| The 40 MHz crystal | Reference of both PLLs | not found | no register that trims it has been identified on this chip | | | |

"None seen" is a statement about one state: the radio already running after the vendor's bring-up, on one channel,
one bit at a time. It is not "does nothing". Section 5.6.6.9 has bits that show nothing in that state and stop the
synthesiser from our cold start, and the reverse (Table 5-35g); seven bits counted here as none seen move the cold
synthesiser's code. A bit can also act only together with another, only in a state not tested (another
channel, another gain index, transmit at full power), or below the thresholds (4 of 4 runs outside the noise range for
the receiver, 1 kHz or 2 dB for the carrier, 1 dB for a packet, 6 dB for the tone). The sign of a bit is not recorded
where the vendor's code held the register.

#### 5.6.1 Overview and scope

This section describes the analog side of the ESP32-S3 radio as far as it has been measured: the eleven blocks on the
internal analog bus, the front-end page at `0x60006000`, the RF page at `0x6001C000`, how they are powered, reset and
reached, which bits hold a write, which registers follow which, and what each bit does to the samples of a running
receiver. The vendor publishes field names for four of the eleven blocks and nothing for the rest; its PHY library is closed.

It is a map and a set of measured effects, not yet a replacement for the vendor's bring-up. The receiver whose samples
are used here is started by the vendor PHY library through ESP-IDF's public RF test calls. What that library wrote into a
register is never given: every value in this section is a power-on default or one written by us, and every effect is
that of our own single-bit write, restored afterwards.

To start: Section 5.6.2.2 is the bus transaction, Section 5.6.6.3 the receive corrections, Section 5.6.12 lists every register and
word with what each bit did.

##### 5.6.1.1 Status summary

**Table 5-9: What has been measured**

| Subject | Result | Section | Confidence |
|---|---|---|---|
| Analog bus: blocks, select bits, command word | 11 blocks answer; read and write from the host and from firmware | 5.6.2.2 | MEASURED |
| Two bus masters and the routing word | `ANA_CONFIG2` bits [16:4] hand each block to one of two command words | 5.6.2.2 | MEASURED |
| Power bits, cold start, three kinds of reset | Clearing a power bit returns its blocks to their defaults | 5.6.2.3 | MEASURED |
| Power-on value and writable bits of every analog register | 154 registers, bit by bit; two boards agree on every writable register | 5.6.3, 5.6.4, 5.6.5, 5.6.12 | MEASURED |
| Which register follows which, at rest | 1115 holding bits inverted one at a time against 432 observers | 5.6.3.3, 5.6.5, 5.6.12 | MEASURED |
| Synthesiser tuning loop from our own writes | Runs after a cold start, follows our frequency word and whole part (the code in use falls by 8 for 7.5 MHz), holds by one bit; reaches targets from about 2455 MHz up in that state | 5.6.3.4, 5.6.6.8 | MEASURED |
| Every analog bit against a running receiver | see Table 5-37 | 5.6.3.5, 5.6.4, 5.6.5 | MEASURED |
| Every front-end bit against a running receiver | see Table 5-37 | 5.6.6 | MEASURED |
| Receive DC offset: switch and codes | Switch `+0x104` [28]; two binary-weighted codes in `+0x078` | 5.6.6.3 | MEASURED |
| Receive I/Q imbalance correction | Switch `+0x07C` [27]; what it does to I and Q measured with a known step; balance bits `+0x078` [30:28], `+0x070` [20]; per-path fields in `+0x074` | 5.6.6.3 | MEASURED |
| Receive chain enables, gain and bias bits in the analog blocks | bits of `0x61`, `0x62`, `0x64`, `0x65`, `0x67`, `0x6A`, each with its effect | 5.6.4, 5.6.5 | MEASURED |
| Select bit of block `0x61` | `ANA_CONFIG` [22] | 5.6.5.1 | MEASURED |
| Which bits differ between idle, receive and a transmitted tone | positions only | 5.6.6.5 | MEASURED |
| Carrier frequency against the registers | 30 MHz x (N + word / 65536): word in `0x63.4` and `0x63.5`, N = 80 + `0x63.3` [1:0]; coarse code `0x62.1`; the loop holds over 20 MHz | 5.6.3.6 | MEASURED (with the vendor's bring-up running) |
| Transmit-side effect of the calibration registers | see Section 5.6.4.4 | 5.6.4.4 | MEASURED (with the vendor's bring-up running) |
| From our own cold start, no vendor PHY call: the baseband switch, a gain index held by us, the converter delivering | `WIFI_BB_CFG` [1]; `RF+0x02C` [23] with [30:24]; 16 to 19 of 128 indices show the converter's small steps | 5.6.6.7 | MEASURED |
| DC codes found by our own search, on that cold chain | mean brought from -62..-56 and +47..+66 to within 2.1 counts of zero, five cold starts | 5.6.6.7 | MEASURED |
| A signal received with no vendor call | not reached: a tone that the vendor's receiver sees 27 dB above its noise changes nothing in any state tried | 5.6.6.7 | MEASURED (negative) |
| What the vendor's transmitted tone depends on | 40 front-end bits and 36 analog bits move it by 6 dB or more; no bit of the RF page (2577) or of `0x6001D000` (703) | 5.6.6.8 | MEASURED (with the vendor's bring-up running) |
| A carrier sent with no vendor call | not reached: single bits (3122), groups of up to 14 bits in every combination, and the vendor tone state's own contents of 3668 words written into three other states all leave the air silent | 5.6.6.8 | MEASURED (negative) |

##### 5.6.1.2 What still depends on vendor calls

> [!WARNING]
> The analog bus, the power bits and every register in this section are reached with our own writes. A working
> receiver is not: the live measurements run on top of the vendor PHY library.

**Table 5-10: Vendor calls used**

| Call | Needed for | What is known |
|---|---|---|
| none | everything in Sections 5.6.2 to 5.6.5 marked "at rest", from download mode | The chip's ROM loader only |
| ESP-IDF start-up code and `wifi_module_enable()` (open source) | the same from firmware, and all of Section 5.6.6.7 | Sets the clock words; it also writes blocks `0x61`, `0x66`, `0x6A` and `0x6D`, so power-on values are taken from download mode |
| `esp_phy_rftest_init()`, `esp_phy_wifi_rx()`, `esp_phy_wifi_tx_tone()` | "receiver live" and Section 5.6.6.5 | Closed PHY library. What it writes is not recorded here |

##### 5.6.1.3 Conventions

- **Register names.** An analog register is written block, dot, register number in decimal: `0x62.5`. A front-end word
  is `FE+0x104` or, inside Section 5.6.6, just `+0x104`; an RF word is `RF+0x02C`. Names in capitals with an `I2C_`,
  `ANA_` or `RTC_CNTL_` prefix are the vendor's published names (ESP-IDF v5.4.4, `components/soc/esp32s3`). Every other
  name ("synthesiser", "DC offset code") is ours and is a reading of the measurement.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Hexadecimal carries a `0x` prefix or is in code type. Sample values are counts of the 10-bit capture
  (Section 5.6.7.4): -512 to 511.
- **Holds.** A bit holds if it reads back inverted after being written inverted. A bit that does not hold is either read-only or not there.
- **Inverted.** With the receiver live a bit is inverted against whatever it held and restored afterwards. Which way it
  went is not recorded, so an effect is "of this bit", not "of setting this bit".
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 5-11: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 5.6.8.1 |
| PUBLISHED | A name or meaning from ESP-IDF's published headers, not measured here |
| INFERRED | Concluded from measurements or from published names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour that a reader would not expect |

#### 5.6.2 System integration

##### 5.6.2.1 Blocks

**Table 5-12: Analog bus blocks**

| Block | Our reading | Registers | Select bit | Routing bit | Power bit | Published | Section |
|---|---|---|---|---|---|---|---|
| `0x61` | low-power bias and brown-out detector | 9 | 22 | 15 | none | `regi2c_ulp.h`, `regi2c_lp_bias.h`, `regi2c_brownout.h`, 6 fields | 5.6.5.1 |
| `0x62` | radio synthesiser | 13 | 11 | 7 | `PLL_I2C_PU` | no | 5.6.3 |
| `0x63` | radio synthesiser, loop | 6 | 9 | 5 | `PLL_I2C_PU` | no | 5.6.3 |
| `0x64` | receive chain | 11 | 8 | 4 | `RFRX_PBUS_PU` | no | 5.6.4.1 |
| `0x65` | clock generation for the converters | 3 | 16 | 13 | `CKGEN_I2C_PU` | no | 5.6.4.2 |
| `0x66` | system PLL (`I2C_BBPLL`) | 11 | 17 | 14 | none | `regi2c_bbpll.h`, 44 fields | 5.6.5.2 |
| `0x67` | tables: three of sixteen entries, and trims | 57 | 10 | 6 | none | no | 5.6.4.3 |
| `0x69` | SAR converters and temperature sensor (`I2C_SAR_ADC`) | 9 | 18 | 16 | none | `regi2c_saradc.h`, 14 fields | 5.6.5.3 |
| `0x6A` | bias and references for the radio | 8 | 13 | 9 | none | no | 5.6.5.4 |
| `0x6B` | transmit side | 12 | 12 | 8 | `TXRF_I2C_PU` | no | 5.6.4.4 |
| `0x6D` | regulators (`I2C_DIG_REG`) | 15 | 14 | 10 | none | `regi2c_dig_reg.h`, 11 fields | 5.6.5.5 |

Block ids `0x60`, `0x68`, `0x6C`, `0x6E` and `0x6F` do not answer (MEASURED on the ESP32-C3, E178; the S3 answers on the
same ids, E181). "Registers" counts those that hold a bit or read non-zero at power-on. The readings of `0x64`, `0x65`, `0x6A` and
`0x6B` are INFERRED from the effects in Sections 5.6.4 and 5.6.5 and from the power bit names.

##### 5.6.2.2 The analog bus

The blocks sit on an internal serial bus. A transaction is one write to a command word; the answer is read from the same
word. MEASURED (E178, E246).

**Table 5-13: Bus words**

| Word | Address | Use |
|---|---|---|
| command, master A | `0x6000E004` | reaches a block whose routing bit is clear |
| command, master B | `0x6000E000` | reaches a block whose routing bit is set |
| `I2C_MST_ANA_CONF0` | `0x6000E040` | PUBLISHED: [2] and [3] force the system PLL's stop signal, [24] its calibration done |
| `ANA_CONFIG` | `0x6000E044` | select bits [18:8] and [22] (Table 5-12): cleared to select, a transaction with the block's bit set reads `0xFF` |
| `ANA_CONFIG2` | `0x6000E048` | routing bits [16:4] (Table 5-12): clear for master A, set for master B. Bits [31:24] do not hold |

**Table 5-14: Command word**

| Bits | Field |
|---|---|
| [7:0] | block id |
| [15:8] | register number |
| [23:16] | data: written, or after a read the value read |
| [24] | write |
| [25] | busy: reads one until the transaction is done |
| [26] | read |

**Two masters (MEASURED, E246).** With all routing bits clear, as the ROM loader leaves them, every block answers on
`0x6000E004` and none on `0x6000E000`. Setting one routing bit moves exactly one block to the other command word: it
stops answering on `0x6000E004` (reads `0xFF`) and starts answering on `0x6000E000`, each tested with the other routing
bits clear. All eleven blocks have a routing bit; bits [12:11] hold and move nothing. After ESP-IDF's start-up code the
word reads with bits [16:8] and [6] set, so firmware that uses `0x6000E004` alone reaches only `0x62`, `0x63` and
`0x64`. This is the "host id" argument of ESP-IDF's `regi2c` calls (INFERRED). `fw/poke` clears the routing bits for
the length of one transaction and restores them.

> [!NOTE]
> HW QUIRK: block `0x61` is selected by bit 22, outside the published field `ANA_CONFIG_M` ([17:8]). The bit is clear
> after reset, so the block answers whatever is done to bits [18:8]; E178 recorded that as "under any select bit".
> `0x69` is on bit 18, the published `I2C_SAR_M`.

Registers above the last one of a block read as the low ones again: the register number is taken modulo 32, and modulo
64 in block `0x67` (MEASURED, E180, E246).

#### 5.6.3 Synthesiser blocks 0x62 and 0x63

The synthesiser is the one part of the analog side that works on its own: no memory-mapped register is involved, and it
runs from download mode with no firmware (E208).

##### 5.6.3.1 Block 0x62

**Table 5-18: Block 0x62 registers**

| Reg | Power-on | Holds | What is known | Confidence |
|---|---|---|---|---|
| 0 | `70` | `FF` | [7] hold: with the loop running, the code in use reads steady. [5] changes status registers 6 and 12. [4] cleared with the loop running: the code wanders | MEASURED |
| 1 | `00` | `FF` | start value of the code: shows in register 5 for a read or two, then the loop moves it. Receiver live: [7] changes the I/Q balance. With a carrier running: the oscillator's coarse code, about 1.45 MHz a step (5.6.3.6) | MEASURED |
| 2 | `18` | `FF` | forced code: with [7] set, register 6 [3:0] shows bits [3:0] of this register. [4] and [7] change status registers 6 and 12 | MEASURED |
| 3 | `71` | `FF` | [5] changes status registers 6 and 12. Receiver live: [5] changes the I/Q balance and correlation | MEASURED |
| 4 | `2C` | `FF` | [4] lowers the code the loop settles on; [5] changes register 6 | MEASURED |
| 5 | `7F`, moves alone | status | the code in use, 7 bits. At rest it sits at `7F`; about one read in four returns `00` | MEASURED |
| 6 | `04` | status | [3:0] shows a forced code | MEASURED |
| 7 | `04` or `05`, moves alone | status | [0] alternates at rest. [1] is the "finished" flag the vendor bring-up polls (E75) | MEASURED |
| 8 | `80` | `FF` | inverted whole it moves registers 5, 6, 7 and 12; no single bit does | MEASURED |
| 9 | `F0` | `FF` | [4] changes register 6 | MEASURED |
| 10 | `A0` | `FF` | none found | MEASURED |
| 11 | `24` | `FF` | [6] changes register 7 | MEASURED |
| 12 | `04`, moves alone | status | result of a loop step: three levels (`00`, `04`, `08`) while the loop runs | MEASURED |

Power-on values are equal on two boards (E208 and E246) and equal to the ESP32-C3's in every writable register (E181).

**Receive tuning, register 12 [3:2] (MEASURED).** Two S3 boards, revision v0.2, ran a receive-only
test with the vendor PHY and ESP-IDF 6.1.1. At a requested 1930 MHz, both returned field value 0.
At 2110, 2412, 2437 and 2462 MHz, one returned 0 and the other 2. Repeating 2437, 1930, 2437 MHz
after reset gave 0, 0, 0 on the first board and 2, 0, 2 on the second. The test software rejected
2 before sampling. No independent carrier measurement established whether the synthesiser locked.
See [`docs/reference/s3-rx-tuning.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/s3-rx-tuning.txt) for the firmware revision, settings and readings.

##### 5.6.3.2 Block 0x63

**Table 5-19: Block 0x63 registers**

| Reg | Power-on | Holds | What is known | Confidence |
|---|---|---|---|---|
| 0 | `37` | `FF` | [4] sends a settled code back to `7F`. With a carrier running: [3] switches the fraction of the frequency word off (5.6.3.6) | MEASURED |
| 1 | `A3` | `FF` | [1] cleared takes `0x62.5` from `7F` to `00` | MEASURED |
| 2 | `00` | `FF` | [0] changes `0x62.12` | MEASURED |
| 3 | `29` | `DF` | [1] loop on. [2], [4], [6], [7] change `0x62.12`; [4] and [7] change `0x62.7`. HW QUIRK: [5] reads one and does not hold a zero. With a carrier running: [1:0] the whole part of the frequency, in steps of 30 MHz (5.6.3.6) | MEASURED |
| 4 | `66` | `FF` | [4] and [7] lower the code the loop settles on. High byte of the frequency word, 117.1875 kHz a step (5.6.3.6) | MEASURED |
| 5 | `66` | `FF` | Low byte of the frequency word, 457.8 Hz a step (5.6.3.6) | MEASURED |

##### 5.6.3.3 Couplings at rest

Each holding bit of every analog register was inverted alone, three times, and all other analog registers, the 128
front-end words, 64 RF words and 16 words of `0x6001D000` compared before and after (E246,
[`docs/reference/e246-s3-couple.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-couple.txt); firmware at rest). Registers `0x62.5` and `0x62.7` move by themselves and were
left out as observers.

**Table 5-20: Bits that move a synthesiser status register (3 of 3)**

| Bit inverted | `0x62.6` | `0x62.12` |
|---|---|---|
| `0x62.0` [5] | [3:2] | [1] |
| `0x62.2` [4] | [2:1] | [3:2] |
| `0x62.2` [7] | [3:2] | [1] |
| `0x62.3` [5] | [3:2] | [2] |
| `0x62.4` [5] | [2] | |
| `0x62.9` [4] | [2:1] | |
| `0x63.1` [1] | [2:0] | [3:2] |
| `0x63.2` [0], `0x63.3` [2], [4], [6], [7] | | [3:2] |
| `0x6A.0` [2], `0x6A.7` [0] | [2:1], [3:2] | |
| `0x6A.1` [1], [2] | | [3:2] |
| `0x61.6` [6] | [2:1], and every register of `0x63` reads differently | |

The last three rows are the only places where a block outside `0x62` and `0x63` reaches the synthesiser: two bits each of
`0x6A` registers 0, 1 and 7, and the published `I2C_ULP_EXT_CODE` bit [6] of `0x61`, which changes what all of block
`0x63` reads. INFERRED: `0x6A` and `0x61` supply the synthesiser's bias or reference.

No bit of any analog block changed a front-end, RF or `0x6001D000` word at rest, and no front-end word changed an analog
register: ten bits of four front-end words appeared to move `0x62.5` and a 12-round check showed that register reading
`00` instead of `7F` as often without the bit as with it ([`docs/reference/e246-s3-fecouple.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-fecouple.txt)).

##### 5.6.3.4 The tuning loop

MEASURED from the host with no firmware (E208), after the cold start of Section 5.6.7.2.

**Table 5-21: Synthesiser tuning loop**

| Step | Register | Value | Observed |
|---|---|---|---|
| At rest | none | none | The code in use, `0x62.5`, sits at `7F`, the top of its range |
| Start | `0x63.3` | [1] set | `0x62.5` settles by itself in `4F`..`5F` from any start value in `0x62.1`; `0x62.12` alternates `00` / `04` / `08`. E249: the bit is the upper bit of the frequency's whole part; set, the target is 60 MHz higher and inside the loop's reach, which is why the code leaves `7F`. The loop runs with it clear too (Section 5.6.6.8) |
| Hold | `0x62.0` | [7] set | `0x62.5` reads `50`, twelve reads of twelve |
| Force a code | `0x62.2` | [7] set, code in the low bits | `0x62.6` [3:0] shows the low four bits of the code |

> [!NOTE]
> Nothing was measured on air for this loop from our own cold start: whether the held code is right for a channel is
> NOT MEASURED. With the vendor's bring-up running, the registers that select the channel are measured (Section 5.6.3.6).

##### 5.6.3.5 Against a running receiver

Of the 72 holding bits of `0x62` and the 47 of `0x63`, these changed the received samples in at least three of four
passes (MEASURED):

| Bit | Effect of inverting it |
|---|---|
| `0x62.3` [5] | Q becomes larger than I (deviation ratio 1.1 to 0.56..0.65) and the two correlated (+0.17 to +0.31); DC of Q moves by -17 to -44 |
| `0x62.1` [7] | deviation ratio 1.1 to 0.74..0.80 |
| `0x62.2` [4] | noise up 4.5 to 5.2 dB on channel 14, DC moves by I +8 to +22, Q +16 to +29 |
| `0x63.3` [5] | noise up 3.2 to 3.3 dB on channel 14 (not on channel 1). This is the bit that does not hold a zero |

A change of I/Q balance from a synthesiser bit fits a change in the two phases of its output (INFERRED).

> [!WARNING]
> The instrument is the statistics of received noise. A bit that moves the synthesiser's frequency and nothing else
> changes none of them, so "no change" in these two blocks does not mean "no function". The frequency was measured
> afterwards with a second radio on air (Section 5.6.3.6).

##### 5.6.3.6 Frequency, measured with a second board (E247)

A second board (an ESP32-C6) sent a single tone by ESP-IDF's public RF test call, and this chip received it with the
vendor receive test on Wi-Fi channel 6 (2437 MHz). The capture of Section 5.6.7.4 gives the tone's distance from this
chip's own carrier to a fraction of a kHz (Section 5.6.8.5). Each register of `0x62` and `0x63` was then written by us with
the tone fixed. A carrier that left the passband was looked for by moving the tone through Wi-Fi channels 1 to 14.
Every figure is MEASURED unless marked. A single-bit result says "inverted" and gives its shift without sign, because
the bit started from what the vendor's call had left.

**Table 5-22: The frequency word**

| Register | Bits | Weight | Measured |
|---|---|---|---|
| `0x63.4` | [7:0] | 117.1875 kHz for the lowest bit, 15 MHz for the highest | single bits [0] to [6]: 117.1, 234.4, 468.7, 937.5, 1875.0, 3750.0, 7500.0 kHz. Our codes `00` to `AA`, every fifth: 585.9 to 586.0 kHz per five codes |
| `0x63.5` | [7:0] | 457.8 Hz for the lowest bit, 58.6 kHz for the highest | single bits [0] to [7]: 0.4, 0.9, 1.8, 3.7, 7.3, 14.6, 29.3, 58.6 kHz. Our codes `00` to `FF`, every seventeenth: 7.78 kHz per step, 116.6 kHz over 255 codes |
| `0x63.3` | [1:0] | 30 MHz and 60 MHz | [0] inverted on channel 6: the carrier locks exactly 30.000 MHz lower. [1] inverted on channel 1: exactly 60.000 MHz higher. Both need the coarse code moved (Table 5-23) |

`0x63.4` and `0x63.5` are one 16-bit binary fraction, `0x63.4` the high byte, and `0x63.3` [1:0] is the whole part
counted from 80:

    carrier = 30 MHz x (N + word / 65536),   N = 80 + 0x63.3[1:0]

- **Checked in absolute terms.** With the word written `8000` by us, the carrier was found at 2415.031 MHz after the
  receive call for channels 1 and 3, 2445.031 MHz for channels 6 and 9, and 2475.032 MHz for channels 11, 13 and 14,
  each seen from five to eight tone channels that agree within 0.4 kHz. That is 30 MHz x 80.5, 81.5 and 82.5, plus
  the 31 kHz by which this board's crystal stood above the other's that hour. So N is 80, 81 and 82 for the three
  thirds of the band.
- **The whole part, by our own write.** On channel 6 (N = 81) with the word `8000`, `0x63.3` [0] inverted and the coarse
  code set by us to any of `C9` to `E1`, the carrier is at 2415.030 MHz, locked (spread 0.0 to 0.1 kHz): N = 80. On
  channel 1 (N = 80), [1] inverted and the coarse code at `A2` to `B7`: 2475.030 MHz, locked (spread 0.8 to 2.7 kHz):
  N = 82. Without the coarse code moved, either bit inverted leaves the loop out of lock (Table 5-24). The value 3 of
  the field (N = 83, above 2490 MHz) is NOT MEASURED.
- **30 MHz** is three quarters of the 40 MHz crystal. INFERRED: the oscillator runs at four thirds of the carrier and a
  fractional divider locks it to the crystal; nothing here measures the oscillator itself.
- **`0x63.0` [3] switches the fraction off.** Inverted, the carrier moves by 6999.7 kHz on channel 6 and by 2000.0 kHz
  on channel 11, locked both times: to 2430 and 2460 MHz, which is 30 MHz x N.
- **The loop holds.** The first capture after a write, a few milliseconds later, already reads the new frequency, and
  the five after it agree within 0.0 to 0.2 kHz.

**Table 5-23: How far the loop follows**

| State | What was changed | Locked | Outside that |
|---|---|---|---|
| Channel 6 as the receive call left it | the word, upwards from `0000` (2430.0 MHz) | to `AA00` (2449.9 MHz): 20 MHz without touching anything else | from `AF00` the carrier stays near 2450 MHz and wanders by 5 to 86 kHz between captures |
| the same | `0x63.4` [7] inverted (15 MHz) | no | the carrier sits 12.8 to 13.6 MHz from where it was, seen from 5 or 6 channels that agree within 38 to 74 kHz |
| the same | the coarse code `0x62.1`, our codes, every second | `B8` to `D2`, 14 codes in a row: the offset stays within 0.3 kHz | about 1.45 MHz a code, lower for a higher code, wandering by 7 to 66 kHz: `B6` +2.6 MHz, `B4` +5.7, `B2` +8.6; `D4` -3.0, `D8` -8.6, `DC` -14.4, `DE` -17.4 |
| Channel 6, word `8000`, `0x63.3` [0] inverted (2415 MHz) | the coarse code, every third | `C9` to `E1` | not locked |
| Channel 1, word `8000`, `0x63.3` [1] inverted (2475 MHz) | the coarse code, every third | `A2` to `B7` | not locked |

So `0x62.1` is the oscillator's coarse code: about 1.45 MHz a step, lower for a higher code (INFERRED from the unlocked
carrier; the window for 2415 MHz lies 17 codes above the one for 2437 MHz, which fits). The loop pulls in about 20 MHz
either side. With the loop locked the coarse code changes nothing that can be measured, neither the frequency nor the
level. The codes that lock are a property of this board at this temperature, not values to copy.

**Table 5-24: Single bits, inverted alone** (120 holding bits of registers 0 to 4 and 8 to 11 of `0x62` and 0 to 5 of
`0x63`; the 85 not marked moved the carrier by less than 1 kHz and its level by less than 2 dB)

| Bit | Carrier |
|---|---|
| `0x63.4` [6:0], `0x63.5` [7:0] | moves by the bit's weight (Table 5-22), locked |
| `0x63.0` [3] | moves to 30 MHz x N, locked (above) |
| `0x62.0` [5] | gone: not found between 2400 and 2496 MHz. The same bit is the synthesiser's enable on the ESP32-C6 |
| `0x62.1` [7], `0x62.3` [5] | gone: not found between 2400 and 2496 MHz |
| `0x62.1` [4] | 10.0 MHz away, not locked (wanders by 63 kHz), 15 dB lower |
| `0x62.1` [5] | 32.1 MHz away, not locked |
| `0x62.1` [6] | gone from the passband; one channel saw something 10.0 MHz away, which is not counted |
| `0x62.2` [3] | 4.4 MHz away, not locked (wanders by 38 kHz), 10 dB lower |
| `0x62.2` [4] | gone from the passband; the channels that see something disagree |
| `0x63.0` [1], `0x63.1` [1] | 21.4 and 23.0 MHz away, not locked |
| `0x63.0` [4], `0x63.3` [0], [4], [5] | 24.0 to 24.2 MHz away, not locked |
| `0x63.2` [0], `0x63.3` [1], [2], [3], [6], [7], `0x63.4` [7] | 12.6 to 12.9 MHz away, not locked |

"Not locked" means that the channels which see the carrier disagree by 14 to 74 kHz, against 0.1 to 0.4 kHz for a
locked one. The two places the carrier goes to, about 12.7 and about 24 MHz from the channel, are INFERRED to be the two
ends of what the loop can pull with the coarse code unchanged. Every bit came back within 1 kHz when restored.

**The forced code** (`0x62.2`, our values). With [7] set, codes `0` to `B` in [3:0] change nothing; `C`, `D`, `E`, `F`
move the carrier by 0.2, 1.6, 3.3 and 4.2 MHz and it is no longer locked (wanders by 15 to 105 kHz). With [7] and [4]
clear, `00` to `0F` change nothing. With [4] set and [7] clear (`10` to `1F`) there is no tone in the passband.
INFERRED: a second, finer code of the oscillator, which the loop absorbs up to a point.

`0x63.3` as a whole, our values `28` to `2F` (the power-on value and its neighbours, word `8000`): the carrier is 23.7 to
23.9 MHz below the channel and not locked for seven of the eight, so the bits of this register above [1:0] matter too,
and what they have to be is NOT MEASURED.

NOT MEASURED: bits [7:2] of `0x63.3`; the frequency word during transmit; the oscillator's own frequency; the same at
another temperature or on a second board; any of this from our own cold start with no vendor call (Section 5.6.3.4 starts
the loop, and its frequency can now be measured the same way).

#### 5.6.4 Radio blocks 0x64, 0x65, 0x67 and 0x6B

At rest these four blocks are plain storage: every register listed holds all eight bits, and no bit of any of them
changes another analog register, a front-end word or an RF word (MEASURED, 648 bits, Section 5.6.3.3). What they do shows
only with the receiver running. Effects below repeated in the sweep on Wi-Fi channel 14 (4 of 4), in the re-run on
channel 1 and in a third pass of 7 shots each way ([`e246-s3-bits-analog.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-bits-analog.txt)), unless a row says otherwise. Sizes are
the range over those passes.

##### 5.6.4.1 Block 0x64: the receive chain

Power bit `RFRX_PBUS_PU`. Power-on `00 00 00 00 48 12 10 48 84 00 FF`; registers 0, 1 and 3 to 10 hold all bits, register 2 holds none.

**Table 5-25: Block 0x64 bits that change the received samples**

| Bit | Effect of inverting it | Our reading | Confidence |
|---|---|---|---|
| `0x64.5` [4] | gain index 76 to 0, noise down 16 to 22 dB, spectrum goes flat | a stage of the receive chain off: what is left is the converter's own noise | MEASURED, reading INFERRED |
| `0x64.8` [2] | the same: gain index to 0, noise down 16 to 24 dB, flat | a second enable of the same chain | MEASURED, reading INFERRED |
| `0x64.5` [1] | noise down 12 to 17 dB, flatter spectrum, DC moves by about I +30, Q +25 | a gain stage or its bias | MEASURED |
| `0x64.5` [0] | DC moves by I -11 to -19, Q -45 to -49; noise up 1.5 to 2 dB | offset of the Q path | MEASURED |
| `0x64.4` [3] | noise down 3.6 to 4.2 dB | gain or bias trim | MEASURED |
| `0x64.4` [1], [4] | noise down 3.5 to 3.8 dB (third pass only) | the same field, [4:1] | MEASURED once |
| `0x64.9` [7] | noise down 2.5 to 2.9 dB, I larger than Q by 23 to 40% | I path only | MEASURED |

The other 73 holding bits changed nothing that repeated, in noise at gain index 76.

##### 5.6.4.2 Block 0x65: clocks of the converters

Power bit `CKGEN_I2C_PU`. Power-on `63 88 10`; three registers, all bits hold.

**Table 5-26: Block 0x65 bits that change the received samples**

| Bit | Effect of inverting it | Confidence |
|---|---|---|
| `0x65.0` [2], [5] | noise down 13 to 25 dB and a flatter spectrum (lag-1 correlation down by 0.30 to 0.37) | MEASURED |
| `0x65.0` [1], [3] | DC of Q moves by -35 to -46, I by +5 to +12 | MEASURED |
| `0x65.0` [4] | DC moves by I +36 to +40, Q -13 to -24 | MEASURED |
| `0x65.0` [6] | DC of Q moves by -31 to -54, and I and Q become correlated (-0.15 to -0.58) | MEASURED |
| `0x65.1` [7] | small: I mean +7 to +18 | MEASURED |

Six of the eight bits of register 0 act on the samples, and they act on I and Q differently. INFERRED: register 0
sets the clocks of the two receive converters (the power bit's published name is "clock generation"); the DC and
correlation changes fit a change of sampling phase. Registers 1 and 2: 15 of 16 bits change nothing.

##### 5.6.4.3 Block 0x67: tables and trims

No power bit: the block answers always and is returned to its defaults only by a reset through the enable pin.
57 registers, all bits hold. The power-on values show its layout:

**Table 5-27: Block 0x67 layout**

| Registers | Power-on | Our reading | Receiver live |
|---|---|---|---|
| 0, 1 | `00 00` | mode bits (0 [6] is written by the vendor bring-up, E175) | none |
| 2, 3 | `2A F4` | configuration | `0x67.2` [5]: noise down 15 to 20 dB, flatter spectrum, DC moves by I +12 to +18, Q +36 |
| 4 to 19 | sixteen `10` | table of 16 entries, one byte each | `0x67.4` [4]: noise up 1.2 to 1.7 dB; [5]: down 2.3 dB (third pass). Registers 5 to 19: none |
| 20 to 35 | sixteen `1E` | table of 16 entries | none that repeats |
| 36 to 51 | sixteen `90` | table of 16 entries | `0x67.36` [0]: DC moves by I +32 to +36, Q +29 to +36; [1]: I -7 to -9, Q -18 to -22; [2]: I -17 to -19, Q -40 to -41. Registers 37 to 51: none |
| 52, 53 | `00 00` | not known | none that repeats |
| 54, 55, 56 | `55 55 AA` | not known | none that repeats |

In each of the three tables only the first entry acts on the samples, and the receiver sat at one gain index (76)
throughout. INFERRED: the tables are indexed by something the receiver holds constant in this test, most simply a gain
step, with entry 0 in use; the third table (registers 36 to 51) is a DC offset correction per step, and the first
(4 to 19) a small gain trim. Registers 28 to 31, which the vendor bring-up writes as a group of four (E175), are entries
8 to 11 of the second table and changed nothing here (also E244, 17 values each).

> [!NOTE]
> NOT MEASURED: any other entry in use. That needs the receiver at another gain index, which needs a signal of known level.

##### 5.6.4.4 Block 0x6B: transmit side

Power bit `TXRF_I2C_PU`. Power-on `00 68 36 AB 08 78 A8 59 04 00 D8 07`; registers 1 to 11 hold all bits, register 0 none.

None of its 88 holding bits changed the received samples: 75 with no change and 13 that left the range once and did
not repeat (MEASURED). E244 found the same for 17 values each of registers 1 and 2. Registers 1 and 2 change when the
receive test selects a channel (Section 5.6.6.5).

**Against a transmitted signal (E247, MEASURED).** This chip sent 1 Mbit/s packets without pause by the vendor's test
call on channel 14, and the second board (an ESP32-C6) received them by its own test call and reported the mean level
of the good packets of a 0.6 s window, in tenths of a dBm (the call's own figure). Ten windows with nothing written
all read -22.0 dBm. Each holding bit was inverted alone for one window and restored; a change of 1 dB or more was
tried twice more and counts when all three agree.

**Table 5-28: Bits that change the transmitted level** (three windows each; negative is weaker)

| Bit inverted | Level | Bit inverted | Level |
|---|---|---|---|
| `0x6B.1` [3] | -1.8 to -1.9 dB | `0x6B.6` [1] | +2.0 dB |
| `0x6B.1` [5] | -1.3 to -1.4 dB | `0x6B.6` [4] | -2.0 dB |
| `0x6B.1` [6] | -2.7 to -2.8 dB | `0x6B.6` [5] | -3.6 to -3.7 dB |
| `0x6B.2` [2] | -1.0 dB | `0x6B.7` [2] | -1.0 dB |
| `0x6B.2` [3] | -3.5 to -3.6 dB | `0x6B.7` [3] | -3.4 dB |
| `0x6B.2` [5] | -1.3 to -1.4 dB | `0x6B.7` [6] | -3.4 to -3.5 dB |
| `0x6B.2` [6] | -1.7 dB | `0x6B.7` [7] | +1.6 to +1.7 dB |
| `0x6B.4` [2] | -2.2 to -2.3 dB | `0x6B.8` [3] | -3.1 dB |
| `0x6B.4` [3] | +1.6 dB | `0x6B.5` [3] | -1.4 to -1.5 dB |

18 of the 88 holding bits of the block; the other 70 stayed under 1 dB. So the block is on the transmit path, and the
two registers the bring-up's second calibration fills in, 1 and 2, are transmit trims: seven of their sixteen bits
move the level by 1 to 3.6 dB. Most single-bit changes lower the level, as they would around a tuned optimum (INFERRED).

The same sweep over the other places the bring-up stores results:

| Place | Result |
|---|---|
| `0x67.0` [6], the mode bit of the third calibration | inverted: 17.6 to 17.9 dB weaker |
| `0x67.2` [3] | inverted: 11.3 to 11.4 dB weaker |
| `0x67.2` [5] | inverted: no good packet in three windows (before: 262 to 308) |
| other bits of `0x67` registers 0 to 3 | under 1 dB (29 bits) |
| `0x67` registers 28 to 31, the quartet of the third calibration | under 1 dB, all 32 bits |
| front end `+0x180`, lowest byte inverted | 20.6 to 20.7 dB weaker, and half as many good packets |
| front end `+0x014` to `+0x030`, `+0x184` to `+0x1BC`, and the upper bytes of `+0x180` | under 1 dB, each byte inverted whole |

The level of a 1 Mbit/s packet does not show a carrier leak or an I/Q error of the transmitter, which is what a quartet
of two pairs would correct. So "under 1 dB" for the quartet and the stored words says only that they are not gain.
NOT MEASURED: the spectrum of what is sent (carrier leak, image, harmonics), other rates, another channel, and the
direction of each bit.

#### 5.6.5 System blocks 0x61, 0x66, 0x69, 0x6A and 0x6D

These five answer with no radio power bit set. Four have published field names; the tables give those names with
what was measured. They matter to the radio because some of their bits reach it.

> [!WARNING]
> **S3 recovery limit.** The early reset observation below applied to isolated trials. After the repeated writes in [E272](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10687), an enable-pin reset did not restore the synthesiser. Avoid setting `0x61.5` bit [4].

##### 5.6.5.1 Block 0x61: low-power bias and brown-out detector

Select bit: `ANA_CONFIG` [22] (MEASURED, E246). It is clear after reset, which is why the block appeared to answer
"under any select bit" (E178). The vendor receive test leaves it set, and the block then reads `0xFF` until it is cleared.

**Table 5-29: Block 0x61**

| Reg | Power-on | Holds | Published field | Measured |
|---|---|---|---|---|
| 0 | `0F` | `FF` | [0] `I2C_ULP_IR_RESETB` | [0] inverted: the firmware stops answering (at rest and with the receiver live) |
| 1 | `02` | `FF` | | none |
| 2 | `08` | `FF` | | none |
| 3 | `49` | status | [0] `I2C_ULP_O_DONE_FLAG`, [3] `I2C_ULP_BG_O_DONE_FLAG` | reads `49` at power-on on two boards |
| 4 | varies | status | | read `49`, `81` and `7C` after three resets of this board and `52` on the other, steady within one boot: a measured code |
| 5 | `00` | see right | [2:0] `I2C_BOD_THRESHOLD`, [6] `I2C_ULP_IR_FORCE_CODE` | [0] inverted in download mode: the loader stops answering. [4] inverted from firmware: the firmware stops |
| 6 | `80` | `FF` | [7:0] `I2C_ULP_EXT_CODE` | [6] at rest: every register of `0x63` reads differently. Receiver live: [7] noise up 6.8 dB and DC by I -51, Q -22; [6] I and Q correlated (+0.11); [5], [4] DC by up to 11 |
| 7 | `0F` | `FF` | | none |
| 8 | `53` | see right | | [0] holds; [1] inverted: the loader stops answering, and so does the firmware |

The block reads all zeros until the four radio power bits are set (E210). The external code of register 6 reaches
the synthesiser and the receive chain, so this is a bias that the radio shares (INFERRED).

> **E272.** An enable-pin reset recovered the earlier isolated stops. Sixteen writes with [4] set
> (values `10` to `1F`, a reset after each) left this board's synthesiser unresponsive after each
> recovery attempt (Section 5.6.6.11). [`tools/trace/e272_cold.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e272_cold.py) leaves these values out.

##### 5.6.5.2 Block 0x66: system PLL

All field names PUBLISHED (`regi2c_bbpll.h`, 44 fields, Section 5.6.12.6). Power-on
`18 25 50 08 6B 80 63 00 C1 92 03` on one board and the same with register 8 = `C2` on the other; registers 0 to 6, 9 and 10 hold all bits.

**Table 5-30: Block 0x66, measured**

| Bit | Published field | Measured |
|---|---|---|
| `0x66.8` [7] | `OR_LOCK` | reads differently with any of 15 bits inverted at rest: `0x66.1` [4], `0x66.2` [3:0] (`OC_REF_DIV`), `0x66.3` [7:1] (`OC_DIV_7_0`), `0x66.4` [7], `0x66.5` [2], `0x66.9` [1] |
| `0x66.8` [1:0] | `OR_CAL_CAP` | follow `0x66.1` [4] (`IR_CAL_ENX_CAP`) |
| `0x66.4` [0] | `RSTB_DIV_ADC` | receiver live: the samples stop changing (4 of 4, three passes) |
| `0x66.4` [5] | `DIV_CPU` | receiver live: the spectrum goes flat (lag-1 correlation down by 0.57 to 0.62), level unchanged |
| `0x66.3` [7:1] | `OC_DIV_7_0` | receiver live: lag-1 correlation up by 0.03 to 0.09 per bit |

The published names agree with what the bits do: the lock flag drops when a divider changes, and holding the
converter's divider in reset stops the samples. This is the check of the method on a block whose meaning is known.
The firmware kept running through every single-bit change of this block.

##### 5.6.5.3 Block 0x69: SAR converters and temperature sensor

Field names PUBLISHED (`regi2c_saradc.h`, Section 5.6.12.8). Power-on `00 60 11 00 60 11 2F 00 05`, nine registers, all
bits hold. At rest no bit moves any observer; with the receiver live none of the 72 bits changes the samples
(MEASURED). The block is not part of the radio.

##### 5.6.5.4 Block 0x6A: bias and references for the radio

Not published for this chip. Power-on `77 77 58 82 1C 0B 10 73`; register 5 is a status register (it read `11` on the
other board and `0B` here, and its bit [5] follows `0x6A.3` [0]); the others hold all bits.

**Table 5-31: Block 0x6A bits that reach the radio**

| Bit | At rest | Receiver live |
|---|---|---|
| `0x6A.0` [2] | moves `0x62.6` | noise down 1.6 to 1.8 dB |
| `0x6A.0` [3] | | noise down 1.9 to 3.3 dB, DC of I up 16 to 36 |
| `0x6A.0` [7] | | DC by I -14, Q -14 |
| `0x6A.1` [1] | moves `0x62.12` | noise up 6 dB, DC by I -42 to -48, Q -30 to -60 |
| `0x6A.1` [2] | moves `0x62.12` | I and Q correlated (-0.30 to -0.34), Q larger than I by a quarter to a half |
| `0x6A.1` [3] | | noise down 11.6 to 14.1 dB, flatter spectrum |
| `0x6A.1` [0] | | noise up 2.2 to 2.4 dB |
| `0x6A.4` [2] | the firmware stops answering | not tested |
| `0x6A.7` [0] | moves `0x62.6` | noise down 12 to 13 dB in three passes of four, DC moves |
| `0x6A.7` [1] | | noise down 12.1 to 13.6 dB, flatter spectrum |
| `0x6A.7` [7] | | noise up 2.8 to 3.2 dB |
| `0x6A.7` [6] | | noise down 1.5 to 1.7 dB |

Fourteen of the 50 bits tested change the received samples and five reach the synthesiser's status registers: more
than any other block. INFERRED: bias currents and reference voltages shared by the synthesiser and the receive chain.

##### 5.6.5.5 Block 0x6D: regulators

Field names PUBLISHED (`regi2c_dig_reg.h`, Section 5.6.12.11). Power-on `F0 04 80 04 98 18 98 18 1F 0F`, then status
registers 10 to 12, then `4E 80` in 13 and 14.

| Bit | Published field | Measured |
|---|---|---|
| `0x6D.6` [4] | `EXT_DIG_DREG`, the digital core voltage | inverted: the firmware stops answering (at rest and live) |
| `0x6D.6` [7] | `ENX_DIG_DREG` | `0x6D.12` [0] follows it |
| all other holding bits | | no observer moves at rest; none of 92 changes the received samples |

## C. S3 receiver and cold start

Receiver corrections, RF gain, converter output, carrier searches and the measurements behind each stage.

**Experiments** · [E246](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9821) · [E248](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10040) · [E249](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10120) · [E269](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10588) · [E270](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10615)

**Manuscript** · [Lines 1321–1859](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L1321-L1859)

#### 5.6.6 Front end, RF block and the receive corrections

##### 5.6.6.1 The front-end page

128 words at `0x60006000`, 86 of which hold at least one bit (Section 5.6.12.12). At rest nothing follows any of them
(Section 5.6.3.3). With the receiver live 2432 holding bits were inverted one at a time; 48 changed the samples four
times in four, in ten words.

**Table 5-32: Front-end words that act on a running receiver**

| Word | Bits | Effect of inverting one | Section |
|---|---|---|---|
| `+0x058` | [0] | noise up 30 to 36 dB and DC to about I +400, Q -400: the corrections of the whole chain are bypassed, or a test source is switched in | 5.6.6.4 |
| `+0x070` | [20] | I 34 to 46% larger than Q, I-Q correlation +0.09 to +0.14 | 5.6.6.3 |
| `+0x070` | [28] | the samples stop changing | 5.6.6.4 |
| `+0x074` | [8:3], [17:12] | two six-bit fields, Q and I: noise and DC of one path | 5.6.6.3 |
| `+0x078` | [10:2], [21:13] | two DC offset codes, Q and I | 5.6.6.3 |
| `+0x078` | [30:28] | I-Q correlation and balance | 5.6.6.3 |
| `+0x07C` | [27] | switch of the I/Q imbalance correction | 5.6.6.3 |
| `+0x088` | [22:19], [23] | level: down 2.3, 4.6, 7.6 and 16 dB for bits 19 to 22; bit 23 up 18 to 31 dB with the gain index dropping | 5.6.6.4 |
| `+0x08C` | [26] | the samples stop changing (also E232, E244) | 5.6.6.4 |
| `+0x100` | [21:20] | spectrum: lag-1 correlation down by 0.12 and 0.25, noise up 1.3 and 2.9 dB | 5.6.6.4 |
| `+0x104` | [28] | switch of a DC offset correction | 5.6.6.3 |
| `+0x110` | [22], [23] | its I half and its Q half | 5.6.6.3 |
| `+0x110` | [9], [15], [26] | the samples stop changing | 5.6.6.4 |

##### 5.6.6.2 The port, at rest

`+0x104` with `+0x110` is used by three of the vendor's calibrations (E175). MEASURED at rest (E208): all 32 bits of
`+0x104` hold, default `0x5FFE0000`; bits [29:0] of `+0x110` hold, default `0x00000050`. `+0x110` [31] reads one while
any of bits [14:1] of `+0x104` is set; [30] is set by the first write to `+0x104` and stays. `+0x0C8` holds 21 bits
(`0x001CFFFF`) and `+0x0CC` 32; neither changes what the other reads.

##### 5.6.6.3 The receive corrections

Four separate mechanisms act on the samples between the converter and the capture point. Each was found by its
effect and then measured bit by bit with 7 shots each way ([`docs/reference/e246-s3-bits-front-end.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-bits-front-end.txt)).

**DC offset codes, `+0x078` (MEASURED).** Two fields, each bit moving the mean of one path by twice as much as the bit below:

**Table 5-33: `+0x078`, change of the mean per bit (counts; three passes agree within 2)**

| Q field | bit 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|
| Q mean moves by | 3 | 7 to 9 | 12 to 15 | 27 | 54 | 111 | 222 | 445 | to the rail |

| I field | bit 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 |
|---|---|---|---|---|---|---|---|---|---|
| I mean moves by | 2 | 3 to 6 | 10 to 13 | 20 | 41 | 84 | 166 | 333 | to the rail |
| the same with `+0x07C` [27] inverted | 3 | 6 | 12 | 28 | 55 | 112 | 224 | 444 | to the rail |

One step of the Q code is 3.4 counts, and the Q field is not changed by the imbalance switch. The codes act with
`+0x104` [28] inverted as well (Q field, bits 2 to 9), so they are not what that switch turns off.

**The imbalance correction, `+0x07C` [27] (MEASURED).** With it inverted the I deviation is 30 to 43% larger than
the Q deviation and the two are correlated by +0.09 to +0.13 (five passes; E244 found +0.09 to +0.11 on another day).
The I row of Table 5-33 measures what the correction does to a known step put in before it: a step of 444 in I comes
out as 333 in I and -35 in Q, so the correction multiplies I by 0.75 and adds -0.08 of it to Q. Q passes unchanged.
INFERRED: the two coefficients (0.75 and -0.08 on this board, this boot) are held somewhere this section has not
found as a field; they are not any single bit of `+0x07C`.

**Balance bits, `+0x078` [30:28] and `+0x070` [20] (MEASURED).** `+0x078` [28] and [29] each move the I-Q correlation
by -0.15 to -0.20; [30] changes the ratio of I to Q deviation from 1.0 to 0.55. `+0x070` [20] does what `+0x07C` [27]
does (I larger by 34 to 46%, correlation +0.09 to +0.14). All four act the same with `+0x07C` [27] inverted, so they are
separate from that switch. Bits [27:22] of `+0x078` change nothing.

**Per-path fields, `+0x074` (MEASURED).** Bits [8:3] act on Q only and bits [17:12] on I only. Each bit raises the
noise of its path (Q field, bits 3 to 8: +0.4, +1.7, +3.1, +8.9, +13.1, +15.5 dB in the third pass) and moves its mean
(I field, bits 14 to 17: 21, 42, 81, 160 counts). NOT MEASURED: what they are. A scale factor would not move the
mean and an offset would not raise the noise; both happen.

**DC offset switch, `+0x104` [28] with `+0x110` [22] and [23] (MEASURED, E244 and E246).** Bit [28] inverted moves
the mean by I -58 to -62, Q -17 to -18 on this boot (E244: I -155 to -186, Q -55 to -77); `+0x110` [22] moves I
alone (-45 to -47) and [23] Q alone (-18). With `+0x104` [0] held inverted none of the three has any effect, nor has
`+0x110` [26]: bit [0] decides whether the port's bits act at all.

> [!NOTE]
> E244 read `+0x104` [28] as the switch of a tracking loop. With `+0x078` now known to hold static codes that act
> whatever that switch is, the two may be a coarse and a fine stage. Which of them the vendor's calibration fills in is NOT MEASURED.

##### 5.6.6.4 Level, bandwidth and the bits that stop the samples

- **`+0x088` [23:19]** (MEASURED): bits 19 to 22 lower the noise by 2.3, 4.6, 7.6 and 15 to 16 dB, close to a
  binary-weighted field in steps of 2.3 dB, with no change of gain index. Bit 23 raises it by 18 to 31 dB and the gain
  index falls by 11 to 76 as the receiver's own gain control reacts. INFERRED: a digital gain after the converter.
- **`+0x100` [21:20]** (MEASURED on channel 14 in two passes; on channel 1 only bit 21 repeated): the lag-1 correlation of the noise drops, so the
  spectrum is wider. INFERRED: a filter bandwidth select.
- **`+0x058` [0]** (MEASURED, four passes): noise up 30 to 36 dB and a DC of several hundred counts in both paths.
- **Samples stop** (MEASURED, 4 of 4 in each of three passes): `+0x070` [28], `+0x08C` [26], `+0x110` [9], [15] and
  [26]. `+0x110` [26] leaves them at I -372, Q -475. In block `0x66`, `RSTB_DIV_ADC` does the same.

> [!NOTE]
> These are snapshots of bit positions in different states. They do not give a programming sequence or the order of controller writes.

##### 5.6.6.5 Which bits differ between idle, receive and a transmitted tone

One boot, ESP-IDF's public calls in order: `esp_phy_rftest_init()` (idle), `esp_phy_wifi_rx(6, 0)` (receive),
`esp_phy_test_start_stop(0)` (stopped), `esp_phy_wifi_tx_tone(1, 6, 0)` (tone). Six snapshots of every analog register,
the front-end page, 64 RF words and 16 words of `0x6001D000` in each state. Only positions are given
([`docs/reference/e246-s3-states.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-states.txt)). MEASURED.

**Table 5-34: Bits that read differently between two states and are steady within each**

| Step | Analog registers | Front-end words | RF words |
|---|---|---|---|
| idle to receive (a channel is set) | `0x62.1` [6:5], [1:0]; `0x62.5` the same; `0x63.3` [1:0]; `0x63.4` and `0x63.5` [7:5], [3:1]; `0x6B.1` [1]; `0x6B.2` [2:1] | `+0x024` to `+0x030`; `+0x11C` [12:9]; `+0x120` [18] | `+0x000` [22], [19], [17]; `+0x06C` [21:18] |
| receive to stopped | none | none | `+0x06C` [19:18], [16] |
| stopped to tone | none | `+0x000` [26]; `+0x040` [18:16], [14:13], [5]; `+0x0C0` [31]; `+0x104` [16:15], [13], [9], [6], [3], [0]; `+0x110` [30], [17:16]; `+0x118` [17:14], [12:4], [2], [0]; `+0x11C` [24:23], [21], [17:13]; `+0x120` [21:20], [18], [6:0]; `+0x124` [6:4], [2:0]; `+0x128` [9]; `+0x1E4` [10] | `+0x050` [6], [4] |

Words that move by themselves in at least one state, and were left out of the comparison bit by bit: `+0x0C0` [27:10],
`+0x114`, `+0x118`, `+0x11C`, `+0x120` [17:10], `RF+0x04C`, `RF+0x050`, `RF+0x06C`, `RF+0x078`, `RF+0x08C`, `0x6001D008`.

**Between channels (MEASURED, [`docs/reference/e246-s3-chans.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-chans.txt)).** The receive test on channels 1, 6, 11 and 14
in one boot, channel 1 visited twice. Registers that differ between channels and never within one: `0x62.1` and
`0x62.5` (bits [6:4], [2:1]; four distinct readings for four channels), `0x63.4` and `0x63.5` (all eight bits; four
readings), `0x63.3` [1:0] (three readings), `0x6B.1` [1] and `0x6B.2` [2:1] (two readings), the front-end words
`+0x024` to `+0x030` (four readings each), `+0x11C` [12:10] and `RF+0x06C` [17]. Nothing else in the analog blocks,
the front-end page or the first 64 RF words depends on the channel.

INFERRED:

- **Setting a channel writes the synthesiser and nothing else in the analog blocks besides `0x6B.1` and `0x6B.2`.**
  `0x63.4` and `0x63.5`, equal at power-on (`66 66`), take a different value on each of four channels: they are the
  pair to look at for the channel's divider. `0x62.1` is the start code of Section 5.6.3.4 and `0x63.3` [1] the loop bit.
- **Going from receive to transmit changes no analog-bus register.** The whole turn is in the front-end page: the port
  (`+0x104`, `+0x110`), `+0x040`, and the run `+0x118` to `+0x128`, which are zero at rest and do not hold writes.
- The stored words `+0x024` to `+0x030` are written when a channel is set, not at init.

##### 5.6.6.6 The RF page

1024 words at `0x6001C000`; 229 hold at least one bit (Section 5.6.12.13), 97 of them below `+0x400`. The page reads zero
until the system clock is on the PLL and a bit of `SYSTEM_WIFI_CLK_EN` has been set (E179, E209). At rest no RF word
follows any analog bit (first 64 words observed).

With the receiver live the words below `+0x400` were swept: 2577 holding bits, 17 changed the samples four times in
four (one pass, channel 14; not re-run on channel 1). Most of them move the gain index, which no front-end bit and
only two analog bits do: this page is where the receiver's gain is decided (INFERRED).

**Table 5-35: RF words that act on a running receiver (MEASURED, one pass)**

| Word | Bits | Effect of inverting one |
|---|---|---|
| `RF+0x028` | [25] | gain index down 19, noise down 4.6 dB, I and Q correlated (-0.20) |
| `RF+0x02C` | [23] | gain index down 6, noise down 5.7 dB |
| `RF+0x038` | [11], [15], [16] | gain index down 30, noise down 12 to 13 dB, each bit the same |
| `RF+0x05C` | [21], [22] | gain index to 0, noise down 17 dB, flat spectrum |
| `RF+0x0B4` | [25] | gain index to 0, noise down 16 dB, flat spectrum |
| `RF+0x0B8` | [0] | gain index to 0, samples otherwise unchanged |
| `RF+0x0B8` | [2] | the samples stop changing |
| `RF+0x0F8` | [25] | gain index down 3, noise down 1.9 dB |
| `RF+0x13C` | [19], [20], [21] | gain index +2, -4, -8; noise +1.5, -3.7, -5.9 dB |
| `RF+0x13C` | [22], [24] | noise down 19 dB with the gain index up 16, and down 64 |
| `RF+0x1B0` | [26] | gain index down 17, noise down 13 dB |

`RF+0x0B8` [0] changes the reported gain index and nothing else, and `RF+0x13C` [21:19] step it by 2, 4 and 8:
these are the bits to try for holding the receiver at a chosen gain index, which Section 5.6.8.4 lists as open. `RF+0x02C`,
which the vendor's fourth calibration writes (E175), acts on the gain through bit [23]. No bit of the words from
`+0x200` to `+0x3BC` held a write with the receiver live.

##### 5.6.6.7 From our own cold start (E248)

Everything above this point that is marked "receiver live" was measured on a receiver the vendor library had started.
This section starts from the other end: a reset through the enable pin, ESP-IDF's start-up code, `fw/poke` command `m`
(ESP-IDF's open-source `esp_wifi_bt_power_domain_on()`, `wifi_bt_common_module_enable()` and `wifi_module_enable()`),
the four power bits cleared and set by us (Section 5.6.7.2), and from there only our own writes. No `esp_phy` function
is called. The instrument is the capture of Section 5.6.7.4, and a second board sending a tone (Section 5.6.8.5).
Raw output `docs/reference/e248-*.txt`. All MEASURED unless marked.

**The baseband switch.** In this state every captured word is zero. Bit [0] of `WIFI_BB_CFG` (`SYSCON` `+0x0C`,
`0x6002600C`, published name, no description) set alone leaves them zero. Bit [1] set by us makes the words non-zero
and lanes 0 to 5 of the engine change. The switch latches: the words stay non-zero with the bit written back to zero,
until a reset, so the other bits of this word and of `WIFI_BB_CFG_2` were tested with it already on and are not
separated. E232 had found that the two words together open the path; bit [1] is enough.

**After the switch alone** both samples sit at -507, five counts from the rail, and the gain index in the captured
word moves by itself, between 0 and 17 in some starts and between 0 and 70 in others: the gain control runs and finds
nothing to settle on.

**A gain index held by us.** `RF+0x02C` with bit [23] set holds the gain index at the value of bits [30:24]: the
index read back in each captured word equals the value written, for all 128 values. This is the bit Section 5.6.6.6
named as the one to try. What the samples do at each index ([`e248-s3-gain-index.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-gain-index.txt), two cold starts, the second with `0x63.3` [1] set):

| Samples | Indices |
|---|---|
| Fixed at -507 in both paths, no word differs from the one before | 98 and 96 of 128 |
| Fixed at +34 in both paths | 8 and 12 |
| Fixed at a rail in one or both paths, other values | 3 |
| Steady mean with steps of one to twelve counts from word to word | 19 and 17, among them 8, 20, 29, 33, 48, 50, 60, 68, 83, 93, 95, 107, 119, 125 |

So most indices put the converter's input out of its range, and about one in seven leaves it inside. Indices 8, 33,
50, 55, 83, 93 and 125 give the same samples (I +4 to +6, Q -17 to -13); the others each have their own mean, from -160 to
+339 counts. Index 48 is the power-on content of the field and was used for what follows. INFERRED: the index is
looked up in tables that the vendor's bring-up fills in and that hold no usable content at power-on.

**What acts at index 48** ([`e248-s3-index48-sweep.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-index48-sweep.txt): 13972 holding bits of the analog blocks, the front-end, RF
and `0x6001D000` pages, the Wi-Fi MAC page and `0x60035000`, each inverted alone; [`e248-s3-index48-words.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-index48-words.txt): 2494
words written all ones and all zeros). Baseline: I -58 to -55, Q +62 to +68, about half of the words differing from the
one before by a count or two.

| Bit or field, our write | Effect | Our reading |
|---|---|---|
| `0x66.4` [0] `RSTB_DIV_ADC` cleared | no word differs any more | the converter's clock divider held in reset (published name) |
| `0x66.10` [2] `BBADC_INPUT_SHORT` set | I spreads to -29..-1 and 1992 of 2048 words differ | the converter's input shorted (published name): with it shorted the converter shows its own noise, so it runs |
| `0x67.2` [6], [7] set | the sign of both means turns over: I +46 to +49, Q -30 to -27 | a polarity switch in front of the converter |
| `0x67.2` [5] cleared | I +6, Q +29 to +35 | not known |
| `0x67.40` [0], [2] inverted | I -160, Q +138 to +143; and I -62 to -58, Q +56 to +62 | entry 4 of the third table of block `0x67`: 48 is 4 x 12. No other entry acts at this index |
| `0x6A.0` [6], [7] | means move by 5 to 22 counts | bias |
| front end `+0x078` [10:2], [21:13] | the mean of Q, of I, moves by 3.5 counts a code step; a higher code lowers it | the DC codes of Section 5.6.6.3 |
| front end `+0x078` [28], [29] | the sign of Q, of I, turns over | |
| front end `+0x094` [6:2] | both means multiplied by 1.12, 1.26, 1.57, 2.5 and 6.2 for bits 2 to 6 | a gain in steps of 1 dB: +1, +2, +4, +8, +16 dB. Bit [7] set alone leaves -1 and +2: the field is signed (INFERRED) |
| front end `+0x088` [22:18] | both means multiplied by 1.12 for bit 18 and by 0.79, 0.64, 0.40, 0.16 for bits 19 to 22; bit 23 puts them at the rails | the level field of Section 5.6.6.4, now with a known input |
| front end `+0x070` [28] set, `+0x08C` [26] cleared | both samples zero | as Section 5.6.6.4 |
| `RF+0x0B8` [0] | the index in the captured word reads 0, the samples do not change | as Section 5.6.6.6: it is the report that changes, not the gain |
| every bit of blocks `0x61`, `0x62`, `0x63`, `0x64`, `0x65`, `0x69`, `0x6B`, `0x6D` (the five registers with a bit that stops the chip left out) | nothing | |

The DC codes and the 1 dB gain are digital stages behind the converter: they act the same where the
converter's output does not move at all (after the switch alone, `+0x078` [6] takes Q from -507 to -452 and it stays
fixed there, [`e248-s3-cold-sweep.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-cold-sweep.txt)). Blocks
`0x64` and `0x65`, which carry the bits that matter most to the vendor's receiver (Tables 5-25 and 5-26), have no
bit that does anything here.

HW QUIRK: the mean does not have one value per state. It sits at one of a few levels (I near -62, -56 or -46; Q near
+41, +47, +53, +60 or +66 at index 48), differs between cold starts, and a write to block `0x67`, to the front-end
words `+0x0E0` to `+0x110`, to `0x6001D028` to `0x6001D048` or to the Wi-Fi MAC words `+0x444` to `+0x45C` and
`+0xCB8` to `+0xCC8` moves it to another level, where it stays after the bit is put back. The cause is NOT MEASURED.
It is why the sweep files hold many rows whose only content is such a step.

**No signal.** The second board sent its test tone at full power on each Wi-Fi channel in turn. The same tone,
received by the vendor's receive test with the boards as they lay, takes the samples from 21.4 dB to 48.1 dB and the
gain index from 76 to 12 ([`e248-control.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-control.txt)). From our cold start it changed nothing:

| State (after the switch) | Tone on channels 1 to 14 | Silent |
|---|---|---|
| index 48 held; the same with `0x63.3` [1] set (the loop bit of Section 5.6.3.4); with the code then held by `0x62.0` [7]; with `RF+0x000` [22], [19], [17] set (the bits that differ between idle and receive, Table 5-34) | power 2.9 to 8.4 dB over the 56 rows of the four states, five captures each | 3.6 to 7.6 dB |
| index 48 with our coarse code `C2` in `0x62.1`; the switch alone | the samples are fixed at a rail in these two starts, tone or no tone | the same |
| every gain index in turn, tone off, on, off, on | no index wider with the tone in both passes | |
| index 48, our values of `0x63.3` (128) against our coarse codes in `0x62.1` (64 each), tone on channel 7 | 8192 cells, none wider than the baseline | |

The power is that of steps of a count or two around a fixed mean, with a lag-1 correlation under 0.07: it is not
receiver noise, which is 21 dB and correlated at 0.87 under the vendor's bring-up.

INFERRED: the converter and the digital chain behind it run from our own writes, and what reaches the converter is a
DC level set by block `0x67` and the bias block. The radio-frequency path in front, the low-noise amplifier, mixer and
the stages of block `0x64`, is not switched on by any single bit or any one word of the pages swept, nor is it a
matter of the synthesiser's frequency alone. NOT MEASURED: what switches it on. The candidates are several values
at once: the gain tables behind the index, the port of Section 5.6.6.2 in a mode that needs more than one bit, and
whatever the Wi-Fi MAC does when the vendor's receive call arms it.

**DC codes by our own search** ([`e248-s3-dc.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-dc.txt)). At index 48 on this cold chain the two codes of `+0x078` were
searched from their power-on value `092` each: two captures give the slope, then steps along it, then the two
neighbours. Five cold starts:

| Start | Mean before, I and Q | I code | Q code | Mean after, five readings |
|---|---|---|---|---|
| 1 | -56.4, +66.1 | `085` | `0A5` | I -1.0 to -0.6, Q +0.4 to +0.7 |
| 2 | -56.3, +47.0 | `085` | `0A0` | I -1.1 to -0.8, Q -1.9 to -1.6 |
| 3 | -61.7, +56.8 | `083` | `0A2` | I +0.7 to +1.8, Q +1.6 to +2.1 |
| 4 | -56.2, +46.8 | `085` | `0A0` | I -1.0 to -0.8, Q -1.7 to -1.4 |
| 5 | -56.3, +65.9 | `082` | `0A5` | I -0.3 to 0.0, Q +0.5 to +0.9 |

One step is 3.5 counts, so 1.75 is the best a single code can do, and the search ends within 2.1. The Q code follows
the level the mean started from (+47 gives `0A0`, +66 gives `0A5`), so the codes are right for that start and that
index, not for the board. These are codes for a chain that carries no signal: they show that the loop closes on our
own measurement, and say nothing yet about a receiver.

##### 5.6.6.8 Towards a carrier from our own cold start (E249)

The aim was a carrier on air from this chip with no `esp_phy` call, seen by a second board. It was not reached. What
was reached is an instrument for it, the list of bits the vendor's own tone depends on, and a control that says why
searches over register contents do not find it. Raw output `docs/reference/e249-*.txt`. All MEASURED unless marked.

**The instrument.** The second board (an ESP32-C6) reads the energy on the sixteen IEEE 802.15.4 channels, 2405 to
2480 MHz in steps of 5 MHz and each about 2 MHz wide, through ESP-IDF's open-source driver (`fw/poke` command `h`).
A reading is the lowest of several 128 us readings a millisecond apart, so that other people's packets do not count.

**Table 5-35a: What the instrument reads** (boards a hand's width apart)

| State of this chip | Reading |
|---|---|
| Reset | -106 to -99 dBm on the sixteen channels |
| The vendor's receive test, its oscillator put on 2445 MHz by our frequency word | no channel moves: an oscillator alone is not seen |
| The vendor's test tone 20 dB below full power, our word `8000` | -42 dBm on 2445 MHz (-47 to -41 over the day), and 8 to 20 dB of broad noise on the other channels |
| The same, then the port's lowest bit `+0x104` [0] inverted for a second | -95 dBm on 2445 MHz, 10 dB over that channel's floor; it does not come back with the bit |

So a transmit path shows by about 60 dB, and one channel is read in 15 ms.

**The synthesiser follows our frequency word from the cold start.** After the cold start of Section 5.6.7.2 the code in
use (`0x62.5`) cycles through a search by itself; `0x62.0` [7] holds it, and it then reads one value 24 times of 24:

**Table 5-35b: Held code against our target, cold start** (target = 30 MHz x (80 + `0x63.3` [1:0] + `0x63.4` / 256), `0x63.5` = `00`)

| Target | Held code | Target | Held code |
|---|---|---|---|
| 2400 to 2452.5 MHz (nine targets) | `7F`, the top of the range | 2489.9, 2490.0 MHz | `5F` |
| 2459.9, 2460.0 MHz | `77` | 2497.5 MHz | `57` |
| 2467.5 MHz | `6F` | 2505.0 MHz | `4F` |
| 2475.0 MHz | `6B` | 2512.5 MHz | `47` |
| 2482.5 MHz | `67` | 2519.9 MHz | `43` |

The code falls by 8 for every 7.5 MHz, and runs on without a gap where `0x63.3` [1:0] steps from 2 to 3: the whole part
and the word are one number here as they are under the vendor's bring-up (Section 5.6.3.6). Targets below about
2455 MHz are out of reach in this state. With the vendor's bring-up running, the same board locks 2437 MHz at coarse
codes `38` to `52` and 2475 MHz at `22` to `37` (Table 5-23, without the top bit), 50 to 70 codes lower. INFERRED: the
bring-up sets something outside blocks `0x62` and `0x63` that moves the oscillator's range. NOT MEASURED: whether the
oscillator is on the target; the instrument does not see an oscillator alone.

**What the vendor's tone depends on** (control). With the tone on 2445 MHz each holding bit was inverted alone and
put back; a change of 6 dB or more was done twice more. The sign of a bit is not recorded.

**Table 5-35c: Bits that move the vendor's transmitted tone by 6 dB or more, three times of three**

| Area | Bits tested | Bits | Effect of inverting one |
|---|---|---|---|
| Front end | 2440 | `+0x040` [4] to [8], [18], [20], [27] | 20 to 35 dB weaker ([3]: 10 dB) |
| | | `+0x06C` [23]; `+0x070` [30]; `+0x088` [15]; `+0x08C` [25], [27] | 31 to 38 dB weaker |
| | | `+0x110` [16], [17] | 26 to 31 dB weaker |
| | | `+0x040` [15], [16], [17] | 9, 18, 29 dB stronger |
| | | `+0x06C` [15] to [19] | 8 to 28 dB stronger, about 5 dB a bit ([3]: 6 dB weaker) |
| | | `+0x070` [4] to [9], and [15] to [19] | 6 to 28 dB stronger, two fields with the same steps |
| | | `+0x044` [18]; `+0x078` [26]; `+0x088` [13], [14] | 27; 29; 8 and 17 dB stronger |
| | | `+0x104` [0] | the tone stops and does not return with the bit |
| Analog blocks | 1040 | 26 bits of `0x62` and `0x63` (those of Table 5-24) | 26 to 48 dB weaker |
| | | `0x65.0` [1], [3], [4], [5], [6] | 44 to 56 dB weaker: the tone is gone |
| | | `0x6A.1` [3]; `0x6A.1` [2] | 53 dB; 11 dB weaker |
| | | `0x67.0` [6], `0x67.40` [2], `0x6B.4` [2] | 6 to 7 dB weaker |
| | | `0x62.0` [0], `0x67.2` [5] | the level does not return with the bit |
| RF page `+0x000` to `+0x3FC` | 2577 | none | |
| Page at `0x6001D000` | 703 | none | |

INFERRED: `+0x040` is the word of the test tone itself, and `+0x06C`, `+0x070`, `+0x044` [18], `+0x078` [26] and
`+0x088` [14:13] are level fields of the transmit baseband; the tone ran 20 dB below full power, which is the room
they have upwards. Block `0x65`, the converters' clocks, did nothing to a received sample from the cold start (Section
5.6.6.7) and takes the transmitted tone away with any of five bits of its register 0. `+0x104` [0] is the transmit
switch as far as one bit can be: off, the level is the 10 dB of the last row of Table 5-35a.

**From the cold start, nothing on air.**

**Table 5-35d: Searches for a carrier** (each cold-start row: the cold start of Section 5.6.7.6 through its step 2, then our writes)

| State | What was set | Tried | Carrier |
|---|---|---|---|
| Cold start | nothing more; and `0x63.3` [1] with `0x62.0` [7] | sixteen channels, three rounds | none |
| Cold start, synthesiser set for 2475 MHz and held | each holding bit of the front-end page and of blocks `0x64`, `0x65`, `0x67`, `0x6A`, `0x6B` inverted alone | 3122 bits | none (no bit moves 2475 MHz by 4 dB) |
| Cold start, our coarse code and word for 2475 MHz | `0x65.0` [1], [3], [4], [5], [6], `0x6A.1` [2], [3], `+0x110` [16], [17] | all 512 combinations | none |
| Control: vendor's receive test | `+0x104` [0], [3], [6], [9], [13], [15], [16], `+0x110` [16], [17] | all 512 | none |
| Control: vendor's bring-up alone, our synthesiser values | the same | all 512 | none |
| Control: the same | the same and `+0x000` [26], `+0x0C0` [31], `+0x1E4` [10], `RF+0x050` [4], [6] | all 16384 | none |
| Control: bring-up alone, and receive test, `+0x104` [0] inverted | `+0x040` [3] to [8], [13], [14], [18], [20], [27], `+0x110` [16], [17] | all 8192, each state | none |

A combination counts when the channel rises by 8 dB and follows our writes twice more.

**Register contents are not enough.** The last control took the question from the other end. With the vendor's tone
running, the test program read 3668 places into its own memory: the 148 analog registers, the front-end page, all 1024
words of the RF page, 256 words at `0x6001D000`, 64 `SYSCON` words, the Wi-Fi MAC page and the page at `0x60035000`.
The chip was then put in another state and all of it written there, the front-end page once more at the end. No
content was printed or stored.

> [!NOTE]
> This negative result records a historical comparison. The project retired the corresponding tool. The [provenance review](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10718-L10733) explains the change.

**Table 5-35e: The tone state's contents written into another state**

| State written into | 2445 MHz before | After all of it |
|---|---|---|
| The vendor's receive test, carrier on 2445 MHz by our word | -105 dBm | -105 dBm |
| The vendor's bring-up alone | -104 dBm | -104 dBm |
| Our cold start with the baseband switch | -105 dBm | -105 dBm |

The tone itself read -42 to -41 dBm in the same runs. So what switches the transmit path on is not what these 3668
places hold: it does not come even on top of the vendor's own bring-up. INFERRED: the vendor's call does something
that leaves no trace in a read: a write that does not read back, or a sequence the hardware steps through; or it uses a
page outside the seven. The same would explain the receive side: Section 5.6.6.7 set contents, 20877 single bits and
2494 whole words, and found no signal. The next searches have to be over writes in order, not over contents.

NOT MEASURED: pages outside the seven (the second front-end page at `0x60005000`, the Bluetooth baseband); each word
of the tone state written once in the vendor's order; the Wi-Fi MAC's transmit start with our values; a frequency for
anything sent, which the energy reading gives only to a channel.

##### 5.6.6.9 The bring-up as a ladder of stages (E269)

A single bit inverted against one fixed state cannot find a bring-up. The analog side is set up in order, and a bit can
act only once the stages before it are in place; Table 5-35e already showed that contents without order give no tone.
So the method changes here. Each stage gets something we can read ourselves; each bit that matters is knocked out of
a working state with every stage read, not only the last; and the sweeps from our own cold start are run again in each
state reached. Raw output `docs/reference/e269-*.txt`, tool [`tools/trace/e269_ladder.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e269_ladder.py). All MEASURED unless marked.

**Table 5-35f: The ladder**

| Stage | What it is | What we read for it | Bits placed on it by the knock-out | Reached from our own cold start |
|---|---|---|---|---|
| 1 | Supplies and bias | nothing of its own was found. Read through stage 2: the code the synthesiser's search settles on | `0x6A.1` [0] to [3], `0x61.6` [4], [6], [7] | yes, by the reset values: the search runs |
| 2 | Synthesiser: oscillator, search, divider | blocks `0x62` and `0x63` as the chip reports them, with the code in use `0x62.5`; the frequency of what is sent or received | 26 bits of `0x62` and `0x63` (those of Table 5-24) with the vendor's bring-up; 22 bits of the two blocks from the cold start, 7 of those not seen in any earlier test | yes for the code, which follows our target (Table 5-35b). NOT MEASURED: that the oscillator is on the target |
| 3 | What both paths need after the synthesiser: the converters' clock, the switch that starts a transmission | lost in both tests with stage 2 unchanged. E270: the read-only front-end words `+0x114` to `+0x120` read differently with the tone running and stopped (Section 5.6.6.10); what they report is NOT MEASURED | `0x65.0` [4], [5], [6]; front end `+0x104` [0]; `0x67.2` [5] | no: nothing we read from the cold start shows it; the new words read neither way from the cold start |
| 4 | Receive chain, gain and corrections | the second board's tone in this chip's samples: level, gain index, mean | 25 bits: 5 of `0x64`, `0x65.0` [2], `0x66.4` [0], 3 of `0x6A`, 15 front-end and RF-page bits | the converter and the corrections, yes (Section 5.6.7.6); a signal from the antenna, no |
| 5 | Transmit path and its level fields | the tone's level on the second board | 34 bits: `0x65.0` [1], [3], `0x67.40` [2], 31 front-end bits (the tone word `+0x040`, level fields `+0x06C`, `+0x070`, `+0x088`) | no |

The knock-out took the 79 bits of Table 5-35c with the vendor's tone running, and those and the 121 receiver bits of
E246 with the vendor's receive test running and the second board sending. 31 more bits move the signal in frequency
with the synthesiser's registers unchanged: the tone word's low bits, six bits of `0x66.3` (the system PLL, which
clocks the converter: the samples are taken at another rate), and front-end and RF-page bits. 58 bits showed nothing
in either test this time, the five of `+0x06C` [19:15] among them (below).

**Steps, not levels.** Three things found here are events and not settings.

- `+0x104` [0] inverted with the tone running: the tone rises 18 dB for a few tens of milliseconds and then stops by
  itself, the bit still inverted. Putting it back, or inverting it again, gives nothing. From that dead state each of
  6723 holding bits of the front-end page, the analog blocks, the RF page and the page at `0x6001D000` was inverted and
  put back, and `+0x104` [0] tried again after each: none brings the tone back twice (two rows came once). Only the
  vendor's tone call does. INFERRED: the call arms something the first edge of this bit uses up, and what it arms is
  not a holding bit of these four areas.
- `0x67.2` [5] inverted: the tone is 12 dB stronger; put back, it is 18 to 23 dB stronger than before the write, and
  stays there. The level in use is taken at an event, not read from a register all the time.
- `+0x06C` [19:15] moved the tone by 8 to 28 dB in the sweep of E249, which went through every word in order, and by
  nothing here, where only the listed bits were written after a new start. The effect of one field depends on what
  was written and put back before it. Which earlier write: NOT MEASURED.

Among bits that only take the tone away and give it back, order does not matter: the 46 bits that cost 20 dB or more
were inverted two at a time and put back in both orders, 2070 ordered pairs, and the tone returned every time.

**The same bit in two states.** From the cold start, with our target of 2475 MHz, each of 6787 holding bits was
inverted, the search let go and held again. 26 move the code it settles on (and one more leaves it changed when put
back): 22 bits of `0x62` and `0x63`, `0x61.6` [6], [7] and `0x6A.1` [0], [1], [2]. No bit of the front-end page, the
RF page, the page at `0x6001D000` or blocks `0x64`, `0x65`, `0x66`, `0x67`, `0x69`, `0x6B`, `0x6D` does.

**Table 5-35g: Bits whose effect depends on the state**

| Bit | From our cold start | With the vendor's bring-up running |
|---|---|---|
| `0x61.6` [6] | the search stops at code `00`, and does not recover when the bit is put back | nothing, receive or transmit |
| `0x6A.1` [1], [2] | the search stops at code `00` | the carrier moves by 71 kHz and by 10 MHz; the synthesiser's registers read the same |
| `0x6A.1` [0] | the code is changed after the bit is put back | nothing |
| `0x62.2` [7], `0x62.4` [5], `0x62.8` [6], `0x62.9` [4], [5], `0x62.11` [6], `0x63.1` [0] | move the code | none seen in E246, E247 or E249 |
| `0x65.0` [1] to [6] | none on the samples (E248) | [4], [5], [6] take away both paths, [2] only receive, [1], [3] only the tone |
| `0x62.2` [3:0] (E270) | none with [7] clear, the reset state; with [7] set the field moves the code over 20 steps (Table 5-35h) | not tested as a field |
| `0x62.8` [3:0] (E270) | none bit by bit; the value `F` lowers the code by 12 to 20, the value `D` sends it to the top | not tested as a field |

No single bit moves the cold oscillator's range to where the vendor's bring-up has it (50 to 70 codes lower, Section
5.6.6.8): the largest single shift is 8 codes (`0x61.6` [7]).

**The receiver sweep again, in the state reached.** With the baseband switch, gain index 48, the synthesiser set by us
for 2472 MHz and held, and the second board's tone on 2472 MHz throughout, 6222 holding bits of the analog blocks, the
front-end page and the RF page were inverted alone. 80 change the capture: the same families as without the
synthesiser (Section 5.6.6.7): the DC codes, the gain index, the tables of `0x67`, the converter's divider. No bit of
`0x62`, `0x63`, `0x64` or `0x65` does, and nothing looks like a tone.

**Where the ladder stops.** Stage 2 is the highest stage our own cold start reaches with a reading to show for it. For
stage 3 no reading exists from the cold start: the oscillator alone is not seen on air (Table 5-35a), and the samples
show no tone. What is missing is a sign that the oscillator's output and the converters' clock reach the mixers.

NOT MEASURED: which earlier write makes `+0x06C` act. The ladder on the ESP32-C6 is in Section 6.6.13, with the two
side by side in Table 6-58. Pairs from the cold start and the pages outside the four areas are in Section 5.6.6.10.

##### 5.6.6.10 From stage 2 towards stage 3: fields, the tone call's other pages, pairs (E270)

Three experiments on what keeps the cold start at stage 2. Raw output `docs/reference/e270-*.txt`; tools
[`tools/trace/e270_fields.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e270_fields.py) (new method: every value of a register) and [`tools/trace/e269_ladder.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e269_ladder.py) (parts `snap`,
`coldpairs`, `course`). All MEASURED unless marked. The cold start does not reach stage 3 here either.

**Fields, not bits.** From the cold start with our target of 2475 MHz, every value of each of the twelve registers
that hold a bit which moves the held code was written alone, the search let go and held again: 2874 values that the
registers read back. Then the registers that lower the code were written together.

**Table 5-35h: Held code against register value, cold start, target 2475 MHz** (cold code `6B`; `00` and `7F` are the ends of the range)

| Register | Codes reached by any value | What the sweep shows that single bits did not |
|---|---|---|
| `0x61.6` | `00`, `5F`, `67`, `68`, `6B`, `6F` | one number: values up to `1A` stop the search, `1D` to `6B` change nothing, `73` to `F3` give `67`, `F4` and over `5F`. After five of the low values the code does not come back |
| `0x62.2` | `00`, `5B` to `6F` | [4] clear stops the search. [3:0] is a field that acts only with [7] set: `6F` at 0 to 3 down to `5B` at `F` |
| `0x62.3`, `0x62.11` | `00`, `6B` | one bit each ([5]; [6]); no other bit acts at any value |
| `0x62.4` | `6B`, `6F` | [5] alone |
| `0x62.8` | `57` to `6B`, `7F` | [6] takes 4. [3:0] acts at two values only: `F` gives `57` to `5F`, `D` the top of the range |
| `0x62.9` | `6B` to `6F` | 4 codes at most |
| `0x63.0` | `6A` to `7F` | [1] and [4:3] raise the code only |
| `0x63.1`, `0x63.2` | `00`, `68` to `6B`, `7F` | [0] and [1] of `0x63.1` and [0] of `0x63.2` stop the search at one end or the other |
| `0x63.3` [7:2] | `00`, `09`, `6B`, `7F` | only [2] set leaves the search alive, at `09` |
| `0x6A.1` | `00`, `6B`, `7F` | [3:0] as one number: 6 and over runs, 5 and under stops; the value 6 goes to the top at eight values of [7:4], and does not come back |

The lowest code that still follows the target is `57`, with `0x62.8` [3:0] = `F`: 20 codes under the cold `6B`.
Written together, `0x61.6`, `0x62.2` and `0x62.8` (100 combinations of one value for each code a register reaches)
reach `57` and no lower: the three do not add. `0x63.3` [2] set gives `09` at 2475 MHz and `0E` at 2467.5 MHz, and
out-of-range readings with the top bit set at 2490 MHz. With `0x62.2` [7] also set it reads `13`, `0D` and the bottom of the range, `00`. INFERRED: [2] is part of the number the divider counts, not of the oscillator's range; the code
falls as it does for a higher target. NOT MEASURED: where the oscillator then is.

So no field of these twelve registers puts the cold range where the vendor's bring-up has it (50 to 70 codes lower,
Section 5.6.6.8). A count that needs no value: in blocks `0x61`, `0x62`, `0x63` and `0x6A`, 103 bits read differently
after our cold start and after the bring-up alone (40, 32, 16 and 15). INFERRED: under the bring-up the synthesiser does not run in the mode of the cold
start, in which the chip's own search picks the code; the gap is a difference of mode and not one field. Which bits
they are is not recorded here (the positions together with the cold values of Table 5-35h would give the values the
bring-up leaves).

**What differs when the tone runs.** 6906 words were read per state: the four swept areas and fourteen more pages
(Table 5-35i), each state read twice in each of two cycles. A bit counts when it differs the same way in both cycles
and is steady within each state. Only positions are recorded.

**Table 5-35i: Pages read around the vendor's tone call, and bits that differ**

| Page (published base) | Words | Tone running against stopped by `+0x104` [0] | Tone running against the bring-up alone |
|---|---|---|---|
| `SYSTEM` `0x600C0000`, `SYSCON` `0x60026000`, `RTC_IO` `0x60008400`, `APB_SARADC` `0x60040000`, `GPIO` `0x60004000`, `IO_MUX` `0x60009000`, second front-end page `0x60005000`, RF page `+0x000` to `+0x3FC`, page `0x6001D000` to `+0xFFC`, Bluetooth page `0x60011000` | 3696 | 0 | 0 |
| `RTC_CNTL` `0x60008000` | 96 | 0 | 3 |
| `SENS` `0x60008800` | 80 | 0 | 6 |
| Analog bus master `0x6000E000` | 64 | 0 | 23 |
| RF page `+0x400` to `+0xFFC` | 768 | 0 | 8, all in `+0xC48` |
| Wi-Fi MAC page `0x60033000` | 1024 | 3 and 31 (two runs; 25 of the 31 in one word, `+0x830`) | 3 |
| Front-end page `+0x000` to `+0x1FC` | 128 | 28 to 31: `+0x114` [15], `+0x118` (16 bits), `+0x11C` (11), `+0x120` (3) | 85 |
| Front-end page `+0x200` to `+0xFFC` | 896 | the same offsets again every `0x200`; in one run one more bit, at `+0x4C0` [31] | 563 |
| Analog blocks | 154 | 0 | 66 |

- The front-end page repeats every `0x200` up to `+0xFFC`: the bits that differ sit at the same offsets in each
  of the eight copies (INFERRED from that; not tested by writing).
- **Stopped against running:** nothing differs outside the front-end page and the Wi-Fi MAC page. The front-end
  words `+0x114` to `+0x120` do not hold a write: they are readings. Six bits hold a write (second run; two in the first), all on the MAC page
  (`0x60033C24` [2], [4]; `0x60033C38` [5], [10], [14], [24]). In the stopped state each was inverted and put back,
  then left inverted, with `+0x104` [0] tried after each, and last all six together: the tone does not come back.
  So what the tone call arms is not a holding bit of any of these eighteen pages. INFERRED: it is a start event
  inside the baseband, and `+0x114` to `+0x120` are its readings.
- **Running against the bring-up alone:** outside the four swept areas 43 bits differ. 16 hold a write (`RTC_CNTL`
  `+0x54` [12]; `0x6000E044` [11], [13]; `0x6000E0C4` [1], [2], [4], [5]; RF page `+0xC48`, eight bits; `0x60033C24` [4]).
  Each was inverted and put back under the running tone and under the receive test with every stage read: no change
  of level, frequency or synthesiser status, so none goes on the ladder. The 27 that do not hold a write were
  written too and say nothing.

**Pairs from the cold start.** The 22 synthesiser bits and the five stage-3 bits, 351 pairs, each inverted together:
the held code and the second board's energy reading on sixteen channels. 242 pairs end at `00` or `7F`. 162 went to
a second pass (the code with nothing, each bit and both; three rounds of energy readings). Energy three times of
three: one pair, on 2420 MHz, and ten more rounds of that pair show nothing (`-105` dBm both ways): another
transmitter, not ours. The code moves by more than the two bits alone in three pairs, all inside the target's own
number (`0x63.3` [0] with [2], `0x63.3` [0] with `0x63.4` [6], `0x62.8` [6] with `0x63.4` [6]). None of the five
stage-3 bits moves the code, alone or with any synthesiser bit. No pair gives a carrier.

**The two events against time** ([`e270-s3-course.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e270-s3-course.txt), three runs each, 200 energy readings 1.3 ms apart; the
write's place in the row is good to some tens of milliseconds). `+0x104` [0] inverted: the tone is 18 dB up and then
falls to the noise within about 10 to 80 ms of the next row, before the bit is put back; one second later it is
still gone. `0x67.2` [5] inverted: 12 dB up; put back: no change within the row; one second later 17 to 19 dB over
the start.

**Where it stands.** Stage 3 is not reached. Ruled out as the cause: any one field of the twelve registers; any
pair of the 27 bits; a holding bit of the eighteen pages for what the tone call arms. Left: the synthesiser's other
mode (the 103 bits, which cannot be taken from the bring-up under the source rule and have to be found from the
cold start: groups of more than two, starting with the search-stopping bits), and the baseband's start event.

NOT MEASURED: groups of three or more from the cold start; pages not read (the UARTs, the flash controllers, the
eFuse page, the interrupt and access-control pages); analog block ids `0x60`, `0x68`, `0x6C`, `0x6E`, `0x6F`, which
do not answer; what `+0x114` to `+0x120` report; the ladder on the ESP32-C6.

## D. S3 limits and bench verification

The interrupted sweep, capture procedures, two-board method, counts, file inventory and unresolved questions.

**Experiments** · [E246](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9821) · [E247](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9938) · [E248](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10040) · [E249](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10120) · [E269](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10588) · [E270](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10615) · [E272](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10687)

**Manuscript** · [Lines 1860–2264](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L1860-L2264) · [Lines 2838–2888](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L2838-L2888)

> [!WARNING]
> **Interrupted test.** The usable part ends at `0x61.5 = 0x0F`. The 7,920 later readings are invalid. A full power cycle was not tested in this record. See the [last valid readings](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-sweep.txt) and [failure record](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-dead.txt).

##### 5.6.6.11 Every value of blocks 0x61, 0x62, 0x63 and 0x6A from the cold start: stopped at 0x61.5 (E272)

The plan was every value of every register of the four blocks, written alone on our cold start with every stage
read; then the registers that moved something written together. No register state of this chip after a vendor PHY
call is read, kept or compared in this experiment. **It did not get there.** The sweep reached `0x61.5`; sixteen
writes of that register with bit [4] set left the synthesiser dead, and it has stayed dead through every reset
available without taking the board's power away. Stage 3 is not reached, and until the board is recovered stage 2
is not either. Raw output `docs/reference/e272-s3-*.txt`, tool [`tools/trace/e272_cold.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e272_cold.py). All MEASURED unless marked.

**The observing chain.** The second board carried `fw/poke`'s default build, which has no energy meter (command
`h` needs the other build, and nothing was flashed). The reading used instead: ESP-IDF's public receive test on
Wi-Fi channel 11 (2462 MHz) for half a second, then the number of packets of other people's Wi-Fi it saw
(`esp_phy_get_rx_result`). A carrier in or near the channel takes that number down.

**Table 5-35j: Controls for the packet count** (three rounds, [`e272-s3-control.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-control.txt))

| State of this chip | Packets in half a second |
|---|---|
| Reset | 72 to 425 (24 readings) |
| The vendor's test tone on channel 11, 20 dB below full power | 5 to 15 (12 readings) |
| The same on channel 13, 10 MHz higher | 0 to 8 |
| The same on channel 9, 10 MHz lower | 3 to 12 |
| Our cold start, target 2462 MHz, code `77` | 43 to 268 (24 readings) |

So a transmit path shows as a count of a tenth or less, 10 MHz either side of 2462 MHz, and the cold start shows
nothing: the negative control. A state is flagged when its count is under half the lowest recent count at rest, and
counts when it is low three times of three and not low three times of three with the write put back. Limits: the
reading does not give a frequency closer than the 20 MHz around the channel; how weak a carrier it still sees is NOT
MEASURED (the call's lower tone levels gave 0 packets, not more); it depends on the neighbours' traffic, which fell
to 50 to 120 packets at night.

**What was read for each value:** the held code at our targets 2475, 2490 and 2462 MHz (`6B`, `5F`, `77` cold;
"follows" when it falls as the target rises); whether the code reads one value eight times of eight; every register
of the four blocks against the cold start; the front-end words `+0x110` to `+0x124`; the packet count.

**Table 5-35k: The sweep, as far as it is valid** ([`e272-s3-sweep.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-sweep.txt), [`e272-s3-sweep-62.8.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-sweep-62.8.txt); 1552 values)

| Register | Values | What moved |
|---|---|---|
| `0x61.0` | 256 | [0] clear stops the chip (128 values; it came back each time). With [3] clear and the top bits high (30 values, `71` to `F7`) the code is 4 higher at 2475 and 2462 MHz and `0x62.6` reads `02` for `04`. At three values (`95`, `A5`, `C5`) block `0x63` reads its power-on values again in place of our target, and `0x62.12` reads `04`. No count low |
| `0x61.1`, `0x61.2` | 256 each | nothing |
| `0x61.3`, `0x61.4` | 256 each | do not hold a write; nothing. Both are readings that change by themselves from one search to the next (`0x61.4` read `41` to `4C` over the cold starts of this pass) |
| `0x61.5` | 16 valid (`00` to `0F`) | `00`, `02` to `08`, `0A` to `0F`: nothing. `01`, `09`: the chip stops and comes back. `10` to `1F`: see below |
| `0x62.8` (trial run before the sweep) | 256 | as Table 5-35h. New: with [3:0] = `F`, where the code is 12 to 20 lower, `0x62.6` reads `0F` for `04` and `0x62.12` `01` for `00`. No count low |

No value of these gives a carrier by the packet count, and none moves a bit of `+0x110` to `+0x124`.

**New readings.** `0x62.6` moves with two of the fields that move the code (`02`, `04`, `0F`), and `0x62.6` and
`0x62.7` both read `00` in the dead state below, where `0x62.7` otherwise reads `04`, `05` or `07` from search to
search. INFERRED: they report the oscillator's swing, and are a reading for stage 2 that does not need the search to
close. `0x62.7` and `0x61.4` are not steady with nothing written and cannot be compared value by value.

**The dead state** ([`e272-s3-dead.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-dead.txt)). `0x61.5` values `10` to `1F` stopped the chip sixteen times in a row, each
followed by a reset through the enable pin. From the next value on:

| Reading | Before | Since |
|---|---|---|
| Held code, any target | `6B` at 2475 MHz | `00` (eight cold starts of eight) |
| `0x62.6`, `0x62.7` | `04`; `04` to `07` | `00`; `00` or `01` |
| Block `0x63` after the cold start | holds our target | reads its power-on values; a write does not read back. `0x62`, `0x64`, `0x65`, `0x6A`, `0x6B` hold |
| Download mode, no firmware, Section 5.6.7.3 | code `7F`, then `4F` to `5F` | code `00`; every holding register reads its power-on value of Table 5-1 |
| The vendor's test tone (control) | packet count 5 to 15 | 86 to 98, as with the chip reset: no carrier |

Tried without effect: a reset through the enable pin (a power-on reset for registers: `RTC_CNTL_STORE0` and two
analog registers of ours read their reset values after it), one second of deep sleep, the enable pin held low for
90 s, the four power bits off for half a second. After the vendor's tone call and a reset, block `0x63` held our
write for one cold start and the code stayed `00`. Not tried: taking the board's power away. INFERRED: the cause
is not a register; an analog supply of the oscillator is latched off, or damaged. One write of [4] alone had
stopped the firmware before and a reset recovered it (Table 5-29); which of the sixteen values did this, or
whether it is their number, is NOT MEASURED. Rows of the sweep after that point (`0x61.6` to `0x6A.7`, 7,920 values) were
measured on the dead synthesiser, are not results and are not kept.

NOT MEASURED: `0x61.5` from `20`, `0x61.6` to `0x61.8` and all of blocks `0x62`, `0x63` and `0x6A` in the full
form (everything read for each value); the registers together, pairs and triples; what `+0x114` to `+0x120` report
as the synthesiser's settings change (parts `joint` and `words` of the tool are written and have not been run);
whether the board recovers when its power is taken away.

#### 5.6.7 Programming sequences

Each sequence uses only our own writes. Addresses of `RTC_CNTL_ANA_CONF` and `ANA_CONFIG` are the published ones.

> [!NOTE]
> The original example waited indefinitely on a busy bit. The example below includes the bounded wait and error return from the [current reference](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md?plain=1#L1427-L1452).

##### 5.6.7.1 One analog-bus transaction

```c
#define REG(a) (*(volatile uint32_t *)(a))
/* sel: the block's select bit (Table 5-12; 22 for block 0x61). data < 0 reads. */
static int ana(uint8_t block, uint8_t reg, int sel, int data)
{
    uint32_t conf = REG(0x6000E044), conf2 = REG(0x6000E048), v;
    REG(0x6000E044) = (conf | 0x7FFu << 8) & ~(1u << sel);
    REG(0x6000E048) = conf2 & ~0x1FFF0u;              /* every block on the command word 0x6000E004 */
    REG(0x6000E004) = block | reg << 8 | (data < 0 ? 1u << 26 : (uint32_t)data << 16 | 1u << 24);
    for (unsigned i = 0; i < 100000; ++i) {
        v = REG(0x6000E004);
        if (!(v & (1u << 25))) break;
    }
    REG(0x6000E048) = conf2; REG(0x6000E044) = conf;
    if (v & (1u << 25)) return -1;
    return data < 0 ? (int)((v >> 16) & 0xffu) : 0;
}
```

Use exclusive access to the bus. This example returns the byte on a read, 0 on a completed write and
−1 if the busy bit remains set. Stop the sequence on timeout. The 100,000 polls follow the limit in
[`fw/poke`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/fw/poke/main/main.c#L322-L338).
The maximum hardware transaction time is NOT MEASURED.

##### 5.6.7.2 Cold start of the radio blocks

1. Clear bits [31], [30], [28] and [27] of `RTC_CNTL_ANA_CONF` (`0x60008034`).
2. Set them. Blocks `0x62`, `0x63`, `0x64`, `0x65` and `0x6B` now answer and read their power-on values (E178).

Block `0x67` is not reset by this. A reset through the enable pin resets it.

##### 5.6.7.3 Start and hold the synthesiser loop

1. Cold start (5.6.7.2).
2. `0x63.3` |= `0x02`: the code in `0x62.5` leaves `7F` and settles in `4F`..`5F`.
3. `0x62.0` |= `0x80`: the code reads steady.

Works from download mode with no firmware (E208). Step 2 works because it raises the target by 60 MHz: write the
target as `0x63.3` [1:0], `0x63.4` and `0x63.5` (Section 5.6.3.6) and the code follows it, from about 2455 MHz up in this
state (Section 5.6.6.8). Whether the oscillator is then on the target is NOT MEASURED.

##### 5.6.7.4 Capture samples and compute their statistics

The capture engine is in the Wi-Fi MAC block (E223, E225). With a receiver running:

1. Select lanes 0 to 3 with `0x60033D90` = `0x000C2040`. Reserve the bank at `0x3FCD0000` from the heap before handing it to the engine with `0x600C101C` = 4.
2. `0x60033D5C` = `0x80000000 | n`, then the same with bit [19] set: n words are captured, at 80 per microsecond.
3. Wait for bit [18]. Clear the word and `0x600C101C`.
4. Decode [9:0] and [19:10] as signed values in the order used by `g` (Section 5.5.7). The inferred gain index is in [27:20].

[`tools/trace/e246_s3.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e246_s3.py) selects the lanes before calling `fw/poke` command `g N`. The script converts its sums to mean, deviation,
I-Q correlation and lag-1 correlation. With a third argument, `g N DIV STEP`, it also measures a narrow signal near a
given frequency (Section 5.6.8.5).

For one receive check on an S3 running `fw/poke`, run `E246_CHAN=6 python3 tools/trace/e246_s3.py PORT rx`.
It starts the vendor receive test on channel 6, reads `0x62.12` [3:2] twice and attempts one capture
for any pair of readings. Only a completed capture produces sample statistics. Completion confirms
that the engine filled the buffer. It does not establish the receiver frequency.

##### 5.6.7.5 Reach block 0x61 while the vendor receive test runs

Clear `ANA_CONFIG` [22] before the transaction of Section 5.6.7.1 and set it again afterwards.

##### 5.6.7.6 Cold start to a converter that delivers, no vendor PHY call

1. Clocks and power domain by ESP-IDF's open-source calls (`fw/poke` command `m`), then the cold start of 5.6.7.2.
2. `0x6002600C` |= `0x2`: the baseband runs and the capture of 5.6.7.4 returns words that are not zero.
3. `RF+0x02C` (`0x6001C02C`): bit [23] set and a gain index in [30:24]. At index 48 the samples are a steady mean with
   steps of a count or two.
4. Search the two codes of front end `+0x078` until the mean is at zero (Section 5.6.6.7).

This is as far as our own writes reach (E248): no signal from the antenna is in these samples.

#### 5.6.8 Bench verification

##### 5.6.8.1 Test setup

**Table 5-36: Setup**

| Item | Value |
|---|---|
| Board | ESP32-S3 development board, chip revision v0.2, MAC `e8:3d:c1:xx:xx:xx`; core revision not read |
| Second board (E208 to E210 only) | ESP32-S3 revision v0.2, MAC `48:ca:43:af:1f:d0` |
| Link | the board's UART bridge, 115200 baud; its reset line is the chip's enable pin |
| At rest, host | download mode, `tools/phy_poke.py`, no firmware |
| At rest, firmware | `fw/poke` built with ESP-IDF v5.4.4: command `m`, then the four power bits set |
| Receiver live | `fw/poke`: `m`, `x i`, `x r 14 0` (vendor PHY `phy_version 711`); antenna as fitted, ordinary room |
| Instrument | capture of 16380 words at 80 MS/s (205 us), statistics on the chip; a figure is the median of 3, 5 or 7 shots |
| Scripts | [`tools/trace/e246_s3.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e246_s3.py), [`tools/trace/e246_tables.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e246_tables.py) |
| Date | 2026-12-28 and 2026-12-29 |

##### 5.6.8.2 Method of the live sweep

For each bit that holds: invert it, take the median of 3 shots, restore it. If a statistic leaves the range of the
baseline (taken over 18 shots and renewed every 64 bits) by more than the width of that range, the bit is tried three
more times, each against 5 shots taken just before; it counts as a change only if the same statistic leaves its range
in all four. After each register the baseline is checked, and the chip is reset and the receive test started again if
it did not come back.

Section 5.6.12 reports a change when it exceeds one of: 1 dB of noise power, 12 counts of mean, 0.05 of I-Q correlation,
15% of the I to Q deviation ratio, 0.03 of lag-1 correlation, any change of gain index. Smaller ones are marked
`small`; the mean wanders by up to 10 counts by itself, so those are not findings.

Baseline on channel 14: gain index 76, I-Q correlation 0.00 to 0.04, lag-1 correlation 0.87 to 0.89, no railed word.
HW QUIRK: the noise deviation differed from boot to boot, between 5 and 17 counts and not always equal in I and Q
(I 12, Q 6 in one boot; 7.4 and 6.2 in the next; 16.5 and 16.5 in E244). It was steady within a boot, and every
comparison here is within one boot.

##### 5.6.8.3 Results

**Table 5-37: Sweep totals**

| Sweep | Bits tested | Change, 4 of 4 | Left the range once | No change | Firmware stops |
|---|---|---|---|---|---|
| Analog blocks at rest (couplings) | 1115 | 34 move another register | n/a | 1080 | 5, of which 4 while testing whether the bit holds |
| Analog blocks, receiver live | 1110 | 56 | 98 | 953 | 3 |
| Front-end page, receiver live | 2432 | 48 | 287 | 2097 | 0 |
| RF page below `+0x400`, receiver live | 2577 | 17 | 286 | 2274 | 0 |

Per block in Section 5.6.12.15. Registers `0x6A.4` and `0x6D.6` were not swept live: one bit of each stops the firmware
(`0x6A.4` [2], `0x6D.6` [4], found at rest) and the sweep skipped the register. About one bit in nine left the range
on its first trial and not again: that is the rate at which something else is on the channel.

**Agreement between passes.** Block `0x61` was swept after the others and is not in this count. Of the 99 bits that changed the samples in the channel 14 sweep (analog and front end),
88 exceeded the thresholds above; 84 of those did so again on channel 1, which is a busy channel here. The DC code steps
of Table 5-33 agree within 2 counts over three passes. One effect of the first sweep did not repeat and is not claimed:
`0x62.1` [6], noise up 27 dB (a burst on the channel).

**Check against published names.** `I2C_BBPLL_OR_LOCK` drops when a divider bit is inverted; `RSTB_DIV_ADC` stops the
samples; `EXT_DIG_DREG` stops the firmware; `I2C_SAR_M` is select bit 18 and `ANA_SAR_CFG2_M` routing bit 16.

##### 5.6.8.4 Not measured

- **Frequency without the vendor's bring-up.** Section 5.6.3.6 measures the carrier of a receiver the vendor library
  started. The loop of Section 5.6.3.4, started by us from a cold start, has not been measured on air: that needs a
  receive path, and Section 5.6.6.7 did not get one.
- **What switches the transmit path on.** Section 5.6.6.8: not single bits, not the groups tried, and not the contents of
  3668 words and registers of the vendor's tone state. Open: writes in order (strobes), pages not yet read, the Wi-Fi
  MAC's transmit start.
- **What switches the radio-frequency path on** from a cold start. Single bits (20877 tried), single words written whole
  (2494) and two synthesiser registers against each other (8192 cells) are done and found nothing. Not tried: the gain
  tables behind the index, more than one bit of the port at a time, the Wi-Fi MAC armed for receive by our own writes,
  and the second front-end page at `0x60005000`, which reads zero in this state.
- **Why the mean sits at one of a few levels** and moves between them on unrelated writes (Section 5.6.6.7).
- **The transmit side beyond level.** Section 5.6.4.4 has the level of a sent packet against block `0x6B`, part of `0x67`
  and the stored front-end words. The spectrum of what is sent, and the calibration loop of `+0x144`, are open: they
  need a receiver that captures samples of this board's signal.
- **Other gain indices.** The receiver sat at 76. Entries 1 to 15 of the three tables in block `0x67`, and any per-gain
  word, were therefore not exercised. Holding `+0x104` [0] inverted, which gave index 73 in E244, left it at 76 here.
  The bits of Table 5-35 that move the gain index were found last and not used for this.
- **Bit combinations and field values.** Every test inverts one bit. A field whose single bits each do little is missed.
- **Direction.** Whether an effect belongs to setting or clearing a bit is not recorded while vendor code holds the register.
- **The values the vendor's calibration arrives at**, on purpose: they have to come from our own procedure.
- **Block `0x6001D000`** against the receiver, the 137 RF words above `+0x3FC` that hold a bit, a second pass over the RF page, and the ESP32-C3.
- **Silicon other than revision v0.2**, and the core revision of this board.

##### 5.6.8.5 The two-board frequency measurement (E247)

**Table 5-38: Setup**

| Item | Value |
|---|---|
| This board | as Table 5-36, `fw/poke`: `m`, `x i`, `x r 6 0` (channel 6 unless stated) |
| Other board | ESP32-C6 devkit, revision v0.2, a hand's width away, `fw/poke`: `m`, `x i`, `x o CHAN 50`, a single tone at a Wi-Fi channel's centre, 20 dB below full power (the call's backoff, published as 0.25 dB a unit) |
| Instrument | three captures of 16380 samples at 80 MS/s. The first gives a rough offset from the lag correlations. The second and third are turned back by that frequency on the chip and summed over segments of 64 and 1024 samples (`g N DIV STEP`); the phase from one segment to the next gives the rest |
| Figure | offset = this chip's carrier minus the tone, median of 3 or 5 such measurements |
| Script | [`tools/trace/e247_freq.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e247_freq.py) |
| Date | 2026-12-29 |

**Table 5-39: Checks of the method** (10 measurements each, [`docs/reference/e247-method.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-method.txt))

| Tone on channel | Expected | Median | Lowest to highest |
|---|---|---|---|
| 4 (2427 MHz) | +10 MHz | +10019.63 kHz | 0.08 kHz |
| 5 (2432 MHz) | +5 MHz | +5019.78 kHz | 0.19 kHz |
| 6 (2437 MHz) | 0 | +20.14 kHz | 0.43 kHz |
| 7 (2442 MHz) | -5 MHz | -4979.46 kHz | 0.39 kHz |
| 8 (2447 MHz) | -10 MHz | -9979.15 kHz | 0.29 kHz |
| 5 again | +5 MHz | +5021.01 kHz | 0.31 kHz |
| none | n/a | no steady value (-11.0 to +11.0 MHz); gain index 76 | n/a |

The five channels are 5000.0 kHz apart within 0.4 kHz, and the constant 20 kHz is the difference between the two
crystals (8 parts in a million). It moved by 1.2 kHz during this check and between 20 and 31 kHz over the session, so
an absolute frequency here is good to about that, and a difference taken within a minute to a fraction of a kHz.

HW QUIRK of the instrument: the receiver's gain control puts a strong tone at the converter's full scale, where 2 to 10%
of the samples clip. The harmonics that makes pull a frequency read from the lag correlations alone by up to 40 kHz,
in a pattern that repeats every 2.5 MHz of offset. The narrow sums are not affected: the first pass of this
measurement used the lag correlations only, showed register weights that were not binary, and was discarded.

A carrier counts as found on the other channels when at least two tone channels see it and agree within 200 kHz; a
locked carrier agrees within 0.5 kHz. One pass was made of each sweep.

##### 5.6.8.6 Second pass of the single-bit carrier sweep (E248)

The sweep of Table 5-24 was run a second time some hours later, same commands, with the search on the other
channels left out: a carrier that leaves the passband is reported as lost and not looked for
([`docs/reference/e248-s3-bits-pass2.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-bits-pass2.txt), compared with [`tools/trace/e248_pass2.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e248_pass2.py)). MEASURED.

| Kind of row | First pass | The same in the second |
|---|---|---|
| carrier within 1 kHz, level within 2 dB | 84 | 84 |
| carrier moved and still in the passband | 17 | 17 |
| no tone in the passband | 19 | 19 |

All 120 rows repeat in kind. Of the 16 that moved by more than 1 kHz in both passes:

- **Eight agree within 1 kHz**: `0x63.4` [0], [1] and `0x63.5` [2] to [7], the low end of the frequency word.
- **`0x63.4` [2] and [3]** read 468.4 and 937.2 kHz against 474.9 and 940.3: the second pass has the binary weights
  (468.75 and 937.5), the first read 6 and 3 kHz high there, as E247 noted.
- **`0x62.1` [4] and `0x62.2` [3]**, the two unlocked carriers of Table 5-24, sit 10.09 and 3.52 MHz away against
  10.05 and 4.42: a carrier that is not locked does not come back to the same place.
- **`0x63.4` [4], [5], [6] and `0x63.0` [3]** read 20 to 73 kHz away from the first pass (1894.1, 3823.1, 7428.5 and
  7072.8 kHz against 1874.4, 3750.0, 7499.9 and 6999.7). The first pass has the binary weights. INFERRED: the last
  stage of the measure is unambiguous over 78.1 kHz only (one turn per 1024 samples), and in the second pass the
  stage before it was off by more than half of that; the baseline of the second pass itself read +5096.1 kHz against
  +5026.3 kHz in the first. The tone was 6 dB lower in the samples and the gain index 16 lower than in E247, so the
  boards did not lie as they had. The large shifts of this pass are not to be used; the kind of each row is.

The ESP32-C6's sweep (Section 6.6.4.8, 152 bits) was repeated in the same session
([`docs/reference/e248-c6-bits-pass2.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-c6-bits-pass2.txt)): all 152 rows repeat in kind, 113 with the carrier within 1 kHz, 22 moved
and 17 lost. The twelve low bits of its frequency word agree within 0.3 kHz; `0x63.4` [4], [5], [6] read 70 to 73 kHz
high, the same fault of the measure; and seven carriers that sit 14 to 19.5 MHz away with a bit of `0x63.1` or `0x63.3`
inverted come back 45 to 136 kHz from where they were.

#### 5.6.9 Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did not measure.

| Entry | Subject | Sections |
|---|---|---|
| E75 | The vendor bring-up's poll of `0x62.7` is an analog-bus read | 5.6.3.1 |
| E175 | Where the vendor bring-up acts (ESP32-C3) | 5.6.4.3, 5.6.6.2 |
| E178 | The analog bus from the host: select bits, power bits, cold start (ESP32-C3) | 5.6.2.2, 5.6.2.3, 5.6.7.2 |
| E179, E180 | Memory-mapped pages from the host; register periods | 5.6.2.2, 5.6.2.4 |
| E181, E210 | The S3 from power-on; resets that leave application state | 5.6.2.3, 5.6.5 |
| E208 | Synthesiser loop from our own writes; front-end port at rest | 5.6.3, 5.6.6.2, 5.6.7.3 |
| E209 | Block `0x67` from power-on; calibrations 2 to 4 do not answer at rest | 5.6.2.3, 5.6.4 |
| E223, E225 | The sample capture engine | 5.6.7.4 |
| E232 | What the receive path depends on | 5.6.6.4 |
| E244 | Calibration result registers against a live receiver; DC and imbalance switches | 5.6.4.3, 5.6.4.4, 5.6.6.3 |
| E246 | Two bus masters and routing; select bit of `0x61`; every bit at rest and against the receiver; correction words; states | all |
| E247 | Carrier frequency against the synthesiser registers, with an ESP32-C6 as tone source; transmit level against block `0x6B`, with the C6 as receiver | 5.6.3.6, 5.6.4.4, 5.6.8.5 |
| E248 | From our own cold start with no vendor PHY call: the baseband switch, the gain index held, what acts on the converter's samples, DC codes by our own search; no signal received. Second pass of the single-bit carrier sweep | 5.6.6.7, 5.6.7.6, 5.6.8.6 |
| E249 | Towards a carrier from our own cold start: the second board as an energy meter, the cold synthesiser against our frequency word, every bit against the vendor's tone, group searches, and the tone state's contents written into three other states; no carrier | 5.6.6.8 |
| E268 | Counts per block of bits with a known effect (Table 5-8a), from the raw files of E246, E247 and E249 | 5.6 |
| E269 | The bring-up as a ladder of stages: knock-out with every stage read, steps against levels, the sweeps again from the cold start | 5.6.6.9 |
| E270 | Towards stage 3: every value of the registers that move the cold code; what differs on eighteen pages around the tone call; pairs from the cold start; the two events against time | 5.6.6.10 |
| E272 | Every value of blocks `0x61`, `0x62`, `0x63`, `0x6A` from the cold start with every stage read, the second board counting packets: 1552 values valid, no carrier; stopped at `0x61.5`, which left the synthesiser dead | 5.6.6.11 |

#### 5.6.10 Files

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| [`docs/reference/e246-s3-bus.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-bus.txt) | Both command words against every block; routing bits; select bit of `0x61` |
| [`docs/reference/e246-s3-classify.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-classify.txt) | Power-on value and holding bits of every analog register, download mode |
| [`docs/reference/e246-s3-words.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-words.txt) | Holding bits of the front-end, RF and `0x6001D000` words |
| [`docs/reference/e246-s3-couple.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-couple.txt), [`e246-s3-fecouple.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-fecouple.txt) | Couplings at rest |
| [`docs/reference/e246-s3-live-analog.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-live-analog.txt), [`e246-s3-live-front-end.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-live-front-end.txt), [`e246-s3-live-rf.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-live-rf.txt) | Single-bit sweeps against the receiver, channel 14 |
| [`docs/reference/e246-s3-recheck-ch1.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-recheck-ch1.txt) | The hits again on channel 1 |
| [`docs/reference/e246-s3-recheck-gain.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-recheck-gain.txt) | The hits again with `+0x104` [0] held inverted |
| [`docs/reference/e246-s3-bits-front-end.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-bits-front-end.txt), [`e246-s3-bits-analog.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-bits-analog.txt) | Per-bit tables of the words and registers that act, 7 shots each way |
| [`docs/reference/e246-s3-states.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-states.txt), [`e246-s3-chans.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e246-s3-chans.txt) | Bits that differ between states and between channels |
| [`tools/trace/e246_s3.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e246_s3.py) | All of the above |
| [`tools/trace/e246_tables.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e246_tables.py) | Writes Section 5.6.12 from the raw files |
| [`docs/reference/e247-method.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-method.txt), [`e247-level.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-level.txt) | E247: checks of the two-board method |
| [`docs/reference/e247-s3-bits.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-s3-bits.txt), [`e247-s3-word-bits.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-s3-word-bits.txt) | E247: single bits of `0x62` and `0x63` against the carrier |
| [`docs/reference/e247-s3-word.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-s3-word.txt), [`e247-s3-coarse.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-s3-coarse.txt), [`e247-s3-abs.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-s3-abs.txt), [`e247-s3-n.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-s3-n.txt) | E247: code sweeps of the frequency word and the coarse code; absolute check; the whole part |
| [`docs/reference/e247-s3-tx.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-s3-tx.txt) | E247: transmit level against block `0x6B`, `0x67` and the stored front-end words |
| [`tools/trace/e247_freq.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e247_freq.py) | E247, all of it |
| [`docs/reference/e248-s3-gate.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-gate.txt), [`e248-s3-cold-sweep.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-cold-sweep.txt) | E248: the baseband switch, lanes, and every bit after the switch alone |
| [`docs/reference/e248-s3-gain-index.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-gain-index.txt) | E248: all 128 gain indices held in turn, tone off and on |
| [`docs/reference/e248-s3-index48-sweep.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-index48-sweep.txt), [`e248-s3-index48-words.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-index48-words.txt) | E248: every bit and every word at index 48 |
| [`docs/reference/e248-s3-tone.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-tone.txt), [`e248-s3-lo.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-lo.txt), [`e248-control.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-control.txt) | E248: the tone against six cold states and against the synthesiser grid; the same tone under the vendor's receive test |
| [`docs/reference/e248-s3-dc.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-dc.txt) | E248: the DC code search, five cold starts |
| [`docs/reference/e248-s3-bits-pass2.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-s3-bits-pass2.txt), [`e248-c6-bits-pass2.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e248-c6-bits-pass2.txt) | E248: second pass of the single-bit carrier sweep, this chip and the ESP32-C6 |
| [`tools/trace/e248_cold.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e248_cold.py), [`tools/trace/e248_pass2.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e248_pass2.py) | E248: the cold-start parts; the comparison of two passes |
| [`tools/trace/e249_tx.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e249_tx.py), [`e249_row.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e249_row.py) | E249: the group searches and controls; rows of the sixteen channels |
| [`docs/reference/e249-instrument.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-instrument.txt), [`e249-s3-cold.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-cold.txt), [`e249-s3-synth-cold.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-synth-cold.txt) | E249: what the energy meter reads; the cold start on sixteen channels; the cold synthesiser against our targets |
| [`docs/reference/e249-s3-control-fe.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-control-fe.txt), `-ana.txt`, `-rf.txt`, `-bb.txt` | E249: every bit against the vendor's tone |
| [`docs/reference/e249-s3-climb.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-climb.txt), [`e249-s3-grid-a.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-grid-a.txt) | E249: single bits and one group from the cold start |
| [`docs/reference/e249-s3-rx-port.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-rx-port.txt), [`e249-s3-idle-port.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-idle-port.txt), [`e249-s3-idle-port14.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-idle-port14.txt), [`e249-s3-idle-tone-word.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-idle-tone-word.txt), [`e249-s3-rx-tone-word.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-rx-tone-word.txt), [`e249-s3-tone-port.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-tone-port.txt) | E249: the groups on top of the vendor's bring-up |
| [`docs/reference/e249-s3-transplant-rx.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-transplant-rx.txt), `-idle.txt`, `-cold.txt` | E249: the tone state's contents written into three other states |
| [`tools/trace/e272_cold.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e272_cold.py), [`docs/reference/e272-s3-control.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-control.txt), [`e272-s3-sweep.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-sweep.txt), [`e272-s3-sweep-62.8.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-sweep-62.8.txt), [`e272-s3-dead.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e272-s3-dead.txt) | E272: the packet-count control; the sweep as far as it is valid; the state the chip was left in |
| `fw/poke` | The firmware; commands `i`, `j`, `g`, and for the cold start `n`, `v` and `y`. On the ESP32-C6, built with `sdkconfig.ed`, command `h` is the energy meter of E249 |

#### 5.6.11 Glossary

| Term | Meaning |
|---|---|
| At rest | No vendor radio call has run since reset |
| Count | One step of the 10-bit captured sample |
| DC | The mean of the captured I or Q samples |
| Gain index | Bits [27:20] of a captured word; 76 in noise on this board |
| Holds | Reads back inverted after being written inverted |
| I-Q correlation | Correlation coefficient of I and Q over one capture; zero for a balanced receiver in noise |
| Lag-1 correlation | Magnitude of the correlation of a sample with the one before it; falls when the spectrum widens |
| Receiver live | The vendor receive test is running and our bit is written on top |
| Routing bit | Bit of `ANA_CONFIG2` that hands a block to the second bus master |
| Select bit | Bit of `ANA_CONFIG` cleared to address a block |

> [!NOTE]
> The register lists continue in Section 5.6.12 of the reference. The measurement conditions and the row affected by E272 are included here before the sweep totals.

#### 5.6.12 Every register

Written by [`tools/trace/e246_tables.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e246_tables.py) from the raw files `docs/reference/e246-s3-*.txt`. All rows MEASURED on the board of Section 5.6.8.1.

- **Power-on**: read in download mode straight after a reset through the UART bridge, the four analog power bits set by us.
- **Holds**: mask of the bits that read back inverted after being written inverted, one at a time.
- **At rest**: other registers that read differently (3 of 3) with the bit inverted, firmware running, no vendor radio call.
- **Receiver live**: what the received samples do with the bit inverted alone while the vendor receive test runs on Wi-Fi channel 14
  (4 of 4 against a baseline taken just before). No entry means no change that repeated. `small` means a statistic left its range by less than the thresholds of Section 5.6.8.2.
  `(channel 14 only)`: the re-run on channel 1 showed no change of the same kind and sign. Block `0x61` and the RF page were not re-run.

##### 5.6.12.1 Analog block 0x61, 9 registers

| Reg | Power-on | Holds | Published field | At rest | Receiver live |
|---|---|---|---|---|---|
| 0 | `0F` | `FF` | [0] `ULP_IR_RESETB` | [0] firmware stops | [0] firmware stops; [3] small (mI) |
| 1 | `02` | `FF` |  |  |  |
| 2 | `08` | `FF` |  |  |  |
| 3 | `49` | `00` | [3] `ULP_BG_O_DONE_FLAG`; [0] `ULP_O_DONE_FLAG` |  |  |
| 4 | `7C`, differs from reset to reset | `00` |  |  |  |
| 5 | `00` (E210) | Mask undetermined. Inverting [0] stops the loader. Avoid setting [4] (Section 5.6.5.1, E272) | [6] `ULP_IR_FORCE_CODE`; [2:0] `BOD_THRESHOLD` | [4] firmware stops | [4] firmware stops |
| 6 | `80` | `FF` | [7:0] `ULP_EXT_CODE` | [6] moves 62.6, 63.0, 63.1, 63.10, 63.11, 63.12, 63.13, 63.14, 63.15, 63.2, 63.3, 63.4, 63.5, 63.6, 63.7, 63.8, 63.9 | [4] noise -1.0 dB; [5] noise +2.2 dB; [6] DC I +27 Q -12, I-Q correlation +0.11, I/Q balance 0.94 to 0.75; [7] noise +6.8 dB, DC I -51 Q -22, I-Q correlation -0.09 |
| 7 | `0F` | `FF` |  |  |  |
| 8 | `53` (E210) | `01` below bit 1; the loader stops answering when bit [1] is inverted |  | [1] firmware stops | [1] firmware stops |

##### 5.6.12.15 Sweep totals

| Sweep | Result |
|---|---|
| block 62 | 6 bits change the received samples (4 of 4), 8 left the range once and did not repeat, 58 no change, 0 stop the firmware, 56 do not hold |
| block 63 | 4 bits change the received samples (4 of 4), 8 left the range once and did not repeat, 36 no change, 0 stop the firmware, 80 do not hold |
| block 64 | 7 bits change the received samples (4 of 4), 12 left the range once and did not repeat, 61 no change, 0 stop the firmware, 48 do not hold |
| block 65 | 7 bits change the received samples (4 of 4), 3 left the range once and did not repeat, 14 no change, 0 stop the firmware, 104 do not hold |
| block 66 | 8 bits change the received samples (4 of 4), 2 left the range once and did not repeat, 62 no change, 0 stop the firmware, 56 do not hold |
| block 67 | 5 bits change the received samples (4 of 4), 38 left the range once and did not repeat, 413 no change, 0 stop the firmware, 56 do not hold |
| block 69 | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 72 no change, 0 stop the firmware, 56 do not hold |
| block 6a | 14 bits change the received samples (4 of 4), 1 left the range once and did not repeat, 35 no change, 0 stop the firmware, 72 do not hold |
| block 6b | 0 bits change the received samples (4 of 4), 13 left the range once and did not repeat, 75 no change, 0 stop the firmware, 40 do not hold |
| block 6d | 0 bits change the received samples (4 of 4), 11 left the range once and did not repeat, 81 no change, 0 stop the firmware, 32 do not hold |
| block 61 | 5 bits change the received samples (4 of 4), 2 left the range once and did not repeat, 46 no change, 3 stop the firmware, 72 do not hold |
| fe +0x000..+0x03c | 0 bits change the received samples (4 of 4), 37 left the range once and did not repeat, 407 no change, 0 stop the firmware, 68 do not hold |
| fe +0x040..+0x07c | 36 bits change the received samples (4 of 4), 50 left the range once and did not repeat, 362 no change, 0 stop the firmware, 64 do not hold |
| fe +0x080..+0x0bc | 4 bits change the received samples (4 of 4), 32 left the range once and did not repeat, 219 no change, 0 stop the firmware, 257 do not hold |
| fe +0x0c0..+0x0fc | 0 bits change the received samples (4 of 4), 45 left the range once and did not repeat, 273 no change, 0 stop the firmware, 194 do not hold |
| fe +0x100..+0x13c | 8 bits change the received samples (4 of 4), 21 left the range once and did not repeat, 106 no change, 0 stop the firmware, 377 do not hold |
| fe +0x140..+0x17c | 0 bits change the received samples (4 of 4), 12 left the range once and did not repeat, 54 no change, 0 stop the firmware, 446 do not hold |
| fe +0x180..+0x1bc | 0 bits change the received samples (4 of 4), 65 left the range once and did not repeat, 447 no change, 0 stop the firmware, 0 do not hold |
| fe +0x1c0..+0x1fc | 0 bits change the received samples (4 of 4), 25 left the range once and did not repeat, 229 no change, 0 stop the firmware, 258 do not hold |
| rf +0x000..+0x03c | 5 bits change the received samples (4 of 4), 76 left the range once and did not repeat, 393 no change, 0 stop the firmware, 38 do not hold |
| rf +0x040..+0x07c | 2 bits change the received samples (4 of 4), 20 left the range once and did not repeat, 351 no change, 0 stop the firmware, 139 do not hold |
| rf +0x080..+0x0bc | 3 bits change the received samples (4 of 4), 26 left the range once and did not repeat, 322 no change, 0 stop the firmware, 161 do not hold |
| rf +0x0c0..+0x0fc | 1 bits change the received samples (4 of 4), 50 left the range once and did not repeat, 399 no change, 0 stop the firmware, 62 do not hold |
| rf +0x100..+0x13c | 5 bits change the received samples (4 of 4), 43 left the range once and did not repeat, 354 no change, 0 stop the firmware, 110 do not hold |
| rf +0x140..+0x17c | 0 bits change the received samples (4 of 4), 20 left the range once and did not repeat, 185 no change, 0 stop the firmware, 307 do not hold |
| rf +0x180..+0x1bc | 1 bits change the received samples (4 of 4), 39 left the range once and did not repeat, 201 no change, 0 stop the firmware, 271 do not hold |
| rf +0x1c0..+0x1fc | 0 bits change the received samples (4 of 4), 5 left the range once and did not repeat, 48 no change, 0 stop the firmware, 459 do not hold |
| rf +0x200..+0x23c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x240..+0x27c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x280..+0x2bc | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x2c0..+0x2fc | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x300..+0x33c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x340..+0x37c | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x380..+0x3bc | 0 bits change the received samples (4 of 4), 0 left the range once and did not repeat, 0 no change, 0 stop the firmware, 512 do not hold |
| rf +0x3c0..+0x3fc | 0 bits change the received samples (4 of 4), 7 left the range once and did not repeat, 21 no change, 0 stop the firmware, 484 do not hold |

### 5.7 Open items

Everything in the open items of the C3, and also:

- the C3 pages from power-on, for a clean word-by-word comparison;
- whether the synthesiser code the loop holds (Section 5.2.3, E208) is right for a channel, from our own cold start: the frequency word and the coarse code are measured with the vendor's start (Section 5.6.3.6);
- the items listed as not measured in Section 5.6.8;
- a capture of a signal of known frequency (Section 5.5.6);
- the receive path on without the vendor library: the digital side, the converter and the DC codes come up from our own writes (`WIFI_BB_CFG` [1], `RF+0x02C`, `+0x078`; Section 5.6.6.7, E248); the radio-frequency path in front of the converter does not yet;
- a carrier from our own cold start: the synthesiser follows our frequency word, and nothing is sent; the contents of the vendor's tone state do not make a tone in any other state, so the search goes on over writes in order (Section 5.6.6.8, E249).

## E. C6 analog bus and synthesiser

Host access, power and reset order, dependencies, search behavior, carrier measurements and transmit levels.

**Experiments** · [E243](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9562) · [E245](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9721) · [E247](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9938) · [E262](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10436) · [E263](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10444) · [E271](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10648)

**Manuscript** · [Lines 2891–2914](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L2891-L2914) · [Lines 2974–2991](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L2974-L2991) · [Lines 3099–3796](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L3099-L3796)

> [!NOTE]
> The fixed command register used here applies to download mode. Under firmware, [E271](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10648) verified master selection through `ANA_CONF2` for five blocks. See [Table 6-16a](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md?plain=1#L2511-L2532).

### 6.1 Access and power conditions

#### 6.1.1 Measurement conditions

The analog blocks were read with the board as its own application had left it. No analog register values are listed,
because the content of a block after a vendor library has run is not a property of the chip. All accesses were reads,
except writes to the clock and select words of the analog-I2C master, which were restored afterwards.

> [!NOTE]
> The analog block defaults were measured later, after a reset (E245): Section 6.6.

#### 6.1.2 Analog-I2C master access

**Table 6-1: Conditions for analog bus access**

| Item | Register | Condition | Confidence |
|---|---|---|---|
| Analog-I2C master clock | `0x600AF800` (master), `0x600AF01C` (`MODEM_LPCON_CLK_CONF_FORCE_ON`) | `MODEM_LPCON_CLK_CONF` bit [2] (set already in download mode) is not sufficient. The master words read zero until `MODEM_LPCON_CLK_CONF_FORCE_ON` bit [2] (`0x600AF01C`) is set | MEASURED |
| Analog block access in download mode | `I2C_ANA_MST_ANA_CONF1` (`0x600AF81C`), `I2C1_CTRL` (`0x600AF804`) | `I2C_ANA_MST_ANA_CONF1` is written as `0x00FFFFFF` with the bit of the target block clear. The command goes to **`I2C1_CTRL`**, with the same word layout as the published code and no read flag. Nothing answers on `I2C0_CTRL` | MEASURED |

> [!WARNING]
> **HW QUIRK.** The clock enable bit in `MODEM_LPCON_CLK_CONF` alone leaves the master words reading zero. The force-on
> bit is also required.

> [!NOTE]
> The [earlier B or C hypothesis](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L2964-L2965) concerned the location of the link layer. E262 and E263 identified a separate MAC.

#### 6.4.3 Parts

The block has three parts, as on the C5.

**Table 6-4: Bluetooth block parts**

| Part | Range | Date word | Writable words | Confidence |
|---|---|---|---|---|
| A | `+0x000`..`+0x1FF`, mirrored up to `+0x7FF` | none found | 72 | MEASURED |
| B | `+0x800`..`+0xBFF` | `0x02201240` at `+0xBFC` | 196 | MEASURED |
| C | `+0xC00`..`+0xCFF`, mirrored up to `+0xFFF` | none found | 17 | MEASURED |

Part B repeats every `0x100`: its 196 writable words are 4 × 49, and the date word reads at `+0x8FC`, `+0x9FC`, `+0xAFC`
and `+0xBFC`. Table 7-18 counts one period (49 words, date word `+0x8FC`).

> [!NOTE]
> Later tests (E262 and E263) place parts A to C in the baseband. The Bluetooth MAC at `0x600A1000` handles packet commands and events. See the [C6 Bluetooth manual](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/chips/esp32c6.md).

> [!NOTE]
> Table 6-9a combines the earlier sweep with the corrected measurements in E271. See part F for the five blocks whose first writes failed.

### 6.6 Analog side: analog bus, power bits, nine analog blocks and the synthesiser

This section covers E243, E245, E247, E249, E268 and E271. It supersedes the notes of Sections 6.1.1 and 6.2 that say the analog defaults are not measured.

**Table 6-9a: The analog side in plain words.** One row per block. MEASURED means the role follows from an effect
measured on air; PUBLISHED that ESP-IDF names it; GUESS that it is our reading of the evidence. The last three columns
count the block's writable bits: those with an effect in at least one on-air test (this chip's receiver, E268 and
E271; its transmitted tone's frequency and level, E247, E268 and E271), those tested with none, and those not written
at all. The tests ran on top of the vendor's bring-up, one bit at a time (Sections 6.6.12 and 6.6.13). For blocks
`0x61`, `0x66`, `0x69`, `0x6A` and `0x6D` only E271 counts: before it their writes did not land (Section 6.6.13).
Counted by [`tools/trace/e268_tables.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e268_tables.py).

| Block | What it does | How sure | Evidence | Effect | None seen in the state tested | Not written |
|---|---|---|---|---|---|---|
| `0x62` | Synthesiser: the oscillator. Its enable, its coarse tuning code, the search that finds the code | MEASURED | carrier vanishes without the enable and moves 1.6 MHz a code (6.6.4.2, 6.6.4.8); 5 bits take a received tone away (6.6.12) | 10 | 86 | 0 |
| `0x63` | Synthesiser: the divider that sets the frequency. A 16-bit fraction in units of 60 MHz | MEASURED | every bit of the word moves the carrier by its binary weight (6.6.4.8) | 28 | 28 | 0 |
| `0x6B` | Transmit amplifier chain: gain and bias | MEASURED that it is transmit only; GUESS which stage | 6 bits move the transmitted tone by 2 dB or more (12 by 1.2 dB), none changes what the receiver reads; power bit named `XPD_TXRF_I2C` (6.6.5, 6.6.12) | 6 | 98 | 0 |
| `0x67` | A table of 32 bytes with mode bits for both paths | GUESS | `0x67.2` [5] takes the received signal away entirely, `0x67.24` [5] and `0x67.25` [5] cost it 8 to 22 dB, `0x67.0` [6] costs the transmitted tone 10 dB; 252 bits show nothing (6.6.5, 6.6.12) | 4 | 252 | 0 |
| `0x6A` | Bias | PUBLISHED; MEASURED that it feeds the synthesiser and the receive chain | `regi2c_bias.h`; one bit makes block `0x63` stop answering at rest (6.6.2.7) and takes the tone away; four bits cost the receiver 18 to 46 dB (6.6.13); four bits are published as a supply's code and were not written | 5 | 23 | 4 |
| `0x61` | Low-power bias and the brown-out detector | PUBLISHED; MEASURED that the radio needs it | `regi2c_lp_bias.h`, `regi2c_brownout.h`; one bit makes blocks `0x63` and `0x6A` stop answering (6.6.2.7); one takes both signals away, one changes the tone's level, two move the carrier by 1.4 and 3.5 kHz (6.6.13); three bits end the connection | 4 | 57 | 3 |
| `0x66` | System PLL: the clock of the digital side | PUBLISHED; MEASURED that the receiver depends on it | `regi2c_bbpll.h`; three bits cost the receiver 26 to 73 dB, none changes the tone (6.6.13) | 3 | 69 | 0 |
| `0x69` | SAR converter (the ADC pins) and temperature sensor. Not part of the radio | PUBLISHED | `regi2c_saradc.h`; no bit acts on the receiver or the tone (6.6.13) | 0 | 64 | 0 |
| `0x6D` | Regulators of the digital supplies | PUBLISHED | `regi2c_dig_reg.h`; no bit acts on the receiver or the tone (6.6.13); 26 bits are voltage codes and switches and were not written | 0 | 70 | 26 |
| all nine | | | | 60 | 747 | 33 |
| Receive amplifier, mixer, filter and the converters | On the ESP32-S3 these are blocks `0x64` and `0x65`. On this chip those ids do not answer (6.6.2.1) | not found | where this chip keeps them is not known; its memory-mapped front end is not mapped | | | |
| The 40 MHz crystal | Reference of both PLLs | GUESS | `0x61.7` [2:0] move the carrier by 0.6 to 3.5 kHz with the synthesiser's registers unchanged (6.6.13); not confirmed as a crystal trim | | | |

"None seen" is a statement about one state: this chip's radio already running after the vendor's bring-up, one bit at
a time. It is not "does nothing". The sweep repeated from a cold start finds bits that act only there, and bits
that act only under the bring-up (Table 6-57; for the ESP32-S3, Table 5-35g). A bit can also act only together with
another, and the receiver test has a blind spot of its own (Section 6.6.12).

#### 6.6.1 Overview and scope

This section describes the analog side of the ESP32-C6 as far as it has been measured from the register side: the
internal bus that reaches the analog blocks, the power bits that switch them, every register of the nine blocks that
answer, and the search that tunes the radio's synthesiser. The vendor publishes names for five of the nine blocks and
for a part of their registers. It publishes nothing for the four blocks of the radio (0x62, 0x63, 0x67, 0x6B).

The first register tests were done from a host computer with the chip in download mode: no firmware ran, and nothing was
written to flash. That is also their limit: they say what each register holds and what follows it inside the chip,
not what it does to a carrier. Sections 6.6.4.8 and 6.6.5 add that for the synthesiser and for block 0x6B. For those the
chip ran firmware with the vendor's bring-up, sent a tone, and a second board measured its frequency and level (E247).

To start: Section 6.6.6.6 is a complete program that brings up the bus, powers the blocks, runs a synthesiser search and
forces a code. Section 6.6.11 lists every register.

##### 6.6.1.1 Status summary

**Table 6-10: What has been measured**

| Subject | Result | Section | Confidence |
|---|---|---|---|
| Analog bus from the host | Answers on every connection with three clock writes | 6.6.2.3, 6.6.6.1 | MEASURED |
| Which power bit switches which block | All six bits of `PMU_RF_PWC` [31:26], nine blocks | 6.6.2.5 | MEASURED |
| Block 0x69 needs its power before its reset is released | Its registers read their reset values only in that order, 20 of 20 against 0 of 12 | 6.6.2.5 | MEASURED |
| Blocks 0x64 and 0x65 | No answer under any of 32 power settings, 2 masters, 24 select bits | 6.6.2.1 | MEASURED |
| Register map of nine blocks | 144 registers read; 807 bits hold a write, in 105 registers | 6.6.11 | MEASURED |
| Reset values | Every one of the 105 writable registers returns to the same value after a reset | 6.6.2.6 | MEASURED |
| What follows each writable bit at rest | 807 bits inverted alone, 153 observers | 6.6.11 | MEASURED |
| Two bits that make other blocks stop answering | `0x61.0` [0] and `0x6A.2` [3] | 6.6.2.7 | MEASURED |
| Synthesiser enable | `0x62.0` [5], with a start condition on bits [7:6] | 6.6.4.2 | MEASURED |
| Synthesiser search | Started by our own writes; result in `0x62.5`; 200 runs | 6.6.4.4 | MEASURED |
| What sets the search result | A 4-bit field of `0x63.3` moves it over the whole range | 6.6.4.5 | MEASURED |
| Carrier frequency against the registers | 60 MHz x (N + word / 65536), word in `0x63.4` and `0x63.5`; N = 40 below 2460 MHz; coarse code `0x62.1`; loop holds over 42 MHz | 6.6.4.8 | MEASURED (with the vendor's bring-up running) |
| Blocks 0x6B and 0x67 against a transmitted tone | 12 bits of 0x6B and 2 of 0x67 change its level; none its frequency | 6.6.5 | MEASURED (with the vendor's bring-up running) |
| A carrier from our own writes alone | none seen between 2401 and 2423 MHz after a cold start and one search; the rest of the band not looked at (Section 6.6.7.3, E249) | 6.6.7.3 | MEASURED (negative) |
| Every writable bit against this chip's receiver | 18 of 807 change its energy reading (10 in E268, where five blocks were not written; 8 more in E271); the frequency word cannot show in this test | 6.6.12, 6.6.13 | MEASURED (with the vendor's bring-up running) |
| Blocks 0x61, 0x66, 0x69, 0x6A, 0x6D against a transmitted tone | E268's 295 bits were not written. E271: 5 bits act at 1 kHz or two index steps, 2 stop the chip, none of 0x66, 0x69, 0x6D | 6.6.13 | MEASURED (with the vendor's bring-up running) |
| The bring-up as a ladder of stages | 71 of 807 bits placed on five stages; the cold start reaches stage 2 by the search's code only | 6.6.13 | MEASURED |
| Bits that act in one state only | Table 6-57: four act only from the cold start, the frequency word and coarse code only under the bring-up | 6.6.13 | MEASURED |
| Order among bits that take a signal away | none: 810 ordered pairs, the signal returned every time | 6.6.13 | MEASURED |
| `0x67.2` [5] | an event: the tone's level stays changed after it is put back; no holding bit restores it twice | 6.6.13 | MEASURED |
| The channel's integer part; received samples | none | n/a | NOT MEASURED |

##### 6.6.1.2 What this section does not replace

> [!WARNING]
> A radio that works still needs the vendor's PHY bring-up (`esp_phy_enable()`, in a closed library). This section
> opens the registers that bring-up writes to. It does not yet give the values a working radio needs, and the project
> does not copy them: a value that vendor code wrote is the vendor's choice, not a property of the chip.

**Table 6-11: What is and is not recorded here**

| Kind of value | Recorded | Reason |
|---|---|---|
| A register's value after a reset, where the reset was shown to restore it | yes | A property of the chip (Section 6.6.2.6) |
| What the chip does after one of our own writes | yes | Our own measurement |
| A status register's reading in download mode | yes, marked "status" | Produced by the chip, not written by anyone |
| Any value read after an application or the vendor's bring-up ran | no | The vendor's choice |

The mask ROM runs before download mode and is vendor code. Whether it writes an analog register was not measured. The
reset values of three blocks published for both chips (0x66, 0x69, 0x6D) agree with those read on the ESP32-S3
straight after power-on in all but two writable registers (Section 6.6.3.2), so they are taken as the chip's own.

##### 6.6.1.3 Conventions

- **Register names.** An analog register is written block, a dot, and the register number in decimal: `0x62.5` is
  register 5 of block 0x62. Names in capitals (`PMU_RF_PWC`, `I2C_ANA_MST_ANA_CONF1`, `IR_RESETB`) are the vendor's
  published names, from ESP-IDF v5.4.4. Words such as "synthesiser" for a block without a published name are this
  project's reading of its behaviour.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Register contents are two hexadecimal digits in code type (`a4`). Addresses and masks carry a `0x` prefix.
- **Cold start.** `PMU_RF_PWC` bits [31:26] cleared, then bits [31:27] set, then bit [26] set (Section 6.6.6.3). Most
  measurements begin with one.
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 6-12: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 6.6.7.1 |
| PUBLISHED | Taken from a published ESP-IDF header or source file, named where it is used |
| INFERRED | Concluded from measurements or from published names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour that a reader would not expect |

#### 6.6.2 System integration

##### 6.6.2.1 Blocks

The analog blocks are not memory mapped. A small bus master in the modem's low-power domain reaches them: each block
has an 8-bit id, 8-bit registers, and one select bit in the master.

**Table 6-13: Analog blocks**

| Block | Select bit | Power bit of `PMU_RF_PWC` | Registers in use | Writable registers | Published name | Subject |
|---|---|---|---|---|---|---|
| 0x61 | [8] | none (always on) | 0 to 10 | 8 | `I2C_ULP`, `I2C_BOD` | Low-power bias calibration, brown-out detector |
| 0x62 | [5] | [31] | 0 to 18 | 12 | none | Synthesiser (Section 6.6.4) |
| 0x63 | [4] | [31] | 0 to 6 | 7 | none | Synthesiser (Section 6.6.4) |
| 0x66 | [7] | none | 0 to 10 | 9 | `I2C_BBPLL` | System PLL |
| 0x67 | [2] | none | 0 to 31 | 32 | none | A table of 32 bytes |
| 0x69 | [9] | [27], reset [26] | 0 to 7 | 8 | `I2C_SAR_ADC` | SAR ADC and temperature sensor |
| 0x6A | [6] | none | 0 to 3 | 4 | `I2C_BIAS` | Bias |
| 0x6B | [3] | [28] | 0 to 15 | 13 | none | Not known; powered by the transmit power bit |
| 0x6D | [10] | none | 0 to 14 | 12 | `I2C_DIG_REG` | Digital regulators |

Select bits of the five published blocks are PUBLISHED (`components/esp_rom/patches/esp_rom_hp_regi2c_esp32c6.c`) and
agree with what was measured; those of the other four are MEASURED (E180). The registers of every block repeat every
32 register numbers (MEASURED, 256 registers read per block).

Blocks 0x64 and 0x65 exist on the ESP32-C3 and the ESP32-S3. On this chip they did not answer: 32 values of
`PMU_RF_PWC` [31:27], each followed by bit [26], on both masters, under each of 24 select bits, registers 0 and 1 read
only `00` or `ff` (MEASURED, 3072 transactions per block).

##### 6.6.2.2 Memory map

**Table 6-14: Addresses used in this section**

| Address | Name | Contents | Confidence |
|---|---|---|---|
| `0x600AF010` | `MODEM_LPCON_I2C_MST_CLK_CONF` | [0] `CLK_I2C_MST_SEL_160M`, the master's clock select | PUBLISHED; effect MEASURED |
| `0x600AF018` | `MODEM_LPCON_CLK_CONF` | [2] `CLK_I2C_MST_EN`, the master's clock enable | PUBLISHED; effect MEASURED |
| `0x600AF01C` | `MODEM_LPCON_CLK_CONF_FORCE_ON` | [2] `CLK_I2C_MST_FO`, the master's clock forced on | PUBLISHED; effect MEASURED |
| `0x600AF024` | `MODEM_LPCON_RST_CONF` | [2] `RST_I2C_MST`, the master's reset | PUBLISHED; effect MEASURED |
| `0x600AF800` | `I2C_ANA_MST_I2C0_CTRL` | Command word of the first master. No block answered in download mode | MEASURED |
| `0x600AF804` | `I2C_ANA_MST_I2C1_CTRL` | Command word of the second master. All nine blocks answered here in download mode | MEASURED |
| `0x600AF818` | `I2C_ANA_MST_ANA_CONF0` | [23:0] hold a write; [31:24] read only, status (Table 6-15) | MEASURED |
| `0x600AF81C` | `I2C_ANA_MST_ANA_CONF1` | Block select: all ones in [23:0] with the block's bit clear | PUBLISHED; MEASURED |
| `0x600AF820` | `I2C_ANA_MST_ANA_CONF2` | In download mode this read `0x00000004`. Published code reads a master select from it | PUBLISHED; not written here |
| `0x600B0154` | `PMU_RF_PWC` | [31:26] power and reset bits of the radio's analog blocks (Table 6-17) | PUBLISHED; effect MEASURED |

**Table 6-15: Status bits of `I2C_ANA_MST_ANA_CONF0`**

| Bit | Reads | What moves it | Confidence |
|---|---|---|---|
| [24] | 1 | Nothing tried. Published as `I2C_MST_BBPLL_CAL_DONE` | PUBLISHED name; value MEASURED |
| [27] | 1 with the synthesiser enabled, 0 otherwise | Power bit [31] and `0x62.0` [6:5] (Section 6.6.4.2). No other bit of 0x62 or 0x63 | MEASURED |
| [29] | 1 | Nothing tried moved it: no power bit, no analog bit | MEASURED |
| [31:30], [28], [26:25] | 0 | Nothing tried moved them | MEASURED |

At rest the word reads `0x2900E408` with the radio blocks powered and `0x2100E408` without. Bits [2] and [3] are
published as the stop and start of the PLL's calibration (Section 6.6.3.2).

##### 6.6.2.3 Clock and reset of the bus master

**Table 6-16: What the master needs before the first transaction**

| Step | Write | Without it | Confidence |
|---|---|---|---|
| 1 | `MODEM_LPCON_CLK_CONF` [2] = 1 | Set already in download mode | MEASURED (E180) |
| 2 | `MODEM_LPCON_CLK_CONF_FORCE_ON` [2] = 1 | The master's words read zero | MEASURED (E180) |
| 3 | `MODEM_LPCON_I2C_MST_CLK_CONF` [0] = 1 | The first transaction never ends on 8 of 12 connections | MEASURED (E243) |

> [!WARNING]
> **HW QUIRK.** Without step 3 the bus works on about one connection in three, and every word that can be read is
> the same on a connection that works and one that does not (E243). With it, 12 of 12 connections answer. The same
> bit is set by ESP-IDF's published `regi2c_ctrl_ll_master_configure_clock()`.

A transaction that did not end is recovered by step 3 followed by a reset of the master, `MODEM_LPCON_RST_CONF` [2]
set and cleared: 14 of 14 (MEASURED, E243).

##### 6.6.2.4 A transaction in download mode

1. Write `I2C_ANA_MST_ANA_CONF1` = `0x00FFFFFF` with the block's select bit clear.
2. Write `I2C_ANA_MST_I2C1_CTRL` = block id | register << 8 for a read, and | data << 16 | 1 << 24 for a write.
3. Read `I2C_ANA_MST_I2C1_CTRL` until bit [25] reads 0. For a read, the byte is in [23:16].

The word layout is PUBLISHED (the same source file); that the second master is the one that answers, and that a read
needs no flag, are MEASURED. From the host one transaction takes two to three serial exchanges.

##### 6.6.2.5 Power bits

**Table 6-17: `PMU_RF_PWC` (`0x600B0154`), bits [31:26]**

| Bit | Published name | Blocks that answer only with it | Other effect seen | Confidence |
|---|---|---|---|---|
| [31] | `XPD_PLL_I2C` | 0x62, 0x63 | `I2C_ANA_MST_ANA_CONF0` [27] reads 1 | MEASURED |
| [30] | `XPD_CKGEN_I2C` | none | none | MEASURED |
| [29] | `XPD_RFRX_PBUS` | none | none | MEASURED |
| [28] | `XPD_TXRF_I2C` | 0x6B | none | MEASURED |
| [27] | `XPD_PERIF_I2C` | 0x69, together with [26] | With [27] alone 0x69 reads `ff` | MEASURED |
| [26] | `PERIF_I2C_RSTB` | 0x69, together with [27] | With [26] alone 0x69 reads `00` | MEASURED |

The word reads `0x08000000` after a reset. Blocks 0x61, 0x66, 0x67, 0x6A and 0x6D answer with all six bits clear.
Blocks 0x62, 0x63 and 0x6B read `00` in every register while not powered, and lose what was written to them: each
cold start returns them to their reset values.

> [!WARNING]
> **HW QUIRK.** Block 0x69 comes up with its reset values only when bit [27] is set before bit [26]. With both set
> in one write, or [26] first, its registers read other values that differ from run to run.

**Table 6-18: Block 0x69 against the order of bits [27] and [26]** (4 runs each, MEASURED)

| Order | Registers 0 to 7 |
|---|---|
| [27], then [26] | `00 60 11 00 60 11 2f 00`, 4 of 4 |
| [31:27], then [26] | the same, 4 of 4 |
| [27], [26], [26] cleared, [26] set | the same, 4 of 4 |
| both in one write, then [26] cleared and set | the same, 4 of 4 |
| [27], then [26], then [31:28] | the same, 4 of 4 |
| [27] and [26] in one write | `00 20 00 00 48 08 04 00` three times, `00 20 00 00 40 08 06 00` once |
| [26], then [27] | `00 20 00 00` then `48`, `68` or `40`, then `08` or `00`, `04`, `04` |
| [31:26] in one write | `00 20 00 00` then `48`, `40` or `08`, then `08 04 00` |

Bit [26] is a reset that is active when clear, as its published name says: clearing and setting it with the power on
brings the reset values back.

##### 6.6.2.6 What a reset restores

A reset through the board's UART bridge (the EN pin) returns every writable analog register to one value.

**Table 6-19: Reset test** (one run, MEASURED)

| Block | Registers written | Changed how | Read back as written | Read the first value again after the reset |
|---|---|---|---|---|
| 0x61 | 8 | one bit each | 8 | 8 |
| 0x62 | 12 | every writable bit inverted | 12 | 12 |
| 0x63 | 7 | every writable bit inverted | 7 | 7 |
| 0x66 | 9 | one bit each | 9 | 9 |
| 0x67 | 32 | every writable bit inverted | 32 | 32 |
| 0x69 | 8 | every writable bit inverted | 8 | 8 |
| 0x6A | 4 | one bit each | 4 | 4 |
| 0x6B | 13 | every writable bit inverted | 13 | 13 |
| 0x6D | 12 | one bit each | 12 | 12 |

So the reset values of Section 6.6.11 are the chip's, whatever ran before the reset. Blocks 0x62, 0x63, 0x69 and 0x6B
are also restored by their power bits alone. Three connections in a row read the same value in every register
except the status registers `0x61.4` (`52`, `53`) and `0x61.9` (`54`, `55`).

In the supply, PLL and bias blocks only one bit per register was changed for this test, so as not to move a supply
far. A reset that restores one bit of a register is taken to restore the register (INFERRED).

##### 6.6.2.7 Blocks that depend on other blocks

> [!WARNING]
> **HW QUIRK.** Two bits outside the synthesiser make blocks stop answering: every register of the block reads `ff`
> while the bit is in that state, and writes to the block are lost.

**Table 6-20: Bits that stop a block answering** (3 of 3 each, MEASURED)

| Bit | State | Blocks that read `ff` | Also |
|---|---|---|---|
| `0x61.0` [0], published `IR_RESETB` | 0 | 0x63, 0x6A | `0x61.3` reads `40`, `0x61.4` `80`, `0x62.12` `08`, `0x66.8` `50` |
| `0x6A.2` [3] | 0 | 0x63 | `0x62.12` reads `08` |

Both blocks answer again when the bit is set. INFERRED: block 0x61 produces a bias that 0x6A and 0x63 need, and
`0x6A.2` [3] gates what 0x6A passes on to the synthesiser.

**Table 6-21: Other couplings between blocks** (3 of 3 each, MEASURED)

| Bit | State | What follows |
|---|---|---|
| `0x61.8` [5] | 0 | `0x62.12` reads `04`; afterwards `0x6B.14` reads `00` until the next cold start |
| `0x6A.0` [7] | 1 | `0x62.12` reads `04` |
| `0x6A.2` [4] | 0 | `0x62.12` reads `05` or `01` |
| `0x62.0` [5] | 0 | `I2C_ANA_MST_ANA_CONF0` [27] reads 0 |

`0x62.12` is the synthesiser's status register (Section 6.6.4.3). No bit of 0x66, 0x67, 0x69, 0x6B or 0x6D moved a
register of another block.

##### 6.6.2.8 Writes that end the connection

Five writes ended the serial connection to the chip. A reset brought it back each time, with every register at its
reset value.

**Table 6-22: Writes that end the connection** (MEASURED)

| Write | Runs | Published name |
|---|---|---|
| `0x61.5` [0] set | 3 of 3 | lowest bit of `BOD_THRESHOLD` |
| `0x61.5` [4] set | 3 of 3 | none |
| `0x61.8` [1] cleared | 3 of 3 | none |
| `0x61.5` [6] set with `0x61.6` = `f0` | 2 of 2 | `IR_FORCE_CODE` with `EXT_CODE` |
| `0x61.5` [6] set with `0x61.6` = `ff` | 2 of 2 | the same |

INFERRED: each resets the chip or stops its clock. Which was not measured. No bit of any other block ended the
connection, among them every bit of the PLL block: `PCR_SYSCLK_CONF` reads `0x28000200` in download mode, and its
published clock select field [17:16] is then 0, the crystal.

#### 6.6.3 Always-on blocks

These five answer with every power bit clear. Their registers are listed in Section 6.6.11 with the published field
names. This section holds what was measured beyond the table.

##### 6.6.3.1 Block 0x61: low-power bias and brown-out detector

Published names: `regi2c_lp_bias.h` (`I2C_ULP`) and `regi2c_brownout.h` (`I2C_BOD`).

**Table 6-23: The calibration of block 0x61** (MEASURED)

| Step | Observed | Runs |
|---|---|---|
| At rest | `0x61.3` = `49`: `O_DONE_FLAG` [0] and `BG_O_DONE_FLAG` [3] set, and bit [6]. `0x61.4` (`OCODE`) steady | 100 reads |
| `0x61.0` [0] (`IR_RESETB`) cleared | `0x61.3` = `40`, `0x61.4` = `80`; blocks 0x63 and 0x6A read `ff` | 20 of 20 |
| Set again | Done flags back and a new `OCODE` at the first read, 27 ms later | 20 of 20 |
| `OCODE` after that | `52` 7 times, `53` 11 times, `54` twice | 20 |
| `0x61.0` [1] cleared and set again | `OCODE` reads `91` afterwards; `8d`, `8e`, `90`, `91` after four runs of the register map, which inverts that bit | 1; 4 |
| `0x61.5` [6] (`IR_FORCE_CODE`) set, `0x61.6` (`EXT_CODE`) `00` to `e0` | `OCODE` does not change | 5 values |

`OCODE` is the result of a calibration that runs by itself when the block leaves reset, and it differs by a few
counts from run to run. A forced code does not show in `OCODE`; what it does was not measured, apart from Table 6-22.
`0x61.9` is a second read-only register (`54` to `56`); `0x61.7` [5] cleared makes it read `20`.

##### 6.6.3.2 Block 0x66: the system PLL

Published names: `regi2c_bbpll.h`. Reset values `18 25 50 08 63 80 63`, `0x66.9` = `96`, `0x66.10` = `03`. The
ESP32-S3 reads the same after power-on except `0x66.4` (`6b`) and `0x66.9` (`92`) (E178).

**Table 6-24: The PLL's status register `0x66.8`** (MEASURED)

| Condition | `0x66.8` | In the published fields |
|---|---|---|
| At rest | `c2`, 100 of 100 reads | `OR_LOCK` and `OR_CAL_END` set, `OR_CAL_CAP` = 2 |
| `0x66.1` [4] (`IR_CAL_ENX_CAP`) set | `42` | lock lost, cap 2 |
| `0x66.2` [0] set (`OC_REF_DIV` 0 to 1) | `cc` | locked, cap 12 |
| `0x66.2` [1], [2] or [3] set | `6f` | not locked, `OR_CAL_OVF` set, cap 15 |
| After `0x66.2` was restored | `4e` | not locked; `c2` again after a reset |
| After `0x66.1` was restored | `c2`, or `c1` once | locked |
| `0x61.0` [0] cleared | `50` | not locked, `OR_CAL_UDF` set |

The published start and stop of the calibration (`I2C_ANA_MST_ANA_CONF0` [3] and [2]) changed nothing in `0x66.8` or
in bit [24] of that word: 10 cycles, then neither bit, then both (MEASURED). INFERRED: the PLL was already calibrated
and locked, and a new calibration needs more than these two bits. The published sequence in
`components/esp_hw_support/port/esp32c6/rtc_clk.c` was not run.

##### 6.6.3.3 Block 0x6A: bias

Published: one field, `DREG_1P1_PVT` in `0x6A.1` [3:0] (`regi2c_bias.h`), not written here. Reset values
`77 77 1a 07`. Three of its bits reach the synthesiser (Tables 2-8 and 2-9).

##### 6.6.3.4 Block 0x6D: digital regulators

Published names: `regi2c_dig_reg.h`. Reset values `f0 04 80 04 98 18 98 18 1f 0f`, `0x6D.13` = `4e`, `0x6D.14` =
`80`: the same as the ESP32-S3 after power-on in every writable register (E178).

Thirty bits of this block and of `0x6A.1` are published as a regulator's voltage code or its power switch. They were
not written (Section 6.6.11, "not written (supply)"). Every other bit holds a write. `0x6D.11` and `0x6D.12` are status:
`04` and `16` after a reset, `05` and `00` after `0x6D.9` was written and restored.

##### 6.6.3.5 Block 0x67: a table

Thirty-two registers that each hold all eight bits. Reset values: `00 00 2a f4`, sixteen times `10`, twelve times
`1e`. No register of any block follows any of its 256 bits at rest (MEASURED). On the ESP32-S3 the same block is
written by the bring-up in the stretch that follows the first synthesiser calibration
(`docs/open-phy-calibration.md`). What reads the table, and when, is NOT MEASURED.

##### 6.6.3.6 Block 0x69: SAR ADC

Published names: `regi2c_saradc.h`. Reset values `00 60 11 00 60 11 2f 00`, the same as the ESP32-S3. All 64 bits
hold; nothing follows them at rest. Power and reset order: Section 6.6.2.5. The published
`regi2c_ctrl_ll_i2c_saradc_enable()` sets two more bits (`ANA_I2C_SAR_FORCE_PD` clear, `ANA_I2C_SAR_FORCE_PU` set);
the block answered the same with and without them (scratch run, 4 combinations, not in the raw files).

#### 6.6.4 Synthesiser blocks 0x62 and 0x63

Both are powered by `PMU_RF_PWC` [31], published as `XPD_PLL_I2C`, and both carry the ids the ESP32-C3 and ESP32-S3
use for the radio's synthesiser. The role names below are this project's.

##### 6.6.4.1 Registers

**Table 6-25: Block 0x62**

| Register | Reset | Access | Role | Confidence |
|---|---|---|---|---|
| `0x62.0` | `70` | R/W | Enable and search trigger (4.2, 4.4) | MEASURED |
| `0x62.1` | `00` | R/W | No effect seen at rest or on the search (16 values). With a carrier running: the oscillator's coarse code (6.6.4.8) | MEASURED |
| `0x62.2` | `18` | R/W | Forced code A: [7] enable, [3:0] code (6.6.4.6) | MEASURED |
| `0x62.3` | `61` | R/W | [6] must be 1 for a code; [1] lowers the search result (6.6.4.5) | MEASURED |
| `0x62.4` | `2c` | R/W | [5] cleared: `0x62.12` reads `02`. No effect on the search | MEASURED |
| `0x62.5` | `a4` | RO | The code in use | MEASURED; role INFERRED |
| `0x62.6` | `0c` | RO | Shows forced code A; `08` when disabled | MEASURED |
| `0x62.7` | `03` | RO | Status (6.6.4.3) | MEASURED |
| `0x62.8` to `0x62.10` | `80 f0 a0` | R/W | No effect seen at rest or on the search | MEASURED |
| `0x62.11` | `24` | R/W | [6] set: code `00`, no search | MEASURED |
| `0x62.12` | `00` | RO | Status (6.6.4.3) | MEASURED |
| `0x62.13` | `00` | RO | Read `00` in every run | MEASURED |
| `0x62.14` | `85` | RO | Shows forced code B | MEASURED |
| `0x62.15` | `30` | R/W | Forced code B: [6:5] mode, [4:0] code. [6:5] = 00: no search | MEASURED |
| `0x62.16` | `07` | R/W | [0] cleared: `0x62.17` reads `00` | MEASURED |
| `0x62.17` | `ff` | RO | Shows forced code C; `20` when disabled | MEASURED |
| `0x62.18` | `60` | R/W | Forced code C: [6] cleared, [5:0] code | MEASURED |
| `0x62.19` to `0x62.31` | `00` | none | Hold nothing | MEASURED |

**Table 6-26: Block 0x63**

| Register | Reset | Access | Role | Confidence |
|---|---|---|---|---|
| `0x63.0` | `5b` | R/W | [1] must be 1 for a code; [3:2] other than `10`: some searches end on `be` | MEASURED |
| `0x63.1` | `ab` | R/W | [0] cleared: the search gives `5f`. [1:0] = `01`: code `00` | MEASURED |
| `0x63.2` | `00` | R/W | [0] set: code `00` | MEASURED |
| `0x63.3` | `08` | R/W | [7:4] must be 0 for a code; [3:0] sets the search result (6.6.4.5) | MEASURED |
| `0x63.4` | `dd` | R/W | Moves `0x62.12` at rest. Search: `be` or `b8` once each in 32 runs. High byte of the frequency word, 234.375 kHz a step (6.6.4.8) | MEASURED |
| `0x63.5` | `dd` | R/W | Low byte of the frequency word, 915.5 Hz a step (6.6.4.8) | MEASURED |
| `0x63.6` | `07` | R/W | No effect seen, at rest, on the search or on a running carrier | MEASURED |
| `0x63.7` | `00` | none | Holds nothing | MEASURED |

##### 6.6.4.2 Enable

`0x62.0` [5] is the enable. When it is clear the synthesiser is off, whatever the other bits are.

**Table 6-27: Disabled and enabled readings**

| Register | Disabled | Enabled, at rest |
|---|---|---|
| `0x62.5` | `00` | `a4` (now and then `a3`) |
| `0x62.6` | `08` | `0c` |
| `0x62.7` | `04` | `03` |
| `0x62.12` | `09` | `00` |
| `0x62.17` | `20` | `ff` |
| `I2C_ANA_MST_ANA_CONF0` [27] | 0 | 1 |

**Table 6-28: `0x62.0` bits [7:5], from three starting states** (3 runs each after a cold start, 72 runs, MEASURED)

| [7:5] written | From disabled (`10`) | From the reset value (`70`) | From `b0` |
|---|---|---|---|
| `000`, `010`, `100`, `110` | disabled | disabled | disabled |
| `001` | stays disabled | stays enabled | enabled |
| `011` | enabled | enabled | enabled |
| `101` | half enabled | half enabled | half enabled |
| `111` | enabled | enabled | enabled |

"Half enabled" (`b0`): `0x62.5` reads `a4`, but `0x62.17` reads `20`, `0x62.7` reads `00`, `01` or `03`, and
`I2C_ANA_MST_ANA_CONF0` [27] reads 0 in 6 of 9 runs.

> [!NOTE]
> **HW QUIRK.** Bit [5] alone does not start a disabled synthesiser: it needs bit [6] or bit [7] with it. Once
> enabled, it stays enabled with bit [5] alone.

`a4` at rest is a preset, not a result: it is the same after every cold start (8 of 8, E243) and with a pause of up to
3 s after one.

##### 6.6.4.3 Status registers

**Table 6-29: `0x62.12`** (MEASURED)

| Reads | When |
|---|---|
| `00` | Enabled, at rest |
| `04` | After a search (200 of 200). At rest with one of `0x63.0` [1], [2], [3], `0x63.1` [0], `0x63.4` [4], [6], [7], `0x61.8` [5], `0x6A.0` [7] changed |
| `08` | At rest with `0x63.1` [1], `0x63.2` [0], any bit of `0x63.3`, `0x63.4` [5], `0x62.11` [6] or `0x6A.2` [3] changed, or `0x61.0` [0] clear |
| `09` | Disabled |
| `05` | While forced code A is on (`0x62.2` [7]); with `0x6A.2` [4] clear |
| `02` | `0x62.4` [5] clear |
| `01` | `0x62.8` = `ff` (E243) |

E243 also read `04` with `0x63.1` [5] or `0x63.4` [2], [3] inverted. E245 did not.

INFERRED: bits [3] and [2] are two comparator outputs, high and low, and bit [0] says a code is forced or absent.

**Table 6-30: `0x62.7`** (MEASURED)

| Reads | When |
|---|---|
| `03` | Enabled, at rest and after a search (200 of 200) |
| `04` | Disabled |
| `07` | `0x62.11` [6] set |
| `00`, `01` | Half enabled (`0x62.0` = `b0`) |

##### 6.6.4.4 The search

Writing `0x62.0` from a value with bit [5] clear to `e0` starts a search. The result is in `0x62.5` at the first read
afterwards and stays there.

**Table 6-31: Conditions for a search** (MEASURED)

| Condition | Evidence |
|---|---|
| The value before has bit [5] clear | 16 of 16 such values searched, 3 runs each; 16 of 16 values with bit [5] set did not (`a4`) |
| The value written is `e0`: bits [7:5] = `111`, bits [4:0] = 0 | `e1` to `e7`: `a4`, 6 of 6 each. `e8`, `f0`, `f8`: `a4` (E243) |
| `0x62.15` [6:5] is not `00` | 64 values with `00`: `a4` or `a5`. 192 others: a search |
| `0x62.3` [6], `0x63.0` [1] set; `0x63.1` [1:0] = `11`; `0x63.2` [0], `0x62.11` [6], `0x63.3` [7:4] clear | Otherwise the code reads `00` or `5f` (6.6.4.5) |

**Table 6-32: The search with reset values**

| Measurement | Result | Runs | Confidence |
|---|---|---|---|
| Result after a cold start | `84` 93 times, `82` 65, `88` 42 | 200 | MEASURED |
| Status after it | `0x62.6` = `0c`, `0x62.7` = `03`, `0x62.12` = `04`, `0x62.13` = `00`, `0x62.14` = `85`, `0x62.17` = `ff` | 200 of 200 | MEASURED |
| Time | Finished at the first read, 14 ms after the trigger write | 6 | MEASURED |
| The result afterwards | The same in 200 reads; kept when `0x62.0` is written back to `70` | 1; 3 | MEASURED |
| Again without a cold start | `84` 27 times, `82` 25, `88` 8 | 60 | MEASURED |
| A pause of 0, 0.01, 0.1, 1 or 3 s before the trigger | The same three codes | 10 each | MEASURED |
| Modem clock words forced on (`0x600A9814`, `0x600A9818` = `0x00FFFFFF`) | `84` 16 times, `82` 10, `88` 4 | 30 | MEASURED |

The three results are `1000 0010`, `1000 0100` and `1000 1000`: one bit of the low four set, never two, never none.
INFERRED: the search ends on a last step that noise decides, and does not track afterwards. Why the low bits come
out one-hot is not known.

##### 6.6.4.5 What sets the result

Each row is a search after a cold start with one register changed. Registers not listed did not move the result: 16
values of each, two searches per value (`0x62.1`, `0x62.2`, `0x62.4`, `0x62.8`, `0x62.9`, `0x62.10`, `0x62.16`,
`0x62.18`, `0x63.5`, `0x63.6`).

**Table 6-33: `0x63.3` [3:0], with [7:4] = 0** (2 searches per value, MEASURED)

| [3:0] | Result | [3:0] | Result |
|---|---|---|---|
| `0` | `00` | `8` (reset) | `82`, `84` or `88` |
| `1` | `a0`, `88` | `9` | `81` |
| `2` | `5f` | `a` | `6f` |
| `3` | `55` | `b` | `56` |
| `4` | `2b` | `c` | `40` |
| `5` | `06` | `d` | `2b` |
| `6` | `e3` | `e` | `17` |
| `7` | `84`, `c2` | `f` | `04` |

With [3] set, each step of [2:0] lowers the result by 0x12 to 0x19, from `81` down to `04`. Any value with one of
[7:4] set gives `00` (240 values, 2 searches each). INFERRED: the search is a closed loop. It settles where a measured
quantity meets a target, and this field moves the target or the quantity over the whole range of the code.

**Table 6-34: Other bits that move the result** (MEASURED)

| Bit | Change | Result | Runs |
|---|---|---|---|
| `0x63.1` [0] | cleared | `5f`, whatever [7:2] | 128 values, 2 each |
| `0x63.1` [1:0] | `01` | `00` | 64 values, 2 each |
| `0x63.0` [1] | cleared | `00` | 128 values, 2 each |
| `0x63.0` [3:2] | not `10` | `82`, `84` or `88`, and `be` or `bf` in 56 of 192 searches (0 of 64 with `10`) | 96 values, 2 each |
| `0x63.2` [0] | set | `00` | 128 values, 2 each |
| `0x62.3` [6] | cleared | `00`; `0x62.14` reads `00` | 128 values, 2 each |
| `0x62.3` [1] | set | `7a` to `7e` | 64 values, 2 each |
| `0x62.3` [5] with [1] | set | mostly `7a`, `7b`, against `7d`, `7e` with [5] clear | 32 values each, 2 each |
| `0x62.11` [6] | set | `00` | 128 values, 2 each |
| `0x62.15` [6:5] | `00` | no search: `a4`, `a5` | 64 values, 2 each |

**Table 6-35: Two changes together** (4 searches each, MEASURED)

| Change | Alone | With `0x63.3` [1] | With `0x63.3` [2] | With `0x63.1` [0] cleared |
|---|---|---|---|---|
| `0x63.3` [1] set | `6f` | n/a | `17` | `5f` |
| `0x63.3` [2] set | `40` | `17` | n/a | `5f` |
| `0x62.3` [1] set | `7a` to `7d` | `65` to `6a` | `3e` to `42` | `5f` |
| `0x62.15` [5] cleared | `a4`, `a5` | `6f` | `40` | `5f` |

`0x62.3` [1] lowers the result by 5 to 10 wherever the `0x63.3` field puts it. `0x63.1` [0] cleared gives `5f`
against everything: INFERRED, a fixed code and not a search result.

##### 6.6.4.6 Forced codes

**Table 6-36: Three forced codes** (every value, MEASURED, E243)

| Write | Read back in | Otherwise reads |
|---|---|---|
| `0x62.2` [7] set, code in [3:0] | `0x62.6` [3:0]; `0x62.6` keeps the last one when [7] is cleared. `0x62.12` reads `05` meanwhile | `0c` |
| `0x62.15` [6:5] not `01`, code in [4:0] | `0x62.14` [4:0] | `85` |
| `0x62.18` [6] cleared, code in [5:0] | `0x62.17` [5:0] | `ff` |

`0x62.16` [0] cleared makes `0x62.17` read `00`. What each code tunes is NOT MEASURED. The ESP32-S31 has the same
three and a fourth in `0x62.19` (E188).

##### 6.6.4.7 Not measured

- A carrier from the search of Section 6.6.4.4, so whether its result is right for a channel. With the vendor's bring-up
  the carrier and the frequency word are measured (Section 6.6.4.8).
- The search with the vendor's bring-up values in the other registers. Those values are not recorded by this project.
- Why the result is one of three codes, and what the low four bits of the code are.
- `0x63.3` [3:0] at rest, beyond `0x62.12` reading `08`.

##### 6.6.4.8 Frequency, measured with a second board (E247)

For this section the chip ran firmware (`fw/poke`): the vendor PHY library was started by ESP-IDF's public RF test
call and sent a single tone on a Wi-Fi channel, 20 dB below full power. An ESP32-S3 a hand's width away received it with
its own receive test and its sample capture, which gives the tone's distance from the S3's carrier to a fraction of a
kHz (method and its checks: E247 in the measurement record, [`docs/reference/e247-method.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-method.txt)). Each register of `0x62`
and `0x63` was then written by us through the bus of Section 6.6.2.4, from firmware, with the tone running. A carrier that
left the S3's passband was looked for by moving the S3 through Wi-Fi channels 1 to 14. Every figure is MEASURED unless
marked. What the vendor's call had put in a register is not given: a single-bit result says "inverted", and its shift
is given without sign.

**Table 6-37: The frequency word**

| Register | Bits | Weight | Measured |
|---|---|---|---|
| `0x63.4` | [7:0] | 234.375 kHz for the lowest bit, 30 MHz for the highest | single bits [0] to [6]: 234.3, 468.7, 937.4, 1875.0, 3749.9, 7499.9, 14999.8 kHz. Our codes `28` to `DC`, every fifth: 1171.8 to 1171.9 kHz per five codes |
| `0x63.5` | [7:0] | 915.5 Hz for the lowest bit, 117.2 kHz for the highest | single bits [1] to [7]: 1.9, 3.7, 7.3, 14.7, 29.3, 58.6, 117.2 kHz. Our codes `00` to `FF`, every seventeenth: 15.6 kHz per step, 233.6 kHz over 255 codes |

The two registers are one 16-bit binary fraction, `0x63.4` the high byte; a higher word is a higher frequency:

    carrier = 60 MHz x (N + word / 65536)

- **Checked in absolute terms.** With the word written `8000` by us, the carrier was at 2429.970 MHz after the tone
  call for channels 1, 3 and 6, seen from six to eight S3 channels that agree within 0.4 kHz. That is 60 MHz x 40.5,
  less the 30 kHz by which this board's crystal stood below the S3's that hour. So N = 40 for the lower part of the band.
- **N above 2460 MHz** is NOT MEASURED: after the tone call for channel 9 the carrier with our word was near 2430.2 MHz
  and not locked, and after the calls for channels 11, 13 and 14 no steady carrier was found. Where N is held is NOT MEASURED.
- **60 MHz** is three halves of the 40 MHz crystal. The ESP32-S3 has the same word in the same two registers with a unit
  of 30 MHz (Section 5.6.3.6). INFERRED: a fractional divider locks the oscillator to the crystal.
- **The loop holds.** The first capture after a write, a few milliseconds later, reads the new frequency, and the five
  after it agree within 0.0 to 0.3 kHz.

**Table 6-38: How far the loop follows** (coarse state as the tone call for channel 5, 2432 MHz, left it)

| What was changed | Locked | Outside that |
|---|---|---|
| The word | from `2800` (2409.4 MHz) to `DC00` (2451.6 MHz): 42 MHz without touching anything else | below, the carrier stays between 2409.4 and 2410 MHz and wanders by 17 to 760 kHz between captures; above, it sits 7 to 10 MHz lower than asked and wanders by 0.1 to 9 MHz |
| The coarse code `0x62.1`, our codes, every fourth | `A4` to `B8`: the offset stays within 0.3 kHz | `A0` 8.0 MHz higher and `9C` 14.2 MHz higher, `BC` 9.4 MHz lower, none locked (wander 31 to 80 kHz); no tone in the passband for the other codes |

So `0x62.1` is the oscillator's coarse code: about 1.6 MHz a step, lower for a higher code (INFERRED from the unlocked
carrier). Section 6.6.4.1 found no effect of this register at rest or on the search; it acts on a running oscillator. With
the loop locked it changes nothing that can be measured. The codes that lock are a property of this board at this
temperature.

**Table 6-39: Single bits, inverted alone** (152 bits of registers 0 to 4, 8 to 11, 15, 16 and 18 of `0x62` and 0 to 6
of `0x63`; the 114 not listed moved the carrier by less than 1 kHz and its level by less than 2 dB)

| Bit | Carrier |
|---|---|
| `0x63.4` [6:0], `0x63.5` [7:0] | moves by the bit's weight (Table 6-37), locked |
| `0x62.0` [5] | gone: not found between 2400 and 2496 MHz. The enable of Section 6.6.4.2 |
| `0x62.1` [7:4] | gone (the coarse code, moved by 16 or more) |
| `0x62.2` [4], `0x62.3` [6], `0x62.16` [0], [1], [3] | gone |
| `0x63.0` [2], [3], `0x63.2` [0], `0x63.3` [6], [7], `0x63.4` [7] | gone |
| `0x63.0` [1] | 24.0 MHz away, seen from three channels that agree within 5 kHz |
| `0x63.1` [1] | 18.6 MHz away, not locked (wanders by 480 kHz), 14 dB lower |
| `0x63.3` [0] to [5] | 14.4 to 19.5 MHz away, not locked (wanders by 450 to 1170 kHz), 9 to 24 dB lower |

Every bit came back within 1 kHz when restored. Several rows match what Section 6.6.4.5 found on the search: `0x62.3` [6]
and `0x63.0` [1] "must be 1 for a code", `0x63.2` [0] set gives code `00`.

- **`0x63.3` [3:0], our values.** Of the sixteen, only `8`, the reset value, keeps the carrier where it was. The
  others put it 9 to 14 MHz away, wandering by 84 to 1730 kHz. So the field that moves the search result over the whole
  code range (Table 6-33) is not a tuning input: any other value takes a running loop out of lock.
- **The three forced codes** (Section 6.6.4.6) do not move a locked carrier: `0x62.2` with [7] set and every code in
  [3:0], and every single bit of `0x62.15` and `0x62.18`, changed it by less than 0.2 kHz and 0.2 dB.
- **`0x63.0` [3]**, which on the ESP32-S3 switches the fraction off, takes the carrier away on this chip.

NOT MEASURED: where N is held and its value above 2460 MHz; the oscillator's own frequency; a carrier from our own
search of Section 6.6.4.4, with no vendor call; the word during receive; another temperature or a second board.

#### 6.6.5 Block 0x6B

Powered by `PMU_RF_PWC` [28], published as `XPD_TXRF_I2C`, so INFERRED to belong to the transmitter. Reset values
`00 02 36 ab 0c 07 98 48 80 00 a8 29 80 06 3f 82`.

- Registers 1 to 8, 10 to 13 and 15 hold all eight bits. Registers 0 and 9 read `00` and hold nothing. Register 14
  is status.
- `0x6B.12` [0] set makes `0x6B.14` read `60` in place of `3f`. No other bit of the block moves anything at rest
  (104 bits, 153 observers, MEASURED).
- `0x6B.14` reads `00` after `0x61.8` [5] was cleared once, until the next cold start.
- On the ESP32-S3, registers 1, 2 and 9 of the same block take the results of the bring-up's second calibration, and
  changing them does nothing to received samples (E244). On this chip register 9 holds nothing.

**Against a transmitted tone (E247, MEASURED).** With the tone of Section 6.6.4.8 running, each bit of registers 0 to 15
of this block and of the 32 registers of block 0x67 was inverted alone and restored (360 bits listed). The measure is
the gain index the S3's receiver settles at: it rises when the tone gets weaker. One step of that index is worth
about 1.2 dB here (the tone call's own backoff, published as 0.25 dB a unit, stepped from 14 to 28 dB moved the index
from 40.0 to 51.4). No bit of either block moved the tone's frequency (all under 0.2 kHz).

**Table 6-40: Bits that change the level of a transmitted tone** (index steps of the receiver; positive is a weaker tone)

| Bit inverted | Index | About | Bit inverted | Index | About |
|---|---|---|---|---|---|
| `0x67.0` [6] | +8.6 | 10 dB weaker | `0x6B.3` [7] | +2.0 | 2.4 dB weaker |
| `0x6B.3` [3] | +3.4 | 4 dB weaker | `0x6B.7` [7] | +1.7 | 2 dB weaker |
| `0x6B.4` [2] | +3.3 | 4 dB weaker | `0x6B.2` [7] | +1.6 | 2 dB weaker |
| `0x6B.11` [0] | -2.7 | 3 dB stronger | `0x6B.4` [3] | -1.5 | 2 dB stronger |
| `0x6B.6` [1] | -2.4 | 3 dB stronger | `0x6B.7` [2], `0x6B.6` [4], `0x67.2` [5] | +1.1 to +1.2 | 1.4 dB weaker |
| `0x6B.6` [5] | +2.2 | 2.6 dB weaker | `0x6B.6` [6] | -1.0 | 1.2 dB stronger |

The other 92 holding bits of 0x6B and 254 of 0x67 moved the index by less than one step. So block 0x6B is on the
transmit path, as its power bit says, and its bits are gain or bias, not tuning. `0x67.0` [6] is the bit the ESP32-S3's
bring-up uses as a mode switch of its third calibration (E209); here it takes 10 dB off the tone. Whether an effect
belongs to setting or to clearing a bit is not recorded, and one pass was made. NOT MEASURED: spectrum, harmonics or
modulation quality; anything with a packet in place of a tone.

## F. C6 verification and state changes

Host example, bench controls, receiver energy, corrected write coverage and the S3 comparison.

**Experiments** · [E243](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9562) · [E245](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9721) · [E247](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9938) · [E249](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10120) · [E268](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10533) · [E271](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10648)

**Manuscript** · [Lines 3797–4000](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L3797-L4000) · [Lines 4206–4405](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4206-L4405)

> [!NOTE]
> This example uses the ROM loader. The [firmware transaction](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md?plain=1#L2511-L2532) checks the bus master for each block.

#### 6.6.6 Programming sequences

All of these were run from the host, through the serial loader's read and write commands.

##### 6.6.6.1 Bus bring-up

1. `MODEM_LPCON_CLK_CONF` (`0x600AF018`) |= 1 << 2.
2. `MODEM_LPCON_CLK_CONF_FORCE_ON` (`0x600AF01C`) |= 1 << 2.
3. `MODEM_LPCON_I2C_MST_CLK_CONF` (`0x600AF010`) |= 1.

If a transaction does not end: step 3, then `MODEM_LPCON_RST_CONF` (`0x600AF024`) [2] set and cleared.

##### 6.6.6.2 Read or write one register

Section 6.6.2.4. The host used `I2C_ANA_MST_I2C1_CTRL` in download mode. See [Table 6-16a](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md?plain=1#L2511-L2532) for firmware routing.

##### 6.6.6.3 Power the radio's analog blocks (a cold start)

1. `PMU_RF_PWC` [31:26] = 0.
2. `PMU_RF_PWC` [31:27] = `11111`.
3. `PMU_RF_PWC` [26] = 1.

All nine blocks answer after it with their reset values. Step 3 must come after step 2 (Section 6.6.2.5).

##### 6.6.6.4 Run one synthesiser search

1. A cold start, or any state with the reset values in 0x62 and 0x63.
2. `0x62.0` = `10` (disabled).
3. `0x62.0` = `e0`.
4. Read `0x62.5`: `82`, `84` or `88`. `0x62.12` reads `04`.
5. Optional: `0x62.0` = `70`. The code stays.

To place the result elsewhere, write `0x63.3` [3:0] before step 2 (Table 6-33).

##### 6.6.6.5 Force a code

`0x62.2` = `80` | code: `0x62.6` reads the code. Write `0x62.2` = `18` to end it; `0x62.6` keeps the code until the
next cold start.

##### 6.6.6.6 Complete example

[`tools/trace/e245_example.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e245_example.py), esptool only. It ran three times on three connections (Section 6.6.7.2).

```python
import sys, esptool

LPCON, MST, PMU_RF_PWC = 0x600AF000, 0x600AF800, 0x600B0154
SELECT = {0x61: 8, 0x62: 5, 0x63: 4, 0x66: 7, 0x67: 2, 0x69: 9, 0x6A: 6, 0x6B: 3, 0x6D: 10}   # bit of ANA_CONF1 to clear

esp = esptool.get_default_connected_device([sys.argv[1]], port=sys.argv[1], connect_attempts=3, initial_baud=115200, chip="esp32c6")
r, w = esp.read_reg, esp.write_reg

# 6.6.6.1 Bus bring-up: clock enable, clock force-on, 160 MHz clock select
w(LPCON + 0x18, r(LPCON + 0x18) | 1 << 2)
w(LPCON + 0x1C, r(LPCON + 0x1C) | 1 << 2)
w(LPCON + 0x10, r(LPCON + 0x10) | 1)

def ana(block, reg, data=None):
    """6.2 One transaction on the second master (I2C1_CTRL). Returns the byte read."""
    w(MST + 0x1C, 0x00FFFFFF & ~(1 << SELECT[block]))
    w(MST + 0x04, block | reg << 8 | (0 if data is None else data << 16 | 1 << 24))
    for _ in range(20):
        v = r(MST + 0x04)
        if not v & 1 << 25: return v >> 16 & 0xFF
    raise TimeoutError("the transaction did not end: reset the master (MODEM_LPCON_RST_CONF bit 2) and try again")

# 6.6.6.3 Power: off, then bits 31:27, then bit 26 (the reset of block 0x69, released after its power)
keep = r(PMU_RF_PWC) & 0x03FFFFFF
for v in (0, 0xF8000000, 0xFC000000): w(PMU_RF_PWC, keep | v)

print("0x62:", " ".join(f"{ana(0x62, i):02x}" for i in range(19)))
print("0x63:", " ".join(f"{ana(0x63, i):02x}" for i in range(7)))
print("code in use at rest, 0x62.5:", f"{ana(0x62, 5):02x}")

# 6.6.6.4 One search: disable (bit 5 clear), then enable with bits 7:5 = 111 and bits 4:0 = 0
ana(0x62, 0, 0x10); ana(0x62, 0, 0xE0)
print("code after the search:", f"{ana(0x62, 5):02x}", " status 0x62.12:", f"{ana(0x62, 12):02x}")
ana(0x62, 0, 0x70)
print("0x62.0 back at its reset value, code:", f"{ana(0x62, 5):02x}")

# 6.6.6.5 A forced code: bit 7 of 0x62.2 with the code in bits 3:0; 0x62.6 shows it
ana(0x62, 2, 0x80 | 0x5)
print("forced 5, 0x62.6:", f"{ana(0x62, 6):02x}")
ana(0x62, 2, 0x18)

w(PMU_RF_PWC, keep | 0x08000000)   # as the reset leaves it
```

Output of one run:

```
0x62: 70 00 18 61 2c a4 0c 03 80 f0 a0 24 00 00 85 30 07 ff 60
0x63: 5b ab 00 08 dd dd 07
code in use at rest, 0x62.5: a4
code after the search: 84  status 0x62.12: 04
0x62.0 back at its reset value, code: 84
forced 5, 0x62.6: 05
```

#### 6.6.7 Bench verification

##### 6.6.7.1 Test setup

**Table 6-41: Device under test**

| Item | Value |
|---|---|
| Device | ESP32-C6 devkit, silicon revision v0.2, 40 MHz crystal, one board |
| State | Download mode, entered by a reset through the board's UART bridge. No firmware ran. Flash not written |
| Host | esptool's `read_reg` and `write_reg` at 115200 baud, through `tools/phy_poke.py` and `tools/trace/e245_*.py` |
| Antenna, receiver | None used. Nothing was measured on air |
| Dates | 2026-12-28 and 2026-12-29 |
| On air (Sections 6.6.4.8 and 6.6.5 only, E247) | The same board running `fw/poke` (ESP-IDF v5.4.4): `m`, `x i`, `x o 5 50`, a tone on Wi-Fi channel 5 at 20 dB backoff. Receiver: an ESP32-S3 rev v0.2 a hand's width away, vendor receive test on channel 6, 16380 samples at 80 MS/s per capture. [`tools/trace/e247_freq.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e247_freq.py) |

##### 6.6.7.2 Results

**Table 6-42: Results**

| Test | Result | Evidence |
|---|---|---|
| Bus answers on a fresh connection with the three clock writes | 12 of 12; 6 of 6 again; every connection of E245 | E243, E245 |
| Power bits against blocks | Table 6-17, one pass of 13 power settings | E245 |
| Block 0x69 against the order of its two bits | Reset values 20 of 20 in the right order, 0 of 12 otherwise | E245 |
| Blocks 0x64, 0x65 | 0 of 3072 transactions each | E245 |
| Each bit inverted alone and read back | 807 bits hold; 30 not written; 3 ended the connection | E245 |
| Reset restores the writable registers | 105 of 105 | E245 |
| Couplings at rest | 807 bits, each against 153 observers; a candidate confirmed 3 of 3 on and off | E245 |
| Enable decode of `0x62.0` | 72 runs, the three runs of each case alike except the half-enabled one | E245 |
| Search with reset values | 200 of 200 end on `82`, `84` or `88` | E245 |
| Search against register values | 7 registers at all 256 values, 10 at 16 values, 2 searches each | E245 |
| The example of Section 6.6.6.6 | 3 of 3 runs; search results `84`, `84`, `82` | E245 |
| Frequency word against a second board | Single bits within 0.2 kHz of binary weights; two code sweeps; absolute check on three channels | E247 |
| Synthesiser bits against a running carrier | 152 bits, two passes; 38 move or remove the carrier, and every row is of the same kind in the second pass (Section 5.6.8.6) | E247, E248 |
| Blocks 0x6B and 0x67 against a transmitted tone | 360 bits, one pass; 14 change the level by one index step or more | E247 |

##### 6.6.7.3 Not measured

- On air, beyond Sections 6.6.4.8 and 6.6.5: a received sample, a packet, the spectrum of what is sent, and any carrier that
  does not come from the vendor's bring-up. One look was taken (E249, [`docs/reference/e249-c6-search.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-c6-search.txt)): the cold
  start of Section 6.6.6.3 and the search of Section 6.6.6.4, with the ESP32-S3 under the vendor's receive test looking in
  bins of 78 kHz for a signal that is there with our writes, gone with this chip reset and there again after a
  second cold start. Only 2401 to 2423 MHz was finished: none. An oscillator alone may be too weak
  to see: the ESP32-S3's own, under the vendor's receive test, is not seen by this chip's energy reading (Section 5.6.6.8).
- The memory-mapped side of the radio's analog part on this chip (the front end that the ESP32-S3 has at
  `0x60006000`). Its registers read zero from the host.
- The 30 bits published as regulator voltage codes and power switches. They were left alone on purpose.
- Whether the mask ROM writes any analog register before download mode.
- Which of reset, brown-out or clock loss ends the connection in Table 6-22.
- A new calibration of the system PLL, and what the forced code of block 0x61 does.
- Blocks 0x64 and 0x65 in a state that makes them answer, if there is one.
- A second board, another silicon revision, temperature.
- Two bits changed together, apart from Table 6-35 and the order pairs of Section 6.6.13.

#### 6.6.8 Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did
not measure.

| Entry | Subject | Sections |
|---|---|---|
| E180 | The bus from the host; select bits of the four unpublished blocks | 6.6.2.1, 6.6.2.3 |
| E243 | Clock select of the master; power bits [31] and [28]; first synthesiser search; forced codes | 6.6.2.3, 6.6.4.4, 6.6.4.6 |
| E245 | Everything else in this section | all |
| E178, E208, E209 | The same blocks on the ESP32-S3, for comparison | 6.6.3.2, 6.6.3.4, 6.6.3.6 |
| E188 | The same synthesiser decode on the ESP32-S31 | 6.6.4.6 |
| E244 | Block 0x6B on the ESP32-S3 with the receiver running | 6.6.5 |
| E247 | Carrier frequency against the synthesiser registers, and blocks 0x6B and 0x67 against a transmitted tone, with an ESP32-S3 as receiver | 6.6.4.8, 6.6.5 |
| E249 | One look for a carrier after our own cold start and search, with the ESP32-S3 as receiver; this chip as an energy meter for the ESP32-S3 (`fw/poke` command `h`) | 6.6.7.3, 5.6.6.8 |
| E268 | Every writable bit against the receiver's energy reading; blocks 0x61, 0x66, 0x69, 0x6A and 0x6D against a transmitted tone; counts per block | 6.6.12, Table 6-9a |
| E271 | The ladder of stages; the bus master of the five published blocks under the bring-up; bits that act in one state only; order pairs and the pulse test | 6.6.13, Table 6-9a |

#### 6.6.9 Files

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| [`tools/trace/e245_survey.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e245_survey.py) | Power bits, register map, couplings, reset test, blocks 0x61 and 0x66 |
| [`tools/trace/e245_synth.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e245_synth.py) | The synthesiser: enable, search, sweeps |
| [`tools/trace/e245_example.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e245_example.py) | The example of Section 6.6.6.6 |
| [`tools/trace/e245_tables.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e245_tables.py) | Writes Section 6.6.11 from the raw files |
| [`docs/reference/e245-c6-power.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-power.txt) | Power bits, the order test of block 0x69, blocks 0x64 and 0x65 |
| [`docs/reference/e245-c6-map.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-map.txt) | Every bit of every register inverted alone |
| [`docs/reference/e245-c6-fresh-restore.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-fresh-restore.txt) | Every register after three resets; the reset test |
| [`docs/reference/e245-c6-couple.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-couple.txt) | What follows each writable bit |
| [`docs/reference/e245-c6-ulp-pll.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-ulp-pll.txt) | Blocks 0x61 and 0x66 with their published bits; the master's words |
| [`docs/reference/e245-c6-synth.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-synth.txt) | Enable decode, 200 searches, sweeps, pairs, timing |
| [`docs/reference/e245-c6-example.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e245-c6-example.txt) | Three runs of the example |
| `docs/reference/e243-c6-*.txt` | E243 |
| [`tools/trace/e247_freq.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e247_freq.py) | The two-board measurement: method check, single bits, code sweeps, absolute check, level |
| [`docs/reference/e247-method.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-method.txt), [`e247-level.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-level.txt) | The method's checks; what one step of the S3's gain index is worth |
| [`docs/reference/e247-c6-bits.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-c6-bits.txt), [`e247-c6-word.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-c6-word.txt), [`e247-c6-abs.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-c6-abs.txt), [`e247-c6-coarse.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-c6-coarse.txt) | Synthesiser registers against the carrier |
| [`docs/reference/e247-c6-tx.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e247-c6-tx.txt) | Blocks 0x6B and 0x67 against the tone's level |
| [`tools/trace/e249_tx.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e249_tx.py), [`docs/reference/e249-c6-search.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-c6-search.txt) | E249: the look for a carrier from our own cold start |
| [`tools/trace/e268_c6.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e268_c6.py), [`docs/reference/e268-c6-rx.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e268-c6-rx.txt), [`e268-c6-tx.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e268-c6-tx.txt), [`e268-c6-tx-check.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e268-c6-tx-check.txt) | E268: every bit against the receiver; five blocks against the tone, and the second and third trial of its rows |
| [`tools/trace/e268_tables.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e268_tables.py) | E268: the counts of Tables 5-8a and 6-9a from the raw files |
| [`tools/trace/e269_ladder.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e269_ladder.py) (chip argument `c6`), `docs/reference/e271-c6-*.txt` | E271: knock-out with every stage read (`knock-rx`, `knock-tx`, `knock-tx-check`), the placement (`ladder`), the cold sweep (`cold-synth`), order pairs (`pairs-rx`, `pairs-tx`), the pulse test (`pulse-tx`), which bits read back in each state (`readback`) |
| `fw/poke` | The firmware of Sections 6.6.4.8 and 6.6.5; command `i` is the bus transaction of Section 6.6.2.4; command `h` (build with `sdkconfig.ed`) reads the energy on an IEEE 802.15.4 channel |

Published sources used for names, all in ESP-IDF v5.4.4: `components/soc/esp32c6/include/soc/regi2c_bbpll.h`,
`regi2c_bias.h`, `regi2c_brownout.h`, `regi2c_defs.h`, `regi2c_dig_reg.h`, `regi2c_lp_bias.h`, `regi2c_saradc.h`;
`components/soc/esp32c6/register/soc/pmu_reg.h`, `i2c_ana_mst_reg.h`; `components/soc/esp32c6/include/modem/modem_lpcon_reg.h`;
`components/hal/esp32c6/include/hal/regi2c_ctrl_ll.h`; `components/esp_rom/patches/esp_rom_hp_regi2c_esp32c6.c`.

> [!WARNING]
> **Correction to E268.** On `0x61`, `0x66`, `0x69`, `0x6A` and `0x6D` the first writes did not take effect. The original readings in Table 6-54 cannot establish absence of an effect. [E271](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10648) repeated the tests with readback and found 12 additional bits with an effect.

#### 6.6.12 First sweep against a running receiver and a transmitted tone (E268)

Sections 6.6.4.8 and 6.6.5 had the synthesiser and blocks 0x6B and 0x67 against a transmitted tone. This section adds
the receiver, and the other five blocks against the tone, so that each of the 807 writable bits has been inverted
alone in both directions of the radio. The 30 bits published as a supply's code or switch and the 3 that end the
connection were not written. Both tests run on top of the vendor's bring-up; what a register held is kept in the
program's memory to put it back and is not recorded, so a result says "inverted" and no more. Raw output
[`docs/reference/e268-c6-rx.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e268-c6-rx.txt), [`e268-c6-tx.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e268-c6-tx.txt), [`e268-c6-tx-check.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e268-c6-tx-check.txt); tool [`tools/trace/e268_c6.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e268_c6.py). MEASURED.

**The receiver.** This chip has no sample capture that is known. Its receiver was read through ESP-IDF's open-source
IEEE 802.15.4 driver, which reports the energy on a channel in dBm (`fw/poke` command `h`, built with `sdkconfig.ed`).
The channel was 2445 MHz, set once. An ESP32-S3 a hand's width away sent the vendor's test tone there (the reading is
then -38 dBm; the levels below are from that run) or was silent (-104 dBm). Each bit was inverted, the energy read (the lowest of four readings), and the
bit put back; a change of 4 dB or more was done twice more.

**Table 6-53: Bits that change what the receiver reads, three times of three**

| Bit inverted | With the tone | Silent |
|---|---|---|
| `0x62.0` [5] | 52 to 53 dB lower | no change |
| `0x62.3` [6] | 71 to 72 dB lower: under the silent reading | no change |
| `0x62.16` [0], [1], [3] | 66 to 68; 71 to 72; 57 dB lower | no change |
| `0x63.1` [1], `0x63.2` [0] | 50 to 52 dB lower | no change |
| `0x67.2` [5] | 90 to 91 dB lower: far under the silent reading | 23 to 24 dB lower |
| `0x67.24` [5] | 10 to 22 dB lower | no change |
| `0x67.25` [5] | 8 to 9 dB lower | no change |

The other 797 bits moved the reading by less than 4 dB in both states; none stopped the firmware. Five bits left
the reading changed after they were put back (`0x67.1` [7], `0x69.0` [7], `0x6B.5` [2], `0x6D.1` [4], [5]); an earlier
run of the same sweep had eight such rows on other bits and none of these, so they are taken as other people's
traffic and not counted.

- The seven synthesiser bits are among those that take a transmitted carrier away (Table 6-39): the receiver uses the
  same oscillator, and the enable of Section 6.6.4.2 is one of them.
- `0x67.2` [5] takes away the signal and 23 dB of the receiver's own noise reading: with it inverted nothing reaches
  the detector. On the ESP32-S3 the same bit stops a sent packet (Section 5.6.4.4). `0x67.24` and `0x67.25` are the only
  entries of the table with an effect.
- **The blind spot.** The frequency word (`0x63.4`, `0x63.5`) and the coarse code (`0x62.1`) show nothing here, though
  each moves a carrier by its weight (Table 6-37). INFERRED: the driver or the PHY under it writes the synthesiser
  again at the start of each reading, so a bit it rewrites cannot show. The command leaves the channel alone between
  readings (`h 0`) and the result is the same. So "no change" in this test is weaker for any register the vendor's
  code writes when a receive starts, and which registers those are on this chip is NOT MEASURED.
- No bit of block 0x6B changed the reading, which fits a transmit-only block. For blocks 0x61, 0x66, 0x69, 0x6A and
  0x6D this run could not tell: their writes did not land (Section 6.6.13, which found eight receive bits in them).

**The tone, remaining blocks.** As Section 6.6.4.8: this chip sends the vendor's test tone, the ESP32-S3 measures its
offset, level and its own gain index. The 295 writable bits of blocks 0x61, 0x66, 0x69, 0x6A and 0x6D:

> [!NOTE]
> Table 6-54 preserves the invalidated first pass for diagnosis. Use Table 6-55 for the corrected totals.

**Table 6-54: Withdrawn results for Blocks 0x61, 0x66, 0x69, 0x6A, 0x6D against a transmitted tone**

| Block | Bits | First pass: moved by 2 dB, 2 index steps or 1 kHz | Repeat in two more trials |
|---|---|---|---|
| 0x61 | 61 | 10 | 0 |
| 0x66 | 72 | 5 | 0 |
| 0x69 | 64 | 1 | 0 |
| 0x6A | 28 | 0 | 0 |
| 0x6D | 70 | 1 | 0 |

**Withdrawn interpretation.** The 17 rows of the first pass each read within 0.4 dB of the baseline in both later trials: they were other people's
traffic moving the ESP32-S3's gain control during one measurement. No bit moved the frequency by 0.2 kHz. So none
of these five blocks trims the transmitter or the synthesiser by a single bit, with the regulator codes not tried.

> [!WARNING]
> Table 6-54 is not a test: under the vendor's bring-up the firmware's writes to these five blocks did not land
> (Section 6.6.13). Done again with writes that read back, five bits of `0x61` and `0x6A` act on the tone.

**Table 6-55: Coverage** (807 writable bits)

| Test | Bits tested | With an effect | Evidence |
|---|---|---|---|
| Receiver's energy reading | 807 | 18: 10 here, 8 more in the five blocks once their writes landed | E268, E271 |
| Transmitted tone: frequency, level | 807 (512 in E247, 295 in E271) | 50: 38 of the synthesiser, 6 of 0x6B, 1 of 0x67, 4 of 0x61, 1 of 0x6A, at 1 kHz or 2 dB | E247, E271 |
| Either | 807 | 60 | |
| Not written | 33 | | E245 |

NOT MEASURED: received samples (noise spectrum, DC, I/Q balance), which is what the ESP32-S3's sweep had; anything
through the vendor's rewrite at the start of a receive; two bits together; the regulator codes.

#### 6.6.13 The bring-up as a ladder of stages (E271)

The method of Section 5.6.6.9, on this chip: each stage gets something we can read ourselves, each bit that matters is
knocked out of a working state with every stage read, and the sweep is run again from our own cold start. The
ESP32-S3 is the instrument. Raw output `docs/reference/e271-c6-*.txt`; tool [`tools/trace/e269_ladder.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e269_ladder.py) with the
chip argument `c6` (one ladder tool for both chips). All MEASURED unless marked.

> [!WARNING]
> **A correction to E268.** In E268 the writes of `fw/poke` to blocks `0x61`, `0x66`, `0x69`, `0x6A` and `0x6D` were
> not checked by reading back, and in that run they did not land. ESP-IDF's published routine
> (`esp_rom_hp_regi2c_esp32c6.c`) picks the bus master per block from `I2C_ANA_MST_ANA_CONF2` [12:8], and the
> firmware now does the same; every write is now checked by read-back, and all 807 bits read back in every state.
> So "no effect" for those five blocks in Section 6.6.12 and Table 6-54 was not a test; this section replaces it,
> and it finds effects in three of the five.

**Table 6-56: The ladder on the ESP32-C6**

| Stage | What it is | What we read for it | Bits placed on it by the knock-out | Reached from our own cold start |
|---|---|---|---|---|
| 1 | Supplies and bias | its own reading, which the ESP32-S3 lacks: blocks `0x63` and `0x6A` stop answering without it (Section 6.6.2.7), and the status `0x62.12` | 9: `0x61.0` [0] and `0x6A.2` [3], [4] stop the chip; `0x61.8` [5] takes both paths away; `0x61.6` [7] changes the synthesiser's status and the tone's level; `0x6A.0` [7], `0x6A.1` [6] change the status only; `0x61.7` [1], [2] move the carrier by 1.4 and 3.5 kHz | yes, by the reset values: every block answers |
| 2 | Synthesiser: oscillator, search, divider | blocks `0x62` and `0x63` as the chip reports them, with the code in use `0x62.5`; the frequency of the tone it sends | 47 bits of `0x62` and `0x63` | the search runs and gives a code (`82`, `84` or `88`). It does not follow the frequency word, and NOT MEASURED: that the oscillator runs at all |
| 3 | What both paths need after the synthesiser | lost in the receive test and changed in the tone test, with stage 2 unchanged | `0x67.2` [5] | no reading exists |
| 4 | Receive chain | the second board's tone in this chip's energy reading (the vendor PHY under ESP-IDF's open-source IEEE 802.15.4 driver) | 9: `0x66.4` [0], [5], `0x66.10` [2], `0x6A.0` [1], [2], [3], `0x6A.1` [7], `0x67.24` [5], `0x67.25` [5] | no reading exists: the energy reading needs the driver, which starts the vendor PHY, and no sample capture is known on this chip |
| 5 | Transmit path | the tone's level on the second board (its gain index; one step is about 1.2 dB) | 5 at two steps or more: `0x67.0` [6], `0x6B.3` [3], `0x6B.4` [2], `0x6B.6` [1], `0x6B.11` [0] | no: no carrier seen (E249, 2401 to 2423 MHz only) |

**The knock-out.** Receive: all 807 holding bits, the ESP32-S3 sending the vendor's test tone on 2445 MHz (-54 dBm
on this chip); a change of 4 dB or more counts when it comes three times of three. Tone: this chip sends the vendor's
test tone and the ESP32-S3's capture measures offset, level and gain index, on 351 bits: all 295 of the five blocks
above, and the 56 bits of the other four blocks that showed an effect in E247, in E268 or from the cold start. The
other 456 bits of `0x62`, `0x63`, `0x67` and `0x6B` had the tone test in E247 without the stage readings. Outside the
synthesiser a tone row is done three times. 71 bits act; 736 show nothing in either test ([`e271-c6-ladder.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e271-c6-ladder.txt)).

- **Stage 4 is where the ESP32-S3 has it.** `0x66.4` [0] and three bits of `0x6A` are receive-only on the ESP32-S3
  too (Table 5-35f). On this chip `0x66.4` [0] and `0x67.2` [5] each take 73 dB off the reading, `0x66.4` [5] 36 dB,
  `0x6A.0` [3] 46 dB, `0x6A.1` [7] 30 dB, `0x66.10` [2] 26 dB, `0x6A.0` [1], [2] 18 to 20 dB. None of the nine changes
  the tone this chip sends. Blocks `0x64` and `0x65`, which hold the rest of the receive chain on the ESP32-S3, do not
  answer here (Section 6.6.2.1), so the list is not the whole chain.
- **Stage 1 can be read here.** `0x61.8` [5] takes the tone away and changes the synthesiser's status, nine times
  of nine, and takes 46 dB off the receiver's reading; `0x6A.2` [3] does the same to the tone. `0x61.0` [0], published as
  `IR_RESETB`, stops the chip in every state.
- **A frequency trim outside the synthesiser.** `0x61.7` [0], [1], [2] move the carrier by 0.6, 1.4 and 3.5 kHz
  (0.25, 0.6 and 1.4 parts in a million), three times of three, with every synthesiser register reading the same;
  `0x61.8` [0] by 0.6 kHz in three runs of four. GUESS: a trim of the reference both PLLs use, which Table 6-9a lists
  as not found. NOT MEASURED: whether the baseband's clock moves with it.
- **The synthesiser's bits that read back but do nothing on air.** `0x62.4` [5], `0x62.15` [0] to [4], [6],
  `0x62.18` [6] and `0x63.1` [0] change the status registers and neither signal.

**Steps against levels.**

- Bits that take the signal away and give it back have no order. The 25 that lose the tone were inverted two at a
  time and put back in both orders, 600 ordered pairs, and the tone returned every time. The 15 that cost the
  receiver 20 dB or more: 210 ordered pairs, the same.
- `0x67.2` [5] is an event on this chip as on the ESP32-S3. Inverted, the tone is one index step weaker. Put back,
  the second board's gain index settles 4 to 20 steps lower and stays there (nine runs; with the level in its
  samples that is a tone 5 to 18 dB stronger, INFERRED). Inverting it again gives the first state again. From the
  changed state each of 797 holding bits was inverted and put back: 44 were followed by the old level once, none of
  those 44 a second time from a new start. Only a reset and the vendor's bring-up restore it. In the receive test
  the same bit takes the signal away and gives it back.
- `0x61.5` [6] (published `IR_FORCE_CODE`) and `0x61.6` [7] each moved the carrier by 71 kHz and the level by 12
  steps in the pass that went through block `0x61` in order. From a new start `0x61.5` [6] did nothing in four runs
  and `0x61.6` [7] moved the level by 3 to 9 steps and the carrier by 0.5 kHz. The effect depends on what was
  written and put back before, as `+0x06C` does on the ESP32-S3. Which earlier write: NOT MEASURED.

**The same bit in two states.** From the cold start of Section 6.6.6.3 each of 797 holding bits was inverted alone on
the reset values and one search run (Section 6.6.6.4); two more stopped the chip at the write. 17 move the code or
end the search ([`e271-c6-cold-synth.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e271-c6-cold-synth.txt)).

**Table 6-57: Bits whose effect depends on the state**

| Bit | From our cold start | With the vendor's bring-up running |
|---|---|---|
| `0x62.11` [6], `0x62.15` [5], `0x62.3` [1] | no search (code `00`; `A4`, `A5`); code `7D` | nothing on the tone or the receiver |
| `0x63.1` [0] | code `5F` | the status changes, neither signal does |
| `0x63.4`, `0x63.5` (the frequency word), `0x62.1` [7:4] (the coarse code) | nothing: the search gives the same three codes | every bit moves the carrier by its weight; `0x62.1` [7:4] and `0x63.4` [7] lose the tone |
| `0x62.2` [4], `0x62.16` [0], [1], [3], `0x63.0` [2], `0x63.3` [0] | nothing | the tone is lost, and for `0x62.16` the received signal too |
| `0x6A.2` [3] | the chip stops answering | under the tone call: the tone is lost and comes back, the chip goes on. Under the 802.15.4 driver: the chip stops |
| `0x6A.2` [4] | nothing on the search | the chip stops under the tone call; under the driver one reading of -63 dB that did not repeat |
| `0x61.8` [5] | code `5F` | both signals lost |
| `0x66.4` [0], [5], `0x66.10` [2], `0x6A.0` [1] to [3], `0x6A.1` [7], `0x67` and `0x6B` | nothing on the search; no other reading exists | receive only (stage 4), or the tone's level (stage 5) |

`0x62.3` [6], `0x63.0` [1], [3], `0x63.1` [1], `0x63.2` [0] and `0x63.3` [1] to [7] act in both states: no code from
the cold start, and under the bring-up the tone lost or far out of place.

**Table 6-58: The two ladders side by side**

| Stage | ESP32-S3 (Section 5.6.6.9) | ESP32-C6 |
|---|---|---|
| 1. Supplies and bias: reading | none of its own; read through the synthesiser's code | blocks that stop answering; status `0x62.12` |
| 1: reached from the cold start | yes | yes |
| 2. Synthesiser: reading | status registers, code in use, frequency of the signal | the same |
| 2: reached from the cold start | the code follows our target; oscillator frequency not measured | the search gives a code that does not follow the frequency word; oscillator not measured |
| 3. Shared by both paths: bits | `0x65.0` [4] to [6], front end `+0x104` [0], `0x67.2` [5] | `0x67.2` [5] |
| 3: reached from the cold start | no; no reading | no; no reading |
| 4. Receive: reading | the chip's own samples | an energy figure from the vendor PHY |
| 4: reached from the cold start | converter and DC corrections; no antenna signal | cannot be read without the vendor PHY |
| 5. Transmit: reading | tone level on the second board | the same |
| 5: reached from the cold start | no carrier | no carrier (one look, 22 MHz of the band) |
| Events that are not settings | `+0x104` [0] (one way), `0x67.2` [5] (level), `+0x06C` (history) | `0x67.2` [5] (level), `0x61.5` [6] and `0x61.6` [7] (history) |
| Order among level bits | none, 2070 ordered pairs | none, 810 ordered pairs |
| Where it stops | at stage 2: nothing shows the oscillator's output reaching the mixers | at stage 2, one step earlier: the search result is not tied to a frequency, and the receive side has no reading of our own at all |

**Where this chip's ladder stops.** Stage 2, and with less in hand than the ESP32-S3. The cold search settles on one
of three codes whatever the frequency word says, so nothing ties its result to a channel. And every reading of the
receive side comes through the vendor PHY. The next reading to look for is a sample capture or a level register on
this chip's memory-mapped side, which is not mapped (Section 6.6.7.3).

NOT MEASURED: the tone test with stage readings on the 456 bits of `0x62`, `0x63`, `0x67` and `0x6B` not listed
above; fields and pairs from the cold start (Section 5.6.6.10 did these on the ESP32-S3); a carrier from the cold start
outside 2401 to 2423 MHz; the pages outside the analog bus; the 30 regulator bits and the 3 that end the
connection. `0x63.3` [0] set gave one of the three usual codes here and `81` from download mode (Table 6-33).

### 6.7 Open items

**Table 6-52: Open items**

| Item | Status | Section |
|---|---|---|
| A carrier from our own synthesiser search, with no vendor call | NOT MEASURED | 6.6.4.7 |
| Blocks 0x64 and 0x65: no answer under any power setting, master or select bit | MEASURED (E245) | 6.6.2.1 |
| What firmware start-up provides for Bluetooth access that download mode lacks | NOT MEASURED | 6.4.1 |
| Function of the raw-interrupt sources at `+0xDE4` and `+0xDEC` | NOT MEASURED | 6.5.1 |

## G. C5 power and link layer

Two power states, Bluetooth block assignments, packet timing, scan responses, connection events and RF level tests.

**Experiments** · [E182](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8049) · [E199](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8328) · [E200](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8342) · [E212](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8639) · [E213](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8668) · [E214](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8704) · [E215](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8750) · [E216](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8820) · [E217](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8899) · [E218](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8960) · [E219](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8997) · [E220](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9032) · [E250](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10247) · [E251](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10279) · [E252](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10302) · [E260](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10416)

**Manuscript** · [Lines 4406–4488](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4406-L4488) · [Lines 4505–4553](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4505-L4553) · [Lines 4586–4613](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4586-L4613) · [Lines 4646–4725](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4646-L4725) · [Lines 4765–4817](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4765-L4817) · [Lines 4860–5035](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L4860-L5035) · [Lines 5067–5092](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5067-L5092) · [Lines 5146–5287](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5146-L5287)

> [!NOTE]
> The [original host observations](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L4382-L4423) and the [powered readbacks](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/c5-analog-readback.txt) began in different states. Selects 5 and 12 read zero. Their functions remain open.

The ESP32-C5 is a dual-band chip. The original host measurements (E182,
[`docs/reference/e182-c5-host.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e182-c5-host.txt)) started with `PMU_RF_PWC` at `0x0C000000`.
Section 7.2.1 repeats the power test from a different initial state on the same board.

### 7.1 Access and power conditions

#### 7.1.1 Analog bus masters

The chip has two analog bus masters.

**Table 7-1: Analog bus masters**

| Master | Access condition | Blocks reached | Confidence |
|---|---|---|---|
| Published `LP_I2C_ANA_MST`, `0x600B2400` | `LPPERI_CLK_EN` bit [29] set (clear in download mode: without it the busy bit never clears). One `DEVICE_EN` bit set per block, `ANA_CONF1` bit [8] clear, byte read in `I2C0_DATA` | 0x67 (bit [0]), 0x66 ([5]), 0x61 ([6]), 0x69 ([7]), 0x6D ([8]). No RF block under any power bit | MEASURED |
| Modem-side master `0x600AF800` (`DR_REG_I2C_ANA_MST_BASE`, ESP-IDF v6.1.1 modem headers) | `MODEM_LPCON` clock enable and force-on bit [2]; `ANA_CONF1` `0x600AF81C` with one bit clear; command to `0x600AF804` | All of the above and the RF blocks | MEASURED |

#### 7.1.2 Board state after the analog bus measurements

The original E182 test left the board with `LPPERI_CLK_EN` bit [29] set. `PMU_RF_PWC` was written back to `0x0C000000`.

### 7.2 Analog bus blocks

**Table 7-2: Analog blocks, select bits and power bits (E182)**

| Block | Select bit (C5) | Select bit (C6) | Power bit of `PMU_RF_PWC` (`0x600B0158`) required to answer | Register bytes when first powered by the test |
|---|---|---|---|---|
| 0x61 | 8 | 8 | none needed | Not listed: read after an application had run |
| 0x63 | 4 | 4 | `XPD_PLL_I2C` ([31]) | See the power sequence and readings in Section 7.2.1 |
| 0x66 BBPLL | 7 | 7 | none needed | Not listed: read after an application had run |
| 0x67 | 2 | 2 | none needed | Not listed: read after an application had run |
| 0x69 | 9 | 9 | none needed | Not listed: read after an application had run |
| 0x6A | 6 | 6 | none needed | Not listed: read after an application had run |
| 0x6B | 3 | 3 | `XPD_TXRF_I2C` ([28]) | `00 02 36 bb bb aa aa 00 00 07 18 3c 88 88 4c 80 a8 29 80 06 3d 82` |
| 0x6D | 10 | 10 | none needed | Not listed: read after an application had run |
| 0x6E | 11 | not seen | `XPD_TC5G_I2C` ([24]) | `03 35 77 57 45 03 00 51 77 07 01 00 44 25 22 04 51 07 04 51 07 04 51 07` |

Every select bit that the C5 shares with the C6 is the same. Block 0x6E is new. By its power bit it belongs to the 5 GHz side.

> [!WARNING]
> No block id answers as 0x62 (the synthesiser on the other chips; select bit [5] on the C6). With all power bits on, select bits [5] and [12] read `0x00` for every block id where an empty select reads `0xFF`. A zero by itself cannot identify a block.
> `GUESS`: the 2.4 GHz and 5 GHz synthesisers, waiting for a power or reset control not yet found.
> `XPD_CKGEN_I2C`, `XPD_RFRX_PBUS`, `XPD_RX5G_I2C` and `XPD_CKGEN5G` made no new block answer.

#### 7.2.1 Readback after switching power

**MEASURED, E182 follow-up.** One ESP32-C5 rev v1.0, three entries into the ROM loader.
Read through `I2C1_CTRL` at `0x600AF804`. Clear the select bit in `0x00FFFFFF` at
`0x600AF81C`. Register numbers below are decimal. Bytes are hexadecimal.

**Table 7-2a: Power controls and first four bytes**

| Block | Select bit | Power bit | Power on | Power off |
|---|---|---|---|---|
| `0x63` | 4 | 31 | `1B AB 01 96` | `00 00 00 00` |
| `0x6B` | 3 | 28 | `00 02 36 BB` | `00 00 00 00` |
| `0x6E` | 11 | 24 | `03 35 77 57` | `00 00 00 00` |

Clear `PMU_RF_PWC` bits [31:27] and [25:23], leaving
`PERIF_I2C_RSTB` [26] set. Turn on each listed bit alone, then all eight, then clear them again.
With power off, even a different block ID (`0x60`, register 1) returned zero on the same select.
With power on, that control returned `FF`. The other command word, `I2C0_CTRL` at
`0x600AF800`, returned `FF` throughout registers 0 to 31 in all six states.

**Table 7-2b: Block 0x63, six powered readings**

| Registers | Bytes in order |
|---|---|
| 0 to 7 | `1B AB 01 96 66 67 00 00` |
| 8 to 15 | `11 xx xx xx 80 xx 00 20` |
| 16 to 23 | `10 0A 80 10 00 90 48 F2` |
| 24 to 31 | `CD C8 14 20 00 00 00 00` |

`xx` marks a byte that varied across those readings. The other bytes are observations under
this sequence. Do not use the row as initialisation values.

With all eight power bits set, each block returned the same 32 bytes at offsets 32, 64, 96,
128, 160, 192 and 224 as at offset 0. All 63 comparisons matched. This establishes the
read pattern only. Write aliasing and the effect of each bit on a running receiver remain open.
See [`tools/trace/c5_analog.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/c5_analog.py) and [`docs/reference/c5-analog-readback.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/c5-analog-readback.txt).

### 7.4 Bluetooth register block

#### 7.4.1 Location and clock

`MEASURED` from the host (E199), silicon revision v1.0, download mode.

- The block is at `0x600A2000`..`0x600A2FFF`, the same place in the modem window as on the S31 (`0x20102000`).
- It reads all zero until `MODEM_SYSCON_CLK_BT_APB_FO` (`0x600A9C08` bit [7]) is set. That bit alone is enough.
- `CLK_BTBB_FO` and `CLK_BTMAC_FO` (bits [5] and [6]), alone or together, show nothing.
- Unlike the S31, a read without the clock returns zero and does not stop the loader.
- The first words are those of the S31: `0x321E0F01 0xF5787001`. Of the 154 offsets that are non-zero on both chips in the parts that the S31 capture covers, 74 hold the same value.

> [!NOTE]
> The original parts B and C hypothesis is superseded. The MAC command block is at `0x600A1000`. The baseband starts at `0x600A2000`.

#### 7.4.2 Parts

The block has three parts, told apart by their date words and the period at which they repeat.

**Table 7-4: Parts of the Bluetooth block (E199)**

| Part | Range | Date word | Repeats every | Writable words |
|---|---|---|---|---|
| A | `+0x000`..`+0x1FF`, mirrored up to `+0x7FF` | `0x02412050` at `+0x1FC` | `0x200` | 84 |
| B | `+0x800`..`+0x9FF`, mirrored up to `+0xBFF` | `0x02401220` at `+0x908` | `0x200` | 51 |
| C | `+0xC00`..`+0xCFF`, mirrored up to `+0xFFF` | `0x02411070` at `+0xCF8` | `0x100` | 17 |

Part A is the counterpart of the C3 block at `0x60011000` (same leading words). Parts B and C have no identified counterpart.

> [!NOTE]
> `GUESS` (superseded by E212–E220): one of parts B and C is the core of the link layer.

#### 7.4.3 Behaviour

**Counting (E199).** With every modem clock on, nothing counts: no word of the block, of `0x600A8400`, `0x600AC000` or `0x600AD000` differed between two reads.

> [!WARNING]
> Side effects of the write test: `+0x0B0` read `0xA30000A3` afterwards (zero before) and `+0xC3C` read `0x00000003`.

**Couplings (E200).** Each of 3686 writable bits of parts A, B and C was toggled alone. Eight effects were found, six of them those of the C6. The six matching effects suggest a shared design (INFERRED).

**Table 7-5: Couplings listed for parts A, B and C**

| Register and bits toggled | Effect | Evidence |
|---|---|---|
| `+0x058` bit [0] | `+0x06C` bits [19:16] and part C `+0xC38` bit [31] | E200 |
| `+0x058` bit [1] | `+0x070` bit [3] clears | E200 |
| `+0x084` bits [5], [10], [12] | The same bit of `+0x08C` | E200 |
| `+0x0FC` bits [23], [24] | `+0x080` bits [11], [12] | E200 |

**Vendor PHY bring-up (E200).** The vendor PHY bring-up for Bluetooth returns when called alone after the clock step. With the radio on, the same four counters run (Section 7.3) and no word of the Bluetooth block changes by itself.

### 7.5 Wi-Fi MAC block

#### 7.5.1 Access and conditions

`MEASURED` from the host (E202, raw output `docs/reference/e202-c5-wifi-mac-*.txt`), base `0x600A4000`, with `MODEM_SYSCON_CLK_CONF_FORCE_ON` (`0x600A9C08`) bits [2:0] set. The headers publish none of the registers of this block.

> [!WARNING]
> The board had run vendor Wi-Fi firmware before the test, and a chip reset does not clear this block. No value found in the block is given here: only the effect of the test writes.

#### 7.5.2 Transmit slots, interrupts and counter

**Table 7-7: Wi-Fi MAC functions measured from the host (E202)**

| Function | Offset / Register | Description |
|---|---|---|
| Transmit slot n (0..7) | Four words `+0xCF0`, `+0xCF4`, `+0xCF8`, `+0xCFC`, each + `0x10` x n | Masks `0xFFFFFFFF`, `0x003FFFFE`, `0xFFFFFFFF`, `0xEFDFFFFF`: the S31's slot (Section 8.5.3) 4 bytes lower |
| Slot trigger | Bit [21] of `+0xCFC` + `0x10` x n | Sets bit [23 - n] of `+0xCB0`; no other bit of the word does |
| Slot status and clear | `+0xCB0` bits [23:16], clear `+0xCAC` | Writing the set bits to `+0xCAC` clears them; `+0xCB4` does not |
| Interrupt group 1 | Raw `+0xC44`, enable `+0xC40`, masked `+0xC48`, clear `+0xC4C` | `0x1FB8FFFF` writable; masked = raw AND enable; bit [19] is raised by a slot trigger and cleared through `+0xC4C` only |
| Interrupt group 2 | Raw `+0xC30`, enable `+0xC2C`, masked `+0xC34`, clear `+0xC38` | 16 bits |
| Other raw-interrupt sources | `+0xC54` (bit [26]), `+0xC5C` (bit [3]), `+0xDEC` (bit [27]), `+0xDF4` (bit [28]) | Written all ones; function unknown |
| Running counter | `+0xE28` | Changes between two reads in download mode (the S31's `+0xE2C`, 1 MHz there; rate not measured here) |

Against the S31, 322 writable words sit at the same offset. From about `+0xC9C` up, the word of the C5 at X is the word of the S31 at X + 4.

> [!NOTE]
> What is known about the slot words of the S31 (section 8.5.3: the length-like field, the pending behaviour) has not been repeated on the C5.

> [!NOTE]
> The [first polling example](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L4591-L4618) relied on `esp_btbb_enable()` for reception. [E250](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10247) and [E251](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10279) document the open baseband setup. The [C5 link-layer case](https://github.com/simantic-dev/esp-open-radio/blob/6408fbeb38e8664f4fbe23b2008b3923c3020195/docs/test-matrix.md#esp32-c5-link-layer) keeps board, scripted peer and simulator results separate.

### 7.6 Bluetooth subsystem: blocks, registers and programming sequences

This section covers E212 to E220. The [ESP32-C5 Bluetooth manual](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/chips/esp32c5.md) is newer and more complete.

#### 7.6.1 Overview and scope

This section describes the Bluetooth LE register blocks of the ESP32-C5 as far as they have been measured: where
they are, how they are clocked and reset, what each known register does, and the register sequences that send and
receive packets. The vendor publishes no reference for these blocks; its controller is a closed library.

The original E212 to E220 experiments polled the radio with interrupts masked. The open peripheral now pairs, exchanges encrypted data and reconnects with a stored key (one full run in E260).

##### 7.6.1.1 Status summary

**Table 7-10: What has been demonstrated**

| Capability | Result | Section | Confidence |
|---|---|---|---|
| Transmit `ADV_NONCONN_IND` on channels 37, 38, 39 | 54 to 58 of about 60 frames per second received with a good CRC (channel 37) | 7.6.6.2 | MEASURED |
| Receive advertisements on channels 37, 38, 39 | 100 of 100 starts, 99 to 100 with a good CRC | 7.6.6.3 | MEASURED |
| Scannable advertising, response decided by firmware | 36 of 36 scan requests answered; 843 of 843 unwanted responses cancelled | 7.6.6.4 | MEASURED |
| Radio side of a connection (peripheral) | 200 of 200 events received and replied to, in three connections | 7.6.6.5 | MEASURED |
| Open controller under NimBLE | Pairing, 20 encrypted reads and a bonded reconnect | E260 | MEASURED |

##### 7.6.1.2 What still depends on vendor calls

> [!WARNING]
> The current C5 driver calls ESP-IDF for the clock and RF front end. It writes the baseband itself (E250, E251).

**Table 7-11: Vendor calls still required**

| Call | Needed for | What is known |
|---|---|---|
| `modem_clock_module_enable(PERIPH_BT_MODULE)` | all access from firmware | Sets the clock enables of Section 7.6.2.3 |
| `esp_phy_enable(PHY_MODEM_BT)` | transmit and receive | Brings up the RF front end. Not characterised at register level here |

##### 7.6.1.3 Conventions

- **Register names.** The vendor publishes no names for these registers. They are written as block prefix plus
  offset: `BTBB+0x1FC`, `BTMAC+0x200`, `BLETMR+0x00`. Names in capitals with a `MODEM_` or `RST_` prefix are the
  vendor's published names.
- **Bit notation.** `[msb:lsb]` for a field, `[n]` for one bit. Bit 0 is the least significant.
- **Numbers.** Hexadecimal carries a `0x` prefix. Times are in µs.
- **Access.** `R/W` read and write, `WO` write-only (reads 0), `RO` read-only, `W0C` holds until written 0.
- **Confidence.** Every statement carries one of these tags, in the table or in the text.

**Table 7-12: Confidence tags**

| Tag | Meaning |
|---|---|
| MEASURED | Observed on the board described in Section 7.6.7.1 |
| INFERRED | Concluded from measurements or from published bit names, not observed directly |
| NOT MEASURED | Open. Nothing should be assumed |
| HW QUIRK | A measured behaviour of this board or block that a reader would not expect |

#### 7.6.2 System integration

##### 7.6.2.1 Blocks

![Figure 7-1: Bluetooth subsystem blocks](assets/c5-bt-blocks.svg)

**Figure 7-1: Bluetooth subsystem blocks and their clock, reset and data paths**

##### 7.6.2.2 Memory map

**Table 7-13: Addresses used in this section**

| Address | Block | Contents | Confidence |
|---|---|---|---|
| `0x60010150` | Interrupt matrix | `INTERRUPT_CORE0_INT_STATUS_REG_0`, source status before any CPU enable | MEASURED |
| `0x600A1000`..`0x600A1FFF` | BTMAC | Bluetooth MAC: commands, events, packet format | MEASURED |
| `0x600A2000`..`0x600A2FFF` | BTBB | Bluetooth baseband, parts A, B, C | MEASURED; role INFERRED from bit names |
| `0x600A8400`..`0x600A85FF` | BLETMR | Bluetooth timer, three units | MEASURED; role INFERRED from bit names |
| `0x600A8800` | Modem event matrix | Address only | INFERRED from bit names |
| `0x600A9C08` | MODEM_SYSCON | Clock enables | MEASURED |
| `0x600A9C10` | MODEM_SYSCON | `MODEM_SYSCON_MODEM_RST_CONF`, reset bits | MEASURED |
| `0x600AD000` | Low-power timer | Address only | INFERRED from bit names |
| `0x600AD800` | Tick counter | Free-running counter, Section 7.6.5.2 | MEASURED |
| `0x600AF480` | Counter | Free-running, 48 MHz / 50 | MEASURED |

#### 7.6.3 Bluetooth baseband block (BTBB)

`0x600A2000`..`0x600A2FFF`. 546 words hold or accept a value. The default of every word and its writable bits are in
the reference file of Section 7.6.9 (`PAGEW` is the value after the reset bits, `MASK` the writable bits).

##### 7.6.3.1 Parts

The block has three parts, found by where the writable masks repeat and where a date-like word sits.

**Table 7-17: BTBB parts on the ESP32-C5**

| Part | Start | Mask repeats every | Date word | Writable words | Reset bit |
|---|---|---|---|---|---|
| A | `BTBB+0x000` | 0x200, up to `+0x7FF` | `BTBB+0x1FC` | 84 | [17] |
| B | `BTBB+0x800` | 0x200 | `BTBB+0x908` | 51 | [18] |
| C | `BTBB+0xC00` | 0x100 | `BTBB+0xCF8` | 17 | [18] |

##### 7.6.3.2 Comparison with the ESP32-C6 and ESP32-S31

**Table 7-18: The same block on three chips**

| Part | Property | ESP32-C5 | ESP32-C6 | ESP32-S31 |
|---|---|---|---|---|
| A | Repeat period | 0x200 | 0x200 | 0x200; `+0x400`..`+0x7FF` is a separate part |
| A | Date word | `+0x1FC` | `+0x158` | `+0x1FC` |
| A | Writable words | 84 | 72 | not counted |
| B | Repeat period | 0x200 | 0x100 | 0x200 |
| B | Date word | `+0x908` | `+0x8FC` | `+0x908` |
| B | Writable words | 51 | 49 | not counted |
| C | Repeat period | 0x100 | 0x100 | 0x100 |
| C | Date word | `+0xCF8` | `+0xCF8` | `+0xCF8` |
| C | Writable words | 17 | 17 | not counted |

**Table 7-19: Writable masks equal between the ESP32-C5 and ESP32-C6**

| Part | Words writable on both | With the same mask |
|---|---|---|
| A | 70 | 41 |
| B | 50 | 29 |
| C | 17 | 14 |

The part boundaries of the C5 are those of the S31; the first two parts of the C6 are shorter. A driver for these
chips therefore needs one register table per chip, not one shared table.

> [!NOTE]
> The comparison uses writable masks only. The C6 and S31 were read as found, not after their own reset bits, so no
> values are compared.

##### 7.6.3.3 Couplings between registers

Toggling 3686 bits one at a time found eight couplings, where writing one word changes another. Six are identical
to the ESP32-C6's. The list is in the evidence for E200 (Section 7.6.8).

##### 7.6.4.2 Packet timeline and the chain register

![Figure 7-2: Packet timeline and turnaround](assets/c5-bt-timeline.svg)

**Figure 7-2: (a) one transmitted packet, (b) scannable advertising through the chain register**

**Table 7-23: Timeline of one packet**

| Interval | Time | Confidence |
|---|---|---|
| Start command to Ready (`+0x100`) | 100.5 µs | MEASURED |
| Go to Address (`+0x104`) | 40.4 µs | MEASURED |
| Go to End (`+0x10C`), empty payload | 80.3 µs | MEASURED |
| Each payload byte | 8 µs | MEASURED |
| Disable to Disabled (`+0x110`) | 8.6 µs | MEASURED |
| Start delay, `BTMAC+0x654[14:10]` | 4 µs per count | MEASURED |
| Gap between two chained transmit packets | 106 to 107 µs | MEASURED |

`BTMAC+0x200` chains the steps in hardware, fast enough for the 150 µs inter-frame space of the Bluetooth Core
Specification in both directions.

**Table 7-24: `BTMAC+0x200` chain register**

| Bits | Field | Access | Description | Confidence |
|---|---|---|---|---|
| [0] | Ready to go | R/W | A start runs through to Address and End without `+0x008[0]` | MEASURED |
| [1] | End to disable | R/W | The block disables itself at the end of a packet | MEASURED |
| [2] | Disabled to transmit | R/W | A transmit start follows the disable | INFERRED |
| [3] | Disabled to receive | R/W | A receive start follows the disable | INFERRED |
| [7:4] | | | | NOT MEASURED |

**Table 7-25: Chain values used**

| Value | Written | Effect |
|---|---|---|
| `0x01` (`0b0001`) | Before a start | One command runs one packet |
| `0x0B` (`0b1011`) | Before a transmit start | Transmit, then receive |
| `0x07` (`0b0111`) | During a receive | A transmit follows whatever is received |
| `0x07` (`0b0111`) | Before a transmit start | The same packet is sent again without end |
| `0x03` (`0b0011`) | During the last packet | The sequence stops after it |

> [!WARNING]
> **HW QUIRK.** The chain does not check what it answers. With `0x07` during a receive, a response follows any
> received packet, and a receive that ends without a packet restarts. Firmware has to decide between the end of the
> request and the start of the response, and rewrite `BTMAC+0x200` (Section 7.6.6.4).

> [!NOTE]
> **Timing correction.** The `+0x654` candidate below is superseded. [E215](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8750) measures the start delay. [E252](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10302) measures the scan response interval at two `+0x650[9:0]` settings. See the [sniffer readings](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e252-c5-sniffer.txt#L116-L118).

The `0x07` write has to land during reception. Its latest valid time remains unmeasured.
The early hypothesis attributed the response interval to `BTMAC+0x654[14:10]`. The later measurements
separate the start delay from the scan response interval.

##### 7.6.4.3 Packet buffers and the access address

![Figure 7-3: PDU buffer and access address](assets/c5-bt-pdu-layout.svg)

**Figure 7-3: (a) PDU buffer address and contents, (b) access address across two registers**

The block reads a packet to send from RAM and writes a received packet to RAM:

- Transmit address = `(BTMAC+0x844[31:20] << 20) | BTMAC+0x830[19:0]`
- Receive address = `(BTMAC+0x844[31:20] << 20) | BTMAC+0x834[19:0]`

`BTMAC+0x844` is shared by both directions and resets to `0x3FC00000`. With `BTMAC+0x834` left at 0 a received
packet is written to the start of the megabyte that `+0x844` selects. Alignment requirements are NOT MEASURED.

The buffer holds the header in byte 0, the length in byte 1, then the payload. On receive, whitening is already
removed.

##### 7.6.4.4 Register summary

**Table 7-26: BTMAC registers with a known function**

| Offset | Access | Reset | Function | Section | Confidence |
|---|---|---|---|---|---|
| `+0x000` | WO | n/a | [0] start transmit | 7.6.4.1 | MEASURED |
| `+0x004` | WO | n/a | [0] start receive | 7.6.4.1 | MEASURED |
| `+0x008` | WO | n/a | [0] go | 7.6.4.1 | MEASURED |
| `+0x010` | WO | n/a | [0] disable | 7.6.4.1 | MEASURED |
| `+0x100`..`+0x110` | W0C | | Events: Ready, Address, Payload, End, Disabled | 7.6.4.1 | MEASURED |
| `+0x130` | W0C | | Event: CRC good | 7.6.4.1 | MEASURED |
| `+0x134` | RO | | Reads `0x10` after a start refused by `+0x650` | 7.6.4.5 | MEASURED; meaning NOT MEASURED |
| `+0x13C` | W0C | | Event: illegal command | 7.6.4.1 | MEASURED |
| `+0x200` | R/W | | Chain | 7.6.4.2 | MEASURED, [3:2] INFERRED |
| `+0x304`, `+0x308`, `+0x30C` | R/W, WO, RO | | Interrupt enable set, enable clear, pending | 7.6.4.1 | MEASURED |
| `+0x400` | RO | | 1 when the received CRC was good | 7.6.4.5 | MEASURED |
| `+0x40C` | RO | | CRC as received, first bit on air in bit [23] | 7.6.4.5 | MEASURED |
| `+0x508` | R/W | | [6:0] frequency | 7.6.4.5 | MEASURED |
| `+0x50C` | R/W | | [4:0] output level | 7.6.4.5 | MEASURED |
| `+0x514` | R/W | | Packet format | 7.6.4.5 | INFERRED from timing; confirmed on air |
| `+0x518` | R/W | | Packet format, whitening, bit order | 7.6.4.5 | MEASURED |
| `+0x51C`, `+0x524` | R/W | | Access address | 7.6.4.3 | MEASURED |
| `+0x52C` | R/W | | Selects among several addresses | 7.6.4.5 | MEASURED, not characterised |
| `+0x530` | R/W | | Receive address enables | 7.6.4.5 | MEASURED |
| `+0x534` | R/W | | [1:0] CRC length | 7.6.4.5 | INFERRED from timing; confirmed on air |
| `+0x538` | R/W | `0x00065B` | CRC polynomial | 7.6.4.5 | MEASURED |
| `+0x53C` | R/W | `0x555555` | CRC initial value | 7.6.4.5 | MEASURED |
| `+0x554` | R/W | | Whitening initial value | 7.6.4.5 | MEASURED |
| `+0x650` | R/W | | Start condition | 7.6.4.5 | MEASURED, meaning NOT MEASURED |
| `+0x654` | R/W | | [14:10] start delay | 7.6.4.2 | MEASURED |
| `+0x728` | R/W | | [0] encrypt the payload and add a 4-byte check | 7.6.4.5 | MEASURED, not characterised |
| `+0x800` | R/W | | Reaches the radio; [31] changes what a transmit start does | 7.6.4.5 | MEASURED, not characterised |
| `+0x830`, `+0x834`, `+0x844` | R/W | `+0x844`: `0x3FC00000` | Buffer addresses | 7.6.4.3 | MEASURED |
| `+0x854` | R/W | | [15:0] receive window | 7.6.4.5 | MEASURED |
| `+0x860` | RO | | Receive end status | 7.6.4.5 | MEASURED |

A blank Reset cell means the value is in the reference file of Section 7.6.9 and is not repeated here.

##### 7.6.4.5 Register and field definitions

**Table 7-27: `BTMAC+0x508` frequency and `BTMAC+0x50C` output level**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x508` | [6:0] | Frequency = 2402 MHz + value in MHz. Channels 37, 38, 39: 0, 24, 78. Data channel k: 2 + 2k for k below 11, 4 + 2k from 11 | MEASURED |
| `+0x50C` | [4:0] | Output level. Acts on the front end at a transmit start | MEASURED |

**Table 7-28: Output level against `BTMAC+0x50C`, at the sniffer of Section 7.6.7.1**

| Value | Level at the sniffer |
|---|---|
| `0x00`..`0x0B` | Nothing received |
| `0x0C` | −89 dBm |
| `0x0D` | −87 dBm |
| `0x0E` | −84 dBm |
| `0x0F` | −82 dBm |
| `0x10`..`0x1E` | Nothing received |
| `0x1F` | One frame at −90 dBm |

**Table 7-29: `BTMAC+0x514` packet format**

| Bits | Field | Value for Bluetooth LE | Confidence |
|---|---|---|---|
| [3:0] | Width of the length field, in bits | 8 | INFERRED from timing; confirmed on air |
| [8] | First header byte present | 1 | INFERRED from timing; confirmed on air |
| [25:24] | Preamble | | INFERRED from timing |

**Table 7-30: `BTMAC+0x518` packet format**

| Bits | Field | Value for Bluetooth LE | Confidence |
|---|---|---|---|
| [7:0] | Maximum length | | INFERRED from timing |
| [15:8] | Fixed payload bytes | | INFERRED from timing |
| [18:16] | Access address length less one | 3 | INFERRED from timing; confirmed on air |
| [24] | Bit order: 1 sends each byte most significant bit first | 0 | MEASURED |
| [25] | Whitening enable | 1 | MEASURED |

**Table 7-31: Other transmit and receive fields**

| Register | Bits | Description | Confidence |
|---|---|---|---|
| `+0x530` | [0] | Receive enable for the address of `+0x51C` and `+0x524` | MEASURED |
| `+0x530` | [7:1] | Receive enables for seven more addresses | MEASURED, not used |
| `+0x534` | [1:0] | CRC length in bytes: 3 | INFERRED from timing; confirmed on air |
| `+0x538` | | CRC polynomial. The reset value `0x00065B` is the Bluetooth LE polynomial | MEASURED |
| `+0x53C` | | CRC initial value. The reset value `0x555555` is the advertising value; a connection writes its CRCInit | MEASURED |
| `+0x554` | | Whitening initial value: `0x40` + channel index. Channels 37, 38, 39: `0x65`, `0x66`, `0x67` | MEASURED |
| `+0x854` | [15:0] | Receive window, 0.94 µs per count. 0 is no limit | MEASURED |
| `+0x860` | | Receive end status: `0x00` good, `0x10` bad CRC, `0x01` window ran out | MEASURED |

**Table 7-32: `BTMAC+0x650` start condition**

| Condition | Effect | Confidence |
|---|---|---|
| `[31:24] < 4`, or `[9:0] == 0` | Either start command ends at once: `+0x110` = 1, `+0x134` = `0x10` | MEASURED |
| Function of [9:0] beyond start checks | Scan response interval at 142 and 144 (E252). See [Table 7-32](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md?plain=1#L3954-L3963). | MEASURED |

> [!NOTE]
> **HW QUIRK.** A packet whose access address differs in one bit is still received.

#### 7.6.5 Bluetooth timer and other clocks

##### 7.6.5.1 Bluetooth timer (BLETMR)

`0x600A8400`..`0x600A85FF`. 47 writable words, all restored by `RST_BLE_TIMER`. Three identical units at
`BLETMR+0x000`, `+0x070` and `+0x0E0`. Nothing counts at rest. One bit at `BLETMR+0x150` and a date-like word
`0x02210310` at `BLETMR+0x154` end the block.

##### 7.6.5.2 Other clocks

**Table 7-35: Free-running counters and neighbouring blocks**

| Address | Description | Confidence |
|---|---|---|
| `0x600AD800` | Counts at crystal / (`MODEM_LPCON_TICK_CONF` target + 1). Target 39: 1.2 MHz (1,199,787 counts in 1000 ms). Target 47: 1.0 MHz. Target 23: 2.0 MHz. Starts at zero when the module clock is enabled. No reset bit of Table 7-15 stops or clears it | MEASURED |
| `0x600AF480` | Counts at 48 MHz / 50 (959,829 counts in 1000 ms) | MEASURED |
| `0x600A8800` | Modem event matrix. `MODEM_SYSCON_CLK_ETM_EN` changes `0x600A88A0` | INFERRED from bit names |
| `0x600AD000` | Low-power timer. `CLK_LP_TIMER_EN` makes five words per 0x80 appear at `0x600AD058` | INFERRED from bit names |

#### 7.6.6 Programming sequences

Each sequence starts from the BTMAC reset default.

##### 7.6.6.1 Initialisation

**Table 7-36: Initialisation**

| Step | Action | Purpose |
|---|---|---|
| 1 | `modem_clock_module_enable(PERIPH_BT_MODULE)` | Clocks for BTBB, BTMAC, BLETMR |
| 2 | `esp_phy_enable(PHY_MODEM_BT)` | RF front end |
| 3 | Write zero to `BTBB+0x82C` | C5 receive setup in the open driver (E250, E251). The original experiment used `esp_btbb_enable()` |
| 4 | Set then clear `0x600A9C10[15]` | BTMAC to its default |

> [!NOTE]
> Tables 7-40 and 7-41 record the E220 probe. The [peripheral driver](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md?plain=1#L4085-L4114) has a different receive lead and sets the scan response interval.

##### 7.6.6.5 Connection event (peripheral)

**Table 7-40: Connection setup, from the `CONNECT_IND`**

| Register | Value |
|---|---|
| `BTMAC+0x51C` | Access address bits [23:0] shifted left by 8 |
| `BTMAC+0x524` | Access address bits [31:24] |
| `BTMAC+0x53C` | CRCInit as a 24-bit number |

**Table 7-41: Each connection event**

| Step | Register | Value | Purpose |
|---|---|---|---|
| 1 | `BTMAC+0x508`, `+0x554` | Frequency of data channel k (Table 7-27), `0x40` + k | Channel |
| 2 | `BTMAC+0x830` | Address of the PDU to send | Reply |
| 3 | `BTMAC+0x200` | `0x07` | Receive, then transmit |
| 4 | `BTMAC+0x004[0]` | 1, written 400 µs before the central's packet is due | Start receive |
| 5 | At the End event: finish the header of the reply; `BTMAC+0x200` = `0x03` | | Stop after the reply |

The time the central's packet is due comes from the transmit window of the `CONNECT_IND` for the first event, and
from the CPU cycle count at the last Address event plus the connection interval for later ones. Firmware command `c`
of `fw/poke` runs this. No control PDU is answered.

#### 7.6.7 Bench verification

##### 7.6.7.1 Test setup

**Table 7-42: Device under test and instruments**

| Item | Value |
|---|---|
| Device | ESP32-C5 devkit, silicon revision v1.0, 48 MHz crystal, one board |
| Core revision | Unknown |
| Receiver | nRF Sniffer for Bluetooth LE, on the same USB hub, next to the board |
| Peer for Sections 7.6.6.4 and 7.6.6.5 | The Bluetooth controller of a Mac, scanning actively or as central |
| Firmware | `fw/poke` (project firmware), driven by host scripts in `tools/trace/` |
| Reference firmware | Stock ESP-IDF v6.1 `bleprph` |

##### 7.6.7.2 Results

**Table 7-43: Results**

| Test | Result | Evidence |
|---|---|---|
| Transmit, channel 37 | 54 to 58 of about 60 frames per second with a good CRC, at −82 dBm | E216 |
| Receive, channels 37, 38, 39 | 100 of 100 starts, 99 to 100 good; each also heard by the sniffer | E217 |
| Turnaround, channel 37 | A Mac reported the scan response; 5 of 7 reports carried the response byte | E218 |
| Scannable advertising | 36 of 36 requests answered; 843 of 843 unwanted responses cancelled | E219 |
| Connection events | 200 of 200 in each of three connections, interval 30 ms | E220 |

##### 7.6.7.3 RF level

> [!WARNING]
> **HW QUIRK.** This board transmits and receives about 30 dB low in both directions with the stock controller.
> The project's own advertisement reaches the sniffer at the level of the stock controller's (−82 dBm against −80
> to −86 dBm), which points to the board's RF path and not to a register setting. Until the cause is found, a sniffer
> has to sit next to the board.

**Table 7-44: Levels with the stock controller**

| Measurement | Value |
|---|---|
| Stock `ADV_IND` at the sniffer | −80 to −82 dBm on channel 39, −84 to −86 on 38, −88 to −89 on 37 |
| Strongest advertisement the C5 reports as a scanner | −83 dBm |
| Strongest the sniffer reports in the same room | −52 dBm |

NOT MEASURED: the distance between the two boards, the antenna, conducted power, a second ESP32-C5, and why channel
39 is 8 dB above channel 37.

##### 7.6.7.4 Outside the original E212 to E220 tests

- More than one packet per connection event, payloads from the peripheral, control procedures, supervision time-out,
  intervals other than 30 ms.
- A start at a programmed time, and a receive window inside a chain.
- Which BTBB registers `esp_btbb_enable()` sets.
- Bits [7:4] of `BTMAC+0x200`.

#### 7.6.8 Evidence index

Each entry is in the measurement record (`docs/measured-behaviour.md`) with its method, raw output and what it did
not measure. How each was learned is in `docs/provenance-gen2.md`.

| Entry | Subject | Sections |
|---|---|---|
| E199 | BTBB location, clock, default and writable bits | 7.6.2.3, 7.6.3 |
| E200 | Access from firmware, couplings | 7.6.3.3 |
| E211 | On air with the stock controller | 7.6.7.3 |
| E212 | BTBB reset bits, parts, comparison with C6 and S31 | 7.6.2.3, 7.6.3.1, 7.6.3.2 |
| E213 | BTMAC location, table, command bits | 7.6.4.1, 7.6.4.4 |
| E214 | BLETMR, interrupt registers, every BTMAC bit against a start | 7.6.2.4, 7.6.4.1, 7.6.5 |
| E215 | Packet timeline, format fields, buffer address | 7.6.4.2, 7.6.4.3, 7.6.4.5 |
| E216 | First advertisement | 7.6.4.5, 7.6.6.2 |
| E217 | Receive | 7.6.4.5, 7.6.6.3 |
| E218 | Turnaround through the chain register | 7.6.4.2 |
| E219 | Scannable advertising | 7.6.6.4 |
| E220 | Radio side of a connection | 7.6.6.5 |

#### 7.6.9 Files and open issues

Paths are relative to the repository, <https://github.com/simantic-dev/esp-open-radio>.

| File | Contents |
|---|---|
| [`docs/reference/e199-c5-bt-block.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e199-c5-bt-block.txt) | BTBB: default (`PAGEW`) and writable bits (`MASK`) of every word |
| [`docs/reference/e212-c5-bt-reset-map.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e212-c5-bt-reset-map.txt) | BTBB reset map |
| [`docs/reference/e213-c5-bt-mac-table.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e213-c5-bt-mac-table.txt) | BTMAC: default and writable bits of every word |
| [`docs/reference/e214-c5-ble-timer-table.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e214-c5-ble-timer-table.txt) | BLETMR: default and writable bits of every word |
| [`tools/trace/e216_adv.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e216_adv.py) | Shortest working transmit example |
| [`tools/trace/e218_scan.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e218_scan.py), [`e219_adv.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e219_adv.py), [`e220_conn.py`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/tools/trace/e220_conn.py) | Turnaround, scannable advertising, connection |

| Issue | Subject |
|---|---|
| [#81](https://github.com/simantic-dev/esp-open-radio/issues/81), [#82](https://github.com/simantic-dev/esp-open-radio/issues/82) | Bring-up, advertising and connection from open code on this chip |
| [#88](https://github.com/simantic-dev/esp-open-radio/issues/88) | Replacing `esp_btbb_enable()` for receive (E250, E251) |
| [#89](https://github.com/simantic-dev/esp-open-radio/issues/89) | Turnaround gaps in µs and the register that sets them |
| [#74](https://github.com/simantic-dev/esp-open-radio/issues/74) | The C6 block after its own reset bits |
| [#69](https://github.com/simantic-dev/esp-open-radio/issues/69) | RF level of the bench board |

#### 7.6.10 Glossary

| Term | Meaning |
|---|---|
| AdvA | Advertiser address field of an advertising PDU |
| BTBB, BTMAC, BLETMR | This section's prefixes for the baseband, MAC and timer blocks |
| CRCInit | CRC initial value of a connection, from the `CONNECT_IND` |
| DUT | Device under test |
| PDU | Protocol data unit: header, length and payload of a packet |
| T_IFS | Inter-frame space, 150 µs |
| Whitening | The scrambling Bluetooth LE applies to header, payload and CRC |

> [!NOTE]
> The open items retain their historical scope. The original C5 simulation status changed during the project. Simulation does not establish silicon behavior.

### 7.7 Open items

The following were listed as open at the time of the tests.

- The synthesiser blocks (Section 7.2).
- Cold power-on defaults versus the readings after switching power in Section 7.2.1.
- Writable bits.
- Every memory-mapped radio block (addresses not published).

The project now runs the C5 peripheral in simulation. The measurements in this chapter come from hardware.

## H. S31 analog and MAC tests

Forced codes, thresholds, address windows, transmit slots, reception, register couplings and sample capture.

**Experiments** · [E183](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8083) · [E184](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8099) · [E186](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8134) · [E187](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8152) · [E188](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8169) · [E189](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8189) · [E190](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8201) · [E191](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8217) · [E193](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8240) · [E194](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8253) · [E195](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8265) · [E196](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8280) · [E197](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L8293) · [E224](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9137) · [E228](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9264) · [E229](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9304) · [E231](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9345) · [E234](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9454) · [E235](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L9496)

**Manuscript** · [Lines 5290–5295](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5290-L5295) · [Lines 5376–5384](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5376-L5384) · [Lines 5457–5558](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5457-L5558) · [Lines 5611–5830](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5611-L5830)

### 8.1 Access and power conditions

#### 8.1.1 Test conditions

The analog block data in this section were read from the host only (E183, raw output [`docs/reference/e183-s31-host.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e183-s31-host.txt)), over the Korvo-1's UART bridge. Silicon revision v0.0. The RF power word read zero as found. The default values of the analog blocks are therefore what the blocks hold when first powered. A power cycle of the blocks gave the same bytes.

#### 8.2.3 Single-bit test method

MEASURED from the host (E186), with power bits [16] and [18] set and every modem clock on. Each register was inverted, then each bit was changed alone. An effect is listed only when the other register read the new value on three reads with the bit changed, and the old value on three reads before and three after. In the tables below, `a→b` is the other register's byte.

The observed set was every register of 0x61, 0x62, 0x63, 0x66, 0x6A, 0x6B, 0x6D and the first 64 words of `0x2010A000` and `0x20102000`. No bit moved a register outside 0x62, 0x63 and 0x6B, and none moved a memory-mapped word.

> [!NOTE]
> This test does not show effects that need a second register set first, or effects that appear only on air.

#### 8.2.7 Control and output relations

**Table 8-9: Relations between analog registers**

| Register | Description | Confidence | Evidence |
|---|---|---|---|
| `0x62` register 3 bit [6] | Switches block 0x63. When cleared, every register of 0x63 reads `0x00`, the value of an unpowered block, and `0x62` register 14 reads `0x00`. | MEASURED | E186 |
| `0x62` registers 5, 6, 7, 12, 14, 17, 18 and `0x6B` register 20 | Outputs. They are the only registers any bit moved. | MEASURED | E186 |
| `0x62` register 12 bits [3:2] | Follows block 0x63's settings. Sixteen bits across `0x63` registers 0 to 4 take it from `0x02` to `0x06` or `0x0A`. | MEASURED | E186 |
| `0x62` register 12 bits [3:2] | A comparison result of the synthesiser that 0x63 configures. | GUESS | E186 |
| `0x62` register 0 bit [5] and register 11 bit [6] | Both take register 5 to `0x00` and change registers 7 and 12. | MEASURED | E186 |
| `0x62` register 0 bit [5] and register 11 bit [6] | They stop or restart the circuit whose result register 5 holds. | GUESS | E186 |

> [!NOTE]
> Register 5 of 0x62 read two values (`0x3C`, `0x40`) at rest during the test. It is a live result, not a latched one.

#### 8.2.8 Forced codes and read-back

MEASURED from the host (E187), same conditions as Section 8.2.3. Each writable register of 0x62 and 0x63 was stepped through 32 values (`0x00` to `0xF8` in steps of 8) while the output registers were read twice per step. The low three bits were not stepped.

**Table 8-10: Forced codes in block 0x62 (MEASURED, E187)**

| Control register | Select condition | Code field | Output register | Read-back |
|---|---|---|---|---|
| `0x62` reg 2 | bit [7] set | bits [5:0] | `0x62` reg 6 | reg 6 reads the code written, for every code `0x00`..`0x3F`; with bit [7] clear reg 6 keeps the last code forced (`0x00` if none since power-up) |
| `0x62` reg 15 | bits [6:5] not `01b` | bits [4:0] | `0x62` reg 14 | reg 14 reads the code written, for every code `0x00`..`0x1F`; with bits [6:5] = `01b` (the default) it reads `0x89` whatever the code |
| `0x62` reg 19 | bit [6] set | bits [5:0] | `0x62` reg 17 | reg 17 reads the code written, for every code `0x00`..`0x3F`; with bit [6] clear it reads `0x3F` whatever the code |

Three of the output registers therefore show either the block's own result or a code forced from a control register, chosen by a select field. GUESS: these are the three calibration results of the synthesiser, each with a manual override.

#### 8.2.9 Comparator and state behaviour

`0x62` register 18 bit [6] reads 1 only while none of `0x62` register 16 bit [5], register 19 bit [6] and register 20 bit [6] is set.

`0x62` register 12 bits [3:2] is a three-level result (`0`, `1`, `2`) that switches at thresholds. The thresholds depend on the other settings. The values were stepped one at a time (E188), with the last forced code of register 2 at `0x3E`.

**Table 8-11: Thresholds of `0x62` register 12 bits [3:2] (E188)**

| Stepped register | Condition | Result by value | Evidence |
|---|---|---|---|
| `0x63` register 3 | last forced code of `0x62` register 2 = `0x3E` | `0` at `0x00`, `1` from `0x01` to `0x39`, `0` at `0x3A`, `2` from `0x3B` up | E188 |
| `0x63` register 4 | last forced code of `0x62` register 2 = `0x3E` | `0` up to `0x0C` and `2` from `0x0D` up | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at its default `0x3B` | `0` for codes `0x00` to `0x0D` and `2` from `0x0E` up | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at `0x08`..`0x38` | `1` for every code | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at `0x40` and above | `2` for every code | E188 |
| `0x62` register 2 (forced code) | `0x63` register 3 at `0x00` | flickers between `0` and `2` from one code to the next | E188 |

> [!NOTE]
> The same code threshold read `0x18` in the coarser E187 run, so it is not fixed between runs. GUESS: a comparator output, the feedback for setting those codes; the flicker is the comparator at its threshold.

**Table 8-12: Other sweep results (E187)**

| Register | Value or condition | Result | Evidence |
|---|---|---|---|
| `0x62` register 0 bits [7:5] | `011b` | register 5 = `0x38`, register 12 = `0x06` | E187 |
| `0x62` register 0 bits [7:5] | `101b` and `111b` | register 5 = `0x3C`, register 12 = `0x02` | E187 |
| `0x62` register 0 bits [7:5] | every other value | register 5 = `0x00`, register 12 = `0x0A` | E187 |
| `0x62` register 3 bits [7:6] | `00b` | register 6 = `0x38`, register 12 = `0x00`, register 14 = `0x00` | E187 |
| `0x62` register 3 bits [7:6] | `01b` | register 5 = `0x38`, register 12 = `0x06`, register 14 = `0x89` | E187 |
| `0x62` register 3 bits [7:6] | `10b` | register 12 = `0x00`, register 14 = `0x00` | E187 |
| `0x62` register 3 bits [7:6] | `11b` (the default) | register 5 = `0x40`, register 12 = `0x02`, register 14 = `0x89` | E187 |
| `0x6B` registers 1 to 21 | each stepped through 32 values | No other register of the block changed. The only coupling seen in 0x6B is register 18 bit [0] on register 20. | E187 |
| `0x62` registers 1, 4, 8, 9, 10 and `0x63` registers 0, 1, 2, 5, 6 | stepped | No output changed. | E187 |

> [!NOTE]
> `0x62` register 7 read `0x02`, `0x03`, `0x01`, `0x00` on four successive steps of register 0 (`0xA0` to `0xB8`) and differed between the two reads on two steps. It is live while register 0 bit [5] is set and bit [6] clear.

#### 8.2.10 Comparison with other chips

- Block 0x62 has the C3's layout with more registers: the same writable set 0 to 4 and 8 to 11 and the same status registers 5, 6, 7, 12. Registers 9 to 11 hold the C3's defaults `F0 A0 24`.
- Block 0x6B is the C5's byte for byte except register 20.
- Block 0x67 holds the C3's power-on bytes.

> [!NOTE]
> Implication for the C5: on the S31 an unpowered block reads `0x00`. The C5's selects 5 and 12 read `0x00` with every named power bit on, so they are most likely blocks still unpowered (GUESS). The C5's power word has unnamed bits that were not tried.

### 8.3 Memory-mapped blocks

#### 8.3.1 Modem window map

The access conditions of this window are in Section 8.1.4.

**Table 8-13: Modem window `0x20100000`..`0x2010FFFF` (E184, one board, download mode)**

| Range | Published base name | Answers as found | Non-zero words at rest (clocks on) | Last word of blocks (looks like a date stamp) |
|---|---|---|---|---|
| `0x20100000`..`0x20101FFF` | `FE` | yes | 420 | `0x02509230`, `0x02508110` |
| `0x20102000`..`0x20102FFF` | none | no | 404 | `0x02508210`, `0x02506170` |
| `0x20103000`..`0x20103FFF` | none here (IEEE 802.15.4 in the SoC headers) | yes | 38 |  |
| `0x20104000`..`0x20104FFF` | `WIFI_MAC` | yes | 116 |  |
| `0x20105000`..`0x201063FF` | none | no | every word non-zero: memory, not registers |  |
| `0x20107000`..`0x20107FFF` | `WIFI_BB` | no | 291 | `0x02509040`, `0x02411260`, `0x02506240`, `0x02507010` |
| `0x20108000`..`0x201083FF` | `WIFI_BB_BRX` | no | 32 |  |
| `0x20108400`..`0x20109BFF` | `MODEM_TIMER`, `MODEM_ETM`, `DATADUMP`, `WIDGETS` | yes | 157 | `0x02509010`, `0x02202221` |
| `0x20109C00` | `MODEM_SYSCON` | yes | (clock words) |  |
| `0x2010A000`..`0x2010AFFF` | none | yes | 16 | `0x02507080`, `0x02505150` |
| `0x2010B000`..`0x2010B3FF` | none | no, with or without clocks |  |  |
| `0x2010D000`..`0x2010DFFF` | `MODEM_PWR` | yes | 140 | `0x02501210` |
| `0x2010F000`, `0x2010F800`, `0x2010FC00` | `MODEM_LPCON`, `I2C_ANA_MST`, its memory | yes; `0x2010FC00` only with the master's clock forced on |  | `0x02411290` |

The headers name no Bluetooth block. Two register ranges are unnamed: `0x20102000`..`0x20102FFF` (Section 8.4) and `0x2010A000`..`0x2010AFFF`.

### 8.4 Bluetooth block

#### 8.4.1 Register block 0x20102000

`0x20102000`..`0x20102FFF` is the counterpart of the block at `0x60011000` on the C3 and S3. It answers only with `MODEM_SYSCON_CLK_BT_APB_FO` set (Section 8.1.4), so it is the Bluetooth register block.

**Table 8-16: First words of the Bluetooth register block**

| Chip | Address | First words | Evidence |
|---|---|---|---|
| S31 | `0x20102000` | `0x321E0F01 0xF5787001 0x02680000 0x0199A1A8` | E184 |
| C3 and S3 | `0x60011000` | `0x321E0F00 0xF5787000 0x1E080000 0x0199AEA8` | E184 |

**Table 8-17: Parts of the Bluetooth register block**

| Offset range | Date word | Description | Evidence |
|---|---|---|---|
| `+0x000`..`+0x1FF` | `0x02508210` at `+0x1FC` | Matches the C3's block. | E184 |
| `+0x400`..`+0x4FF` | `0x02506170` at `+0x4FC` | What this part is has not been established. | E184 |
| `+0x800`..`+0xBFF` | at `+0x908` | Part B of the C5's block (Table 7-18). Words not listed here. | E212 |
| `+0xC00`..`+0xCFF` | at `+0xCF8` | Part C of the C5's block. Words not listed here. | E212 |

#### 8.4.2 Link layer core

The link layer's core is the block at `0x20101000`..`0x20101FFF`, the place of the C5's Bluetooth MAC in the modem window (MEASURED, E234). The packet format words are at the C5's offsets. The command, event and chain words and the upper part of the packet address are not; E234 lists both sets. Packet addresses are given in 4-byte words. Advertising, scan response, receive and connection events run from our own writes to it (E234, E235).

### 8.5 Wi-Fi MAC block

#### 8.5.1 Overview

MEASURED from the host (E189, raw output [`docs/reference/e189-s31-wifi-mac.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e189-s31-wifi-mac.txt)). The headers publish the block's base, `DR_REG_WIFI_MAC_BASE` = `0x20104000`, and none of its registers. It answers in the state the chip is found in. With every modem clock on and the RF power word at zero, each of its 1024 words was read twice, then written all ones, all zeros and restored.

- 341 words accept writes, and 14 more hold a value and accept none. The rest read zero and accept nothing.
- Nothing counts at rest: no word differed between the two reads, so no MAC timer runs in this state.
- The block's date word is at `+0xFF8` (`0x02508270`) and is itself writable in bits [27:0].

> [!WARNING]
> Two words changed during the test and did not return: `+0xC44` read `0x00080000` and `+0xCB4` read `0x00FF0000` afterwards (both zero before). Which write caused each has not been traced.

The function of the other registers is not known. Section 8.5.8 lists where each can be reached and what it will hold.

#### 8.5.2 Interrupts

The block has two interrupt groups, each with a raw word, an enable word and a masked word (MEASURED, E192). A word that no single write moved turned out to need two.

**Table 8-18: Wi-Fi MAC interrupt groups (MEASURED, E192)**

| Group | Raw status | Enable | Masked status (read only) | Clear | Bits |
|---|---|---|---|---|---|
| 1 | `+0xC44` | `+0xC40` | `+0xC48` | `+0xC4C` | `0x1FB8FFFF` |
| 2 | `+0xC30` | `+0xC2C` | `+0xC34` | not found | `0x0000FFFF` |

The masked word reads the bits set in both the raw word and the enable word, and zero if either is zero. The raw words take a direct write, which is how this was seen from the host. The second group's clear register has not been looked for.

> [!NOTE]
> E197 observed a change in trigger status between zero and nonzero values. There was no decoded frame to verify a length. The receive-list interpretation also remains open.

#### 8.5.3 Transmit slots

The block has eight slot words at `+0xD00 + 0x10 × n` (MEASURED, E190).

**Table 8-19: Slot trigger, status and clear behaviour (MEASURED, E190)**

| Offset | Bits | Description | Evidence |
|---|---|---|---|
| `+0xD00 + 0x10 × n` | [21] | Writing bit [21] of slot word n sets one bit of `+0xCB4`: slot 0 sets bit [23], slot 7 bit [16]. The bit order is the reverse of the address order. | E190 |
| `+0xCB4` | [23:16] | Slot status. | E190 |
| `+0xCB0` | [23:16] | Slot status clear: writing the set bits to `+0xCB0` clears `+0xCB4`. `+0xCB8` and `+0xCBC` do not. | E190 |
| `+0xC44` | [19] | Raised by the trigger of any of the eight slots. | E190 |
| `+0xC4C` | [19] | Writing that bit to `+0xC4C` clears it. `+0xC4C` reads zero. Writing it to `+0xC44` or `+0xC48` does not clear it. | E190 |

> [!NOTE]
> The RF power word was zero during the E190 test, so nothing was transmitted. Which condition the slot status reports (done, error or timeout) is not established.

A slot is four words ending in its trigger word; slot 0 is `+0xCF4`..`+0xD00`. The first structure was measured with the radio on and a Pico 2 W in monitor mode listening (MEASURED, E197).

**Table 8-20: Transmit slot 0 words (MEASURED, E197)**

| Offset (slot 0) | Writable bits | Description |
|---|---|---|
| `+0xCF4` | [31:0] | holds a 32-bit value; no effect on the trigger seen |
| `+0xCF8` | [21:1] | holds 21 bits: a RAM address written to it keeps only its low bits |
| `+0xCFC` | [31:0] | bits [11:0]: with any of them set, the trigger no longer reports at once (below). Bit [23]: the trigger also raises interrupt bit [26] and clears `+0xE44` and `+0xE48` |
| `+0xD00` | [31:0] | bit [21] is the trigger |

**Table 8-21: Trigger behaviour against `+0xCFC` bits [11:0] (E197)**

| `+0xCFC` bits [11:0] | Behaviour on trigger | Evidence |
|---|---|---|
| zero | The trigger sets the slot's status bit in `+0xCB4` and interrupt bit [19] at once, radio on or off. | E197 |
| non-zero | The trigger sets neither. After one second the slot has still not reported; interrupt bit [26] is raised instead. Slot 1 behaves the same with its own word (`+0xD0C`). | E197 |

GUESS: bits [11:0] are the frame length and a zero-length frame is refused.

> [!WARNING]
> With a 41-byte beacon and a descriptor in RAM and the trigger fired 20 times per channel, the sniffer heard no frame carrying this board's address on channels 1 to 13. The missing condition is unknown.

#### 8.5.4 Reception

> [!WARNING]
> Reception has not been made to work (E196).

A descriptor was placed in RAM in the layout the open-source project gives for the original ESP32 (owner bit and size, data pointer, next pointer) and its address written to `+0x304`. Then each of 1388 writable bits of `+0x000`..`+0x0FC`, `+0x300`..`+0x33C` and `+0xC00`..`+0xC1C` was toggled for 150 ms. No byte of the buffer changed.

The following are not known at this point: whether the PHY is tuned to a channel with traffic and has its receiver on, whether the S31's descriptor has that layout, and whether more than one bit is needed.

#### 8.5.5 Timer and PHY bring-up

These results were obtained with project firmware on the chip (MEASURED, E193 and E194): `fw/poke`, a register command server built on ESP-IDF's open start-up code with no Wi-Fi or Bluetooth stack.

**Table 8-22: Results with `fw/poke` (MEASURED, E193, E194)**

| Item | Description | Evidence |
|---|---|---|
| Microsecond timer at `+0xE2C` | Reads zero and stands still until the Wi-Fi module's modem clocks are enabled (`modem_clock_module_enable(PERIPH_WIFI_MODULE)`), then counts up at 999.986 kHz measured against the host's clock over 10 s, so 1 MHz. It does not need the PHY. | E193, E194 |
| Vendor PHY bring-up | `esp_phy_enable(PHY_MODEM_WIFI)`, called alone after the clock step, returns (PHY library version 100). On the C3 the same call alone never returns. What the call leaves in the registers is not recorded here. | E193, E194 |
| Start of reception | No single bit tested started reception. With the radio on, every writable word outside the transmit slots was written all ones for 30 ms while the whole block was watched for anything changing. Nothing but the timer changed. GUESS: reception needs several settings, including a list with a buffer. | E193, E194 |

#### 8.5.6 Registers that depend on other registers

Every writable word was written all ones and all 1024 words of the block were read back (MEASURED, E191).

**Table 8-23: Words changed by a write to another register (MEASURED, E191)**

| Written register | Word that changed | Change |
|---|---|---|
| `+0x000` or `+0x004` | `+0x3B8` | bit [24] clears (`0x01C00128` to `0x00C00128`) |
| `+0x568` | `+0xE5C` | bit [16] sets |
| `+0xC78` | `+0x09C` | bit [1] sets |
| `+0xD68` | `+0x534` | bits [22:16] set |
| `+0xDB8` | `+0x530` | bit [13] sets |
| slot words `+0xD00 + 0x10 × n` | `+0xCB4`, `+0xC44` | as in Section 8.5.3 |

With the radio on, every one of 7067 writable bits outside the transmit slots was toggled alone and the whole block compared before and after (MEASURED, E195).

**Table 8-24: Registers that copy the value of another register (MEASURED, E195)**

| Written register | Follower (read only) | Behaviour |
|---|---|---|
| `+0x304`, 32 bits | `+0x300` | reads the value of `+0x304`, bit for bit; setting bit [4] of `+0xC00` makes it read zero |
| `+0x2C8`, `+0x2D0`, `+0x2D8`, `+0x2E0`, `+0x2E8`, `+0x2F0`, 16 bits each | the word 4 below each | reads the value written |
| `+0x2F8`, 12 bits | `+0x2F4` | reads the value written |

`+0x304` / `+0x300` behaves as the base and current pointer of a descriptor list would, and it is the only 32-bit pair that does. GUESS: the receive list. The seven 16-bit pairs sit where the original ESP32's open-source description has its statistics counters. GUESS: counters with a preset.

**Table 8-25: Other single-bit effects (E195)**

| Offset | Bits | Description | Evidence |
|---|---|---|---|
| `+0xC00` | [6] (set by default) | Clearing it changes `+0xE38`, `+0xE58` and `+0xE60`. | E195 |
| `+0x020` or `+0x02C` | [31] | Sets bit [26] of `+0x52C`. | E195 |
| `+0xE60` | [3] | Moves by itself. | E195 |

#### 8.5.7 Comparison with the original ESP32

The esp32-open-mac project publishes register names for the Wi-Fi MAC of the original ESP32 and the ESP32-S2 (`esp-pacs`, `esp-wifi-hal`; MIT / Apache-2.0). It covers no other chip. Its descriptions are used here as claims to test, and a function is listed only when this board showed it (MEASURED, E190).

**Table 8-26: Original ESP32 descriptions tested on the S31 (MEASURED, E190)**

| Description for the original ESP32 | Location on the S31 | Measured behaviour |
|---|---|---|
| Interrupt status `+0xC48`, clear `+0xC4C` | status `+0xC44`, clear `+0xC4C` | Section 8.5.3 |
| Five transmit slots, configured at descending addresses | eight slot words, `+0xD00 + 0x10 × n` | Section 8.5.3 |
| Slot status with a separate clear register below it (`+0xCBC`/`+0xCC0`, `+0xCC4`/`+0xCC8`) | status `+0xCB4` bits [23:16], clear `+0xCB0` | Section 8.5.3 |
| Receive control `+0x084`, receive list `+0x088`..`+0x090` | not at these offsets | `+0x088`..`+0x094` hold nothing and accept nothing on the S31 |

The S31's MAC has the same kinds of register as the original ESP32's (an interrupt status with a clear, numbered transmit slots, a slot status with a clear) but not the same offsets or slot count. An offset from the open-source description cannot be carried over; each one has to be found on the chip.

#### 8.5.8 Register map

The register list is Table A-8 in Appendix A.

#### 8.5.9 Data dump block

Base `0x20109000`, the published `DR_REG_MODEM_DATADUMP_BASE`; its registers are not published (E224, E227). It needs the
vendor PHY on and the published `MODEM_SYSCON_CLK_DATA_DUMP_EN` and `_FO` bits.

**Table 8-27: Data dump block registers**

| Offset | Writable mask | Description | Confidence |
|---|---|---|---|
| `+0x00` | `0x00000001` | Function | NOT MEASURED |
| `+0x04` | `0xBFFBFFFF` | Reset `0x03C00000`. [14:0] word count, [19] arm, [18] complete (read only). [15] delays the start by 410 us. [16], [21]: the capture does not complete. 80 words per microsecond; no rate field found | MEASURED |
| `+0x08` | `0x01FE0000` | [17] gate: an armed capture starts when it is cleared. [15:0] reads count - 1 and [16] reads 1 when complete | MEASURED |
| `+0x0C` | `0x8FF9FFFF` | Function | NOT MEASURED |
| `+0x10` | `0x8003FFFF` | Function | NOT MEASURED |
| `+0x14` | `0x0000FFFF` | Function | NOT MEASURED |
| `+0x18` | `0x01FFFFFF` | The same 25 bits as the S3's lane select word | GUESS |
| `+0x1C` | none | Reads `0x02202221` | MEASURED |
| `0x20586114` `HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG` | published, [31:0] | [23:16] all set: the capture writes to `0x2F040000`, up to 32767 words. A subset writes word 0 only or nothing | MEASURED |

**Table 8-28: Capture sequence, ESP32-S31**

| Step | Write | Effect |
|---|---|---|
| 1 | `0x20586114` = `0x00FF0000` | Hands `0x2F040000`..`0x2F05FFFF` to the capture |
| 2 | `+0x08` = `0x00020000` | Gate closed |
| 3 | `+0x04` = `0x83C00000` \| n, then with bit [19] set, then without | Armed for n words |
| 4 | `+0x08` = 0 | Capture starts; `+0x04` [18] sets when n words are written |
| 5 | `+0x04` = `0x03C00000`, `0x20586114` = 0 | Released; the CPU reads the words |

> [!NOTE]
> With the vendor receive test running the words are receiver samples at 80 MS/s (E228). The word is the S3's rotated by
> 16 bits: one signed 10-bit sample in [25:16], the other with its low six bits in [31:26] and its top four in [3:0].
> Against tones of known frequency (E229) the first is I and the second -Q, and the capture was centred on 2462 MHz
> whatever channel the vendor receive test was called with: on this chip the call never ran (E231). With the PHY on and no receive call the words are zero.

> [!NOTE]
> The original list includes the location of the link layer. E234 and E235 resolved that question at `0x20101000` (Section 8.4.2).

### 8.6 Open items

**Table 8-29: Open items**

| Item | Description |
|---|---|
| Wi-Fi MAC registers | The function of every Wi-Fi MAC register. |
| Wi-Fi baseband blocks (`0x20107000`, `0x20108000`) | Have only been read. |
| The other fourteen power bits | What they do (they power no analog block). |
| Link layer core | Resolved in E234 and E235 (Section 8.4.2). |
| Forced codes | What they tune; this needs an on-air or frequency measurement. |
| Bluetooth Classic | The Bluetooth Classic side. |
| Blocks 0x64, 0x65, 0x69 and 0x6E | None answered. |
| Simulator support | The original tests had no S31 radio model. |

## I. Tools and sources

Host and firmware commands, examples, reading a result, attribution and revision history.

**Manuscript** · [Lines 5831–5958](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md?plain=1#L5831-L5958)

> [!WARNING]
> **Historical procedures.** Check the board, silicon revision, power state and limits before any write. The two programs below cover register access. On-air results also required the second board or sniffer described in the corresponding setup.

### 9. Reproducing the measurements

The register probes used two programs from the repository. Bench setups, dependencies and limits are recorded with the individual measurements.

### 9.1 From the host: `tools/phy_poke.py`

The chip is held in download mode, where its ROM answers "read this word" and "write this word" over the serial port.
The tool is about 200 lines of Python on top of `esptool`'s `read_reg` and `write_reg`; each line it prints is one
question to the silicon and the answer.

```
python tools/phy_poke.py PORT COMMAND [ARGS] [-- COMMAND [ARGS] ...]
```

**Table 9-1: `phy_poke.py` commands**

| Command | What it does |
|---|---|
| `r ADDR...` | read words |
| `w ADDR VALUE [MASK]` | write a word (only the masked bits if a mask is given) and read it back |
| `page BASE [N]` | read a run of words; print the non-zero ones and the period at which the page repeats |
| `masks BASE [N]` | per word: read twice, write all ones, all zeros, restore; print default, writable bits, and anything that moved |
| `sweep BLOCK REG LO-HI[/STEP] OR OBS...` | write a range of values to one analog register and print observer registers three times after each |
| `follow BASE WLO-WHI OLO-OHI [VALUE]` | which words follow which: zero every word of the write range, then write each alone and print the words of the observe range that moved (offsets in hex) |
| `bits ADDR MASK PROBE...` | set each bit of a word alone and read the probe addresses, to see what the bit switches on |
| `scan` | every analog block id under every select bit; print the ones that answer |
| `probe BLOCK...` | the first registers of a block under every select bit, raw |
| `pu NAME...` | set RF power bits by name |
| `dump BLOCK...` | registers 0 to 15 of an analog block |
| `wr BLOCK REG VALUE` | write one analog register |
| `rwmask BLOCK REG...` | writable bits of analog registers, with side effects inside the block |
| `effects W ... O ... M ...` | cause and effect: change each register, then each bit, and report which observed registers follow |
| `btclk` | set the chip's published Bluetooth clock force-on bits |
| `window [btclk]` | the modem window one 1 KB block at a time, reconnecting after a block that stops the loader |
| `reset` | leave download mode |

The whole analog-bus transaction, as the tool does it (C3 form):

```python
def ana(block, reg, sel, data=None):
    # clear the block's select bit
    w(0x6000e044, r(0x6000e044) & ~(1 << sel))
    op = 0x01000000 if data is not None else 0x04000000
    w(0x6000e004, block | reg << 8 | (data or 0) << 16 | op)
    while r(0x6000e004) & 1 << 25: pass   # busy
    return r(0x6000e004) >> 16 & 0xff     # the byte read
```

Examples, each the command behind a table in this document:

```
# S31: which analog blocks exist, RF power word all on
python tools/phy_poke.py /dev/cu.usbserial-310 w 20704184 ffff0000 -- scan
# S31: defaults and writable bits of the Wi-Fi MAC block
python tools/phy_poke.py /dev/cu.usbserial-310 w 20109c08 ffffffff -- masks 20104000 1024
# S31: what each bit of blocks 0x62 and 0x63 moves
python tools/phy_poke.py /dev/cu.usbserial-310 w 20704184 00050000 -- effects W 62:0-20 63:0-7 O 62:0-20 63:0-7 6b:0-21
```

### 9.2 On the chip: `fw/poke` and `tools/fw_poke.py`

The host link manages about 190 register operations a second and cannot keep the radio on. `fw/poke` is a firmware
image of about 80 lines, built for the S31, C6 and C5: it reads one command per line from the console UART and executes it on the chip.
It is built on ESP-IDF's open start-up code, links the vendor PHY library and no Wi-Fi or Bluetooth stack.

**Table 9-2: `fw/poke` commands**

| Command | What it does |
|---|---|
| `r ADDR N` | read N words |
| `w ADDR VALUE` | write a word, reply with what it reads back |
| `d ADDR N MS` | read N words, wait, read again; reply with the words that changed by themselves |
| `t ADDR VALUE BASE N MS` | snapshot N words at BASE, write VALUE to ADDR, wait, compare, restore; reply with the words that followed |
| `b` | address of a 4 KB buffer in RAM, for experiments that need the hardware to be given memory |
| `m [b]` | enable the modem clocks of the Wi-Fi module, or with `b` the Bluetooth module |
| `p [b]` | call the PHY bring-up for Wi-Fi, or with `b` for Bluetooth |

```
idf.py --preview set-target esp32s31 && idf.py build flash        # in fw/poke
# which Wi-Fi MAC words run by themselves
python tools/fw_poke.py /dev/cu.usbserial-310 m 'd 20104000 400 500'
# what follows +0x304
python tools/fw_poke.py /dev/cu.usbserial-310 m 't 20104304 2f012d2c 20104000 400 0'
```

**The radio with no stack.** `fw/poke` also wraps ESP-IDF's public RF test calls (`esp_phy_cert_test.h`): `x i` initialises,
`x r CHAN RATE` puts the PHY in receive, `x t CHAN RATE LEN NUM` sends NUM test packets, `x s` stops, `x g` prints the
receive counters. This is the vendor PHY library, used to get a known radio state under our own register experiments; what
it writes is not recorded. Example (E207): `fw_poke.py PORT_A m 'x i' 'x r 1 0'`, then `fw_poke.py PORT_B m 'x i' 'x t 1 0 100 200'`,
then `x s` and `x g` on A.

### 9.3 Reading a result

Each log entry in `docs/measured-behaviour.md` names the board, its silicon revision, the conditions and the raw output
file under `docs/reference/`. A table row in this document can be traced to a line of that output. If your board gives a
different answer, that is a finding: please open an issue with the chip revision and the output.

### 10. Sources and revision history

The measurement log is `docs/measured-behaviour.md` in the esp-open-radio repository, including E176, E178 to E220, E223 to E229, E231, E232, E243 to E251, E260, E262 to E264 and E268 to E272, with raw
captures under `docs/reference/`. The C3's memory-mapped pages are listed word by word in
[`docs/reference/e180-host-sweeps.txt`](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e180-host-sweeps.txt).

Third-party source, used only for claims that were then tested on the chip: the esp32-open-mac project's `esp-pacs` and
`esp-wifi-hal` repositories (register names for the original ESP32's Wi-Fi MAC).

The receive tuning test in Section 5.6.3.1 used Jonathan Muller's NoModem `cell_scan` at
`b7e23ed0` with two diagnostic prints. The setup and results are in the E246 follow-up.

**Table 10-1: Revision history**

| Date | Change |
|---|---|
| 2026-12-31 | S3 sample order and frequency sign (5.5.7, E247), receive tuning and capture checks (5.6.3.1 and 5.6.7.4) |
| 2026-12-31 | C5 analog power controls and 32-byte readback pattern (Section 7.2.1, E182 follow-up) |
| 2026-12-31 | v0.2.0. Updated C5 and C6 controller results, C6 Wi-Fi and the role of libphy. |
| 2026-12-29 | Analog side of the ESP32-S3 (Section 5.6) and the ESP32-C6 (Section 6.6): every analog register, receive corrections, synthesiser frequency word, transmit level (E243 to E247) |
| 2026-12-29 | ESP32-S3 from our own cold start with no vendor PHY call (Section 5.6.6.7, E248): baseband switch, gain index held, DC codes by our own search; no signal received yet |
| 2026-12-29 | The analog side in plain words, one row per block with counts (Tables 5-8a and 6-9a); every writable analog bit of the ESP32-C6 against its receiver and its transmitted tone (Section 6.6.12, E268) |
| 2026-12-29 | Towards a carrier from our own cold start (Section 5.6.6.8, E249): the cold synthesiser follows our frequency word; what the vendor's tone depends on; register contents alone do not make a tone; no carrier yet |
| 2026-12-28 | v0.1.0. The ESP32-C5 Bluetooth reference, until now a separate document, is Section 7.6; contents grouped by radio |
| 2026-12-01 | First issue: ESP32-C3, ESP32-S3, ESP32-C6, ESP32-C5, ESP32-S31 |
| 2026-12-23 | Reorganised by chip in datasheet form, with numbered tables and confidence tags |
| 2026-12-26 | ESP32-S31 link layer core identified (Section 8.4.2) |
| 2026-12-24 | ESP32-S3 sample capture registers and sample format (Section 5.5.6); ESP32-S31 data dump block (Section 8.5.9) |
| 2026-12-23 | Long register lists moved to Appendix A; cross-references, coverage table and blank cells corrected; a block diagram of the two families added |

### Corrections across manuscript revisions

The [earlier manuscript](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md) predates the last S3 and C5 updates. These records explain why apparently similar observations differ.

| Earlier observation | Later evidence |
|---|---|
| [S3 samples](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L1958-L1969) were labelled I in [9:0] and Q in [19:10]. | The sign depends on the decoding order. [Section 5.5.7](https://github.com/simantic-dev/esp-open-radio/blob/ddcae4fb1c9d8024b303c06ab7952f1e58924a51/docs/open-phy-register-map.md?plain=1#L639-L650) states the convention and its limits. |
| [C6 parts B and C](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L2964-L2965) were candidates for the link layer. | [E262](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10436) and [E263](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10444) locate MAC commands in a separate block. |
| [C5 host measurements](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L4382-L4423) left `LPPERI_CLK_EN` [29] set and restored `PMU_RF_PWC` to `0x0C000000`. The starting state of `0x63` was uncertain. | [Three ROM loader runs](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/c5-analog-readback.txt) record the power controls, including the variable bytes. |
| The [C5 polling probe](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L4591-L4618) had no link-layer control procedures. The original [receive sequence](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L5028) used `esp_btbb_enable()`. | [E250](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10247) and [E251](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10279) describe the baseband write. [E260](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/measured-behaviour.md?plain=1#L10416) records pairing, encrypted reads and a bonded reconnect. |
| The [original C5 status](https://github.com/simantic-dev/esp-open-radio/blob/7372ed6d9a04f04117d7080c0150a03345bb7d42/docs/open-phy-register-map.md?plain=1#L5220-L5224) reported no simulation support. | The [C5 test matrix](https://github.com/simantic-dev/esp-open-radio/blob/6408fbeb38e8664f4fbe23b2008b3923c3020195/docs/test-matrix.md#esp32-c5-link-layer) identifies which results came from a simulator. |

## J. Measurement log index

This index follows the [merged notebook](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md) in source order. Each link opens the corresponding passage, including the method, controls and limitations where recorded. A heading can cover several experiments or one part of a longer experiment. Early headings retain their original wording so that corrections remain traceable.

### Records beyond the register manuscript

| Subject | Source |
|---|---|
| Experiment firmware | [Programs and the question each one addresses](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/experiments/README.md) |
| Captures and readouts | [Raw records](https://github.com/simantic-dev/esp-open-radio/tree/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/reference) and [test equipment and peers](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/peers.md) |
| BLE controller | [Hardware findings](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/ble-learned.md), [register map](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/rw-ble-registers.md) and [GATT access](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/gatt-access.md) |
| Wi-Fi and RF | [Wi-Fi findings](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/wifi-learned.md) and [PHY calibration](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/open-phy-calibration.md) |
| Generation 2 | [Evidence ledger](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/provenance-gen2.md), [C5 manual](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/chips/esp32c5.md) and [C6 manual](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/chips/esp32c6.md) |
| Verification | [Board test plan](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/silicon-test-plan.md), [test matrix](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/test-matrix.md) and [simulator exceptions](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/simulator.md) |
| Pending work | [Experiment queue](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/experiment-queue.md) |

> [!NOTE]
> **Reading the index.** Entries include withdrawn claims, simulator observations and inconclusive runs. Read the corrections alongside the original result. A simulator observation cannot establish a hardware fact.

### Methods and bench

| Log lines | Heading |
|---|---|
| [1–11](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1-L11) | ESP32-C3 BLE core: what we have measured ourselves |
| [12–29](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L12-L29) | The rule for adding to this document |
| [30–44](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L30-L44) | Bench |
| [45–58](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L45-L58) | Method notes |
| [59–60](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L59-L60) | Findings |

### First boots, peripheral access and clock gates

| Log lines | Heading |
|---|---|
| [61–77](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L61-L77) | Experiment: minimal no-BT app boots and prints |
| [78–93](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L78-L93) | Experiment: does anything respond at 0x60031000? |
| [94–112](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L94-L112) | Experiment: sweep 0x60031000-0x6003107c, read-only, twice |
| [113–139](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L113-L139) | Experiment: does enabling the public BT peripheral clocks change the readback? |
| [140–157](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L140-L157) | Sanity check: is the read/print pipeline itself trustworthy? |
| [158–181](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L158-L181) | Anomaly: serial capture can miss the first ~1-2s of output after flashing |
| [182–196](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L182-L196) | Correction: `0x60031000` is not documented as anything, not even "reserved between named blocks" |
| [197–229](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L197-L229) | Experiment: does an address the TRM itself calls "Reserved" actually fault? |
| [230–278](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L230-L278) | Experiment: coarse peripheral-space survey (0x60000000-0x6004FFFF, 0x600C0000-0x600CFFFF) |
| [279–326](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L279-L326) | Experiment: is 0x60035000 a free-running counter, and what shape is the block around it? |
| [327–387](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L327-L387) | Experiment: power domain, not just clock gates |
| [388–436](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L388-L436) | Experiment: esp_phy_enable(PHY_MODEM_BT) |
| [437–464](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L437-L464) | Summary: where things stand after this session |
| [465–586](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L465-L586) | Experiment: does 0x60031004 read a plausible RW-BLE VERSION word once the controller is clocked? |
| [587–628](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L587-L628) | Experiment: what does the vendor controller enable that public IDF calls do not? |
| [629–655](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L629-L655) | Experiment: can we bring the core up ourselves? |
| [656–710](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L656-L710) | Experiment: is the Exchange Memory mapping table hardware or firmware state? |
| [711–778](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L711-L778) | Experiment: how is the core's timebase read, and in what units? |

### Exchange memory, interrupts and the scheduler

| Log lines | Heading |
|---|---|
| [779–834](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L779-L834) | does the hardware read the Exchange Memory map? |
| [835–871](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L835-L871) | what is in RWBLECNTL? |
| [872–928](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L872-L928) | can we take an interrupt from the core, and get out again? |
| [929–1000](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L929-L1000) | what is at 0x080..0x1FF? |
| [1001–1068](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1001-L1068) | what makes the core read Exchange Memory? (nothing we have found) |
| [1069–1107](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1069-L1107) | what the vendor controller's register state shows |
| [1108–1131](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1108-L1131) | does the vendor's control word turn on EM? (no) |
| [1132–1172](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1132-L1172) | replaying the vendor's register state (still no EM traffic) |
| [1173–1184](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1173-L1184) | the vendor's Exchange Memory, captured while advertising |
| [1185–1205](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1185-L1205) | The Exchange Table is at EM 0x0000, 16 bytes per entry |
| [1206–1225](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1206-L1225) | The CS array is at EM 0x0400 with stride 0x5a, exactly as inherited |
| [1226–1244](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1226-L1244) | Other structure |
| [1245–1295](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1245-L1295) | on-air confirmation, and the sniffer calibrated against it |
| [1296–1363](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1296-L1363) | L4: the event-program doorbell is real, and it is consumed · [Correction](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2512-L2516) |
| [1364–1376](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1364-L1376) | Two corrections to this program's own earlier runs |
| [1377–1395](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1377-L1395) | the PHY does not come up under our own firmware |
| [1396–1448](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1396-L1448) | the scheduler mirrors the loaded event into registers |
| [1449–1464](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1449-L1464) | the detector says the core never loads our entry |
| [1465–1486](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1465-L1486) | configuration and an event, together, still nothing |
| [1487–1505](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1487-L1505) | two hazards found the hard way |
| [1506–1563](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1506-L1563) | the vendor PHY comes up under our own firmware (the L5 blocker, closed) |
| [1564–1582](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1564-L1582) | and the radio clock was NOT what the scheduler was waiting for |
| [1583–1657](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1583-L1657) | the schedule is firmware-driven; the hardware does not walk the table |
| [1658–1695](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1658-L1695) | L1 confirmed against ground truth, and the open stack runs end to end |
| [1696–1721](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1696-L1721) | what the L1 self-test deliberately does NOT claim |
| [1722–1738](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1722-L1738) | CONFIRMED: +0x100 is the event-program doorbell · [Correction](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1802-L1806) |
| [1739–1778](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1739-L1778) | the doorbell write takes, and the hardware reacts · [Correction](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2512-L2516) |
| [1779–1801](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1779-L1801) | what this changes |
| [1802–1862](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1802-L1862) | CORRECTION: the doorbell sets a slot; it does not program an event |
| [1863–1899](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1863-L1899) | the hardware does not walk the exchange table -- now properly measured |
| [1900–1918](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1900-L1918) | and this sharpens the puzzle considerably |
| [1919–1931](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1919-L1931) | a note on this file's own reliability |

### Event programming and failed starts

| Log lines | Heading |
|---|---|
| [1932–1980](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1932-L1980) | the per-event register sequence, recovered |
| [1981–2017](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L1981-L2017) | the full sequence, tried on a clean machine, still errors |
| [2018–2030](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2018-L2030) | two experiment bugs found along the way |
| [2031–2037](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2031-L2037) | experiments/clone -- cloning an accepted entry, and the doorbell that starts an event |
| [2038–2062](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2038-L2062) | E0: the entry the hardware accepts, captured from its own events |
| [2063–2067](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2063-L2067) | `+0x2d8` bit 15 is read-only status |
| [2068–2112](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2068-L2112) | The doorbell is bit 31, and an instrument that could not have said otherwise |
| [2113–2119](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2113-L2119) | What is NOT yet established |
| [2120–2130](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2120-L2130) | Next |
| [2131–2166](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2131-L2166) | What "link layer active" is, in registers -- and three hypotheses it killed |
| [2167–2178](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2167-L2178) | Hypothesis: INTCNTL bit 11 must be set to run an event. FALSIFIED. |
| [2179–2190](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2179-L2190) | Hypothesis: the short-lead arms were arming events in the past. TRUE, AND FIXED, AND NOT THE CAUSE. |
| [2191–2200](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2191-L2200) | An instrument caveat worth keeping |
| [2201–2206](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2201-L2206) | Also measured, in passing |
| [2207–2211](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2207-L2211) | On air: the doorbell transmits nothing, in either link-layer state |
| [2212–2225](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2212-L2225) | Idle link layer: acknowledged, inert, silent |
| [2226–2236](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2226-L2236) | Active link layer: FSMERR, and the status byte exonerated |
| [2237–2269](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2237-L2269) | `+0x0ec` is writable, and writing it does NOT arm an event |
| [2270–2276](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2270-L2276) | An instrument note |
| [2277–2284](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2277-L2284) | Where this leaves L4 |
| [2285–2286](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2285-L2286) | The L4 elimination ledger, and a third rule |
| [2287–2321](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2287-L2321) | This is progress, and it is worth saying how |
| [2322–2347](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2322-L2347) | Rule 3: name what the instrument cannot see |

### Sequencer and event controls

| Log lines | Heading |
|---|---|
| [2348–2351](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2348-L2351) | E13, run 2026-08-27: `+0x2cc` is read-only, and it is a sequencer we can read |
| [2352–2378](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2352-L2378) | Rung A: the falsifier fired. `+0x2cc` is READ-ONLY. |
| [2379–2406](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2379-L2406) | Rung B: the internal shape of a real advertising event |
| [2407–2424](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2407-L2424) | Two prior claims corrected |
| [2425–2432](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2425-L2432) | What this buys: an oracle |
| [2433–2459](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2433-L2459) | E14 rung A, run 2026-08-27: all three known candidates fail BEFORE the sequencer |
| [2460–2467](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2460-L2467) | The quiet-machine negatives are the weaker half, and say so |
| [2468–2475](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2468-L2475) | `+0x0ec` is writable, retentive, and inert |
| [2476–2486](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2476-L2486) | And a correction: the stopped-machine ring was never inert |
| [2487–2503](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2487-L2503) | Two instrument bugs the guards caught, before they became findings |
| [2504–2511](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2504-L2511) | Where this leaves L4 |
| [2512–2536](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2512-L2536) | E14 mask sweep, 2026-08-27: THERE IS NO BIT-31 DOORBELL |
| [2537–2555](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2537-L2555) | `+0x100` bit 31 is not implemented. It never was. |
| [2556–2563](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2556-L2563) | And `+0x100` is not `COEXIFCNTL0` either |
| [2564–2578](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2564-L2578) | What the architecture then implies |
| [2579–2586](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2579-L2586) | The next experiment writes no register at all |
| [2587–2604](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2587-L2604) | `+0x2cc`'s idle field is the exchange-table index, times four |
| [2605–2611](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2605-L2611) | E16/E17, run 2026-08-27: a correctly-programmed entry is not run, with the sequencer demonstrably running one beside it |
| [2612–2630](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2612-L2630) | What the exchange table actually is |
| [2631–2639](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2631-L2639) | E16 -- program an entry and press nothing |
| [2640–2645](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2640-L2645) | E17 -- the same, plus the slot index |
| [2646–2675](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2646-L2675) | The control that makes those negatives worth having |
| [2676–2693](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2676-L2693) | What is left, and it is specific |
| [2694–2700](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2694-L2700) | E18-E32 (experiments/e18): the vendor's programming protocol, measured; the start bit found; and an error code |
| [2701–2716](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2701-L2716) | The pending status byte is 0x0a (E18) |
| [2717–2726](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2717-L2726) | The vendor's sequence at the `+0x0ec` timer, and its lead |
| [2727–2736](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2727-L2736) | Nothing else moves -- anywhere |
| [2737–2746](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2737-L2746) | Everything visible, replicated, does not arm it (E19, E21, E24, E25, E27-E29) |
| [2747–2753](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2747-L2753) | `+0x2d8` is writable (E30) -- and was disturbed |
| [2754–2789](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2754-L2789) | The start bit exists, and the core answers (E31, E32) |
| [2790–2812](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2790-L2812) | E33 -- when does each ERRORTYPESTAT bit appear? (2026-08-28) |
| [2813–2836](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2813-L2836) | E34 -- +0x060 across the vendor's own programming and event (2026-08-28) |
| [2837–2867](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2837-L2867) | E37 -- is START fine on the vendor's own entry? (2026-08-28, the pivot) |
| [2868–2900](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2868-L2900) | E36 -- is it the CPU state? (2026-08-28) |
| [2901–2947](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2901-L2947) | E38 -- writability masks of +0x2d8 and +0x02c (2026-08-28) |
| [2948–2991](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2948-L2991) | E35 -- which property of the entry makes the fetch fail? (2026-08-28) |
| [2992–3018](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L2992-L3018) | E39 -- same-value rewrite of the 56 EM mapping entries (2026-08-28) |
| [3019–3058](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3019-L3058) | E40 -- same-value rewrite of every core register, 0x000..0x3fc (2026-08-28) |
| [3059–3137](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3059-L3137) | E41 -- time-position of the arming action (2026-08-28, second board) |

### Ordering, corrections and control runs

| Log lines | Heading |
|---|---|
| [3138–3192](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3138-L3192) | E45: the order, from the simulator -- clearing INTCNTL bit 11 before START is what raised the error · [Correction](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3506-L3510) |
| [3193–3275](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3193-L3275) | E48 -- a clean instrument: does a START in the vendor's order run the event? |
| [3276–3299](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3276-L3299) | Disclosure: the simulator firewall was crossed while finding E45 |
| [3300–3390](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3300-L3390) | E49 -- a START in the vendor's order, at a slot the vendor does not want |
| [3391–3505](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3391-L3505) | E50 -- which step after START raises the error |
| [3506–3553](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3506-L3553) | CORRECTION to E45: the ordering was never the cause |
| [3554–3657](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3554-L3657) | E51 -- bisecting from the only positive (E37) toward the negative (E50) · [Correction](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3912-L3916) |
| [3658–3743](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3658-L3743) | E15 -- which sequencer state is the transmission |
| [3744–3911](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3744-L3911) | E52 -- reading out across the crash |
| [3912–3951](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3912-L3951) | VOID: E51 never ran more than one variant |
| [3952–4011](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L3952-L4011) | E53 -- the null arm E52 was missing (2026-09-03) |
| [4012–4104](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4012-L4104) | E54 -- the firmware writes status 0x02; the core writes 0x0a. L4 closed (2026-09-03) |
| [4105–4150](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4105-L4150) | E57 -- the recorded bringup, replayed without the vendor controller (2026-09-03) |
| [4151–4206](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4151-L4206) | E58 -- whole-chip diff, vendor machine vs replayed machine; the emulator's blob took a different path (2026-09-03) |
| [4207–4260](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4207-L4260) | E59 -- what the blob writes outside the core window, and why the model diverged (2026-09-03) |

### Advertising, PHY and scanner

| Log lines | Heading |
|---|---|
| [4261–4304](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4261-L4304) | E60-E64 -- +0x0f8 is load-bearing; the model's walk kills a live machine (2026-09-03) |
| [4305–4353](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4305-L4353) | E65 -- the vendor's stores, recorded on silicon (2026-09-03) |
| [4354–4480](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4354-L4480) | E66/E67 -- the tracer made ISR-aware; the vendor's per-event work and its exchange memory, on silicon; the replay launches an event that dies going on air (2026-09-10) |
| [4481–4550](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4481-L4550) | E68 -- the blob's loads on silicon; the mapping-valid mask; the first complete advertising event on the open controller (2026-09-10) |
| [4551–4585](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4551-L4585) | E69 -- the packets seen on air: M1 (2026-09-10) |
| [4586–4622](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4586-L4622) | E70/E71/E72 -- bisecting the silicon table; the advertiser as code; the on-chip oracle is not the air (2026-09-11) |
| [4623–4667](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4623-L4667) | E70b/E73 -- the on-air bisection; the controller as code, on air, through its own API (2026-09-11) |
| [4668–4692](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4668-L4692) | E74 -- what the dropped rows buy: one register, three channels (2026-09-11) |
| [4693–4755](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4693-L4755) | E75-E80 -- the PHY's PLL-calibration poll is an analog-I2C read, measured (2026-09-14) |
| [4756–4836](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4756-L4836) | E81-E84 -- the vendor's scanning program on silicon: control structure, per-window entry, RX descriptor ring (2026-09-14) |
| [4837–4879](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4837-L4879) | E85 and M3 -- the descriptor refill rule; the open controller scans (2026-09-14) |
| [4880–4960](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4880-L4960) | E86 -- the vendor scanning and the open scanner, snapshot against snapshot (2026-09-14) |
| [4961–4991](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4961-L4991) | E87 -- the advertiser under the nRF sniffer: channel 37 only, then the channel table (2026-09-15) |
| [4992–5068](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L4992-L5068) | E88-E89 -- the vendor controller as a connection peripheral, sniffed and snapshotted (2026-09-15) |

### Connection setup and event timing

| Log lines | Heading |
|---|---|
| [5069–5098](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5069-L5098) | E90 -- gated trace of the connection path (2026-09-15) |
| [5099–5133](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5099-L5133) | E91 -- every store to the control structures during a connection (2026-09-15) |
| [5134–5215](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5134-L5215) | E92 -- the exchange table through a connection, with the same run's CONNECT_IND (2026-09-17) |
| [5216–5277](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5216-L5277) | E93 -- the peripheral's TX path: two descriptors, a buffer pool, four stores per PDU (2026-09-17) |
| [5278–5326](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5278-L5326) | E94 -- the open advertiser's RX ring: SCAN_REQ in, no SCAN_RSP out, and the registers that decide it (2026-09-18) |
| [5327–5379](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5327-L5379) | E96 and M4 (peripheral) -- the open controller holds a connection with a Mac (2026-09-18) |
| [5380–5450](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5380-L5450) | E97 -- LL control replies and LL_TERMINATE_IND (2026-09-18) |
| [5451–5573](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5451-L5573) | E98 -- what the hardware writes back after our first control PDU (2026-09-18) |
| [5574–5681](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5574-L5681) | E98b -- anchor on the event's first packet; the RX descriptor status word (2026-09-18) |
| [5682–5751](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5682-L5751) | E98c -- the dump moved out of the link; the link lasts to the Mac's ATT timeout (2026-09-18) |
| [5752–5867](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5752-L5867) | E98d -- the replies on air (2026-09-18) |
| [5868–5976](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5868-L5976) | E99 -- the SCAN_RSP rate: vendor vs open (2026-09-18) |

### Channel maps and receive windows

| Log lines | Heading |
|---|---|
| [5977–6037](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L5977-L6037) | E100 -- apply LL_CHANNEL_MAP_IND at its instant (2026-09-18) |
| [6038–6123](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6038-L6123) | E101 -- does an entry whose fine time is near the half-slot edge start? (2026-09-18) |
| [6124–6185](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6124-L6185) | E99b -- the five missing advertising-enable writes (2026-09-18) |
| [6186–6319](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6186-L6319) | E101b -- how wide is the band of fine values at which an entry never starts? (2026-09-18) |
| [6320–6410](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6320-L6410) | E99b, measured -- and E99c: the SCAN_RSP "rate" is the scanner's signal, not the controller (2026-09-18) |
| [6411–6502](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6411-L6502) | E102 -- answer ATT so the link outlives the Mac's ATT timeout (2026-09-18) |
| [6503–6597](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6503-L6597) | E103 -- a second, controllable peer: Zephyr central on an nRF52840 DK; WinOffset 0; reconnecting after a link (2026-09-18) |
| [6598–6643](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6598-L6643) | E104 -- 200 connections from the DK: no event-2 stall at any fine; the exit race (2026-09-19) |
| [6644–6717](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6644-L6717) | E105 -- CS1 +0x1a bounds the RX window: shifted entries survive only when it is widened (2026-09-19) |
| [6718–6762](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6718-L6762) | E107 -- 16 Mac connections with the event probes buffered: no event-2 stall (2026-09-19) |
| [6763–6797](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6763-L6797) | E108 -- what the Mac asks of the link layer over a 40 s link: nothing we do not already answer (2026-09-19) |
| [6798–6858](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6798-L6858) | E109 -- M7 on the bench: an ESP32-S3 with stock NimBLE as the central; update, features, length, channel map, pairing, AES-CCM, ping; two core anomalies found and worked around (2026-11-15) |

### Packet length, advertising and duplicate filtering

| Log lines | Heading |
|---|---|
| [6859–6884](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6859-L6884) | E110 -- Data Length Extension to 251 octets on the bench (ESP32-S3 central, 2026-11-15) |
| [6885–6909](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6885-L6909) | E111 -- LE 2M PHY: the C3 can be made to receive a 2M packet; transmitting one was not found. Feature left off (2026-11-15) |
| [6910–6931](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6910-L6931) | E112 -- privacy: resolving list, own RPA, and the TxAdd bit is CS0 +0x02 bit 7 (2026-11-15) |
| [6932–6944](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6932-L6944) | E113 -- Connection Parameters Request, and a LL_LENGTH_REQ the S3 does not answer (2026-11-15) |
| [6945–6951](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6945-L6951) | Not done in M8 |
| [6952–6959](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6952-L6959) | M9: several PDUs per connection event |
| [6960–6982](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6960-L6982) | E114 -- the core walks a ring of six TX descriptors and sends several in one event (2026-11-15) |
| [6983–6993](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6983-L6993) | E115 -- header bit 4 of a TX descriptor is required for the core to send it (2026-11-15) |
| [6994–7003](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L6994-L7003) | E116 -- the entry's duration (+a) bounds how many queued PDUs go out in an event (2026-11-15) |
| [7004–7015](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7004-L7015) | E117 -- waiting for EVTEND: the wait must use the widened window (2026-11-15) |
| [7016–7019](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7016-L7019) | Host side (not silicon) |
| [7020–7026](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7020-L7026) | M10: extended advertising on 1M |
| [7027–7037](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7027-L7037) | E118 -- the instrument, and the first half of an extended advertisement from the open controller (2026-11-15) |
| [7038–7050](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7038-L7050) | E119 -- the auxiliary packet from a second exchange-table entry: runs, built from its own CS, not received on a data channel (2026-11-15) |
| [7051–7060](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7051-L7060) | E120 -- what the vendor leaves in exchange memory for an extended advertisement (state, `experiments/extem`, 2026-11-15) |
| [7061–7068](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7061-L7068) | E121 -- extended advertising commands with legacy PDUs (2026-11-15) |
| [7069–7077](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7069-L7077) | E122 -- what the vendor controller changes in exchange memory when it scans actively instead of passively (state, `experiments/escan`, runs 1006/1007, 2026-11-15) |
| [7078–7098](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7078-L7098) | E123 -- the open scanner scans actively with those fields (runs 1000-1008, 2026-11-15) |
| [7099–7108](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7099-L7108) | E124 -- what the vendor controller leaves in exchange memory while initiating, and once connected as central (state, `experiments/escan`, runs 1009/1010, 2026-11-15) |
| [7109–7144](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7109-L7144) | E130 -- the connection-RX duplicate filter: does the core drop repeats itself, and which rule catches them (2026-11-15) |
| [7145–7176](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7145-L7176) | E131 -- advertising types, scan response data and the connect filter policy, seen by a stock S3 central (2026-11-15) |
| [7177–7186](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7177-L7186) | E132 -- LE Secure Connections and a resolvable private address on the first connection (2026-11-15) |
| [7187–7212](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7187-L7212) | E133 -- reliability soak of the peripheral: interval x encryption, silicon and sim (2026-11-15) |
| [7213–7265](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7213-L7265) | E134 -- the 7.5 ms burst: why PDUs went out twice, what removes most of it, and the failure that is left (2026-11-15/16) |

### NimBLE, encryption and link loss

| Log lines | Heading |
|---|---|
| [7266–7292](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7266-L7292) | E135 -- first silicon run of an unmodified NimBLE host: Mac discovers the service and reads the characteristic, 10/10 (2026-11-14) |
| [7293–7321](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7293-L7321) | E136 -- 230 Mac cycles and three 30 s holds on the NimBLE build: 218/230 reads, 12 failed links, cause not yet separated (2026-11-14) |
| [7322–7346](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7322-L7346) | E137 -- 107 timestamped cycles with serial log and advertising check: 1 failed link with zero ACL data, then the board left the USB bus and stopped advertising (2026-11-14) |
| [7347–7358](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7347-L7358) | E138 -- strict spec check of the 7.5 ms encrypted burst: the only violations are an empty PDU after an unacknowledged data PDU (2026-11-21) |
| [7359–7366](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7359-L7366) | E139 -- event shape: Espressif sends the data PDU first, ours sends an empty PDU first (2026-11-21) |
| [7367–7374](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7367-L7374) | E140 -- the TX descriptor carries no acknowledgement field; the sent mark is bit 15 of word 0 (2026-11-20/21) |
| [7375–7383](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7375-L7383) | E141 -- simulator reproduction of the duplicate, not a measurement (2026-11-22) |
| [7384–7404](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7384-L7404) | E143 -- the exchange memory's parity word at CS1 +0x18 is rewritten by the hardware; not overwriting it removes the duplicate (2026-11-23) |
| [7405–7444](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7405-L7444) | E144 -- silicon soak of the default image (KEEP_PARITY on, EVCAP off), 4 intervals x encryption on/off (2026-11-23) |
| [7445–7469](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7445-L7469) | E145 -- the 7.5 ms encrypted link loss: the hardware flags a bad reception in RX status bit 3 and we decrypt it (2026-11-23) |
| [7470–7479](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7470-L7479) | E148 -- RX descriptor status word, every pattern seen (2026-11-23) |
| [7480–7487](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7480-L7487) | E149 -- CS1 +0x18 encodes the slave's SN and NESN; event end (2026-11-23) |
| [7488–7495](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7488-L7495) | E150 -- encrypted case, link-loss rate, capture build vs default (2026-11-23) |
| [7496–7501](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7496-L7501) | E151 -- per-event register snapshot (RS lines), what reads as what (2026-11-23) |
| [7502–7513](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7502-L7513) | E152 -- logic-analyser timing of the connection event, 7.5 ms, enc on (2026-11-23) |
| [7514–7518](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7514-L7518) | E153 -- GPIO markers vs failure rate (2026-11-23) |
| [7519–7523](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7519-L7523) | E154 -- anomaly pulses and link ends (2026-11-23) |
| [7524–7527](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7524-L7527) | E155 -- window length and a missing master (2026-11-23) |
| [7528–7537](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7528-L7537) | E156 -- Espressif's controller vs ours on the same C3, S3 and sniffer (2026-11-24) |
| [7538–7554](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7538-L7554) | E157 -- four ideas against the 7.5 ms encrypted link loss, interleaved, default images (2026-11-24) |
| [7555–7577](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7555-L7577) | E158 -- OPENBLE_DROP_BADRX_LEN (idea A): 40 more interleaved pairs at 7.5 ms and regression cells at 15/30/50 ms (2026-11-24) |
| [7578–7597](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7578-L7597) | E159 -- OPENBLE_DROP_BADRX_LEN made the default: the 7.5 ms encrypted loss pooled, and the 8-cell matrix on the default image (2026-11-24 and 25) |

### Phones, central role and interoperability

| Log lines | Heading |
|---|---|
| [7598–7609](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7598-L7609) | E160 -- an iPhone as central: connect, read and reconnect against the default image (2026-11-26) |
| [7610–7622](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7610-L7622) | E161 -- Espressif's own `blehr` (NimBLE Heart Rate sensor) on the open controller, with an iPhone (2026-11-26) |
| [7623–7635](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7623-L7635) | E162 -- the ESP32-S3's BLE core answers at the C3's address with the C3's VERSION (2026-11-26) |
| [7636–7646](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7636-L7646) | E163 -- central role, stage 1: the initiating image of E124 reproduced in our scanner; no CONNECT_IND on the air yet (2026-11-26) |
| [7647–7670](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7647-L7670) | E164 -- central role, stage 1: our CONNECT_IND is on the air; the cause was our own mapping-valid mask, not the initiating image (2026-11-26) |
| [7671–7684](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7671-L7684) | E165 -- central role, stage 2: our C3 runs the master's connection events; the sniffer sees a held link, the S3 controller answers every event, but the S3 host did not print `connect status 0` (2026-11-26) |
| [7685–7703](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7685-L7703) | E166 -- central role, stage 2: the S3 reports `connect status 0` once our master answers LL_VERSION_IND and LL_FEATURE_REQ; the R2 violations are the S3 not taking master frames on data channel 17, as with the vendor master (2026-11-26) |
| [7704–7733](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7704-L7733) | E167 -- A simulator observation; per CONTRIBUTING.md a model is not evidence about silicon: our central on the simulator, and where the model differs from E163 to E166 (2026-11-26) |
| [7734–7765](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7734-L7765) | E168 -- A simulator observation; per CONTRIBUTING.md a model is not evidence about silicon: eleven stock NimBLE peripheral examples on our controller, and the HCI commands they send (2026-11-26) |
| [7766–7792](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7766-L7792) | E169 -- the open controller runs on the ESP32-S3: advertising, peripheral and central, both directions between the two boards on our controller (2026-11-26) |
| [7793–7826](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7793-L7826) | E170 -- the ESP32-S3 as peripheral: vendor central against our S3 (nimble-peripheral, blehr), and the channel-17 R2 violations disappear when our central leaves channel 17 out of the channel map (2026-11-27) |
| [7827–7857](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7827-L7857) | E171 -- the Mac as central against both boards on the open controller; `blehr` on the S3 reboots on a stack overflow in the FreeRTOS timer task (2026-11-27) |
| [7858–7865](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7858-L7865) | E172 -- the `blehr` timer-task stack overflow of E171: cause, fix on silicon, and the same margin seen in the simulator (2026-11-27) |
| [7866–7897](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7866-L7897) | E173 -- A simulator observation; per CONTRIBUTING.md a model is not evidence about silicon: a simulated central and injected faults find three failures in our controller that no bench run had shown (2026-11-27) |
| [7898–7921](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7898-L7921) | E174 -- Open PHY step 0: where `esp_phy_enable` leaves state on the C3, over five boots (2026-12-01, values removed 2026-12-02) |

### Analog bus and modem mapping

| Log lines | Heading |
|---|---|
| [7922–7947](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7922-L7947) | E175 -- Open PHY step 0: every register `esp_phy_enable` touches on the C3, and the analog registers by block (2026-12-01) |
| [7948–7959](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7948-L7959) | E176 -- Open PHY: a power-control probe left the C3 unreachable over USB (2026-12-01, incomplete) |
| [7960–7989](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7960-L7989) | E178 -- Open PHY: the analog bus mapped from the host; power bits, cold start, writable bits (2026-12-01) |
| [7990–8010](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L7990-L8010) | E179 -- Open PHY: the radio's memory-mapped blocks read from the host; what gates the RF block (2026-12-01) |
| [8011–8028](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8011-L8028) | E180 -- Open PHY: whole-page sweeps on the C3; the C6's analog bus from the host (2026-12-01) |
| [8029–8048](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8029-L8048) | E181 -- Open PHY: the S3's radio registers from the host; at rest it is the C3's radio (2026-12-01) |
| [8049–8066](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8049-L8066) | E182 -- Open PHY: the C5's analog bus from the host; two masters, power bits in PMU_RF_PWC (2026-12-01) |
| [8067–8082](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8067-L8082) | E183 -- Open PHY: the S31's analog bus from the host; synthesiser block reached, power bits found (2026-12-01) |
| [8083–8102](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8083-L8102) | E184 -- Open PHY: the S31's modem window probed from the host; which blocks answer and when (2026-12-01) |
| [8103–8117](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8103-L8117) | E185 -- Open PHY: the S31's unnamed block at 0x2010a000, writable bits from the host (2026-12-01) |
| [8118–8135](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8118-L8135) | E186 -- Open PHY: cause and effect between the S31's RF registers, bit by bit, from the host (2026-12-01) |
| [8136–8152](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8136-L8152) | E187 -- Open PHY: S31 synthesiser registers stepped through their values; forced codes read back (2026-12-01) |
| [8153–8172](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8153-L8172) | E188 -- Open PHY: S31 power bits, latched codes, block 0x6b, clock gates, command bit, all from the host (2026-12-01) |
| [8173–8184](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8173-L8184) | E189 -- S31 Wi-Fi MAC block: defaults and writable bits from the host (2026-12-01) |
| [8185–8200](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8185-L8200) | E190 -- S31 Wi-Fi MAC: interrupt status and clear, eight transmit slots and their status, from the host (2026-12-01) |
| [8201–8214](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8201-L8214) | E191 -- S31 Wi-Fi MAC: which words follow which, whole block, from the host (2026-12-01) |
| [8215–8223](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8215-L8223) | E192 -- S31 Wi-Fi MAC: two interrupt groups, raw / enable / masked (2026-12-01) |
| [8224–8236](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8224-L8236) | E193 -- S31: our own firmware runs; MAC timer; the vendor PHY bring-up returns (2026-12-01) |
| [8237–8248](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8237-L8248) | E194 -- S31 Wi-Fi MAC with the radio on: no single register starts any activity (2026-12-01) |
| [8249–8263](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8249-L8263) | E195 -- S31 Wi-Fi MAC, radio on: which registers copy another's value (2026-12-01) |
| [8264–8276](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8264-L8276) | E196 -- S31 Wi-Fi MAC: a descriptor and one control bit do not start reception (2026-12-01) |
| [8277–8294](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8277-L8294) | E197 -- S31 transmit slot with the radio on; Pico 2 W monitor-mode sniffer in use (2026-12-01) |
| [8295–8311](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8295-L8311) | E198 -- C6: modem window, Bluetooth register block at 0x600a2000 (firmware only), 1 MHz timer (2026-12-01) |
| [8312–8325](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8312-L8325) | E199 -- C5: Bluetooth register block at 0x600a2000 from the host (2026-12-01) |

### C5 and S3 register tests

| Log lines | Heading |
|---|---|
| [8326–8341](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8326-L8341) | E200 -- C5 from our own firmware: running counters, Bluetooth block couplings, PHY call returns (2026-12-01) |
| [8342–8363](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8342-L8363) | E202 -- C5 Wi-Fi MAC block: the S31's block, upper part 4 bytes lower (2026-12-02) |
| [8364–8377](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8364-L8377) | E203 -- C6 Wi-Fi MAC block: reachable from the host, the C5's slot layout (2026-12-02) |
| [8378–8396](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8378-L8396) | E204 -- S3 Wi-Fi MAC block: an older layout, the same mechanism (2026-12-02) |
| [8397–8421](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8397-L8421) | E201 -- ESP-NOW on silicon between S3, C6 and C5: every pair works; frame fields (2026-12-02) |
| [8422–8436](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8422-L8436) | E205 -- Stock BLE advertising on air: S3 and C6 heard, C5 not (2026-12-02) |
| [8437–8467](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8437-L8467) | E206 -- Wi-Fi MAC from our own firmware on C6, C5, S3: receive-list words, a reset bit, timer reset, slot flags (2026-12-02) |
| [8468–8501](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8468-L8501) | E207 -- Slot configuration field, the radio with no stack (RF test calls), and a first step of the receive list (2026-12-02) |
| [8502–8539](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8502-L8539) | E208 -- S3 open PHY from the host: the synthesiser's tuning loop runs from our own writes; front-end port and table pair (2026-12-02) |
| [8540–8573](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8540-L8573) | E209 -- S3 open PHY from the host, second pass: block 0x67 from power-on, calibrations 2 to 4 do not answer at rest (2026-12-02) |
| [8574–8600](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8574-L8600) | E210 -- Clean-room pass: the S3 re-measured from power-on; values left by vendor code removed from this branch (2026-12-02) |
| [8601–8622](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8601-L8622) | E211 -- C5 Bluetooth on air: heard and hearing, about 30 dB low in both directions (2026-12-03) |

### C5 Bluetooth MAC and packet tests

| Log lines | Heading |
|---|---|
| [8623–8651](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8623-L8651) | E212 -- C5 Bluetooth block: which reset returns it to its default, and its three parts against the C6 and S31 (2026-12-03) |
| [8652–8687](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8652-L8687) | E213 -- C5 Bluetooth MAC block at 0x600a1000: table, command bits, and what a start command does and does not do (2026-12-03) |
| [8688–8733](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8688-L8733) | E214 -- C5 Bluetooth timer block at 0x600a8400, the MAC's interrupt words, and every MAC bit against a start (2026-12-03) |
| [8734–8803](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8734-L8803) | E215 -- C5 Bluetooth MAC: the packet timeline, the words that set a packet's format, and where a packet is read from (2026-12-04) |
| [8804–8882](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8804-L8882) | E216 -- C5: the first advertisement from our own register writes, on channels 37, 38 and 39 (2026-12-04) |
| [8883–8943](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8883-L8943) | E217 -- C5: receiving advertisements through our own register writes, on channels 37, 38 and 39 (2026-12-04) |
| [8944–8980](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8944-L8980) | E218 -- C5: send-receive-send turnaround through the chain word, against a scanner that is not ours (2026-12-05) |
| [8981–9015](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8981-L9015) | E219 -- C5: scannable advertising on three channels, our firmware deciding inside the 150 us whether to answer (2026-12-05) |
| [9016–9058](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9016-L9058) | E220 -- C5: the radio side of a connection, 200 of 200 events against a Mac as the central (2026-12-05) |

### Capture, channel selection and peer behavior

| Log lines | Heading |
|---|---|
| [9059–9075](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9059-L9075) | E221 -- the peer address type while initiating: CS0 `+0x32` and the CONNECT_IND header (2026-12-15) |
| [9076–9089](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9076-L9089) | E222 -- ESP32-S3 peripheral against a Mac: 23 connect-and-read cycles and one link held 30 minutes (2026-12-23) |
| [9090–9120](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9090-L9120) | E223 -- S3: the sample capture engine runs from the host with no firmware (2026-12-23) |
| [9121–9150](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9121-L9150) | E224 -- S31: the data dump block arms and completes; where it writes is not found (2026-12-24) |
| [9151–9178](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9151-L9178) | E225 -- S3: samples from the receiver, 10-bit I and Q at 80, 40 and 16 MS/s (2026-12-24) |
| [9179–9213](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9179-L9213) | E226 -- S3 peripheral against an S31 central on the vendor controller: 28% and 52% of connection attempts fail to establish (2026-12-24) |
| [9214–9247](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9214-L9247) | E227 -- S31: the capture lands at 0x2F040000 once the TCM hand-over word is set; 80 words per microsecond (2026-12-24) |
| [9248–9287](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9248-L9287) | E228 -- S3: the capture's write index; S31: receiver samples through the data dump block (2026-12-24) |
| [9288–9328](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9288-L9328) | E229 -- A tone of known frequency in the S31's capture: centre 2462 MHz, 5 kHz agreement, second sample is -Q (2026-12-24) |
| [9329–9351](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9329-L9351) | E231 -- S31: after the vendor receive-test init the serial input is dead and no tone is sent (2026-12-24) |
| [9352–9401](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9352-L9401) | E232 -- S3: what the receive path depends on, and a cold chip brought to live baseband words from the host (2026-12-24) |
| [9402–9437](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9402-L9437) | E233 -- Connection start against an S31 central: the 70 us receive window after event 0 (2026-12-24) |
| [9438–9479](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9438-L9479) | E234 -- S31: the Bluetooth MAC at 0x20101000, its words against the C5's, and advertising, scan response, receive and connection events from our own writes (2026-12-26) |
| [9480–9494](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9480-L9494) | E235 -- S31: a connection held five minutes with a stock central, link-layer control and GATT on our own radio writes (2026-12-26) |

### Link checks, radio sweeps and calibration

| Log lines | Heading |
|---|---|
| [9495–9516](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9495-L9516) | E236 -- S3 peripheral against an S31 central at 30 ms after #125: two failures left, one of them permanent (2026-12-26) |
| [9517–9545](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9517-L9545) | E237 -- One missed event end puts every later event an interval late; cleared where advertising starts an event (2026-12-27) |
| [9546–9627](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9546-L9627) | E243 -- C6 open PHY from the host: the analog bus made reliable, power bits, defaults, and a synthesiser search started by our own writes (2026-12-28) |
| [9628–9704](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9628-L9704) | E244 -- S3: the calibration result registers against a live receiver; the DC and I/Q corrections are in the front-end port (2026-12-28) |
| [9705–9804](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9705-L9804) | E245 -- C6 analog side from the host: every block bit by bit, reset values, couplings, power order, the synthesiser search decoded (2026-12-29) |
| [9805–9904](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9805-L9904) | E246 -- S3: every analog register and front-end bit against a live receiver; two bus masters; the DC codes and the imbalance correction (2026-12-29) |
| [9905–10014](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9905-L10014) | E247 -- Two boards: the synthesiser's frequency word, whole part and coarse code on the S3 and the C6; which blocks set the transmit level (2026-12-29) |
| [10015–10094](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10015-L10094) | E248 -- S3 from our own cold start with no vendor PHY call: the baseband switch, a gain index held by us, DC codes by our own search; no signal reaches the samples (2026-12-29) |
| [10095–10221](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10095-L10221) | E249 -- A carrier from our own cold start: not reached; an instrument for it, what the vendor's tone depends on, and a control that shows register contents are not enough (2026-12-29) |
| [10222–10253](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10222-L10253) | E250 -- C5: receive works without esp_btbb_enable() from a strong sender; any one of four baseband words brings the weak ones back (2026-12-24) |

### Baseband, pairing and signal levels

| Log lines | Heading |
|---|---|
| [10254–10276](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10254-L10276) | E251 -- C5: a full connection on the open controller, without esp_btbb_enable() (2026-12-24) |
| [10277–10297](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10277-L10297) | E252 -- C5 with the sniffer: answer gap on air, what sets the output level, and the own write against esp_btbb_enable() (2026-12-24) |
| [10298–10327](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10298-L10327) | E253 -- C6: full connections without esp_btbb_enable(): four baseband settings of our own (2026-12-24) |
| [10328–10342](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10328-L10342) | E254 -- examples/bare-radio: sending and receiving from one file of register writes, run on the C6 (2026-12-25) |
| [10343–10355](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10343-L10355) | E255 -- Baseband: the detection threshold of the C5 and what helps the C6, against a sender of known strength (2026-12-25) |
| [10356–10362](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10356-L10362) | E256 -- MAC block: every writable word changed on a working link (C5, 2026-12-25) |
| [10363–10371](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10363-L10371) | E257 -- Link encryption in the MAC block (C5 and C6, 2026-12-25) |
| [10372–10380](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10372-L10380) | E258 -- 2M and coded PHYs from register writes (C5 and C6, 2026-12-25) |
| [10381–10390](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10381-L10390) | E259 -- MAC block: access addresses, device address filter, chain bits (C5, 2026-12-25) |
| [10391–10399](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10391-L10399) | E260 -- Pairing, encryption and link procedures with a stock central (C5 and C6, 2026-12-25) |
| [10400–10410](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10400-L10410) | E261 -- Signal level of a received packet (C5 and C6, 2026-12-25) |
| [10411–10418](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10411-L10418) | E262 -- The C6's MAC block against the C5's (2026-12-25) |
| [10419–10435](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10419-L10435) | E263 -- The C6 on its own: timeline, format, interrupts, resets, timer, output level and every word on a working link (2026-12-26) |
| [10436–10464](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10436-L10464) | E264 -- C6 Wi-Fi MAC: a receive ring and a sent frame by our own writes (2026-12-23, entered 2026-12-27) |
| [10465–10478](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10465-L10478) | E265 -- Our own station MAC joins an open network, in the simulator only (2026-12-27) |
| [10479–10493](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10479-L10493) | E266 -- WPA2-PSK with encryption in software, in the simulator only (2026-12-27) |

### C6 peripheral and analog bring-up

| Log lines | Heading |
|---|---|
| [10494–10507](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10494-L10507) | E267 -- C6: the C5's Bluetooth MAC path runs, once the gap word is set (2026-12-23, entered 2026-12-28) |
| [10508–10562](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10508-L10562) | E268 -- C6: every writable analog bit against its receiver and its transmitted tone; counts per block for the S3 and the C6 (2026-12-29) · [Correction](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10559-L10562) |
| [10563–10589](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10563-L10589) | E269 -- S3: the analog bring-up as a ladder of stages; steps against levels; bits that act only in one state (2026-12-29) |
| [10590–10622](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10590-L10622) | E270 -- S3: from stage 2 towards stage 3: fields, the pages around the tone call, pairs from the cold start (2026-12-29) |
| [10623–10661](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10623-L10661) | E271 -- C6: the analog bring-up as a ladder of stages; five blocks that were never written under the bring-up (2026-12-29) |
| [10662–10718](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10662-L10718) | E272 -- S3: every value of blocks 0x61, 0x62, 0x63, 0x6A from the cold start; stopped at 0x61.5, synthesiser left dead (2026-12-30) |

## K. S3 and C6 board studies

These six studies follow two questions. How much timing information survives in an S3 capture? Which analog writes survive a change of startup code or clock? Each study links to its board readouts. Start with **K2** to read a frozen capture or **K6** to diagnose an S3 write that appears to have no effect.

| Study | Original label | Question and result |
|---|---|---|
| [K1. Phase](#k1-receiver-phase) | E270 | How does a later frequency return affect phase? The mean shifted by about 36° at −11 MHz. The external reference failed its control. |
| [K2. History](#k2-capture-history) | E271 | Where does a full ring start? The frozen index pointed to the oldest word. Toggling the trigger alone left the capture frozen. |
| [K3. Modes](#k3-trigger-modes) | E274 | Can capture finish with the software trigger low? Mode 2 completed on arm in ROM download mode. |
| [K4. Search](#k4-synthesiser-search) | E275 | Do the same analog commands give the same readback from RAM and ROM? The S3 control byte differed. On C6 the late search code varied even when the command held. |
| [K5. Startup](#k5-standalone-ram) | E276 | Must the ROM loader execute the S3 write? Standalone code in SRAM retained the byte after handoff. |
| [K6. Clock](#k6-write-clock) | E277 | Which clock selection mattered on S3? Switching to XTAL for the writes alone was sufficient in this setup. |

**How to cite the records.** Use K1–K6 for these studies. The original labels identify the bench notes and appear in some log headers. The merged log already uses [E270](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10590-L10622) for the S3 cold start and [E271](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L10623-L10661) for C6 analog bring-up. Part J keeps that numbering intact.

**Evidence and scope.** The eight text files contain the per-shot estimates, marker and index checks, or register reads used below. The phase record contains derived values. The original sample buffers, bench builds and custom probe sources are outside this archive. The procedures describe the setup used to collect the data. Image hashes identify builds where available.

**Reading the tables.** Register bytes and masks are hexadecimal. Counts, times and sample indices are decimal. An address such as `0x63.4` means analog block `0x63`, register 4. A control readback, a search code and a measured RF carrier are different observations. K4 and K5 recorded control and search bytes. K6 checked control and frequency word readback. None measured a carrier.

### K1. Receiver phase

**30 December 2026 · ESP32-S3 rev v0.2 · [Per-shot estimates](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k1-s3-phase.txt)**

Two S3 boards used 40 MHz crystals and `fw/poke` on ESP-IDF v5.4.4. The receiver used USB Serial/JTAG (ELF prefix `a45b5e03e`) and the transmitter used UART (`9b151c146`). ESPARGOS/esp-sdr supplied the candidate addresses tested in [E223](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9090-L9120). The setup follows [E225](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9151-L9178), [E228](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9248-L9287), [E246](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9805-L9904) and [E247](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9905-L10014). Espressif’s RF test library started the receiver and handled the tone request.

**Method.** On Wi-Fi channel 6, each shot captured 16,380 sample pairs at 80 MS/s without stopping the clock. The receiver recorded the write index and CPU cycle count near 55 and 135 µs. Arm 0 skipped the writes. Arm 1 wrote the same byte twice. Arm 2 inverted `0x63.4[4]` then restored it. Arm 3 delayed the return to 136 µs. Only arms 2 and 3 changed the first readback. All final readbacks matched.

**Failed control.** The second S3 requested a 2432 MHz tone with 26 dB backoff. Across 20 attempts, the weakest of three windows put at most 2.25% of its power in the candidate +5 MHz bin. The replay required a majority in every window. No independent instrument verified the transmitter output.

**Measured with the transmitter idle.** We followed the unexplained line from [E231](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9329-L9351) and a second line near −3 MHz. A receiver reset separated the runs. Each result gives the circular mean phase change over all 20 shots and the number whose strongest bin matched the expected one.

| Arm | −11 MHz first | −11 MHz repeat | −3 MHz first | −3 MHz repeat |
|---|---|---|---|---|
| 0, no write | −16.3°, 20 | −38.2°, 12 | −18.0°, 14 | −28.3°, 9 |
| 1, same byte | −16.3°, 20 | −19.9°, 11 | −7.5°, 16 | −8.2°, 11 |
| 2, step and return | −8.5°, 19 | −9.4°, 16 | −10.3°, 18 | +5.5°, 17 |
| 3, later return | +27.5°, 20 | +25.9°, 15 | +36.2°, 18 | +41.9°, 15 |

Phase is the angle of the 152–192 µs complex sum times the conjugate of the 8–48 µs sum. During 80–120 µs, the centre bin should win for arms 0 and 1, either side bin at ±1.875 MHz for arms 2 and 3.

**Reading the log.** Rows ending in `-rx` give phase, centre amplitude and the stronger side amplitude for −11 MHz, then the same three values for −3 MHz. A second header marks the receiver reset. The first 22 records cover the attempted reference, bracketed by idle shots.

**Inferred.** The two step intervals were 12,800 and 12,962 cycles at 160 MHz. If the step length changed by that 1.0125 µs, a 1.875 MHz offset predicts a wrapped shift of magnitude 36.56°. The −11 MHz differences were 36.0° and 35.3°. Timestamps preceded the writes. The switching instants, source of the lines and phase across transmit/receive turnaround remain unknown.

### K2. Capture history

**30 December 2026 · ESP32-S3 rev v0.2 · [Bank and trigger log](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k2-s3-capture.txt)**

The UART board from [E225](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9151-L9178) ran the bank checks in ROM download mode with the clocks from [E223](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9090-L9120). Trigger checks used `fw/poke` on ESP-IDF v5.4.4 (ELF prefix `9b151c146`), with bank 2 reserved. Only the final nine trials used the receive test on channel 6. No transmitter was used.

**Bank limit.** We marked words 0, 1, 15, 16, 16382 and 16383 in banks 0 and 1. Repeating lane 6 in each byte gives `01010101`. With a count of 16 and no trigger all markers survived. Owner masks 1 and 2 selected their respective banks. Mask 3 changed the first three probes in both banks and left both word 16 markers intact.

| Count (mask 3) | What the probes showed |
|---|---|
| 16,383 | Both banks kept their last marker. |
| 16,384 | Both last words changed and completion asserted. |
| 16,385, 32,767 or 0 | Completion stayed clear. Index reads 10 ms apart differed. |

The two banks showed the same pattern at the sampled positions. This configuration gave no evidence of a contiguous 128 KiB buffer.

**Pre-trigger history.** With Wi-Fi MAC `+0xD5C[17]` set, enabling capture started the writer. After at least 36 µs to fill a 257-word ring, the board switched `+0xD90` from repeated lane 6 to lane 11 (`08080808`), waited, then set bit 19. The writer stopped and bit 18 asserted. Word 257 kept its marker. Requested delays exclude loop and bus overhead.

- Clearing bit 17 gave 257 new words. Omitting the lane change gave 257 old words. Omitting the trigger left a moving index, bit 18 clear and 257 new words by readout.
- Starting at the frozen `+0xD60` index and wrapping at the end gave old words followed by new words in all 13 marker trials. Increasing the delay from 1 to 2 µs added 80, 40, 17 and 16 new words for divider codes 0 to 3 respectively.
- All nine receiver trials showed the same order. The test changed from repeated byte 3 to sample lanes and counted unequal bytes. It can miss samples with four identical bytes.

**Reading a full ring.** At divider 1 and 4 µs both tests froze at 77 with 170 new words. Read slots 77–256, then 0–76. Slot 77 is oldest and 76 newest. Ordering before the first complete lap remains open.

**Rearm.** Toggling bit 19 alone left completion set, index 18 fixed and 257 old words intact. Lowering enable [31] with the trigger low before re-enabling, or clearing the whole control word, gave a moving index and 257 new words on the next stop. Readout leaves a gap in the history.

### K3. Trigger modes

**30 December 2026 · ESP32-S3 rev v0.2 · [160 mode trials](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k3-s3-modes.txt)**

The UART board ran in ROM download mode with esptool 4.14. The probe used scratch SRAM in bank 0. There was no stub, application load, PHY initialisation or RF test.

[E228](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9248-L9287) tested individual bits after pulsing the trigger. Here we also read completion and the write index **before** raising the software trigger. Mode denotes the numeric value of Wi-Fi MAC `+0xD5C[30:28]`. The experiment leaves open whether those bits form one field.

**Reading the log.** Each row starts fresh. Enable [31] stays high throughout. Each stage selects a different constant byte before the control write. Lanes 6, 11 and 24 repeat `01`, `08` and `80` in every byte, printed as `1`, `8` and `H`. The ring has time for many laps between serial commands.

| Test | Sequence |
|---|---|
| `arm` | Set enable, count, mode and optional pre-trigger [17]. Leave [19] clear. |
| `raise` | Arm, then set [19] in a second write. |
| `return` | Arm, raise [19], then clear [30:28] while keeping [19] high. |
| `late` | Start in mode 0, switch to the test mode, then change lanes alone. Keep [19] low. |

Each triple gives completion and two index reads. After clearing control and releasing SRAM, the probe read all 17 slots in the short test or slots 0, 1, 2, 8190, 16378 and 16379 in the 16,380-word test. A dot denotes an untouched marker. The last column checks the guard at the programmed count.

**Measured.** The strongest distinction was visible before the software trigger.

| Mode on arm | Ordinary capture | Pre-trigger ring |
|---|---|---|
| 0 | Waited for [19]. | Ran until [19] went high. |
| 2, bit 29 alone | Completed at arm with the index equal to the count. | Stopped at index 1. Only slot 0 changed among the probes. |
| 1, 3, 4, 5, 6 or 7 | No data appeared even with [19] high. | Completion stayed clear and the ring followed lane changes. |

Changing a running 17-word ring from mode 0 to 2 froze the second lane pattern across all 17 slots. The third lane change left that pattern intact. For modes other than 0 and 2, returning to 0 with [19] high started ordinary capture or froze the ring without another rising edge.

**Open.** The ROM trials leave the hardware inputs and live receiver behaviour unresolved. They establish no packet detection or signal-level trigger.

### K4. Synthesiser search

**30 December 2026 · [C6 trials](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k4-c6-loop.txt) · [S3 trials](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k4-s3-loop.txt) · [RAM repeat](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k4-blecore-loop.txt)**

One C6 and one S3, both rev v0.2 with 40 MHz crystals, ran two resets per path. The C6 used native USB Serial/JTAG and the S3 used UART. The ROM path used esptool 4.14 without a stub. The RAM path used direct register access from an ESP-IDF v5.4.4 application at 160 MHz. Neither path started an RF test.

**Controls.** Power down the four radio bus blocks and check that `0x62.0` no longer reads `70`. Enable PLL_I2C alone, with CKGEN, with RFRX, or with both. Leave TXRF clear and C6 peripheral I2C bits [27:26] unchanged. Check the reset values of `0x62.0` and `0x63.3`. The log’s `write=00` means the final write was omitted.

Read `0x62.5` once over ROM or 16 times from RAM, then read the control byte. After at least 1 ms, read `0x62.5` eight times, the control again and `0x62.12`. RAM times include bus transactions from command return to the end of each read. ROM reads include serial overhead.

After each trial restore `0x62.0` to `70` on C6, then on both chips write `85` to `0x62.2` and check for `85` there and `5` in `0x62.6[3:0]`. All 160 checks passed. This verifies access to block `0x62` only.

**C6.** Each trial started by writing and verifying `10` at `0x62.0`. Each set of eight late reads was constant. Counts pool the four power settings.

| Final write | RAM first two reads | RAM late code (24 trials) | ROM late code (8 trials) |
|---|---|---|---|
| Omitted | 00, 00 | 00 × 24 | 00 × 8 |
| E0 | C0, 90 | 84 × 13, 88 × 3, B6 × 1, BC × 6, BD × 1 | 84 × 3, 88 × 2, BC × 2, BD × 1 |
| E1 | 00, 00 | BC × 24 | BC × 8 |

For E0 the first reads ended at 188 and 380 cycles (1.175 and 2.375 µs). All 13 third reads of `84` stayed there. Of eight third reads of `88` only three stayed there. E1 gave four zeros, then `C0` at 950 cycles. Both commands read back as issued. [E245](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9705-L9804) used a different board and power sequence.

**S3.** Writing `2B` to `0x63.3` gave `2B` twice in 8/8 ROM trials and `29` twice in 24/24 RAM trials. Omitting the write gave `29` on both paths. Late codes were `00` or `7F`, outside the `4F`–`5F` range seen in [E208](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8502-L8539).

**RAM repeat.** Using the blecore synthesiser helper reproduced the control and marker checks in 72 C6 and 48 S3 trials. C6 E0 gave `C0` and `90` at 187 and 377 cycles in 24/24 trials. Late codes were `84` × 12, `BC` × 7, `88` × 4 and `BD` × 1. S3 again returned `29` for all 24 writes of `2B`.

### K5. Standalone RAM

**31 December 2026 · S3 and C6 rev v0.2 · [Runs and image hashes](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k5-bare.txt)**

**Question.** Does the S3 need the ROM loader to execute the write to `0x63.3`? K4 used different environments for the ROM and RAM transactions. Here the loader handed control to standalone code before the first analog write.

**Setup.** One S3 used UART and one C6 used native USB. Each reset started the loader, which downloaded a program to SRAM and jumped to it. The standalone probe used `-nostdlib` and called no ROM function. The S3 image had 700 bytes in its allocated section and the C6 image had 974. Each inherited the loader’s stack and console setup and reported by direct UART or USB writes. The test began after ROM handoff. Flash programming was unnecessary.

**Method.** Both builds used the K4 bus operations. Power down the blocks, then request PLL_I2C alone. First omit the final write, power down again and repeat with the write. On C6 both arms include the disable step. Read `0x62.5` followed by the control byte. Wait 250,000 loop iterations and read both again. Check the marker and echo in block `0x62`.

On the same S3, the same trial function also ran as an ESP-IDF v5.4.4 RAM application without the K4 task delay or formatted printing. The two builds differed in startup and compiler options. The delay was a loop count, so equal elapsed times cannot be assumed.

| Target and build | Omitted control | Requested → both control reads | First → late code with write |
|---|---|---|---|
| S3 standalone | 29 | 2B → 2B in 3/3 | 00 → 00 |
| S3 IDF | 29 | 2B → 29 in 2/2 | 00 → 00 |
| C6 standalone | 10 | E0 → E0 in 3/3 | C0 → 84, 88, 84 respectively |

**Measured.** All eight omitted trials gave `00` twice at `0x62.5`. All 16 trials passed the bus checks. The standalone S3 retained `2B` after the handoff. The IDF build read `29` both times. Neither build reproduced the earlier [E208](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L8502-L8539) code range.

**Reading the log.** Each `B` row starts with the requested write, the power-off and power-on reads, the initial coarse byte and a check flag. The next four bytes are the first search code, first control readback, late search code and late control readback. The final two are the marker and echo.

**Limit.** Standalone code can retain the S3 write. This comparison alone leaves the cause open. K6 changes the clock in the IDF build separately for writes and reads.

### K6. Write clock

**31 December 2026 · S3 and C6 · [Register triples and image hashes](https://github.com/simantic-dev/esp-open-radio/blob/bd3c38129ad94d65e5249dafcd53763baf4047d6/docs/reference/k6-words.txt)**

**Question.** Did the S3 write fail to change the bytes, or did the read hide the change? In this setup, selecting XTAL during the writes alone was sufficient to retain all three requested bytes. Changing the clock only for the first read left all three at their reset values.

**Setup.** One UART S3 and one native USB C6 ran two loader resets per build. The standalone images ran in SRAM after ROM handoff. The ESP-IDF v5.4.4 RAM builds started at 160 MHz. The probes used direct register access without an RF transmission.

**Method.** Reset the analog blocks, request PLL_I2C alone and verify that `0x62.0` changes from absent to `70`. Check the initial three bytes. On S3 write `2B` to `0x63.3`. On C6 write `10` then `E0` to `0x62.0`. Write `55 AA` or `AA 55` to `0x63.4` and `0x63.5`. Read the control and the two word bytes immediately and again after the K5 delay. Check marker `85` and echo `5` in block `0x62`, then power down.

Mode 4 omitted the trigger and word writes while keeping the C6 disable step. All 24 omitted trials stayed at `29 66 66` on S3 and `10 DD DD` on C6. All 56 trials passed the power, initial value and marker checks.

**S3 clock selection.** The single-core IDF probe changed `SYSTEM_SOC_CLK_SEL` at `0x600C0060[11:10]` inside a critical section. It checked for PLL and an XTAL divider of one, verified each selection and restored the original clock before leaving the section. The second read always used PLL. Each pattern ran in order 0, 1, 2, 3, 0 with omitted trials around it.

| Mode | Clock during writes | First read | All three bytes held on both reads |
|---|---|---|---|
| 0 | PLL, 160 MHz CPU | PLL | 0/8 |
| 1 | XTAL, 40 MHz | PLL | 4/4 |
| 2 | PLL, 160 MHz CPU | XTAL | 0/4 |
| 3 | XTAL, 40 MHz | XTAL | 4/4 |

The twelve unsuccessful trials returned `29 66 66` on both reads. In the log, compare the `F` rows under `idf-s3`. The requested word follows the mode. The three groups after the check flag give initial, immediate and late bytes.

**Other builds.** The standalone S3 and C6 each retained all three requested bytes in 4/4 trials with the inherited clock. The C6 IDF build retained them in 4/4 at 160 MHz. The C6 clock was never switched during these trials.

> **Bench limit.** Do not switch the system clock this way in a live stack. Clock selection also changes bus timing. These trials leave the internal clock and minimum pulse width unresolved. Readback alone cannot establish carrier frequency, lock or packet reception.
