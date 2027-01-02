# Maintained firmware

This directory contains the Wi-Fi firmware and tools for testing the radio and Bluetooth LE controller.

| Folder | What it is |
|---|---|
| [`openwifi`](openwifi/README.md) | Experimental C6 Wi-Fi station and access point, with separate board and simulator results. |
| `selftest` | The open controller, running: one binary that exercises every layer and prints pass or fail. |
| `poke` | A register poke server for measuring a chip, driven from the host by `tools/fw_poke.py`. |
| `probe` | A baseline app that boots, prints and enables no Bluetooth: the known-good image to flash back to. |

## C6 capture with the poke server

Use ESP-IDF v5.4.4 and esptool 4.14 with a dedicated C6 on native USB Serial/JTAG.
From the repository root, set `PORT` to that board and run

```sh
(
  cd fw/poke
  out="$PWD/../../build/e273-c6rx"
  idf.py -B "$out" -D SDKCONFIG="$out.config" -D IDF_TARGET=esp32c6 \
    -D POKE_C6_CAPTURE=1 -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.c6capture" build
)
python3 tools/trace/c6_capture.py "$PORT" poke
```

The tool resets the board, loads the image into RAM, checks the command before and during
Espressif's channel 6 receive test, prints statistics and resets back to flash. No flash step.
The opt-in image excludes the NVS command `p` and reserves 128 KiB for the dump engine.
Leave `POKE_AUTO` unset. Use the console one command at a time without queued register writes.

For the E278 receive divider measurement, use the C6 UART0 bridge and the same IDF.
Set `PORT` to the bridge and `BASE_MAC` to the expected C6 base MAC. Use a fresh build
directory and config. Check that `_heap_start` is below `0x40840000` before loading.

```sh
(
  cd fw/poke
  out="$PWD/../../build/e278-c6uart"
  idf.py -B "$out" -D SDKCONFIG="$out-uart.config" -D IDF_TARGET=esp32c6 \
    -D POKE_C6_CAPTURE=1 \
    -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.c6capture;sdkconfig.c6uart" build
  grep '_heap_start =' "$out/poke.map"
)
python3 tools/trace/c6_divider.py "$PORT" --expected-mac "$BASE_MAC" 7
python3 tools/trace/c6_divider.py "$PORT" --expected-mac "$BASE_MAC" words
```

A channel number (1 to 13) runs a clear, set and restore cycle. `words` also steps
the fractional synthesiser word during channel 7 RX. Each invocation uses RAM,
prints spectral summaries, restores the analog settings and resets back to flash.

For an interactive RAM session the order is `m`, `x i`, `x r 6 0`, wait half a second,
`g 3ffc 0`, then `x s` when finished. The hex arguments are count (1 through 3ffc),
divider (0 through 3) and optional frequency step in turns scaled by 2^32. See
[main.c](poke/main/main.c) for the S3-compatible output. The C6 uses the same arithmetic
on candidate sample fields. Gain, flag meanings and frequency direction remain unverified.
For pre-trigger history use the separate [E272-C6 experiment](../experiments/c6dump/main/main.c).
