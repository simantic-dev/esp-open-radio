# Testing Nordic RADIO predictions on the ESP32-C6

Nordic's [nRF52840 RADIO manual](https://docs.nordicsemi.com/r/bundle/ps_nrf52840/page/radio.html)
suggests tests for the C6 packet engine. The two peripherals line up at
fourteen consecutive word offsets from +0x508 through +0x53C, including
the PHY mode numbers 3–6 and five field positions in +0x518. Compare
[C6 tables 4-8 through 4-14](../../docs/chips/esp32c6.md#45-register-and-field-definitions).
Use this correspondence to choose experiments. It does not establish
who designed either chip or that writes transfer between them.

| Relative offset | nRF52840 RADIO | C6 BTMAC evidence |
|---|---|---|
| +0x100…+0x110 | READY through DISABLED | Same event sequence in [Table 4-2](../../docs/chips/esp32c6.md#41-commands-and-events) |
| +0x13C | End of energy detection | Illegal command on C6 (Table 4-2) |
| +0x200 | Automatic transitions | Bits 0, 1 and 4 have corresponding effects. Bits 2 and 3 remain inferred on C6 ([Table 4-5](../../docs/chips/esp32c6.md#42-packet-timeline-and-the-chain-register)) |
| +0x504 | Buffer pointer | C6 splits the RX pointer across +0x844 and +0x834 ([packet layout](../../docs/chips/esp32c6.md#43-packet-buffers-and-the-access-address)) |
| +0x508 | Default origin 2400 MHz | Normal C6 BLE requests use 2402 MHz as the origin (Table 4-8) |
| +0x510 | BLE modes 3, 4, 5, 6 | C6 measured 1M, 2M, coded S=8 and S=2 respectively (Table 4-14) |
| +0x518 | Payload limits, address length, bit order and whitening | Same field positions. Some C6 meanings come from timing (Table 4-11) |

## Three predictions

All offsets are relative to C6 BTMAC at `0x600A1000`. The
[earlier C6 measurements](../../docs/reference/e262-c6-bt-mac-table.txt)
gave the same writable masks as the
[C5](../../docs/reference/e213-c5-bt-mac-table.txt) for all three
controls. The [S31](../../docs/reference/e234-s31-bt-mac-table.txt)
differs. These are readback comparisons only.

| BTMAC offset | C6 mask | C5 mask | S31 mask |
|---|---|---|---|
| +0x508 | 0x17F | 0x17F | 0x37F |
| +0x200 | 0xFF | 0xFF | 0x01 |
| +0x560 | 0xFFF | 0xFFF | 0xFFF |

1. **Channel map.** Nordic's +0x508 bit 8 lowers the frequency by
   40 MHz. On C6 the normal input for advertising channel 38 is 24.
   If the same shift applies, setting bit 8 with input 64 should recover
   reception on 38. Compare 24 and 64 with bit 8 clear and set. Keep
   whitening at 0x66. Check the BTBB input, adjusted code, analog word
   and verified packets independently.
2. **Bit counter.** Nordic's +0x200 bit 6 starts counting on the address
   event. If this works on C6, +0x128 should assert for an 8-bit
   threshold at +0x560 on verified packets. With a threshold of 4095
   the packet ends first. Compare with bit 6 clear. Keep bit 4 set as
   an independent signal-level check at +0x11C.
3. **CRC error.** Flip bit 0 of the local CRC seed at +0x53C. Check
   +0x134 against the C6's receive status at +0x860 and independently
   recompute the CRC with the original seed. Complement the access
   address in a separate group to distinguish a missed packet from
   a CRC failure.

The [probe](main/count.h) only starts RX. It clears events before each
window, checks the settings, waits for READY and END with timeouts, then
disables RX before sampling the events. It exports aggregate counts only.
The two boots reverse the order within each sweep.

## C6 results (E292)

One ESP32-C6 rev 0.2, 40 MHz crystal, ESP-IDF v5.4.4, BLE 1M.
Each probe ran twice from RAM over UART0, reversing sweep order on
the second boot. The full 8 MiB flash digest matched before and after
each pair. Earlier execution of the application in flash is possible.
The [firmware](main/main.c) calls `esp_phy_enable(PHY_MODEM_BT)` for
startup. Open Radio then programs the packet engine directly. The
receiver used ambient advertisements with channel 38 whitening. No
second board or transmitter was required. Counts include repeats.

### CRC error and channel selection

In the [count log](results/pair/count.txt), 663 of 1,056 windows had
ADDRESS. Exactly one CRC event appeared in each of those windows.
Software verified all 430 hardware passes. The other 233 asserted
+0x134 bit 0. In every window this bit agreed with +0x860 equal to
0x10. With the seed changed to 0x555554, all 85 address matches failed
in hardware, but 64 passed in software with the original seed. The
complemented access address gave zero matches in 96 windows.

The first five groups per boot isolate +0x508 bit 8. The ordinary
request brackets the other three groups.

| Request | BTBB input | Adjusted code | Fraction | Windows | ADDRESS | Verified |
|---|---|---|---|---|---|---|
| 0x018 | 24 | 28 | 0x7777 | 192 | 166 | 114 |
| 0x118 | 24 | 28 | 0x7777 | 96 | 84 | 59 |
| 0x040 | 64 | 68 | 0x2222 | 96 | 1 | 0 |
| 0x140 | 64 | 68 | 0x2222 | 96 | 0 | 0 |

Bit 8 read back but left all three readings unchanged for each input.
The predicted 40 MHz shift failed this test. Its function remains open.

### Packet progress at +0x128

With +0x200 set to 0x51 and +0x560 set to 8, all 246 address matches
raised +0x128 bit 0, including the 85 wrong-seed matches. At 4095
none of 85 did. The event can precede CRC failure.

The [timing log](results/pair/edges.txt) covers 753 verified packets in
1,280 windows. The probe polled +0x104 (ADDRESS) and then +0x128 on
a 160 MHz CPU. No verified packet had +0x128 set at the first check.
The following sweep used +0x200 = 0x41. Medians include polling latency.

| +0x560 | Matches / verified | Median cycles, forward / reverse |
|---|---|---|
| 8 | 40 / 40 | 1431 / 1431 |
| 16 | 29 / 29 | 2691 / 2691 |
| 32 | 35 / 35 | 5267 / 5267 |
| 48 | 32 / 32 | 7815 / 7815 |
| 64 | 35 / 35 | 10391 / 10391 |
| 128 | 34 / 35 | 20639 / 20621 |
| 256 | 19 / 34 | 41107 / 41107 |
| 4095 | 0 / 29 | — |

Moving the threshold from 8 to 64 moved the median by 8,960 cycles
(56 µs) in both orders. This fits one count per bit on BLE 1M.
Other PHY rates and the reason for individual misses remain untested.

At threshold 32, +0x200 = 0x01 gave 0/36 matches on fresh boots and
42/42 immediately after the sweep. A single idle write of 1 to +0x020
suppressed matches (0/39), then 1 to +0x01C restored them (43/43).

Next, delay a command relative to ADDRESS. For enable, write +0x020
before each window with chain 0x01. For suppress, use chain 0x41.

| Delay | Enable (+0x01C) | Suppress (+0x020) |
|---|---|---|
| 0 µs | 44 / 44 | 0 / 40 |
| 16 µs | 48 / 48 | 0 / 43 |
| 48 µs | 0 / 44 | 45 / 45 |

Enabling at 0 and 16 µs gave nearly identical medians (32.8 µs from
ADDRESS). Late enable missed the comparison. Late suppression left
the event latched. Polling resumed after the write, so the 48 µs
suppress rows only bound when the event occurred. These controls
support enabling a comparison against progress from ADDRESS. They do
not establish the internal counter implementation.

## Independent check with an nRF Sniffer

On 2 January 2027 UTC an nRF Sniffer for Bluetooth LE supplied the
advertising frames and its CRC flag over USB. This checks the host
CRC routine in [bench.py](bench.py) against a second implementation.
It does not exercise the C6 or identify the designer of either radio.

From the repository root, with Python and pyserial installed, use a
dedicated sniffer running Nordic sniffer firmware.

```sh
python3 experiments/c6air/nrf_check.py "$SNIFFER"
```

The [checker](nrf_check.py) requests passive scanning and waits for
a ping reply before counting for six seconds. Reports from a previous
scan were still arriving after an idle request in the pilot, so the
checker discards the backlog through the reply. It requests idle on
exit. The firmware can still emit reports. No address, payload or raw
capture is written to disk.

The check accepts complete legacy advertising frames of types 0, 1, 2
and 6 on channels 37–39, with payload length 6–37 and the advertising
access address. It skips the sniffer pad byte and reverses the bit
order of each received CRC octet to compare against the C6 convention.

| Run | Channel | Frames | Both accepted | Both rejected | Disagreements |
|---|---|---|---|---|---|
| 1 | 37 | 329 | 318 | 11 | 0 |
| 1 | 38 | 371 | 359 | 12 | 0 |
| 1 | 39 | 372 | 363 | 9 | 0 |
| 2 | 37 | 322 | 317 | 5 | 0 |
| 2 | 38 | 370 | 366 | 4 | 0 |
| 2 | 39 | 367 | 358 | 9 | 0 |

In both runs combined the sniffer and software accepted 2,081 frames
and rejected 50. For each accepted frame the checker repeated the
calculation twice, first changing the seed to 0x555554, then changing
only bit 0 of the last payload byte with the normal seed. Neither negative
control passed. The changes were made to local copies only. Repeated
advertisements can contribute more than once. These counts give no
estimate of receiver sensitivity.

## Reproduction

Build the [gate_ref image](OFFSET.md#method-and-replay) with ESP-IDF
v5.4.4. On a dedicated ESP32-C6 with UART0 and a known chip address,
run from the repository root.

```sh
for order in forward reverse; do
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --reference --count
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --reference --edges
done
```

## Reading the output

The count log predates the addition of `--edges`, so the two image
hashes differ. The flash check in both logs came from a separate
before/after digest of the board. Run `python3 experiments/c6air/test_pair.py`
to check the recorded groups offline.

Each EDGE group has 32 windows. Fields are chain (hex), threshold, idle
and active command offsets (hex, zero skips), delay in µs, verified
packets, matches after DISABLED, matches already high at first poll,
new matches observed during polling, median cycles (upper middle,
zero if none) and cycles per µs. Verification requires ADDRESS, CRC
good, zero receive status and the software CRC check.

Each count group has 48 windows.

- TUNE gives +0x508 in hex, the first BTBB input and channel code,
  the first block 0x63 pair in hex and the number of windows with all
  three readings unchanged and channel DONE set at READY.
- FLAGS gives the bitwise OR of +0x128 and +0x134 in hex, the number of
  windows with +0x860 equal to 0x10 and the number where that condition
  differed from a nonzero +0x134.
- COUNT starts with the chain word in hex, threshold, seed flip and
  complemented-address flag. The next four counts are ADDRESS, CRC good,
  nonzero +0x134 and both CRC events together. Then come nonzero +0x128,
  its intersection with software-valid packets, and windows with any of
  the three test events but no ADDRESS. The last four counts are software
  CRC matches, their intersections with CRC good and nonzero +0x134,
  and the signal-level event.

The software check requires ADDRESS, status 0 or 0x10, a legacy PDU type
0–6, length 6–37 and a CRC-24 over the header and payload equal to
+0x40C using seed 0x555555. The wrong-seed group deliberately allows
software and hardware to disagree. A zero sampled after DISABLED cannot
exclude a transient event earlier in the window.
