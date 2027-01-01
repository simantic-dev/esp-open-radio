# Analog register aliases and forced-code readback

Mac mini bench, 1 January 2027 UTC. One board per chip. The ROM loader read and wrote registers directly. No flash programming, radio driver or RF measurement was involved in these trials.

## Block 0x63, offsets 4 and 5

For each byte, the eight addresses spaced 32 apart behaved as aliases. For example, writing `0x67` to address `0xA4` on C3 changed the pair at addresses 4 and 5 from `66 66` to `67 66`. The same pair appeared at every copy through `E4 E5`. All numbers in byte pairs are hexadecimal.

| Board and evidence | Bit 31 clear | Bit 31 set | Write and restore | Write and power cycle |
|---|---|---|---|---|
| [C3 v0.4](reference/analog-alias-c3.txt) | 00 00 | 66 66 | 32/32 | 16/16 |
| [S3 v0.2](reference/analog-alias-s3.txt) | 00 00 | 66 66 | 32/32 | 16/16 |
| [C5 v1.0](reference/analog-alias-c5.txt) | 00 00 | 66 67 | 32/32 | 16/16 |
| [C6 v0.2](reference/analog-alias-c6.txt) | 00 00 | DD DD | 32/32 | 16/16 |

Each trial began with a power cycle. We read both bytes on every page before writing. In forward and reverse page order we inverted bit 0 of one byte and restored it by writing the starting value. In the third run we inverted bit *p* on page *p* (0 to 7) and cycled power without writing the old byte back. This covers each bit once per byte in the third run. It does not cover every bit at every address.

A pass required all eight pairs to show exactly the one-bit change, a matching base pair after a further 10 ms host delay, and the original values at the base and written page after restoration. The eight reads count as one trial. Zero with power off alone cannot distinguish a responding block from an inactive bus.

A [separate C6 receiver experiment](c6-rx-aliases.md) tests whether writes through each address also change the spectrum after RX startup.

**C5 scope.** The [three earlier C5 v1.0 runs](https://github.com/simantic-dev/esp-open-radio/blob/87f594f52f1dd35fb77c6dd13ac5a4ab6c68b349/docs/reference/c5-analog-readback.txt) read `66 67` with PLL power and peripheral reset deasserted. The 32-byte read window repeated with all power controls enabled. Those runs did not write analog bytes. The new C5 trials confirm write aliasing for offsets 4 and 5 only. They do not establish the RF function of either byte. Block 0x62 has no confirmed C5 route.

## Block 0x62, releasing a forced code

C3, S3 and C6 returned the requested code in register 6 while register 2 bit 7 was set, in 64/64 trials each. They differed when we cleared bit 7.

| Board | Register 6 before any write | Immediately after clearing bit 7 | After restoring register 2 to 18 and waiting at least 10 ms |
|---|---|---|---|
| C3 | 04 × 63, 08 × 1 | 04 × 64 | 04 × 64 |
| S3 | 04 × 61, 08 × 3 | 04 × 63, 08 × 1 | 04 × 63, 08 × 1 |
| C6 | 0C × 64 | Last forced code × 64 | Last forced code × 64 |

The C6 kept the last forced code even when the restored control byte was identical across trials. In 60 of 64 trials the code differed from the starting value. A simulator needs separate state for the control byte and the observed code on C6. A single rule that keeps the code on every chip would fail on C3 and S3.

### Register 12 during forcing

[E243](https://github.com/simantic-dev/esp-open-radio/blob/465e3e490eeeec8af639c091b5e06678eab24ae6/docs/measured-behaviour.md?plain=1#L9599-L9604) reported `05` while forcing on C6. With only the PLL power bit set within the tested mask, `05` appeared in 24 of 64 trials. The status also depended on the requested code. Each code had four trials across two ROM connections.

| Forced code | C6 register 12 |
|---|---|
| 0–5 | 05 in 24/24 |
| 6–9 | 01 in 16/16 |
| A | 01 twice in forward order, 00 twice in reverse order |
| B–F | 00 in 20/20 |

Each C6 status byte stayed unchanged through release, restoration and the delayed read. Order and connection changed together. The split at A cannot establish an order effect. No status value here establishes RF lock.

### C6 control using the earlier power mask

A separate 32-trial run (`latch-full`) cleared and set bits 31 through 27 together, as in E243. Register 6 kept the code in 32/32 trials. Register 12 read 05 eleven times, 01 eleven times and 00 ten times while forced. At input 15 the status changed from 01 to 05 on release. Both trials at code 8 read 01, where the [earlier sweep](reference/e243-c6-synth.txt) recorded 05. The earlier board and write sequence differed. Matching the power mask alone did not reproduce that result.

### Reproduction

Use [analog_alias.py](../tools/trace/analog_alias.py) with esptool 4.12.0 on an idle development board. The tool resets the chip, checks the family, saves the bus and power controls, then restores the controls and requests a hard reset on exit. Use the UART bridge on C6 for this setup.

```sh
python3 tools/trace/analog_alias.py PORT ESP32-C6
python3 tools/trace/analog_alias.py PORT ESP32-C6 reverse
python3 tools/trace/analog_alias.py PORT ESP32-C6 cycle
python3 tools/trace/analog_alias.py PORT ESP32-C6 latch
python3 tools/trace/analog_alias.py PORT ESP32-C6 latch-reverse
python3 tools/trace/analog_alias.py PORT ESP32-C6 latch-full
```

For C5, substitute `ESP32-C5` in the first three commands. The probe rejects latch modes on C5. It uses I2C1 select 4 and `PMU_RF_PWC` at `0x600B0158` with mask `FB800000`. Bit 26 stayed set throughout. The off and on words were `04000000` and `84000000`, respectively.

C3 and S3 use `0x60008034` with mask `D8000000`. Except for the separate control, C6 uses `0x600B0154` with mask `F0000000`, leaving peripheral power and reset untouched. The tool clears the mask for the off control and sets only bit 31 within it for the on control. It waits at least 2 ms per change. C3 and S3 use selects 9 and 11 for blocks 63 and 62. C6 uses selects 4 and 5 on I2C1.

In each latch trial we power-cycled, checked the block 63 pair, and sampled block 62 registers 2, 6 and 12 in sequence. We wrote register 2 with the input, the input OR 80, the input again, then 18. Each write had a separate three-byte sample. The final sample followed another 10 ms host delay. Inputs ran from 10 to 1F then 00 to 0F, then in reverse order on the next connection. These serial reads cannot resolve transition timing.
