# Silicon test plan, M6 (HCI + NimBLE host)

Nothing in M6 has been on air. The unit tests (`tests/host/run.sh`) and the simulator fixtures
(`openble-*`) are regression checks on our own code, not evidence about silicon. This plan is what
turns "code written" into measured. Run it on an ESP32-C3 devkit with the images from
`tools/silicon_kit.sh`.

## Kit and setup

- Images (merged, write at 0x0): `nimble-peripheral.bin` (steps 1-14), `peripheral.bin` (step 15, the
  pre-M6 built-in-ATT control), `scan.bin` (steps 11-12), `selftest.bin` (step 0). Flash commands:
  `FLASH.txt`. Checksums: `SHA256SUMS`. ELFs are alongside for addr2line.
- Serial: USB-Serial-JTAG at 115200; log every run to a file (`... | tee run-N.log`).
- Phone: nRF Connect (Android or iOS). Mac: nRF Connect for Desktop (or LightBlue) with a connection-
  parameter editor. Sniffer: nRF52840 DK with nRF Sniffer for Bluetooth LE, Wireshark; `tools/sniff.py`
  is enough for advertising-only checks.
- Device under test advertises as `OPENBLE-NIMBLE`; its address is on the first serial line.
- Fix numbers used below: **F1** controller task blocks instead of spinning 2.5 ms (host starvation);
  **F2** LL control replies queued apart from the ACL buffer, NumCompletedPackets after the peer's
  acknowledgement; **F3** supervision timeout from CONNECT_IND; **F4** LE_Rand / LE_Encrypt / PHY /
  Read_Remote_Version commands; **F5** scan drain every 250 us plus an overrun counter (counter in `scan.c`).
- A step passes only if the serial log shows no `Guru Meditation`, no `ASSERT`, no `abort`.

## Checklist

0. **Bring-up control (selftest.bin).** Expect `[L0]`..`[L5]` lines all `PASS`. Capture the serial log.
   Exercises: nothing new; proves the board, ROM and PHY behave as in the earlier bench runs. If it fails,
   stop: the rest is meaningless.
1. **Boots, no IRK error (nimble-peripheral.bin).** Expect `nimble synced` and `adv_start 0` within 2 s of
   reset, and **no** `Failed to generate local IRK`. Capture serial. Exercises F4 (LE_Rand, LE_Encrypt,
   supported-commands bitmap).
2. **Phone sees the device.** nRF Connect scan shows `OPENBLE-NIMBLE`, RSSI steady, advertising interval
   about 100 ms (count 30 adverts in 3 s on the sniffer). Capture: sniffer pcap, 30 s. Exercises the
   advertising path under F1 (the task now sleeps and wakes 400 us before each event; a late wake shows as a
   missing or late advertising event, so look at inter-advert gaps in the pcap: all within +-1 ms of
   the interval + advDelay).
3. **Connect at the phone's default interval.** Tap Connect. Expect `gap: connect status 0` and the phone
   stays connected for 30 s. Capture: serial, sniffer pcap from before the connect (CONNECT_IND visible).
   Exercises F1, F2, F3. Record connInterval, timeout and latency from CONNECT_IND in the notes.
4. **Interval 7.5 ms.** Ask for 7.5 ms from the central (Android: requestConnectionPriority HIGH; Mac desktop
   app: connection parameter update), or connect with it already set. The central's LL_CONNECTION_UPDATE_IND
   is applied at its instant since M7 (E109: an ESP32-S3 central moved a link from 50 ms to 30 ms and it held
   30 s); a 7.5 ms target is still untried. Expect the link stays up and no
   host stall. Capture pcap. Exercises F1 at the tightest spacing: the host has 7.5 ms minus the event
   duration, and a missed event means the wake margin is wrong.
5. **Interval 15 ms and 30 ms.** Same as step 4 for 15 and 30 ms. If the central cannot be forced, connect
   from the Mac with the interval set before connecting. Capture pcap, count events with no packet from the
   device (the "missed" count, also printed on disconnect if present).
6. **GATT read.** Browse services, read the characteristic of the one custom service (UUIDs `6f70656e-626c-6500-0000-000000000001` service,
   `...0002` characteristic). Expect value `hello from the open controller`. Capture pcap
   (ATT_READ_REQ/RSP) and serial. Exercises F2: the ATT response is ACL data; any LL control PDU that
   crosses it (LL_VERSION_IND, LL_FEATURE_REQ, LL_LENGTH_REQ right after connect) used to overwrite it.
   Repeat the read 20 times; all must succeed.
7. **Control PDUs racing data.** Connect with the Mac app (it sends LL_VERSION_IND, LL_FEATURE_REQ and
   often LL_LENGTH_REQ / LL_PHY_REQ right after connecting) and immediately start a service discovery.
   Expect discovery completes, no `ATT timeout` on the Mac. Capture pcap. Exercises F2 directly: look for
   an ATT response that never appears and for repeated ATT requests.
8. **NumCompletedPackets gate (F2).** Read a long attribute repeatedly (Read Blob) or enable the Mac's
   rapid-read loop for 60 s. Expect no `BLE_HS_ENOMEM`-style host stall and no throughput collapse. Capture
   the sniffer pcap and count how many events carry our ACL PDU vs retransmissions (same SN, same payload).
   Silicon question this answers: does the core retransmit a PDU the peer NACKed, or must we?
   (See experiments, E-ACK.)
9. **10-minute hold.** Connect, read once, then leave idle 10 minutes with the phone screen on, then read
   again. Expect still connected and the read succeeds. Capture serial. Exercises F1 (host starvation:
   the host's own timers, e.g. NimBLE's connection supervision and GATT timeouts, must fire) and F3
   (no false supervision loss; the old fixed 40-event limit would have dropped a 7.5 ms link after 300 ms
   of interference).
10. **Host Disconnect.** Phone taps Disconnect, then reconnects. Expect `gap: disconnect reason 0x13`,
    advertising resumes within 1 s, and the second connection works (step 6 passes again). Capture
    serial and pcap (LL_TERMINATE_IND from the phone). Then the other direction: make the firmware
    disconnect (hold the device's host-side action if available; else skip and note it) and expect
    LL_TERMINATE_IND from the device with the host's reason code. Exercises the Disconnect path with the
    new ACL queue (state cleared, no stale `s_mb`).
11. **Scan in a busy room (scan.bin).** Flash `scan.bin`, run 60 s where at least 15 advertisers are audible
    (office, phones, trackers). Expect reports the whole minute and the periodic `scan overruns N` line
    staying 0. Capture serial and the advertiser count. Exercises F5's counter in `scan.c` only. Any
    non-zero count is a finding.
12. **Gap: HCI scan path.** `ctrl.c`'s scan role (250 us drain) is not exercised by any image in this kit:
    `nimble-peripheral` has the observer role off and `scan.bin` uses its own polling loop. Not tested
    on silicon until an observer-enabled NimBLE example exists; do not claim F5's `ctrl.c` half from this plan.
13. **Supervision timeout by shielding.** Connect with a known timeout (set 2 s from the Mac if possible,
    note the value from CONNECT_IND). Wrap the DUT in a shielding bag (or walk out of range) and start a
    stopwatch. Expect `gap: disconnect reason 0x8` (connection timeout) at about the CONNECT_IND timeout
    after the last packet, within one interval. Capture serial with timestamps and pcap. Repeat at a
    short timeout (500 ms) and a long one (6 s). Exercises F3: before the fix the loss came after 40
    events regardless of the timeout (300 ms at 7.5 ms, 1.2 s at 30 ms).
14. **Advertise -> connect -> advertise cycle x20.** With `nimble-peripheral.bin`: connect, disconnect, wait for
    advertising to resume, 20 times (phone, or by hand on the Mac). Expect 20/20 connections, advertising
    back within 1 s every time, no reset. Capture serial. The scan leg of "scan -> adv -> connect" needs a
    role switch the kit cannot do (step 12): alternate `scan.bin` and `nimble-peripheral.bin` by reflashing
    for a few rounds if a mixed run is wanted. Exercises F2/F3 state cleanup and F1 across re-arming.
15. **Control: the pre-M6 path (peripheral.bin).** Connect once and hold 60 s. The built-in ATT stub answers
    MTU requests. Expect it to behave as in E107/E108. Capture serial. Exercises the `conn.c` change
    (LL replies now go through the queue and out on the next event): any regression against E107/E108
    shows here.

16. **M8: Data Length Extension.** Connect with any central that asks for 251 octets (nRF Connect "Request MTU 247" plus
    data length on Android; the S3 bench central does it itself). Expect `hci ev le-07: 01 00 fb 00 48 08 fb 00 48 08` and a 240-octet write to
    characteristic `...0003` read back identical, plain and after pairing. Expect no `gap: disconnect reason 0x23d` (MIC failure) in a 5-minute encrypted transfer: one was
    seen in E110 before descriptors with the miss marker were skipped. Capture serial and pcap. Exercises the 251-octet TX pool (EM 0x3000, stride 0x100),
    the widened entry window and software CCM time (~0.9 ms per 240-octet PDU, done before the event wait, not between timer fire and entry).
17. **M8: notify throughput.** Write `4e 3c 00 f0 00` to characteristic `...0003` ('N', 60 notifications, 240 octets). Expect all 60 in about 5.3 s at a 30 ms interval
    (21.5 kbit/s, one PDU per three events: the single ACL buffer and the NumCompletedPackets proxy are the limit, E110), unencrypted and encrypted.
18. **M8: Connection Parameters Request.** Ask for a new interval from a central that uses LL_CONNECTION_PARAM_REQ (the S3 does; Zephyr, Android and iOS do when both sides claim
    the feature). Expect `hci ev le-06` then `le-03` with the new values, the link held. Peripheral-initiated (call `ble_gap_update_params` on the C3 against a central that supports it) is
    host-tested only: run it and record what the central answers.
19. **M8: privacy.** Pair with a central that distributes its IRK (the example asks for identity keys), disconnect, reconnect from the central with its RPA. Expect the C3 to
    advertise from a changing RPA (`adv from ... txadd 1` in a trace build), `hci ev le-0a` with peer type 2, encryption restored from the stored key without new pairing.
    Never on air: RPA timeout rotation (default 900 s; set it to 30 s with LE Set RPA Timeout and watch the address change).

Record for every step: firmware commit (`FLASH.txt` header), the capture file names, pass/fail and
the one-line observation. Failures go to GitHub issues with the log attached; do not tune constants
until the experiment below that owns the constant is done.

## Open silicon experiments (nothing in the code depends on the answer being known)

- **E-WAKE** (constant `BLECORE_WAKE_MARGIN_US`, ctrl.c). The old 2.5 ms was never measured; 400 us is a
  guess above esp_timer dispatch latency. Measure: GPIO toggle or `esp_timer_get_time()` at wake and at the
  fire for 10 000 events at 7.5 ms with the host busy; find the smallest margin with no late wake, then add
  headroom. Lower margin = more host time, higher = fewer missed events.
- **E-ACK** (ctrl.c, `s_acl_sent`). NumCompletedPackets is sent when the peer's packet in a later
  event is seen, as a proxy for its acknowledgement. NESN is not checked. Measure with the sniffer whether
  the core retransmits an ACL PDU the peer did not acknowledge, or whether our descriptor has to be
  re-armed (and whether the SN toggles correctly on a retransmission).
- **E-SUP** (ctrl.c, `miss_limit`). A "missed" event is one with no valid RX anchor. If the core reports
  CRC-failed packets as anchors (or the reverse), the supervision clock runs wrong. Measure with a sniffer
  while injecting interference: count events with CRC errors against the device's missed counter.
- **L0b divider.** `SYSTEM_BT_LPCK_DIV` set to a value other than the default: only XTAL/40 has been
  observed. Needed before any low-power or sleep-clock work; the simulator does not model it either.
- **Skip-on-past-due.** The hardware refuses to run a past-due event (architecture.md). What it does
  to the next event is measured only for the advertising path; for a connection event whose timer
  was missed (F1 mis-sized margin, step 4/5) the core's behaviour and the interrupt state afterwards are
  unmeasured. The simulator model runs a past-due event late, which is a known divergence (simulator issue 3344).
- **RX-ring self-follow.** simulator issue 3344 models the core filling RX descriptors by following its own
  descriptor pointer (CS+0x04, else the HCI-reset list at EM 0x1000; E83-E85) with no vendor controller state. Silicon
  evidence to date is scan and connection RX working through that ring; the unmeasured part is
  the exact ring behaviour under overrun (all nine buffers full: does the core stop, drop the newest, or
  overwrite). F5 only counts that case; step 11 produces the first data.
- **Supervision before the first packet.** The spec ends an unestablished link after 6 events; the code uses the
  same limit as an established link. Measure what a central does if the first events are lost.
- **LL_PHY_REQ / LE 2M PHY.** The PHY update responder is code and host-tested; the feature bit is not claimed, so no stock central sends LL_PHY_REQ.
  E111: CS1 +0x04 bit 2 makes the C3 receive 2M, no transmit bit found. Open: CS1 +0x18/+0x28/+0x2a, multi-bit combinations, the TX descriptor, the PHY library.
- **M7 bench status.** `docs/measured-behaviour.md` E109 is the record of the ESP32-S3 bench (steps 3, 6 and 10 of
  this plan are covered by it; no sniffer was used).

## Logic-analyser markers (OPENBLE_GPIO_MARK=1, C3 only, default OFF)

`OPENBLE_GPIO_MARK=1` in the environment of the example build adds direct GPIO set/clear register stores (no driver call, no print) in the event path
(`components/blecore/blecore_mark.h`; touch `examples/nimble-peripheral/CMakeLists.txt` when the flag changes). The pins are made outputs once per link, in `run_conn`.

| C3 pin | Saleae (bench rig) | Signal |
| --- | --- | --- |
| GPIO3 | CH7 | event window: high from `blecore_conn_fire` entry to `blecore_conn_end` exit |
| GPIO10 | CH6 | high while the announce loop (in fire) and `drain_rx` run |
| GPIO4 | CH5 | anomaly pulse (about 0.1 us): at fire entry with a descriptor still announced from the event before; in `drain_rx` on RX status bit 3; at event end when the first queued descriptor is not marked sent (proxy for an empty PDU going out at the old SN). About 20 us pulse = link end |

Capture and analysis: `tools/saleae_capture.py` (Logic 2 Automation server, Preferences > Automation > Enable server), `tools/saleae_events.py`, `tools/saleae_agg.py`. E152 onward in `docs/measured-behaviour.md`.
