# ESP32-C6 channel offset and BLE reception

**The C6 received packets with channel bit 23 clear when we added four
to the baseband request.** On a C6 rev 0.2 with a 40 MHz crystal, this
gave 110 verified advertisements in 240 windows after normal PHY startup.
Adding two or six gave none. Whitening stayed on the original channel.

The [C5 observation](https://github.com/simantic-dev/esp-open-radio/blob/6f333bbbbcd8f4bdea3a9295a7965525e5192907/experiments/c5listen/README.md#channel-control-bit-26)
led us to test nine bit positions above the request on C6. The C5
experimenters then suggested reading the next word at READY. Both ideas
transferred. Each chip still needs its own startup test.

## Reception after PHY startup

[Two RAM boots](results/pair/gate_ref.txt), 2 January 2027 UTC, ESP-IDF
v5.4.4, esptool 4.12.0. Open Radio runs the packet engine after
`esp_phy_enable(PHY_MODEM_BT)`. These are passive ambient observations.
Each stage uses 40 windows per channel in each order. Packet counts can
include repeats and give no measure of sensitivity.

| Stage | Channel control | Added to BTMAC | Address events | Verified on 37 / 38 / 39 |
|---|---|---:|---:|---|
| 0 | Reset, preserve entry | 0 | 170 | 44 / 34 / 41 |
| 1 | Clear only bit 23 | 0 | 0 | 0 / 0 / 0 |
| 2 | Restore entry | 0 | 177 | 37 / 32 / 44 |
| 3, 5 | 42000000 | 0 | 0 | 0 / 0 / 0 |
| 4, 6 | 42800000 | 0 | 355 | 69 / 76 / 78 |
| 7 | 42800000, wrong address | 0 | 0 | 0 / 0 / 0 |
| 8 | Restore entry | 0 | 172 | 37 / 34 / 34 |
| 9 | 42000000 | 2 | 0 | 0 / 0 / 0 |
| 10 | 42000000 | 4 | 171 | 33 / 34 / 43 |
| 11 | 42000000 | 6 | 0 | 0 / 0 / 0 |
| 12 | 42000000, wrong address | 4 | 0 | 0 / 0 / 0 |
| 13 | 42800000 | 0 | 167 | 35 / 38 / 32 |

Stage 10 gave 48 verified packets forward and 62 reverse. Both input
pairs produced the same channel code at READY.

| Control at 0x600A00C0 | BTMAC +0x508 and BTBB +0x06C[12:6] | 0x600A00C4[15:8] at READY |
|---|---|---|
| 42800000 | 0 / 24 / 78 | 4 / 28 / 82 |
| 42000000 | 4 / 28 / 82 | 4 / 28 / 82 |

The analog pair at block 0x63 offsets 4 and 5 matched its channel's
stage 0 word in all 240 stage 10 windows, including after reversing
channel order. The wrong-address controls also reproduced the fraction.
DONE was high at READY and END and low after disable throughout all 3,360
windows. These tests establish two working programming choices for this
receiver. They do not measure oscillator frequency or explain the unit
of the correction.

## Channel arithmetic without PHY startup

[The second image](results/pair/gate.txt) used the IDF RAM startup,
modem clocks and ROM delays, with no call to the PHY and no allocated
libphy code in the link map. It required PMU_RF_PWC to start at
`0x0C000000` and used `0xEC000000` with TXRF clear. These were two UART
loader resets on the same board. Earlier application execution is
possible. The C6 has yet to pass a power-on test with the flash app
excluded.

The two boots repeated stages 3–7 and 9–13. **Zero verified packets in
2,400 windows.** The baseband tracked the requested inputs, and DONE
again read high at READY and END and low after disable. The fraction
matched its first sample on every channel and equaled the pre-start
sample throughout. Changing the sum alone did not recover reception.

We then tested the channel word directly. BIT records the single set bit
below request, whether it held, DONE after the pulse and the resulting
code. On both boots, bits 0–3 read back clear, 4–6 held with code zero,
and 7–13 supplied code bits 0–6. A pilot assumed bit 0 would hold and
stopped on that failed guard. Only complete boots enter the counts.

Each STEP gives the unsigned nibble, manual input, BTMAC input, manual
code, READY code, BTBB mirror and two hexadecimal fraction samples
(after the pulse and at READY). Each step resets the channel, pulses bit
14, waits 500 µs, then resets again before starting RX without a pulse.
The second boot reverses the sweep. Input values cover 0, 1, 24, 78 and
127. We first hold the manual field at zero, then permute those inputs
so the two sources differ. Whitening stays at 37.

All 320 paired trials followed the same rule. After the manual pulse,
`0x600A00C4[14:8]` held `0x600A00C0[13:7]`. At READY it held the
BTMAC input plus the signed four-bit field at `0x600A00C0[24:21]`,
modulo 128. For example, input 127 and adjustment +4 gave code 3.
Input 0 and adjustment −8 gave 120. BTBB still showed the unadjusted
input. All 640 analog samples were DDDD. The arithmetic works before
the receiver can verify packets.

## Method and replay

Use a dedicated idle ESP32-C6 with UART0, a known base MAC and an active
ESP-IDF v5.4.4 environment. From the repository root, build each RAM
application separately. The helper checks the board identity, loads RAM
and resets the board afterward. Each invocation can let the installed
application run between tests. The bench also compared the full 8 MiB
flash digest before and after each pair of runs.

```sh
(cd experiments/c6air && idf.py -B "$PWD/../../build/gate" \
    -D SDKCONFIG="$PWD/../../build/gate.config" -D IDF_TARGET=esp32c6 \
    -D AIR_GATE=1 -D AIR_NO_PHY=1 build)
(cd experiments/c6air && idf.py -B "$PWD/../../build/gate_ref" \
    -D SDKCONFIG="$PWD/../../build/gate_ref.config" -D IDF_TARGET=esp32c6 \
    -D AIR_GATE=1 build)
for order in forward reverse; do
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate
done
for order in forward reverse; do
    python3 experiments/c6air/pair.py "$C6" "$MAC6" "$order" --gate --reference
done
```

[The probe](main/gate.h) holds bit 30 low for 10 µs, releases reset,
waits 500 µs and requires DONE low before each three-channel group.
The second run reverses channel order, stages 3–6 and stages 9–11.
[The observer](main/reference.h) checks the length and legacy PDU type,
address event, hardware CRC, clear timeout and an independent CRC-24
over the packet. Only aggregate packet counts leave the board.

Each CODE row gives the channel, stage, first low half of 0x600A00C4
at READY in hex and count matching that entire half. The low byte
varied in some entry groups. The two explicit words used for the
compensation test gave 40 identical samples per group. REF follows the
[idle comparison](PAIR.md#reproduce) format with the stage number
replacing the bit number. Run `python3 experiments/c6air/test_pair.py`
to check the saved measurements offline.
