# C6 receive path against an external tone

On one ESP32-C6 rev 0.2 running Espressif's RF test RX, an external tone
from a second board appears in the SRAM capture at receiver centre minus
tone, follows our own write of the frequency word, and disappears when
the synthesiser enable bit is cleared. **This needs PHY startup on the
C6.** It gives E278 and E284 the external reference they lacked. It says
nothing about the standalone receiver, lock time or packets.

Measured on 2 January 2027 UTC, 40 MHz crystal, UART loader reset,
ESP-IDF v5.4.4, esptool 4.12.0. The C6 runs the `fw/poke` capture build
on Wi-Fi channel 7 (2442 MHz). An ESP32-C3 rev 0.4 runs a RAM build of
`fw/poke` and sends ESP-IDF's public single tone, `x o CHAN 80`. Both
images enter through the ROM loader and no flash is written. Earlier
flash application execution is possible on both boards.

## Tone

One boot, three captures of 8192 words per phase, in this order.
[Log](results/tone.txt). Level is the strongest bin outside ±100 kHz, in
dB re one sample count.

| Phase | Strongest bin | Level, dB |
|---|---|---|
| Before any tone | −9.47, +0.47, +2.00 MHz | 15.5 to 25.1 |
| Tone on channel 6, 2437 MHz | +4.912, +4.922, +4.922 MHz | 42.2 to 43.9 |
| Tone on channel 8, 2447 MHz | −5.078 MHz, 3/3 | 41.6 to 42.3 |
| Tone on channel 6 again | +4.922 MHz, 3/3 | 41.8 to 42.0 |
| Our word B000, predicted −0.750 MHz | +4.170, +4.180, +4.180 MHz | 40.9 to 41.2 |
| Our word D000, predicted +6.750 MHz | +11.680 MHz, 3/3 | 28.7 to 37.7 |
| Word written back | +4.922 MHz, 3/3 | 41.2 to 41.4 |
| `PMU_RF_PWC` bit 29 cleared | +0.205 MHz, 3/3 | 36.7 |
| written back | +4.922 MHz, 3/3 | 41.4 to 41.7 |
| `0x62.0` bit 5 cleared | +7.22, +9.23, +8.25 MHz | 18.2 to 21.9 |
| written back | +4.922 MHz, 3/3 | 40.8 to 41.3 |
| Transmitter reset | +2.00, +2.00, +1.43 MHz | 5.9 to 24.1 |

* The offset is receiver centre minus tone, the sign E247 found on the
  S3. Both lines sit 78 to 88 kHz from nominal, the difference between
  two crystals.
* Writing `0x63.4` and `0x63.5` ourselves moved the line by −0.75 and
  +6.76 MHz. E247's F = 2400 + 60 × word / 65536 predicts −0.750 and
  +6.750. One bin is 9.8 kHz. `0x62.16` bit 3 stayed as PHY startup left
  it, clear.
* With the RX power bit clear the tone bin fell by about 25 dB in the
  kept banks and a line at +0.205 MHz dominated.
* The RF test stop call did not end the C3's tone in a pilot on
  1 January. Here the tone ends with the transmitter's reset, after which
  the C3 runs its flash application.
* Up to 323 of 8192 samples railed with the tone on.

A first attempt to see the C6 receive oscillator from an S3 capture,
with nothing transmitting, showed no line that followed the C6. It is
not included.

## Which known conditions the sample stream needs

With no tone, [remove.py](remove.py) clears one set of bits under the
same RF test RX, captures three times, writes the old value back and
captures three times. Five boots. "Flat" is zero variance over 8192
words. Logs: [1](results/remove-1.txt), [2](results/remove-2.txt),
[3](results/remove-3.txt), [4](results/remove-4.txt),
[5](results/remove-5.txt).

| Removed | While removed | After write-back |
|---|---|---|
| `MODEM_SYSCON_CLK_CONF1` bit 14, FE 160 MHz | flat 3/3 | live 3/3 |
| `CLK_CONF_POWER_ST` [15:12], FE gate map | flat 3/3 | live 3/3 |
| `MODEM_SYSCON` reset bit 8, WIFIBB, held | flat 3/3 | live 3/3 |
| `MODEM_SYSCON` reset bit 14, FE, held | flat 6/6 in two boots | **flat 6/6** |
| `CLK_CONF1` bits 13 and 16, WIFIBB clock enables, Wi-Fi gate map | live | live |
| `PMU_RF_PWC` bits 30, 28, 27 and 26 | live | live |
| `PMU_RF_PWC` bits 29 and 31, `0x62.0` bit 5 | live | live |

The same boots on 1 January gave the same flat and live outcomes. Sample
power moved by 20 dB between captures as found, and the power read with
bit 29 or bit 31 clear differed between the two days. Without a tone,
power cannot show whether the RF path or synthesiser is working. The
tone table above does.

## Reproduce

Build the C6 image as in [fw/README.md](../../fw/README.md), then the
transmitter:

```sh
(
  cd fw/poke
  out="$PWD/../../build/c6tone-c3"
  idf.py -B "$out" -D SDKCONFIG="$out.config" -D IDF_TARGET=esp32c3 \
    -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.usbjtag;sdkconfig.c6capture" build
)
python3 experiments/c6tone/tone.py --rx-port "$C6" --rx-mac "$MAC6" \
  --rx-image build/e278-c6uart/poke.bin --tx-port "$C3" --tx-mac "$MAC3" \
  --tx-chip ESP32-C3 --tx-image build/c6tone-c3/poke.bin --backoff 80 --out banks
python3 experiments/c6tone/remove.py "$C6" --expected-mac "$MAC6" --conditions rst_fe
```

Images: C6 `6e501a87ed096641c8abd6734a8ceb91746aaa5f735f1226ff108c44a4c2a664`,
C3 `3705a4c069824769e49dcdc03fd9cddfedc515b6ab9e9ad62922c24f67732b91`.
The tone is a deliberate 2.4 GHz transmission of about 40 s at the
call's backoff 80. Conditions that lose state (`rst_fe`, `pll_i2c`,
`synth_enable`, `txrf_i2c`) go last in a boot.
