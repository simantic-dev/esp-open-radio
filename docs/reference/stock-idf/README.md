# Stock Espressif reference images

Unmodified ESP-IDF examples on Espressif's own controller, ESP32-C3, built with `tools/reference_images.sh`
(ESP-IDF `v5.4.4`, see `IDF_VERSION`). The resolved `sdkconfig` of each build is in this directory. The ELFs are not in
the repo (they link the Espressif controller blob); rebuild them with the script. The only config change from the
example defaults is the HCI image's UART: 115200 8N1, no flow control, the speed the test bed's HCI host uses.

They are the oracle for `tools/ll_brute.py`, `tools/fault_matrix.py` and `tools/conformance.py`: a case counts only if
the reference passes it, or the reference's failure is listed below as a reference deviation with the spec text.

Results on simulator main (2026-11-30, a model run, not silicon):

| image | example | covers | result on its own rows |
|---|---|---|---|
| `bleprph` | nimble/bleprph | legacy advertising peripheral, pairing + encryption, DLE / PHY / ping answered by the controller | conformance 23 pass, 2 FAIL (known: ADV-5, CON-1); ll_brute --quick 289 pass, 3 FAIL (deviations below), 4 not-reached of 296 runnable |
| `phy_prph` | nimble/ble_phy/phy_prph | peripheral advertising for 1M / 2M / Coded | conformance 21 pass, 2 FAIL (same two); ll_brute phy-req 10/10, dle 24/24 |
| `multi_adv` | nimble/ble_multi_adv | four extended advertising sets | conformance ADV-1 pass, ADV-2/ADV-3 FAIL (rows written for one legacy set: several interleaved sets break the "one event" grouping; not judged as a deviation), the rest not-reached |
| `periodic_adv` | nimble/ble_periodic_adv | extended + periodic advertising | nothing judged: every advertising row is legacy-only, and ADV_EXT_IND/AUX/periodic rows need hook `raw-adv` on the receive side (simulator issue 5497) |
| `blecent` | nimble/blecent | scanner + initiator (DUT as central) | not reached: blecent only connects to an advertiser carrying its service UUID, and the peer's advertising data cannot be set (simulator issue 5497) |
| `hci_uart` | hci/controller_hci_uart_esp32c3_and_esp32s3 | controller only, H4 over UART1 | no HCI answer on the simulated UART (simulator issue 5384, still open on main); HCI rows stay `skip (no HCI)` |

## Reference deviations (stock fails, spec says otherwise)

| case | spec | what stock does |
|---|---|---|
| `LL/prto/0c` | 5.2, 5.1.5 | its LL_VERSION_IND left unanswered: link still up after 40 s, no 0x22 |
| `LL/prto/05` | 5.2, 5.1.3.1 | its LL_START_ENC_REQ left unanswered: no 0x22 after 40 s |
| `LL/prto/17` | 5.2, 5.1.10 | after its LL_PHY_RSP no LL_PHY_UPDATE_IND comes: no 0x22 after 40 s |
| CON-1, ADV-5 (conformance) | 4.5.5, 4.4.2 | first connection event unanswered; advertises once after the CONNECT_IND (known) |
| `INST/*/instant-past` (fault_matrix) | 5.5.1 | a past instant does not end the link with 0x28 (known) |

`LL/prto/08`, `0f`, `10`, `14` are not-reached on stock: bleprph never starts those procedures itself.

## ESP32-C5 (`esp32c5/`)

Built with `tools/reference_images.sh OUT c5` from ESP-IDF `v6.1.1` (`esp32c5/IDF_VERSION`; v5.4.x builds C5 only as a
preview target). Resolved `sdkconfig`s are in `esp32c5/`. Each build keeps `bootloader/bootloader.bin` and
`partition_table/partition-table.bin` next to the app ELF: the simulator now lays out flash from them and refuses an app ELF
without them. The ELFs (Espressif blob) stay out of the repo. The only config change from the example defaults is the
HCI image's `CONFIG_BT_LE_HCI_UART_FLOWCTRL=n` (115200, TX 8 / RX 9 are the example's own defaults).

| image | example | covers |
|---|---|---|
| `bleprph` | nimble/bleprph | legacy + extended advertising peripheral, pairing, DLE / PHY |
| `phy_prph` | nimble/ble_phy/phy_prph | peripheral on 1M / 2M / Coded |
| `multi_adv` | nimble/ble_multi_adv | extended advertising sets |
| `periodic_adv` | nimble/ble_periodic_adv | extended + periodic advertising |
| `periodic_sync` | nimble/ble_periodic_sync | DUT synchronises to a periodic train |
| `blecent` | nimble/blecent | scanner + initiator |
| `power_save` | nimble/power_save | light sleep between events (C5 sleep-clock path) |
| `hci_uart` | nimble/hci | controller only, H4 over UART1 (C5 has no `controller_hci_uart_*` example: HCI UART is a controller option) |

Results on simulator main `ece5430c` (2026-12-01): **nothing reaches the air**. A C5 machine on a BLE medium is refused
("the ESP32-C5 platform has no radio yet") and the app does not boot (no C5 ROM in the simulator): simulator issue 5595
(boot + radio) and simulator issue 169 (BLE MAC). Every conformance_c5 row is `not-reached` / `skip (no HCI)` /
`skip (peer)`; logs in `esp32-open-ble-captures/2026-12-01/c5-tests/`.

## ESP32-C6 (`esp32c6/`)

Built with `tools/reference_images.sh OUT c6` from ESP-IDF `v6.1.1` (`esp32c6/IDF_VERSION`): the same eight examples
and the same single config change as the C5 (`CONFIG_BT_LE_HCI_UART_FLOWCTRL=n`). Resolved `sdkconfig`s are in
`esp32c6/`; the ELFs stay out of the repo.

Results on sim 0.11.1 build `31abed53` (2026-12-03): **no row could be judged**, a property of that binary, not of the
C6 model. The scenario with the scripted peer is refused ("a Wireless.ScriptedBlePeer overlay part is only attached on
the ESP32-S3 native path, not on this chip"; the C6 scripted central is in simulator issue 5997), and an app ELF
started alone begins with `sp = 0`. The tools report such runs as `skip (model)`; the table is in
`docs/chips/esp32c6-ble-controller-requirements.md`.
