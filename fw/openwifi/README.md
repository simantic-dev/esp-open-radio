# openwifi: our own Wi-Fi station on the ESP32-C6

Joins an open or WPA2-PSK network, gets an address by DHCP and pings the gateway, without Espressif's Wi-Fi driver.
**Only the simulator has run the whole of it (E265, E266).** On a board, the receive and transmit writes alone are proven (E264).

| Part | Whose |
|---|---|
| `radio.c`: receive ring, transmit slot | ours, C6 only |
| `sta.c`, `wpa.c`: join, handshakes, data frames | ours, host-tested in `tests/host/test_sta.c` |
| cryptography, IP | `wpa_supplicant` and lwIP, both open source, from ESP-IDF |
| PHY, channel | **closed**: `libphy`, `libbtbb`, `librftest` through ESP-IDF's public RF-test calls |

## On two boards

1. C5: build `fw/wifipeer` with ESP-IDF v6.1.1 (`-DSDKCONFIG_DEFAULTS=sdkconfig.usbjtag` for its USB port), flash it, and send `A` for the open access point `openradio` on channel 6 (`W`: WPA2, password `openradio1`).
2. C6, ESP-IDF v5.4.4: `idf.py -DIDF_TARGET=esp32c6 build flash`; add `'-DOPENWIFI_PASSWORD="openradio1"'` for WPA2.
3. Expected on the C6 console: `STATE ... -> up`, `IP ...`, `PING ... ok 20 lost 0`. Null arm: the console command `j othername` must stay in `scan`.

## In the simulator

Add `-DOPENWIFI_SIM=1 -DOPENWIFI_CHANNEL=1`; the differences this covers are listed in E265. The simulator boots the C6 from a merged flash image
(`esptool merge_bin`), not from the app ELF.

`tools/openwifi_images.sh build/openwifi` builds the open and the WPA2 image that way, and `tools/conformance_wifi.py --chip esp32c6 build/openwifi`
judges them from the air capture against the 802.11 rows the stock driver is held to: 18 of 30 pass, none fail (`docs/test-coverage-wifi.md`).
