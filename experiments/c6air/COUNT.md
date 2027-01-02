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
done
```

## Reading the output

Each group has 48 windows.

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
