# Blob traces (EMULATED -- hypotheses with addresses, not claims)

Everything in this file was recorded by running the vendor controller blob on
the simulator and logging the **CPU-side** accesses it makes -- register reads and
writes of the core window and stores into exchange memory. Per
`CONTRIBUTING.md` ("The blob running on a model is not the model") these are
recordings of *firmware* behaviour and are admissible; nothing here was taken
from a model's source. And per the same rule **nothing here is a claim**:
each line is a hypothesis that names the silicon experiment that would confirm
it. Confirmed items move to `measured-behaviour.md`; the rest stay here.

Tooling: `fw/e55` (the instrumented advertiser), `tools/trace/e55_run.py`
(two-pass recording; the EM window is derived from the mapping table the
firmware programs), `tools/trace/e56_diff.py` (`summary | sequence | dump |
diff`). The simulator branch `agent/ble-write-trace-c7a2` provides
`PYRITE_BLE_ACCESS`, `PYRITE_ET_WATCH=<base>[:<size>]` and `PYRITE_UART_TS`.

## E55 -- the enable-time sequence (2026-09-03)

> **Update (2026-09-18):** the simulator `main` answers `RWBLECONF` with the
> silicon's `0x0f22d0b0` and seeds the baseband block from the E58 defaults
> since commit `e15b955` (2026-09-03). E55 has not been re-recorded; E95
> below was recorded on the fixed model.
>
> **CAVEAT (E58, same day):** this recording was taken on a model that
> returns `RWBLECONF (+0x008) = 0` where silicon returns `0x0f22d0b0`, and
> with zero reset defaults in the `0x60011000` baseband block. The blob's
> init phase on the model is therefore a degraded path (`+0x048 = 0x1f0`,
> `+0x0f8` table to `0x331`) that differs from silicon (`0x3fff7`, `0x1221`).
> E57 replayed it: the START is accepted but the event never launches. The
> per-event sequence and the E56 structure map are unaffected (silicon
> confirmed both); the enable sequence must be re-recorded once the simulator
> answers `RWBLECONF` and the BB defaults from silicon
> (`docs/reference/e58-silicon-bb-defaults.txt`).

`fw/e55` variant 0, phases cut at the firmware's own UART markers. Register
writes and EM stores before the first `+0x100` START:

| phase | register writes | EM bytes | what it touches |
|---|---|---|---|
| `esp_bt_controller_init` | 113 | 2518 | the 56-entry mapping table (`0x204..0x2a0` with `0x2c4`/`0x2c8` accumulating a bitmap), zeroing of every EM block, radio/timing setup regs, `INTCNTL = 0x1180`, `0x150/0x15c/0x160` |
| `esp_bt_controller_enable` | 121 | 920 | `0x0f8` walked through a 4x4 sequence (`0x000`..`0x331`), the setup regs again, then `0x000 = 0x8010070f`, `+0x2d8 = 0x8000001e`, `INTCNTL = 0x00640166`, `0x120..0x174`, `0x148 = 0x10`, `+0x2d4 = 0xff`, `0x024 = 0x1000`, `0x178/0x17c` (random seeds), `0x090..0x09c`, `0x150 = 0xf3`, `0x048 = 0x1f0`; EM: the exchange table statuses (`0x18` at each entry), one byte at each of 12 control structures (stride `0x5a` from `0x0402`), the TX descriptor array (stride `0x14` from `0x1000`), the buffer area `0x2400..0x273b` |
| `HCI Reset` | 37 | 81 | `INTCNTL = 0`, `INTACK = 0xffffffff`, then the enable sequence's second half again |
| `LE Set Adv Params` | 3 | 17 | `0x32c`, `0x220`, `0x2c4`; EM `0x2400..0x2414` |
| `LE Set Adv Data` | 12 | 32 | the adv control structure `0x0400..0x0432`, TX descriptor `0x1400..0x1412`; regs `0x330`, capture, `+0x0ec`, `+0x0f0`, INTACK, `0x38c`, INTCNTL, `0x178/0x17c` |
| `LE Set Adv Enable` | 11 | 12 | entry 0 of the exchange table, `0x0400`, `0x0418`, `0x140a`, `0x1418`; then the per-event sequence already confirmed on silicon (E54) |

The complete ordered write list is `docs/reference/e55-enable-sequence.txt`
(271 register writes; EM bursts collapsed to the range they touch). **This is
the candidate contents of `components/blecore/bringup.c`.** It has not run on
silicon without the blob; that is E57.

Observed but not yet meaningful: `0x0f8` is walked through 64 values in a
strict pattern during enable (`0x000 0x001 0x010 0x011 0x020 ... 0x331`) --
it looks like an indexed table (4 x 4 x 4) being loaded through a
select/strobe register. The mapping table's companion registers `0x2c4`/
`0x2c8` accumulate one bit per populated entry.

## E56 -- which byte carries which parameter (2026-09-03)

Seven builds, one HCI parameter changed each, diffed against variant 0 in the
pre-START EM state (offsets are EM offsets, resolved through the mapping
table). Two bytes (`0x99a0`, `0x99b0`) change in every variant including the
interval-only one and are treated as software bookkeeping, not hardware
fields.

| varied | EM bytes that changed | reading |
|---|---|---|
| own address random (`c0:11:22:33:44:55`) | `0x0402: 00 -> 80`; `0x0406..0x040b = 55 44 33 22 11 c0`; `0x1402: 20 -> 60`; `0x1410: 04 -> 44` | CS byte 2 bit 7 = own-address-type random; CS `+6` = own address; descriptor header byte bit 6 = TxAdd; descriptor `+0x10` bit 6 mirrors it |
| adv data bytes (`RUN` -> `XYZ`) | `0x2408..0x240a` | the AD payload lives at EM `0x2400`, the descriptor's data pointer |
| adv data 3 bytes shorter | `0x1403: 12 -> 0f`; `0x2403: 08 -> 05`; tail of `0x2408..` | descriptor `+3` = PDU length (6 + AD length); `0x2403` is the AD structure's own length byte inside the payload |
| interval 100 -> 200 ms | nothing static | the interval is not a hardware field: the vendor computes each event's T in software (consistent with E18/E54) |
| channel map 37 only | `0x000a..0x000b: f7 0a -> c9 03`; `0x0426: e0 -> 20` | CS `+0x26` = channel map (bits 5..7 of that byte = ch 37/38/39); entry bytes 10..11 = the event's duration budget, ~3x smaller for one channel (`0x0af7` vs `0x03c9`) |
| `ADV_NONCONN_IND` | `0x000a..0x000b -> bd 08`; `0x1400..0x1402: 0e 14 20 -> 00 00 22`; `0x1419: 0d -> 00` | descriptor header byte low nibble = PDU type (`0x0` ADV_IND, `0x2` ADV_NONCONN_IND); descriptor next-pointer cleared (no RX descriptor follows a non-connectable event); entry duration shrinks (no RX window) |

### The three structures, as the vendor leaves them at the first START (variant 0)

```
exchange table entry 0, EM 0x0000:
  02 28 32 06 00 00 70 02 00 02 f7 0a 00 0c 00 0f
  ^status 0x02 (E54)   T=0x0632   fine 0x0270   CS ptr 0x0200 hw (= EM 0x0400)   dur 0x0af7

advertising control structure, EM 0x0400 (entry bytes 8-9 point here):
  0400: 04 04 00 08 00 00 02 00 00 00 00 00 d6 be 89 8e   +0c: access address (adv)
  0410: 55 55 55 00 00 00 27 80 0b 00 00 00 00 14 00 00   +10: CRC init 0x555555; +1c: TX desc ptr EM 0x1400
  0420: 08 00 00 00 00 00 e0 00 00 00 00 00 00 00 00 00   +26: channel map (37/38/39)

TX descriptor, EM 0x1400 (CS +0x1c points here):
  1400: 0e 14 20 12 00 24 00 00 00 00 00 0d 00 00 00 14   +0: next 0x140e; +2: hdr 0x20 len 0x12; +4: data ptr EM 0x2400
  1410: 04 06 00 00 00 00 00 00

payload, EM 0x2400 (descriptor +4 points here):
  2400: 02 01 06 08 09 45 35 35 52 55 4e 00 ...            flags AD, then complete local name "E55RUN"
```

These four structures, plus the enable sequence, are everything the vendor
gives the hardware for one `ADV_IND`. The advertiser's own address is not in
the payload: the hardware inserts it from the CS (`+6`) -- the on-air PDU the
model's tap showed was `<hdr 20 12> <02 00 00 00 00 00> <02 01 06 08 09 ...>`,
the CS address followed by the payload buffer, exactly.

## E95 -- the peripheral's whole connection program, one emulated pass (2026-09-18)

the simulator `main` (682511d) runs the vendor `bleprph` and `blecent` images on two
C3 machines over one `BleMedium` (`crates/rn-engine/tests/esp32c3_ble_m3.rs`);
the peripheral accepts the central's CONNECT_IND. Recorded with
`PYRITE_BLE_ACCESS=1` and the write watch extended to several tagged windows
(the simulator branch `agent/etw-multi-3f1e`: `PYRITE_ET_WATCH=3fca2144:1d20,3fcac624:400,60031000:400`,
the peripheral's exchange memory from its own mapping table plus the core
register block). Stream: `docs/reference/e95-sim-m3-prph-writes.txt`
(decoded by `tools/trace/e95_etw_decode.py`; the `[etw:a2b4]` tag is the
peripheral, identified by its `+0x204` mapping write). Images:
`hil-setups/c3-ble/{bleprph,blecent}-flash.bin`, ROM `~/.sim_cache/roms/esp32c3-rom.bin`.

**What it confirms of the silicon record, in order, in one pass:** CS1 setup
exactly as E91 (`+0x00 0x0003, +0x04 0x1100, +0x02 0x0801, AA, CRC, +0x16
0xce00, +0x18 0 then 0x000b, +0x20/+0x1e, +0x28 0xfb, +0x2a 0, +0x1a 0x1e,
map, hop<<8, TX ring, +0x1c 0x147e`), the TX ring of E93 with the
VERSION_IND queued by the five E93 steps into 0x1c00, the exchange-table
entry of E92 (`+2 +4 +6 +a +c` then `+e +8 +0`, CS pointer 0x22d, `+e
0x0f00`, `+c 0`), the RX descriptor freed by the E85 rule at the CONNECT_IND.

**What it adds (hypotheses for silicon):**

- The timer: `EVTNEXT (+0x0ec) = entry T − 3`, `EVTNEXTCFG (+0x0f0) = the
  entry's fine`, for the first event written right after CS1, then at every
  event end. Advertising's constant 0x270 was the entry fine all along.
  (E96 built on this and it held.)
- `INTCNTL` gains bit 9 (0x200) at connection start (`INTACK 0x200`, `+0x38c
  0x200`, then 0x00640b66); the fire handler leaves it set (0x00640366).
- `+0x330`: 0 -> 0x50 -> 0x00050050 -> 0x00850050 -> 0x80850050 on the first
  event, then 0x80850050 five times per event; back to 0 when advertising
  resumes. E89's silicon snapshot had 0x00850050 during a connection.
- `+0x0e4` = 0x0fb9 / 0x0fd7 / 0x0fe1 written once per LL control PDU
  queued; E89 saw 0x13d4 there on silicon. Not needed for E96's link.
- Per-event CS1: `+0x50` counter, `+0x18` 0x000b (silicon: 0x500b/0x600b),
  `+0x00` 0x0603 twice once a PDU has been queued, `+0x1a` 0x0540 then +50
  per 50 ms event while unsynced (silicon, synced: 0x45/0x46).
- Never synced in this run: the model peripheral heard no central packet, so
  every entry stayed 0xf802 and `+a` widened 0x0f43 -> +0x64 per event =
  1000 ppm x 50 ms: the window widening the spec asks for, from the SCA
  fields. conn.c widens the same way from the CONNECT_IND's SCA.
- `+0x1e/+0x20` = 0x004c for Interval 40 where silicon had 0x002c for 24:
  2 x interval − 4 fits all three.

**Rule of use, restated:** the sequence chose what conn.c writes and in what
order; every number in conn.c that silicon had measured is the silicon's.
The model's own timing (where its first-event entry sat relative to the
window, its RX handshake values) was not used.

## What to run on silicon next

- **E57** -- `components/blecore` replays `e55-enable-sequence.txt` from
  reset with the blob unlinked, builds the four structures above, and issues
  E54's per-event sequence. Oracle: `+0x2cc` idle at `slot<<2`, `+0x2d8 =
  0x1e`, then a burst with E15's `09xx` on-air states; `ERRORTYPESTAT` clean.
  Null arm: everything except the START. Self-certified.
- **E58** -- from a working E57, remove one enable-time write per arm, on
  the simulator first (deterministic, minutes), then confirm the load-bearing set on
  silicon.
- **E59** -- the sniffer: one well-formed `ADV_IND` from our address (M1).
