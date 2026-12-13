# ESP32-C5: Bluetooth register block and bench state

Measured on one board: ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal, core revision unknown). Entries are in
`docs/measured-behaviour.md`; how each one was learned is in `docs/provenance-gen2.md`. No open controller runs on this
chip yet (ladder: issue #51), but the board has sent a valid advertisement (E216), received the room's advertisements
(E217), answered the scan requests of a Mac while advertising on three channels (E218, E219), and held the radio side
of a connection with it for 200 events (E220), through our own register writes.

## Bluetooth block (rung R0)

| what | value | entry |
|---|---|---|
| location | `0x600a2000`..`0x600a2fff` | E199 |
| clock | reads zero until `MODEM_SYSCON_CLK_BT_APB_FO` (`0x600a9c08` bit 7) is set, or `modem_clock_module_enable(PERIPH_BT_MODULE)` from firmware | E199, E200 |
| reset | `MODEM_SYSCON_MODEM_RST_CONF` (`0x600a9c10`): `RST_BTBB_APB` (bit 17) for `+0x000`..`+0x7ff`, `RST_BTBB` (bit 18) for `+0x800`..`+0xfff`. A chip reset does not restore the block. | E212 |
| default and writable bits | `docs/reference/e199-c5-bt-block.txt` (`PAGEW` = value after the reset bits, `MASK` = writable bits), 546 words that hold or accept a value | E199, E212 |
| couplings between words | eight, six of them the C6's | E200 |

## Against the C6 and the S31

The three chips have the same three parts (table in E212). The C5's part boundaries are the S31's (date words at `+0x1fc`,
`+0x908`, `+0xcf8`); the C6's first two parts are shorter (`+0x158`, `+0x8fc`). Between C5 and C6 the writable mask is equal
on 41 of 70 common words of part A, 29 of 50 of part B and 14 of 17 of part C.

For generation-2 code this means one driver with a per-chip register table, not one shared table. The C6 and S31 tables
still have to be read after their own reset bits before values are compared (issues #109 and #65).

## Bluetooth MAC block (E213)

| what | value |
|---|---|
| location | `0x600a1000`..`0x600a1fff`; answers from firmware after `modem_clock_module_enable(PERIPH_BT_MODULE)`, not from the host loader |
| reset | `RST_BTMAC_APB` (bit 15 of `0x600a9c10`) returns every register to its default |
| default and writable bits | `docs/reference/e213-c5-bt-mac-table.txt`: 148 writable words, no repeat, nothing counting |
| command words | write-only: `+0x000[0]` and `+0x004[0]` (two starts, state `+0x100`), `+0x008[0]` (state `+0x13c`; after a start it ends it and sets `+0x104`, `+0x10c`), `+0x010[0]` (state `+0x110`) |
| packet configuration | around `+0x500`: `+0x538` resets to the CRC polynomial `00065b`, `+0x53c` to the advertising CRC initial value `555555` |
| time base | not in this block: see the timer block below |

With the vendor PHY enabled the two start bits switch front-end and baseband words, each a different set (E213).

### What E214 adds

| what | value |
|---|---|
| interrupt | `+0x304` enables, `+0x308` clears enables, `+0x30c` reads enabled pending events; an enabled pending event sets the published `BT_MAC` source (bit 4 of `0x60010150`) |
| events | `+0x100` after either start command; `+0x104` and `+0x10c` after `+0x008[0]` following `+0x000[0]`; `+0x110` after `+0x010[0]`; `+0x13c` when a command is written that the state cannot take (E216); `+0x130` when a packet arrives with a good CRC (E217) |
| `+0x200[0]` | with it set, `+0x000[0]` alone runs through to `+0x104` and `+0x10c` |
| `+0x650` | top byte below 4, or low ten bits zero: a start command ends at once (`+0x110`, `+0x134` = `0x10`) |

### What E215 adds: the packet

Found by timing: the firmware measures how long after a command an event word sets, and a word that moves that time
is one the packet timeline reads.

| what | value |
|---|---|
| timeline | start to `+0x100`: 100.5 us. `+0x008[0]` to `+0x104`: 40.4 us (preamble and address), to `+0x10c`: 80.3 us (end of an empty packet). 8 us per byte |
| packet in RAM | at `+0x844` (top 12 bits of the address, resets to `3fc00000`) plus `+0x830` (low 20 bits). Byte 0 header, byte 1 length, then payload |
| format words | `+0x518[18:16]` address length less one (3), `+0x514[25:24]` preamble, `+0x514[8]` first header byte present, `+0x514[3:0]` width of the length field (8), `+0x518[7:0]` maximum length, `+0x518[15:8]` fixed payload bytes, `+0x534[1:0]` CRC length (3) |
| other events | `+0x108` when the packet has payload; `+0x110` 8.6 us after `+0x010[0]` |
| next packet | `+0x010[0]`, then a start again. Event words hold until written 0 |
| words that reach the radio | `+0x200`, `+0x508` (7 bits, baseband only: the frequency, E216), `+0x50c` (5 bits, front end on the `+0x000` start: the output level, E216), `+0x800` |
| start delay | `+0x654[14:10]`, 4 us per count |

The roles in the format row were read from the timing against the Core specification's packet; E216 confirms the
address, header, length and CRC on air.

### First advertisement (E216)

Rung R2: an `ADV_NONCONN_IND` built from these writes alone is received by a sniffer with a good CRC on channels 37, 38
and 39 (54 to 58 of about 60 frames per second of sending on channel 37, at -82 dBm).

| write | what it is |
|---|---|
| `+0x844`, `+0x830` | address of the PDU in RAM: top 12 bits, low 20 bits |
| `+0x200` = 1 | one start command runs the whole packet |
| `+0x508` | frequency: 2402 MHz plus the value in MHz (0, 24, 78 for channels 37, 38, 39) |
| `+0x50c` = `0xf` | output level. `0xc` to `0xf`: -89 to -82 dBm at the sniffer; nothing heard below `0xc` or from `0x10` to `0x1e` |
| `+0x51c` = `89bed600`, `+0x524` = `8e` | access address: three bytes in `+0x51c[31:8]`, lowest first on air, then `+0x524[7:0]` |
| `+0x518[25]` | whitening on |
| `+0x554` = `0x40` + channel index | whitening start value |
| `+0x518[24]` | each byte most significant bit first (leave clear) |
| `+0x538`, `+0x53c` | CRC polynomial and start value: the reset defaults are the advertising ones; `+0x53c` takes a connection's value (E220) |
| `+0x010[0]`, then `+0x000[0]` | for every packet |

Also found: `+0x728[0]` encrypts the payload and adds a 4-byte check; `+0x52c` selects among several addresses;
`+0x004` is the receive start and `+0x854[15:0]` its window (0.94 us per count; E217).

The script `tools/trace/e216_adv.py` is the shortest working example.

### Receive (E217)

The room's advertisements arrive in our RAM with a good CRC on channels 37, 38 and 39: 100 of 100 starts, 99 to 100 of
them good, each one also heard by the sniffer next to the board.

| what | value |
|---|---|
| before anything | ESP-IDF's public `esp_btbb_enable()` once after `esp_phy_enable(PHY_MODEM_BT)`: without it nothing is received (sending works without). Its state survives a chip reset |
| words as for sending | `+0x508`, `+0x51c`, `+0x524`, `+0x518[25]`, `+0x554`, `+0x200` = 1, `+0x844` |
| `+0x530[0]` | receive enable of that address (bits 1 to 7: seven more addresses, not set here) |
| `+0x834` | low 20 bits of where the packet is written: header, length, payload, whitening removed. Left at 0 it writes to the start of the megabyte `+0x844` selects |
| per packet | event words written 0, `+0x004[0]`; after the end event `+0x010[0]` |
| events | `+0x104` address, `+0x108`, `+0x10c` end, `+0x130` CRC good |
| status | `+0x400` = 1 CRC good; `+0x40c` the CRC as received, first bit on air in bit 23; `+0x860` = 0 good, `0x10` bad CRC, 1 window ran out |
| window | `+0x854[15:0]`, 0 for no limit |

One wrong address bit is still received. Still missing for rung R3: a start at a programmed time (a receive window
right after our own packet), and then a link layer on top. Open as well: which baseband words the vendor call sets.

### Turnaround (E218)

The chain word `+0x200` turns the radio around in hardware, fast enough for the 150 us of the specification in both
directions: a Mac scanning actively sent scan requests after our advertisement, the C5 received them, and the Mac
reported the scan response the C5 sent after them.

| `+0x200` bit | effect |
|---|---|
| 0 | ready event to go |
| 1 | end of a packet to disable |
| 2 | disabled to a send start (`INFERRED`) |
| 3 | disabled to a receive start (`INFERRED`) |

`0xb` on a send start: our packet, then receive. 7 written during that receive, with `+0x830` moved to the response:
the response follows whatever is received. Two chained packets of ours are 106 to 107 us apart. The chain does not
check what it answers: firmware has to rewrite `+0x200` between the two halves. `tools/trace/e218_scan.py`.

### Advertising events on the chip (E219)

Firmware command `a` of `fw/poke` runs scannable advertising on channels 37, 38 and 39 and answers a scan request only
when it is addressed to us: the response is armed in hardware with `+0x200` = 7 and taken back with `+0x200` = 1 and
`+0x010[0]` at the end event unless `+0x130` is set, the type is SCAN_REQ and the AdvA matches. 36 of 36 requests
answered, a Mac reports the response data, 843 of 843 unwanted responses taken back before they started. This is the
shape of rung R3; it polls with interrupts off and is not yet a controller. `tools/trace/e219_adv.py`.

### A connection's radio side (E220)

Firmware command `c` answers a CONNECT_IND of a Mac and runs the connection events: 200 of 200 events received with a
good CRC and replied to, in three connections.

| what | value |
|---|---|
| access address | `+0x51c` = low 24 bits shifted left by 8, `+0x524` = top byte, as for advertising |
| CRC start value | `+0x53c` = the CRCInit of the CONNECT_IND as a 24-bit number |
| channel | `+0x508` = MHz above 2402 (data channel k: 2 + 2k below 11, 4 + 2k from 11), `+0x554` = `0x40` + k |
| per event | `+0x830` at our PDU, `+0x200` = 7, `+0x004[0]` 400 us early; at the end event the header of our PDU is finished and `+0x200` = 3 |

No control PDU is answered: the link layer on top is the next piece. `tools/trace/e220_conn.py`.

## Bluetooth timer block (E214)

| what | value |
|---|---|
| location | `0x600a8400`..`0x600a85ff`, clock `MODEM_SYSCON_CLK_BLE_TIMER_EN` (set by the module clock call), reset `RST_BLE_TIMER` |
| default and writable bits | `docs/reference/e214-c5-ble-timer-table.txt`: 47 writable words, three identical units 0x70 apart |
| a unit | `+0x00[0]` start, `+0x04[0]` stop, `+0x0c[0]` clear, `+0x10`..`+0x20` capture into `+0x40`..`+0x50` |
| rate | 1,500,000 per second (48 MHz / 32); no word found that changes it |
| compare | no effect found; the published `BLE_TIMER` interrupt source never sets |

Other clocks found on the way: `0x600ad800` is a tick counter at crystal / (`MODEM_LPCON_TICK_CONF` target + 1), 1.2 MHz
as found; a modem event matrix answers at `0x600a8800` and a low-power timer at `0x600ad000` (addresses only so far).

## On air

The bench board transmits and receives Bluetooth LE with the stock controller, about 30 dB low in both directions (E211).
Until the cause is found (issue #100) this board is a weak silicon reference: a sniffer has to sit next to it.
Our own advertisement reaches the same sniffer at the same level as the stock controller's (-82 dBm, E216), so the low
level belongs to the board, not to a setting.
