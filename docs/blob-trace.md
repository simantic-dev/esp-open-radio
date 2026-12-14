# Blob traces (EMULATED -- hypotheses with addresses, not claims)

Everything in this file was recorded by running the vendor controller blob on
the simulator and logging the **CPU-side** accesses it makes -- register reads and
writes of the core window and stores into exchange memory. Per
`CONTRIBUTING.md` ("The blob running on a model is not the model") these are
recordings of *firmware* behaviour and are admissible; nothing here was taken
from a model's source. And per the same rule **nothing here is a claim**:
each line is a hypothesis that names the silicon experiment that would confirm
it. Confirmed items move to `measured-behaviour.md`; the rest stay here.

Tooling: `experiments/e55` (the instrumented advertiser), `tools/trace/e55_run.py`
(two-pass recording; the EM window is derived from the mapping table the
firmware programs), `tools/trace/e56_diff.py` (`summary | sequence | dump |
diff`). The simulator branch `agent/ble-write-trace-c7a2` provides
`PYRITE_BLE_ACCESS`, `PYRITE_ET_WATCH=<base>[:<size>]` and `PYRITE_UART_TS`.

## E55 -- the enable-time sequence (2026-09-03)

> **Update (2026-09-18):** simulator `main` answers `RWBLECONF` with the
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

`experiments/e55` variant 0, phases cut at the firmware's own UART markers. Register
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

simulator `main` (682511d) runs the vendor `bleprph` and `blecent` images on two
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

## E95c -- the central's program: scan, initiate, master connection events (2026-09-18)

Same simulator `esp32c3_ble_m3` two-machine test as E95, this time watching
`blecent`'s own exchange memory instead of `bleprph`'s. Branch
`agent/etw-multi-3f1e`, run:

```
ESP32C3_ROM=$HOME/.sim_cache/roms/esp32c3-rom.bin \
ESP32C3_BLEPRPH_FLASH=$HOME/path/to/bleprph-flash.bin \
ESP32C3_BLECENT_FLASH=$HOME/path/to/blecent-flash.bin \
PYRITE_BLE_ACCESS=1 PYRITE_UART_TS=1 \
PYRITE_ET_WATCH=3fca0e84:1d00,60031000:400 \
timeout 540 esp32c3_ble_m3-<hash> --nocapture > e95c-run.log
```

The two tags seen are `cac0` (bleprph, `+0x204 = 0x00028851`) and `cb10`
(blecent, `+0x204 = 0x000283A1` -- the pairing the recipe named). Decoded with
the new `tools/trace/e95c_etw_decode.py` (same shape as `e95_etw_decode.py`,
central's own block table) into
`docs/reference/e95c-sim-m3-cent-writes.txt` (10135 lines). Block `0x2400`
(the TX buffer pool logical address on the peripheral) was never given a
`+0x204`-style mapping-table entry with a nonzero offset in this run --
confirmed by decoding the mapping table itself (see below) -- so it is not in
the block list; every other block matches the recipe's addresses exactly and
the same offset-arithmetic the E55 table implies: `mapping value = (logical
block << 24) | ((RAM address − 0x3fc00000) >> 2)`, checked against three
independent entries.

**Bench note, not a finding:** the central's `CONNECT_IND` fires twice in
this run (untagged `[esp32c3-ble]` diagnostics, admissible as context: "master
role active" / "CONNECT_IND accepted (slave)" at WinOffset 35, then again at
WinOffset 34). Only the second one produces a CS1 field dump and a live
connection; two "CONNECT_IND arrived but RX gate closed (evtLive=false) --
dropped" lines follow the first. This looks like the same class of model
timing race noted elsewhere in this doc (E90's gate-timing bug), on the
peripheral's accept-mid-event gate, not a controller-blob behaviour -- the
analysis below uses only the second, successful attempt.

### 1. The scanning/initiating structure and its windows

**EMULATED (the simulator, this run):** CS0 (logical `0x0400`, word address
`0x0200`) is programmed once, early (`t≈108365` half-us, well before either
`CONNECT_IND`): `+0x02 0x0800`, `+0x06 0x0004`, `+0x08 0xf900`, `+0x0a
0x6055`, `+0x0c/+0x0e/+0x10 0xbed6/0x8e89/0x5555` (a 48-bit address --
plausibly the initiator's own random address, reusing the slot CS1 later uses
for the peer's Access Address), `+0x14 0x0041`, `+0x16 0x8027`, `+0x18 0x0000`
then `0x000b`, `+0x1a 0x8030`, `+0x20 0x0030`, `+0x28/+0x2a/+0x1c/+0x34 0`,
`+0x00 0x0228` then, after `REG +0x124 = 0x00010001` and `REG +0x364 =
0xc0007900` are written (once, together -- **hypothesis: the scan/init-enable
trigger pair**, distinct from advertising's `+0x100` START), `+0x00 0x0208`.
This is a one-time "scanning" enable, not repeated per window.

**EMULATED (the simulator, this run): every initiating window is a CS1 (word address `0x022d`)
reprogram plus one exchange-table entry**, in this order, repeated with no
CS0 involvement at all once scanning is under way:

```
CS1  +0x00 0x060e (twice)   +0x1e 0x0022..0x0025 (counts down toward the CONNECT_IND)
     +0x1e mirrored to +0x28/+0x2a hack fields   +0x18 0x000b

entry +0 0x5002   +2 T   +4 0   +6 0x0270   +8 0x022d (CS1)
      +a varies (0x0271 .. 0x2710)   +c 0x0c00   +e 0x0f00
```

`+0x0c/+0x0e` (0x0c00/0x0f00) match the **peripheral's own advertising row**
in E92's table exactly, not its "first conn event" row -- **hypothesis:**
`+0xc`/`+0xe` classify the *window shape* (a long, possibly-multi-channel
listen/transmit window), independent of role; scanning and initiating are the
same window shape as advertising from the hardware's point of view. `+0`
(`0x5002`) is neither advertising's `0x2802` nor the first connection event's
`0xf802` -- a third value for a third window kind. Six such windows were
recorded before the successful `CONNECT_IND` in this run, roughly 1.2-2.7 ms
apart on `+2`'s counter, `+a` growing on the last one (`0x2710` = 10000, a
much longer listen just before the packet that succeeded) -- consistent with
a backoff or an extended scan window, not measured by deliberate variation.

**Silicon experiment:** a C3 as vendor `blecent` under `--trace-symbol` on
the scan-start and init-start blob routines (ROM/blob symbol names TBD from the ELF)
would confirm CS0 is scan-only and CS1 doubles as the initiating window,
by comparing the same field offsets against a sniffer's scan/init air log.

### 2. Deciding to connect: CS1 becomes the master's CS, then the first LL control PDU is queued

**Not captured in this window: the raw `CONNECT_IND` PDU bytes as software
writes them.** The exchange-table entry that carries the `CONNECT_IND` is
built entirely inside the initiating windows above (the `0x5002` entries);
no separate 34-byte payload buffer write was seen in `0x0000..0x1cff` timed
to either `CONNECT_IND` accept. **Hypothesis:** on this hardware the
initiator's `CONNECT_IND` is templated by the ROM from CS1's own fields
(Access Address, CRCInit, channel map, hop, WinSize/WinOffset -- the same
fields the *master* CS1 needs for the first connection event) rather than
built as a separate TX descriptor+buffer the way advertising and LL control
PDUs are; software's job is only to fill in the master CS1, once, timed to
double as the packet. Confirming this needs a silicon run with
`--trace-symbol` on the initiate path watching for any buffer write between
the last scan RX and the `CONNECT_IND`'s time on air.

**EMULATED (the simulator, this run): CS1 (word address `0x022d`, same location scanning used) is
rewritten in full at `t=1116937..1116975` (half-us), 7.3 ms after the
"accepted" diagnostic and ~44.3 ms after the model's own record of the
`CONNECT_IND`'s air time** (consistent with WinOffset 34 × 1.25 ms +
transmitWindowDelay 1.25 ms .. + WinSize 2 × 1.25 ms = 43.75-46.25 ms, the
spec's anchor-point window), in this order:

```
+0x00 0x0002        +0x04 0x1100        +0x02 0x0801
+0x0c 0xc6c7 (AA lo) +0x0e 0x2ec1 (AA hi)
+0x10 0x24cd (CRCInit lo16) +0x12 0x000b (CRCInit hi8)
+0x16 0xce00         +0x18 0x0000 then 0x000b
+0x20 0x004c         +0x1e 0x004c
+0x28 0x00fb (251)   +0x2a 0x0000
+0x1a 0x001e
+0x22 0xffff (map lo16) +0x24 0xffff (map hi16)
+0x26 0x0e1f
+0x1c 0x147e (TX ring pointer)
```

AA `0x2ec1c6c7` and CRCInit `0x0b24cd` are exactly the values the
`[esp32c3-ble]` diagnostic logged for this `CONNECT_IND`. Right after (t=
1116981-1117000): `+0x0ec 0x077d` (EVTNEXT), `+0x0f0 0x270` (EVTNEXTCFG, the
same constant E95/E96 found for the peripheral's first event), `INTCNTL`
gains bit 9 exactly as E95 found for the peripheral (`+0x018 0x200`, `+0x38c
0x200`, `0x00640166 -> 0x00640b66`), then `+0x0e4 = 0x1c7` once (E96 saw this
per LL-control-PDU-queued for the peripheral; here it fires once at
connection start, before any PDU is queued -- not yet reconciled).

**Then the first LL control PDU is queued, by the master, before the first
connection event fires** -- an `LL_FEATURE_REQ` (opcode `0x08`), the
initiator's role per spec (the peripheral's E93 trace only ever saw
`LL_FEATURE_RSP`, opcode `0x09`): `memcpy` into the buffer pool at logical
`0x1c00` (`08 ff f9 01 00 00 00 00 00` -- opcode + 8-byte feature bitmap),
descriptor A header `+0x1480 = 0x0903` (length 9 | flag `0x03`, one step
short of E93's `0x13` staging value -- either this run's capture missed the
earlier write or the master path sets the MD-adjacent bit differently),
`+0x1482 = 0x1c00` (data pointer), ring pointer `+0x147e = 0x148c` (bit 15
cleared, same as E93 step 4), then CS1 `+0x00` toggled `0x0602` twice --
the master's version of E91's "`+0x00 0x0603` twice once a PDU has been
queued" (bit 0 is 0 here where the peripheral's was 1).

### 3. Master CS1 vs. the peripheral's E91 CS1, field by field

| field | peripheral (E91) | central, this connection (E95c) | same? |
|---|---|---|---|
| `+0x00` static/toggle | `0x0003` / `0x0603` | `0x0002` / `0x0602` | **bit 0 differs** -- hypothesis: role bit (slave=1, master=0) |
| `+0x02` | `0x0801` | `0x0801` | same |
| `+0x04` | `0x1100` | `0x1100` | same |
| `+0x0c/+0x0e` AA | peer's AA | peer's AA | same convention |
| `+0x10/+0x12` CRCInit | peer's CRCInit | peer's CRCInit | same convention |
| `+0x16` | `0xc500` (E91) / `0xce00` (E92b) | `0xce00` | matches E92b's value; still unexplained both sides |
| `+0x18` | `0x0000` then `0x000b` | `0x0000` then `0x000b` | same |
| `+0x1e/+0x20` | `0x004c` for Interval 40 | `0x004c` for Interval 40 | same formula (E95's `2×interval−4`) |
| `+0x28/+0x2a` | `0x00fb` / `0` | `0x00fb` / `0` | same |
| `+0x1a` | `0x0787` (E91, WinOffset unknown) / `0x0792` (E92b, WinOffset 14) | `0x001e` (30 decimal), WinOffset 34 | **no shared formula found yet** -- neither WinOffset nor Interval alone fits 30 |
| `+0x22/+0x24` map | peer's ChM | peer's ChM (`0xffff`/`0xffff` here -- all-channels map) | same convention |
| `+0x26` hop | `hop<<8` (E91/E92b) | `0x0e1f` for hop 14 (`0x0e00 | 0x1f`) | **extra low byte** (`0x1f`=31) not seen on the peripheral -- hypothesis: master-only field, e.g. `numUsedChannels−1` under CSA#1, packed into the same halfword as hop |
| `+0x1c` TX ring ptr | `0x147e` | `0x147e` | same |

Same code path (`r_llc_con_start`-style setup, same field order, same base
CS1 slot), programmed with the master's own values where the roles differ.
**Silicon experiment:** program a second C3 as vendor `blecent` initiating
against a sniffed peripheral with a known, non-all-`1` channel map and a
known WinOffset, to pin down `+0x1a` and `+0x26`'s extra byte independently.

### 4. The first master event and steady state

**EMULATED (the simulator, this run): `+0x330` runs the identical bring-up sequence E96 found for the
peripheral's first event** -- `0 -> 0x50 -> 0x00050050 -> 0x00850050 ->
0x80850050`, at `t=1198260-1198261`, 44.3 ms after CS1 setup started (one
`WinOffset`-scale interval, as expected for the anchor). The exchange-table
entry at that time: `+0 0xf802` (**identical to the peripheral's own
first-event value in E92**, confirming this is a link-generic "first event"
tag, not a slave-only one), `+2 0x0780`, `+4 0`, `+6 0x0270`, `+8 0x022d`
(CS1, reused), `+a 0x04e2`, `+c 0`, `+e 0x0f00` -- same field layout as
E92's "first conn event" row, values matching within the differences already
explained by this connection's own parameters.

**EMULATED (the simulator, this run): every following event is 100000 half-us = 50 ms apart** --
exactly Interval 40 × 1.25 ms, confirmed on `+0x330`'s five-write burst at
each event boundary (`1298151/1298152`, `1398153/1398154`, ... regularly
spaced) through at least 8 events, then the burst shrinks to one write
(`0x00850050` only) once no LL control PDU is pending -- matching E96's "back
to 0 when advertising resumes" pattern in shape, here "back to one write when
idle" for a master connection.

**EMULATED (the simulator, this run): the master's second queued LLCP PDU is `LL_VERSION_IND`**
(opcode `0x0c`), alternating to descriptor B as E93 predicts:
`0c 09 e5 02 16 00` at buffer `0x1c1b` -- VersNr `0x09`, CompId `0x02e5`
(Espressif's assigned Bluetooth Company Identifier), SubVersNr `0x0016`.
`+0x148e = 0x0603`, `+0x1490 = 0x1c1b`, `+0x148c = 0x147e` (ring pointer
clear), same five-step shape E93 found, master-initiated instead of
peripheral-initiated.

**Silicon experiment:** repeat E92's channel-per-event correlation (CSA#2)
on the master side with a sniffer following the whole exchange, to confirm
`+a`'s duration reading and the event cadence against the air, the way E92
did for the peripheral.

### 5. What the central writes that the peripheral does not

Diffing every distinct `0x60031xxx` register address either tagged stream
touched in this run: **`+0x124` and `+0x364`**, both written once, together,
at CS0's one-time scan-enable (`t=108368`, section 1) -- `+0x124 = 0x00010001`,
`+0x364 = 0xc0007900`. Nothing else in the register block was central-only in
this run; `+0x2d8`'s extra low-bit patterns (`0x083f`/`0x103f`/`0x803f`/
`0x20003f`) are written by **both** roles (verified against the peripheral's
own `+0x2d8` writes in the same log) and are not a central-vs-peripheral
difference, despite `+0x2d8`'s resting/read-only-status value being `0x1e`
on silicon per `measured-behaviour.md` -- the low bits both roles set here
(`0x3f`-masked) have not been seen on silicon at all and are themselves
worth a silicon check.

**Silicon experiment:** watch `0x60031124` and `0x60031364` on a vendor
`blecent`/central-role image from cold start; if they fire once, together, at
the same point in `esp_ble_gap_start_scanning`/`start_ext_scan`, that is the
scan/init-enable trigger this section hypothesises.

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

## E174 -- the accesses of `esp_phy_enable` on the simulator (2026-12-01, issue #52)

`experiments/phytrace` (first version, sha256 `679eae3a...`), `sim` 0.10.11, `ESP32-C3`:
`sim ESP32-C3 run --elf build/phytrace.elf --timeout 5 --ascii --trace-memory phytrace_mark --trace-memory 0x60001000:237568
--trace-memory 0x6003c000:606208`, cut at the firmware's marker and summed by `tools/trace/phytrace_decode.py`
(`docs/reference/e174-sim-phy-access-map.txt`: counts per page, per address and per analog register, no order).

- The call returns after 14.8 ms of guest time (36 to 39 ms on silicon, E174) with 33 755 accesses: front end `0x60006000`
  12 608, analog-I2C master `0x6000e000` 16 137, RF `0x6001c000` 980. Silicon gave the same ranking in E79.
- The analog-I2C traffic goes to blocks 0x62, 0x63, 0x64, 0x67 and 0x6b. Block 0x62 registers 1 and 2 are written about 100
  times each while register 12 is read 100 times; block 0x6b registers 1 and 2 are written many times each.
  Hypothesis: two searches, and the registers they end on hold a calibration result.
- In the 2 s after the call the firmware touches no radio page. Hypothesis: nothing tracks temperature unless something asks.
- The simulator is no judge of a replacement PHY: after the call its blocks 0x63, 0x64, 0x67 and 0x6b read back unchanged and
  nothing differs between runs.

## E177 -- the bring-up cut into stretches by time (2026-12-01, issue #52)

The E174 log binned at 250 us (`tools/trace/phytrace_decode.py LOG timeline`) falls into eight stretches with different registers
active in each; `LOG phase LO HI` lists one. `docs/reference/e177-sim-phy-phases.txt` has all of it. Read with the silicon counts
of E175 in `docs/reference/e174-c3-silicon-access.txt`. Hypothesis throughout: the simulator's analog blocks answer nothing, so the lengths of
the searches and every value read back are not silicon's.
