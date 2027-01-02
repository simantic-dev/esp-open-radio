# Programming the C6 synthesizer fraction from command memory

The ESP32-C6 can apply both bytes of a frequency word with a single
modem I²C burst request. Open Radio filled the command memory, selected
the pair and verified both bytes at BLE RX READY without PHY startup.
Only the separately initialized receiver decoded advertisements.

One C6 rev 0.2, 40 MHz crystal, ESP-IDF v5.4.4 and esptool 4.12.0,
2 January 2027 UTC. These RAM boots used UART loader resets. The flash
application may have run previously. Both builds use IDF startup, modem
clocks and ROM delays. The independent image has no allocated libphy
members in its link map. The assisted image calls
`esp_phy_enable(PHY_MODEM_BT)` once. Open Radio operates the packet
engine. TXRF power bit 28 stayed clear at the checks during RX.

## Command memory

We used the range format in Espressif’s published
[phy_common.c](https://github.com/espressif/esp-idf/blob/v5.4.4/components/esp_phy/src/phy_common.c#L328-L349)
and the clock, power and status definitions in
[MODEM_LPCON](https://github.com/espressif/esp-idf/blob/v5.4.4/components/soc/esp32c6/include/modem/modem_lpcon_reg.h)
and [I2C_ANA_MST](https://github.com/espressif/esp-idf/blob/v5.4.4/components/soc/esp32c6/register/soc/i2c_ana_mst_reg.h).
The [probe](main/burst.h) supplies its own commands using the byte
layout from our direct block 0x63 tests. It saves and restores the 64
words on the device.

With channel reset asserted, the probe wrote 64 different markers
starting at 0x600AFC00. They repeated at +0x100, +0x200 and +0x300
in all four boots. This gives 1,024 matching reads. We tested the
other three ranges by reading them.

The high byte goes to offset 4 and the low byte to 5. For example,
to program 7777, load 00770463 and 00770563 into consecutive slots.
A master 1 request for slots 0 and 1 is 80400000 at 0x600AF810.
We held it for 100 µs, cleared the request, waited 20 µs and read back
both bytes. These delays are test conditions. Status bit 0 was already
high before each request and cannot by itself prove a new transfer.

For pairs starting at 0, 7, 31 and 62 we compared four operations.

1. Request both slots through master 0. The word stayed unchanged.
2. Request the first slot through master 1. Only the high byte was selected.
3. Request the second slot through master 1. Only the low byte was selected.
4. Reload both slots for 7777 and request the pair through master 1.

All endpoints matched, including the pair spanning slots 31 and 32.
Some single-byte writes repeated the value already present. The second
boot of each build reversed the order of the four pairs.

## Packet test

The channel controller ran with 42800000. Requests 0, 24 and 78
produced codes 4, 28 and 82. We loaded the [E289](PATH.md) predictions
1111, 7777 and 5DDD into slot pairs 0–1, 2–3 and 4–5. We issued one
burst before each group of 40 passive receive windows. Each stage
covered channels 37, 38 and 39 on two boots, reversing channel order
and exchanging stages 1 and 3 on the second boot.

Stages 0 and 5 left D8 at entry and wrote 0888 before every group.
The initialized receiver replaced that marker at READY. Without PHY
startup it remained at 0888. In stages 1–4 we cleared only the E289
fields of D8 containing 7 or 8. D8 already read zero without startup.
We left all other channel operations in place. Stage 2 selected the
next channel’s fraction cyclically without changing the baseband
request or whitening. Stage 4 complemented the access address.

| Stage | Initialized receiver | Address events | Verified on 37 / 38 / 39 |
|---|---|---:|---|
| 0 | Automatic selection | 165 | 27 / 36 / 29 |
| 1 | Requested pair | 169 | 30 / 38 / 33 |
| 2 | Rotated pairs | 0 | 0 / 0 / 0 |
| 3 | Requested pair | 152 | 28 / 41 / 39 |
| 4 | Complemented address | 0 | 0 / 0 / 0 |
| 5 | Restore automatic selection | 148 | 30 / 43 / 31 |

With our pairs, stages 1 and 3 verified **209 advertisements in 480
windows**. An earlier run before the final build verified 219 in 480.
The table and logs cover the final build only.

Without PHY startup, all 480 windows in stages 1 and 3 matched the
predicted word at READY. All 1,440 windows across the six stages
reported zero address events. In both builds, the complemented address
retained the expected words, and the rotated pairs produced zero
matches to the requested fraction.

A match requires the [packet checks](OFFSET.md#method-and-replay)
including software CRC-24. Ambient packets can repeat. These counts
cannot establish sensitivity. The experiment demonstrates a separate
software-triggered transfer. The C6 still needs an independent startup
test that produces packets, and the automatic D8 update remains open.

## Reproduce and check

Build the [two gate images](OFFSET.md#method-and-replay). Use a dedicated
C6 on an idle UART. From the repository root run

```sh
for order in forward reverse; do
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --burst
done
for order in forward reverse; do
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --reference --burst
done
python3 experiments/c6air/test_pair.py
```

[Independent log](results/pair/burst.txt) · [Initialized log](results/pair/burst_ref.txt).
BANK counts matching markers. BURST gives request in hex, status bits
2–0 before and at 100 µs, and the fraction before and after the request
in hex. CODE and REF follow the [offset format](OFFSET.md#method-and-replay)
with the predicted fractions as the three references. The bench wrapper
compared the full 8 MiB flash digest before and after all four boots.
Both extracts carry that shared result.
