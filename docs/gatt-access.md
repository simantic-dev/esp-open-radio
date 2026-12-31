# Can a peer read the value before encryption?

The normal [NimBLE peripheral](../examples/nimble-peripheral/main/main.c) publishes
a 30-byte greeting on characteristic `6f70656e-626c-6500-0000-000000000002`.
The test build adds one permission, `BLE_GATT_CHR_F_READ_ENC`, to that same
characteristic. The [reader](../tools/sim_central_exerciser/main/main.c) gets
the handle by UUID. It reads once before starting security and once afterwards,
then disconnects. It does this three times without rebooting.

| Peripheral | Before encryption | After encryption | Pyrite, C3 | Boards |
| --- | --- | --- | --- | --- |
| Public control | Exact greeting | Exact greeting | 3/3 | Untested |
| Protected | ATT security error, zero bytes | Exact greeting | 3/3 | Untested |

Local run with ESP-IDF 5.4.4, sim 0.12.0 (92955a8f), seed 1. Both chips
are simulated ESP32-C3s. The peripheral runs NimBLE on Open Radio and the
reader runs NimBLE on Espressif's controller. The protected reads returned
NimBLE status 261 on the first connection and 271 on both reconnects.
These are ATT insufficient authentication (0x05) and insufficient encryption
(0x0f) with NimBLE's 0x100 offset. A timeout fails the test.

Both runs logged repeat pairing on the two reconnects. The check covers access
on a new link. Reusing a stored bond remains unverified here.

## What this covers

- [BSAM-EN-02](https://www.tarlogic.com/bsam/controls/force-use-encryption-bluetooth/).
  The peripheral controller reports HCI Encryption Change for the active
  handle. NimBLE reports the GAP status. The peer records its encryption
  state and compares the bytes it received.
- [BSAM-SE-03](https://www.tarlogic.com/bsam/controls/bluetooth-service-access-control/).
  The application declares the permission and NimBLE enforces it. The public
  control catches a reader that simply fails every unencrypted read.

This checks one read permission. Just Works pairing provides no MITM guarantee.
Writes, notifications, other services, key storage and on-air verification
remain outside this case. The [AutoPTS demo](https://github.com/simantic-dev/auto-pts/tree/501192a7e6bed52a546a0e00673ed7cea1c43ff3/tools/pyrite)
reads the public Device Name from a Zephyr peer. A cross-host comparison
would need that peer to read this UUID on both sides of encryption.
See [#164](https://github.com/simantic-dev/esp-open-radio/issues/164) and
[#274](https://github.com/simantic-dev/esp-open-radio/issues/274).
This is a project regression test. It produces no BSAM Checker or Bluetooth SIG PTS verdict.

## Reproduce

Activate ESP-IDF 5.4.4 and put the Pyrite `sim` executable on PATH.
From the repository root, use a fresh build directory.

```sh
GATT_ONLY=1 tools/sim_images.sh build/sim
python3 tools/gatt_access.py build/sim build/gatt
```

CI keeps each scenario and both UART streams in the ESP32-C3 simulator
artifact under `gatt/{public,protected}/`. The job log includes ELF hashes.
Use the commit and run link when reporting results.

## Compare with boards

Use two dedicated ESP32-C3 boards. Set the reader's `CONFIG_EX_PEER_ADDR`
to the peripheral's public Bluetooth address printed at boot. Rebuild the
reader with `EXTRA_CFLAGS=-DOPENBLE_PROTECTED_READ=1` and keep three cycles.
Use the same reader for both builds. Reset both boards between builds,
starting the peripheral first. Save raw UART text for each board separately,
without terminal timestamps or monitor prefixes.

```sh
python3 tools/gatt_access.py --uart public public-central.txt public-peripheral.txt
python3 tools/gatt_access.py --uart protected protected-central.txt protected-peripheral.txt
```

Record the commit, chip revisions, IDF version, firmware hashes, repeat
pairing count and both results. Share the summary without device identifiers
or key material. Keep board results separate from simulation.
