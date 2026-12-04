# ESP32-C5: Bluetooth register block and bench state

Measured on one board: ESP32-C5 rev v1.0 (MAC 10:bd:a3:c8:74:34, 48 MHz crystal, core revision unknown). Entries are in
`docs/measured-behaviour.md`; how each one was learned is in `docs/provenance-gen2.md`. No open controller runs on this
chip yet (ladder: issue #51).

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
| command words | write-only: `+0x000[0]` and `+0x004[0]` (transmit and receive enable, state `+0x100`), `+0x008[0]` (state `+0x13c`; after a start it ends it and sets `+0x104`, `+0x10c`), `+0x010[0]` (state `+0x110`) |
| packet configuration | around `+0x500`: `+0x538` resets to the CRC polynomial `00065b`, `+0x53c` to the advertising CRC initial value `555555` |
| time base | not in this block: see the timer block below |

With the vendor PHY enabled the two enable bits switch front-end and baseband words, each a different set (E213).

### What E214 adds

| what | value |
|---|---|
| interrupt | `+0x304` enables, `+0x308` clears enables, `+0x30c` reads enabled pending events; an enabled pending event sets the published `BT_MAC` source (bit 4 of `0x60010150`) |
| events | `+0x100` after either enable command; `+0x104` and `+0x10c` after `+0x008[0]` in transmit; `+0x110` after `+0x010[0]`; `+0x13c` after `+0x008[0]` in receive |
| shortcut | `+0x200[0]`: a transmit enable runs through to `+0x104` and `+0x10c` by itself |
| `+0x650` | top byte below 4, or low ten bits zero: an enable command ends at once (`+0x110`, `+0x134` = `0x10`) |
| layout | follows the RADIO chapter of Nordic's public nRF52840 Product Specification offset for offset (list in E214); no word at `0x504`, where that document has the packet pointer |

That public layout is used as a list of hypotheses, never as a fact: each word gets its own test on this board.
Tried that way, receive on channels 37 to 39 raises no address event, and 150 transmit attempts that raise the address
and end events are not seen by the sniffer (E214). Still missing for rung R2: where a packet buffer is given, a detector
for energy on air, and what receive needs beyond these words.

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
