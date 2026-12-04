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
| command words | write-only: `+0x000[0]` and `+0x004[0]` (two starts, state `+0x100`), `+0x008[0]` (state `+0x13c`; after a start it ends it and sets `+0x104`, `+0x10c`), `+0x010[0]` (state `+0x110`) |
| packet configuration | around `+0x500`: `+0x538` resets to the CRC polynomial `00065b`, `+0x53c` to the advertising CRC initial value `555555` |
| time base | not in this block: the only counting words are `0x600ad800` and `0x600af480` |

With the vendor PHY enabled the two start bits switch front-end and baseband words, each a different set. A start bit
alone does not yet produce receive activity (E213), so what is still missing for rung R2 is: the frequency word, the
access-address word, the packet buffer, and whatever arms the event (a timer entry is the candidate).

## On air

The bench board transmits and receives Bluetooth LE with the stock controller, about 30 dB low in both directions (E211).
Until the cause is found (issue #100) this board is a weak silicon reference: a sniffer has to sit next to it.
