# ESP32 Radio Research Notes

**Open questions about the C3, S3, C6, C5 and S31**

Companion to the [radio register reference](https://github.com/simantic-dev/esp-open-radio/blob/05580ce42004f40a3bd29cce58b8559ccdc5e43b/docs/open-phy-register-map.md). Each question links to the observations behind it.

## How a finding enters the register reference

A repeatable observation can support a register entry while its explanation stays open. Treat hypotheses and proposed interpretations as `INFERRED`. Reserve `MEASURED` for repeatable effects observed on hardware.

1. **State the hypothesis here.** Name the chip, register and field. Link the observation that suggested it. Describe a result that would distinguish the hypothesis from another explanation.
2. **Run the experiment on hardware.** Follow the [project controls](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/CONTRIBUTING.md#an-instrument-certifies-itself-and-every-comparison-ships-its-null). Record silicon revision, starting state, firmware, the changed input, the control without that change and repeated results. Keep simulator results separate.
3. **Link the evidence.** Add the experiment number, procedure, observations and conclusion to the [measurement log](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#the-rule-for-adding-to-this-document). Link the raw readout or capture in [docs/reference](https://github.com/simantic-dev/esp-open-radio/tree/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/reference). Mark only repeatable effects `MEASURED`.
4. **Update the reference and this note together.** Give the field, tested conditions, observed effect and experiment link in the register table or its evidence index. In these notes, link the experiment, raw data and table. If the result contradicts the hypothesis, record the correction. Leave any untested mechanism open.

### Worked example • ESP32-C5 scan response timing

The [earlier interpretation](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/open-phy-register-map.md#L4844-L4846) proposed `BTMAC+0x654[14:10]` for the interval between a scan request and its response. Two measurements distinguish the timing intervals.

| Experiment | Field | MEASURED on ESP32-C5 rev v1.0 |
|---|---|---|
| [E215](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8734) · [Probe readings](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/reference/e215-c5-probes.txt#L166-L171) | `+0x654[14:10]` | Each count adds 4 µs from the start command to Ready. |
| [E252](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L10277) · [Sniffer readings](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/reference/e252-c5-sniffer.txt#L116-L118) | `+0x650[9:0]` | From SCAN_REQ end to SCAN_RSP start, 142 gave 147–149 µs over 58 responses. At 144 the interval was 150–151 µs over 19 responses. |

**Resolved.** [C5 Table 4-13](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/chips/esp32c5.md#L496-L504) records the two scan response settings. The [start delay](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/chips/esp32c5.md#L327) has its own entry. These readings alone do not establish a formula for every setting.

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

**Records** · [E215](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8734) · [E218](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8944) · [E252](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L10277) · [Earlier C5 field assignments](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md#L4882-L5004)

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

**Records** · [E246](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L9805) · [E247](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L9905) · [E249](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L10095) · [Cold-start readback](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/e249-s3-synth-cold.txt#L8-L14) · [RF block notes](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md#L700-L707)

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

**Records** · [E247](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L9905) · [E271](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L10623) · [Carrier measurements](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md#L3721-L3732) · [Block observations](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md#L3110-L3118)

## 4. ESP32-C5 and S31 • Analog controls

### C5 • What do the two silent selects mean?

On the C5, selects 5 and 12 returned `00` for every block ID tested with all named power controls on. Empty selects typically returned `FF`. Select 5 reaches block `0x62` on the C6. On this C5 no block answered as `0x62`.

**INFERRED.** The two selects could reach separate 2.4 GHz and 5 GHz synthesiser circuits behind an unidentified control. Neither a band assignment nor an address follows from a zero read.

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

**Records** · [E182](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8049) · [E187](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8136) · [E188](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8153) · [C5 readback](https://github.com/simantic-dev/esp-open-radio/blob/05580ce42004f40a3bd29cce58b8559ccdc5e43b/docs/open-phy-register-map.md#721-readback-after-switching-power) · [S31 notes](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md#L5462-L5506)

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

> **Reading the notes.** Each hypothesis describes a possible mechanism. Use the [register reference](https://github.com/simantic-dev/esp-open-radio/blob/05580ce42004f40a3bd29cce58b8559ccdc5e43b/docs/open-phy-register-map.md) for measured fields and access conditions. The [earlier manuscript](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md) preserves the longer reasoning, including interpretations since revised.

**Records** · [E181](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8029) · [E195](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8249) · [E196](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8264) · [E197](https://github.com/simantic-dev/esp-open-radio/blob/fe322fae543a62d12a1fec2af7f2dd663bfc8471/docs/measured-behaviour.md#L8277) · [Bluetooth layout](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md#L324-L339) · [RF comparison](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/open-phy-register-map.md#L521-L538)
