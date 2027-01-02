# ESP32-C5 passive BLE listener

This RAM experiment counts legacy advertising-channel PDUs without sending a
scan request. It uses the [C5 Bluetooth register sequence](../../docs/chips/esp32c5.md)
and reports aggregate counts. No addresses or payloads are printed.

## Reproduce

Use an idle C5 v1.0 with native USB Serial/JTAG. The loader resets the chip on
entry and exit. The installed app may run before and after the test. Use an
idle board whose existing firmware may safely run. The probe changes analog
power, clocks and radio registers. It does not write firmware to flash.

With ESP-IDF v6.1.1 active, build from this directory. Use esptool 4.12 for
the Python runner (a separate environment if needed). Replace PORT with the
native USB serial device.

```sh
idf.py -D IDF_TARGET=esp32c5 -D PHY_CONTROL=OFF -D REVERSE=OFF build
python ../../tools/trace/c5_listen.py PORT build/c5listen.bin
idf.py -D PHY_CONTROL=OFF -D REVERSE=ON build
python ../../tools/trace/c5_listen.py PORT build/c5listen.bin
idf.py -D PHY_CONTROL=ON -D REVERSE=OFF build
python ../../tools/trace/c5_listen.py PORT build/c5listen.bin
```

The first two builds omit the PHY startup call. The third explicitly calls
`esp_phy_enable(PHY_MODEM_BT)` once before listening. Each run starts from a
loader reset. Prior RF calibration or modem state can survive this reset.
A true power-on test requires independent control of power and boot mode.

## Read the counts

Each line covers 60 receive windows on one channel. `end` and `off` count the
corresponding hardware events. `address` counts access-address matches and
`hw` counts completed windows with the CRC-good event. `verified` also requires
an address event, a legacy PDU type 0–6, a length of 6–37 bytes and a software
CRC-24 over the header and payload matching BTMAC +0x40C. The access address
is 0x8E89BED6, complemented for the negative controls. Counts can include
repeated advertisements. The number sent is unknown.

Before each `cycled` group the test clears PMU_RF_PWC bit 31 for 2 ms, restores
it and writes block 0x63 offset 19 on select 4. `gate` and `after` show that
byte and offset 0 of 0x68 on select 5 and 0x65 on select 12, before and after
the group. A starting value need not persist while listening.

## C5 v1.0 results

[Board log](../../docs/reference/c5-listen.txt) from one board with a
previously running PHY-assisted peripheral. The two builds without the
PHY call verified 188, 349 and 292 PDUs on channels 37, 38 and 39 respectively.
All 829 hardware CRC passes also passed the software check. The complemented
access address produced zero matches in 720 windows.

| Build | Initial | Start 10 | Start 11 | Start 12 | Start 13 | Wrong address |
|---|---:|---:|---:|---:|---:|---:|
| No PHY call, forward | 87 | 77 | 62 | 67 | 75 | 0 |
| No PHY call, reverse | 99 | 92 | 80 | 101 | 89 | 0 |
| PHY control, forward | 98 | 76 | 80 | 78 | 71 | 0 |

Each starting condition has 180 windows per build. Wrong-address counts
combine two groups of 180. Traffic was ambient and varied over time, so the
counts do not measure sensitivity or a delivery ratio. In all twelve cycled
groups, the final readback was `91` at 0x63 offset 19, `30` at 0x68 offset 0
and `00` at 0x65 offset 0. The test does not establish when that change
happened or which setting is necessary for reception.

The two no-call builds had no libphy.a object contributions between
"Linker script and memory map" and "Cross Reference Table" in the GNU link
maps. The PHY control did. This does not exclude retained hardware state.
