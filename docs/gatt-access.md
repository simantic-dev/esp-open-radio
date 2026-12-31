# Can a peer read the value before encryption?

The normal [NimBLE peripheral](../examples/nimble-peripheral/main/main.c) publishes
a 30-byte greeting on characteristic `6f70656e-626c-6500-0000-000000000002`.
The test build adds one permission, `BLE_GATT_CHR_F_READ_ENC`, to that same
characteristic. The [reader](../tools/sim_central_exerciser/main/main.c) gets
the handle by UUID. It reads once before starting security and once afterwards,
then disconnects. It does this three times without rebooting.

| Peripheral | Before encryption | After encryption | Pyrite, C3 | Board logs linked here |
| --- | --- | --- | --- | --- |
| Public control | Exact greeting | Exact greeting | 3/3 | None attached |
| Protected | ATT security error, zero bytes | Exact greeting | 3/3 | None attached |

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

## What the Zephyr peer adds

The [AutoPTS case][case] uses a separate NimBLE test service on Open Radio
[`6684844`](https://github.com/simantic-dev/esp-open-radio/commit/66848448e180e49c69fd43c58aaafb0e7d72084d).
It gives us a second client implementation and a way to tell bond reuse
from another pairing. The Zephyr nRF52840 tester reads a fresh synthetic
name through three handles on the simulated ESP32-C3.

| Coverage | Zephyr client observation | Responsible layer |
| --- | --- | --- |
| EN-02, SE-03 | Public name readable. Protected reads return zero bytes before encryption, including on reconnect. The encryption-only handle returns the exact name at level 2. | Application permissions, NimBLE enforcement, controller encryption |
| SE-03 | The authenticated handle still returns ATT 0x05 after Just Works. | NimBLE checks the authentication requirement |
| Bond reuse | Client writes the subscription once and reads it back after reconnect. ESP reports the known peer and a restored subscription. | Zephyr client and NimBLE bond store in RAM |

All three local two-link runs passed. The [filtered trace][trace] includes
the ELF hashes for one run. The C3-to-C3 test above checks the peripheral's
HCI event directly. The AutoPTS case checks the two hosts' security events
and the Zephyr client's encryption event. Keep the first in simulator CI
and use the second when investigating access policy and bond reuse.
No board trace for the AutoPTS pair is attached.

## Remaining security coverage

| BSAM area | What this leaves open |
| --- | --- |
| DI-06 | The test uses fixed identities. Address rotation and resolution need a privacy-enabled peer. |
| PA-04/05 | Just Works cannot demonstrate successful authenticated pairing or the application's full pairing policy. |
| PA-08/10 | The same peer reconnects without a reboot. Bond deletion, persistence and access by a different peer remain untested. |
| EN-03 | The client reports a 16-byte key. Minimum key size enforcement is untested. |
| AU-03 | Orderly disconnects give no evidence about recovery under load or link loss. |

Notification delivery, protected application writes, TrouBLE and S3 are
outside these runs. See [#164](https://github.com/simantic-dev/esp-open-radio/issues/164)
and [#274](https://github.com/simantic-dev/esp-open-radio/issues/274).
These regression tests produce no BSAM Checker or Bluetooth SIG PTS verdict.

[case]: https://github.com/simantic-dev/auto-pts/blob/3d06854bb3d87d67424c09db312725c0ef522947/tools/pyrite/README.md#gatt-permissions-and-bond-reuse
[trace]: https://github.com/simantic-dev/auto-pts/blob/3d06854bb3d87d67424c09db312725c0ef522947/tools/pyrite/security-trace.txt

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
