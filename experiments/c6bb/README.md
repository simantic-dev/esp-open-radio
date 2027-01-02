# ESP32-C6 digital baseband startup check

On one ESP32-C6 rev 0.2 we produced a repeating digital pattern from reset,
without calling a PHY library or a ROM function from the RAM program. The
pattern is useful for checking the clocks and automatic gain control (AGC)
interface before attempting live reception. **I and Q remained constant
within every bank.** A changing 32-bit capture alone would give a false
positive for [independent reception](https://github.com/simantic-dev/esp-open-radio/issues/298).

The [channel request experiment](CHANNEL.md) isolates a second digital
check. It measures the channel completion flag separately from dump
completion and variation of I/Q.

The [measurements](../../docs/reference/c6-bb-clock.txt) cover 13 separate
UART0 loader boots on 1 January 2027 UTC. Each boot uses a hardware reset
into the ROM loader. The program inherits its stack, UART and initial
clock state. The flash app can run between resets. Power-on with no prior
firmware execution is untested.

The [C6 oscillator window study](WINDOW.md) tests manual coarse
tuning without PHY startup and repeats the BLE check at the selected code.

## A clock needed for writes

With the clock state map at `0x600A980C` reading zero, set bit 1 in
`WIFI_BB_CFG` (`0x600A981C`). On the four configurations below, bits 28–30
of the normal dump word repeated every 64 words. The low 20 bits stayed
at `0xF07C1` (−63, −63 in the E273 packing). We then set bit 29 in
`0x600A7030`, called `FECOEX_AGC_DIS` in Espressif's
[public sleep-resume source](https://github.com/espressif/esp-idf/blob/v5.4.4/components/esp_hw_support/lowpower/port/esp32c6/sleep_modem_state.c).
Each row ran twice, once in each of two boot orders.

| Case | CLK_CONF1 | CLK_CONF1_FO | AGC bit 29 read back set | Pattern stopped |
|---|---|---|---:|---:|
| 60c0 | 60C0 | 60C0 | 0/2 | 0/2 |
| 164c0 | 64C0 | 60C0 | 0/2 | 0/2 |
| 264c0 | 60C0 | 64C0 | 2/2 | 2/2 |
| 64c0 | 64C0 | 64C0 | 2/2 | 2/2 |

The difference is Wi-Fi APB bit 10 at `0x600A9814` (enable) and
`0x600A9818` (force-on). In this state **force-on by itself was sufficient
for the AGC write**. All four successful disables reversed when the old
AGC value was written back. This result covers this register, map and reset
state only. For future experiments, check a write by readback and by
its effect on the pattern before attributing a failure to the receiver.

## Which clocks carry the pattern?

The [clock names](https://github.com/espressif/esp-idf/blob/v5.4.4/components/soc/esp32c6/include/modem/modem_syscon_reg.h)
are from ESP-IDF v5.4.4. With the same mask in both words, compare stage 1
of the five additional boots with case 60c0. Each additional case ran once.

| Mask | Change from 60C0 | 64-word pattern | Low 20 bits |
|---|---|---|---|
| 20C0 | Omit FE 160 MHz, bit 14 | Yes | 00000 |
| 40C0 | Omit FE 80 MHz, bit 13 | No | 00000 |
| 6040 | Omit WIFIBB 80X1, bit 7 | No | 00000 |
| 6080 | Omit WIFIBB 40X1, bit 6 | No | F07C1 |
| 62C0 | Add Wi-Fi MAC, bit 9 | Yes | F07C1 |

Mask 20C0 is sufficient for the pattern in this setup. The separate FE
160 MHz result gives a way to distinguish an active digital status path
from the fixed sample fields. The function of the three changing bits
remains unknown.

## Repeat on an idle UART0 bridge

Use the ESP-IDF v5.4.4 RISC-V tools, esptool 4.12.0 and pyelftools on
macOS. Set `PORT` and `BASE_MAC` to the known bridge and board identity.
Resetting interrupts the running application. Use a new log directory.

```sh
bash experiments/c6bb/build.sh
python3 experiments/c6bb/test.py
mkdir build/c6bb/logs
for mode in 264c0 164c0 60c0 64c0 64c0 60c0 164c0 264c0 20c0 40c0 6040 6080 62c0
do
    n=$((${n:-0} + 1))
    python3 experiments/c6bb/run.py "build/c6bb/probe-$mode.elf" \
        --port "$PORT" --expected-mac "$BASE_MAC" --log "build/c6bb/logs/$n.log" || break
done
python3 experiments/c6bb/run.py build/c6bb/logs/1.log
```

[Probe](probe.c) and [reader](run.py) adapted from the Open Radio Mini
C6 RX experiment. The probe switches to the PLL clock root, selects
the dump clock and routes the E272 bank at `0x40840000`. It leaves
`PMU_RF_PWC` unchanged at `0x08000000`. The four high power controls
read zero throughout. No TX commands or analog bus writes.

Stages 0–3 clear, set, clear and set the baseband bit from its reset value.
Stages 4–5 request AGC disable and restore. Stages 6–7 hold and release
Wi-Fi baseband reset. Stages 8–9 hold and release front-end reset. The
held front-end reset can produce a different upper-bit transition pattern.
Do not use that phase as a live-sample check.

Each stage has one omitted and one enabled trigger. All 130 omitted
triggers preserved the markers. All 130 triggered banks replaced all
8192 words, reached index 8192 and preserved the guard and bank ownership.
The reader compares the two signed 10-bit fields separately from the whole
word. Instrument success says only that the capture checks passed.
