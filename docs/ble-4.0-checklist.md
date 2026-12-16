# BLE 4.0 legacy checklist (peripheral)

State of each LE 4.0 link-layer feature in this controller. "Measured" means
a bench run against one stock NimBLE central (ESP32-S3), silicon rev v0.4, runs
of about two minutes. Entries are in `measured-behaviour.md`.

| Feature (Core Spec Vol 6) | State | Evidence |
|---|---|---|
| Advertising: ADV_IND, ADV_DIRECT_IND, ADV_NONCONN_IND, ADV_SCAN_IND, scan response | measured | E69, E73, E131 |
| Scanning: passive, active, accept list | measured | E122-E123 |
| Connection as peripheral (CONNECT_IND, window, ARQ SN/NESN, MD) | measured | E135, E143 |
| Connection intervals 7.5-50 ms | measured, 10 runs/cell | E158, E159 |
| Channel selection #1 / CSA#2 | measured | E89, E100 |
| LL_CONNECTION_UPDATE_IND, LL_CHANNEL_MAP_IND | measured | E100 |
| LL_FEATURE_REQ/RSP, LL_VERSION_IND, LL_TERMINATE_IND | measured | E109-E113 |
| LL_ENC_REQ/RSP, START_ENC (AES-CCM in software), pause | measured | E109, E112 |
| Bonded reconnect with privacy | measured once | E132 |
| Supervision timeout, slave latency | latency: not tested | |
| Central role (scan, initiate, master ARQ) | works for one link from a NimBLE host on the C3, with encryption; one stock S3 peripheral tested; not in the simulator | #19, PR #106 |
| Advertising restart after disconnect | not tested (#8) | |
| Long runs, phones, other centrals | not tested | |

Also present from later versions: LL_PING (4.1), Data Length Extension (4.2,
251 octets), CSA#2 (5.0). 2M PHY is partial and unverified (E111).
