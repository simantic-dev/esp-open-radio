# Generation 2 (ESP32-C5, C6, S31): how each fact was learned

This is the proof trail for the Bluetooth baseband and link-layer work on the chips that ship with `libble_app`. Each
row names the experiment, the tool, the raw output and the commit behind one fact, so a reader can repeat it. The rule it
serves is in `CONTRIBUTING.md` ("Where the code comes from" and "Observing the vendor stack").

A row is added in the same commit as the fact it covers. A fact without a row is not used in controller code.

## Inputs that are used

| input | exactly what | where it enters |
|---|---|---|
| Published ESP-IDF headers (Apache-2.0 OR MIT) | ESP-IDF v6.1, `components/soc/esp32c5/include/modem/reg_base.h` (`DR_REG_MODEM_SYSCON_BASE`) and `modem_syscon_reg.h`: the register names `MODEM_SYSCON_CLK_CONF_FORCE_ON`, `MODEM_SYSCON_MODEM_RST_CONF` and the bit names `CLK_BT_APB_FO`, `RST_BTMAC_APB`, `RST_BTMAC`, `RST_BTBB_APB`, `RST_BTBB`, `RST_BLE_TIMER`, `RST_FE`, `RST_ETM`, `RST_MODEM_SEC` | which clock and reset bits to try (E199, E212, E213) |
| Published ESP-IDF calls | `modem_clock_module_enable(PERIPH_BT_MODULE)` (open source) and `esp_phy_enable(PHY_MODEM_BT)` (public API of the vendor PHY library) | clocks the block from firmware; turns the radio on for effect tests |
| Bluetooth Core Specification | Vol 6, Part B, 3.1.1: CRC polynomial, advertising CRC initial value; the advertising access address | recognising two reset values (E213); the value written in the receive test |
| Our own writes on our own board | `fw/poke` (firmware) and `tools/phy_poke.py` (host, download mode): read, write, write-and-watch | every table, mask, coupling and effect below |
| The air | nRF Sniffer through `tools/sniff.py` | E211 |
| More published ESP-IDF headers (v6.1) | `soc/esp32c5/include/modem/modem_lpcon_reg.h` (`TICK_CONF`, `LP_TIMER_CONF`, `CLK_CONF`), `modem_syscon_reg.h` (`CLK_BLE_TIMER_EN`, `CLK_ETM_EN`), `soc/esp32c5/include/soc/interrupts.h` (source numbers), `register/soc/interrupt_matrix_reg.h` (`INT_STATUS_REG_0`) | which clock bits to toggle and where a pending interrupt source can be read (E214) |

## Inputs used once, outside the ledger

An earlier version of this page listed the first two as never used. That was wrong. This is what happened:

| input | exactly what | where it is |
|---|---|---|
| Symbol table and disassembly of Espressif's C5 controller library | Static facts. From the symbol table: library and symbol names, and how many ROM symbols the image binds. From the disassembly: which address ranges the library touches. Committed 2026-12-01, before E213 measured the MAC block | The symbol-table facts are in [`chips/esp32c5-ble-controller-requirements.md`](chips/esp32c5-ble-controller-requirements.md), marked as such. The address-range list was removed from that file on 2026-12-28, because `CONTRIBUTING.md` allows no disassembler output in files; it remains in the git history and in v0.1.0. The ledger row for the MAC block (E213) rests on the published reset bits, not on that list |
| A third-party write-up: the capture path in the ESP-SDR project's documentation (ESPARGOS/esp-sdr) | Register addresses, taken as claims to test | E223 (S3) and E224 (S31), in [`measured-behaviour.md`](measured-behaviour.md) |
| Values the vendor radio library left in registers | Written back to a cold ESP32-S3 to find what its receive path depends on. S3 only, and not controller code | E232. The values were removed from the entry and its raw output on 2026-12-28; they remain in the git history and in v0.1.0 |

## Inputs that are not used

| input | status | decided |
|---|---|---|
| Disassembly or decompilation of any vendor binary, ROM symbol names | not used for any row of the ledger below; one other document has such facts, see above | `CONTRIBUTING.md` |
| The simulator's Bluetooth and Wi-Fi model source | never read by the controller side | `CONTRIBUTING.md`, "The simulator firewall" |
| Values written by vendor code, including what a register holds after vendor code or an application ran | not used for any row of the ledger; the S3 radio entry E232 used some and no longer holds them, see above | owner, 2026-12-01 and 2026-12-02 |
| The list of words that differ while the stock controller advertises, even as addresses without values | not produced, not used | owner, 2026-12-03 (issue #117, comment of that date) |
| Third-party reverse-engineering write-ups | not used for the Bluetooth blocks; the S31 capture engine address is the exception, see above | `CONTRIBUTING.md` |
| Register documentation of any other chip vendor | not an input. One such public document was consulted once, on 2026-12-03, after the E213 table and the E214 hunts existed; two experiments were designed from it and both found nothing. The owner ruled the source out the next day. The comparison and both experiments were removed from the repository, and no row of the ledger rests on it | owner, 2026-12-04 |

Why the last decision matters: such a list would say where the vendor's code writes during advertising. Finding the
transmit path without it means every word in that path is found by our own writes and their effect, and the search steps
are all in the ledger.

## Where vendor code runs, and what is taken from it

| vendor code | why it runs | what is recorded | what is not |
|---|---|---|---|
| Vendor PHY library, through `esp_phy_enable` in `fw/poke` | a radio that is switched on, so the effect of our own write to a command bit can be seen | that the call returns; which words change when **we** write a command bit afterwards (addresses); values only for the MAC block, which the call leaves at its reset default (checked in E213, part 4 of the probes file) | anything the library wrote |
| Stock ESP-IDF v6.1 `bleprph` and a scanner on the stock controller | is this board's radio alive at all | PDU counts, addresses and signal levels on air (E211) | register state |
| Stock controller, then reset into the loader | does a chip reset restore the block | one count: 114 of 1024 baseband words differ from the reset default (E212), which shows a chip reset is not a block reset | which words, and their values; the capture is local only and no search step was taken from it |

## Ledger

Board for every row: ESP32-C5 rev v1.0, MAC 10:bd:a3:c8:74:34, 48 MHz crystal, core revision unknown.

| fact | entry | how it was learned | state the block was in | tool or script | raw output | commit |
|---|---|---|---|---|---|---|
| Baseband block at `0x600a2000`, reads zero until `CLK_BT_APB_FO` | E199 | all 64 blocks of the modem window read from the host, one clock bit at a time | download mode | `tools/phy_poke.py` `btclk`, `page` | `docs/reference/e199-c5-window.txt`, `e199-c5-bt-gates.txt` | `5abe2ad` |
| Baseband default values and writable bits | E199, confirmed by E212 | each word written all ones and zero and read back; E212 shows the table equals the block after its four reset bits in all 1024 words | after `RST_BTMAC_APB`, `RST_BTMAC`, `RST_BTBB_APB`, `RST_BTBB` | `tools/phy_poke.py` `page`, `masks` | `docs/reference/e199-c5-bt-block.txt` | `5abe2ad`, `bfb09de` |
| Eight couplings between baseband words | E200 | 3686 bits toggled one at a time from our own firmware | module clock on; clock words not cold (said in E200) | `fw/poke`, `tools/fw_poke.py` | `docs/reference/e200-c5-fw.txt` | `5abe2ad` |
| Which reset bit restores which part of the baseband | E212 | 80 fully writable words inverted, one reset bit pulsed, words back at default counted | download mode, own writes only | `tools/phy_poke.py` `rstmap` | `docs/reference/e212-c5-bt-reset-map.txt` | `bfb09de`, `87261ef` |
| Three parts, compared with C6 and S31 | E212 | where writable masks repeat and where a date-like word sits; masks compared, not values | as E199 | read from the three tables | `docs/reference/e199-c5-bt-block.txt`, `e198-c6-bt-block.txt`, `e184-s31-modem-window.txt` | `bfb09de` |
| The board transmits and receives, about 30 dB low | E211 | sniffer counts and levels; the board's own scan reports | stock firmware, on air only | `tools/sniff.py`, `tools/cap.py` | `docs/reference/e211-c5-on-air.txt` | `bfb09de` |
| MAC block at `0x600a1000` | E213 | the two published MAC reset bits pulsed; the only block whose words change | module clock on, own firmware | `tools/trace/e213_mac_table.py` | `docs/reference/e213-c5-bt-mac-table.txt` | `df61f07` |
| MAC default values and writable bits (148 words) | E213 | each word written all ones and zero after the reset bits; 142 inverted words all return on `RST_BTMAC_APB` | after both MAC reset bits | `tools/trace/e213_mac_table.py` | `docs/reference/e213-c5-bt-mac-table.txt` | `df61f07` |
| `+0x538` and `+0x53c` are packet configuration | E213 | their reset values are the Core specification's CRC polynomial and advertising CRC initial value | reset default | table above, Core specification | same file | `df61f07` |
| Three mirrors inside and out of the MAC block | E213 | each of 2868 writable bits set alone, block watched, PHY off and on | reset default before each bit | `tools/trace/e213_follow.py` | `docs/reference/e213-c5-bt-mac-probes.txt` part 1 | `df61f07` |
| Four write-only command bits and their state words | E213 | all ones written to each word, then each bit of `+0x000`..`+0x03c` alone | reset default | `tools/trace/e213_strobe.py`, `e213_cmd_bits.py` | probes file parts 2 and 3 | `df61f07` |
| With the radio on, the two start bits switch front-end and baseband words | E213 | our write of one command bit, the modem window compared 20 ms later | vendor PHY enabled; MAC block at reset default | `tools/trace/e213_cmd_effects.py` | probes file part 4 | `df61f07` |
| Nothing counts in the MAC block; two counters elsewhere | E213 | two reads of the modem window 100 ms apart, idle and after each start bit | as above | `tools/trace/e213_live.py` | probes file part 6 | `df61f07` |
| A start bit alone does not receive | E213 | advertising access address written by us, five words stepped 0 to 100, either start bit | as above | `tools/trace/e213_rx_hunt.py` | probes file part 5 | `df61f07` |
| Interrupt status word as a detector | E214 | published address read at rest and after each experiment | own firmware | `tools/trace/e214_timer.py` | `docs/reference/e214-c5-probes.txt` part 1 | the commit that adds E214 |
| `0x600ad800` is a tick counter set by `TICK_CONF`, not the Bluetooth timer | E214 | rate over 1000 ms at three values of the published field written by us; four reset bits pulsed | own firmware, PHY off | `e214_timer.py`, `tools/fw_poke.py` | probes parts 1, 2 | the commit that adds E214 |
| Bluetooth timer block at `0x600a8400`; event matrix and low-power timer addresses | E214 | one published clock bit toggled by us, the modem window compared | own firmware, PHY off | `tools/trace/e214_clocks.py` | probes part 3 | the commit that adds E214 |
| Timer default values and writable bits | E214 | each word written all ones and zero after `RST_BLE_TIMER`; all 47 return on that bit | after `RST_BLE_TIMER` | `tools/trace/e214_ble_timer.py` | `docs/reference/e214-c5-ble-timer-table.txt`, probes parts 4, 5 | the commit that adds E214 |
| Start, stop, clear, capture; 1.5 MHz; three units | E214 | every word written, then a capture; rate against the tick counter | after `RST_BLE_TIMER` | `e214_timer_start.py`, `e214_timer_unit.py` | probes parts 6, 7 | the commit that adds E214 |
| No compare effect; the timer does not release a MAC start | E214 | 64 settings; MAC start commands with units running and stopped | after the reset bits | `e214_timer_compare.py`, `e214_mac_with_timer.py` | probes parts 8, 9 | the commit that adds E214 |
| The four bits that change what a start command does | E214 | each of 2868 writable MAC bits inverted alone before a start command, state and status words and the interrupt status compared | vendor PHY enabled; MAC block at reset default | `tools/trace/e214_start_bits.py` | probes parts 10, 11 | the commit that adds E214 |
| MAC interrupt enable, clear, pending words and which event follows which command | E214 | each enable bit alone, five command sequences | as above | `tools/trace/e214_events.py` | probes part 12 | the commit that adds E214 |
| The four MAC words that reach the radio on a start; `+0x508` 7 bits, `+0x50c` 5 bits | E215 | each of 148 writable MAC words inverted alone before our own start command; which words of three radio blocks end up different (addresses only), then every value of the two words | vendor PHY enabled; MAC block at reset default before each word | `tools/trace/e215_reach.py` | `docs/reference/e215-c5-probes.txt` parts 1 to 4 | the commit that adds E215 |
| Packet timeline: time from each command to each event word | E215 | CPU cycles counted by our firmware between its own write and the first read that shows the event (public calls `esp_cpu_get_cycle_count`, `esp_rom_get_cpu_ticks_per_us`) | as above | `fw/poke` command `u`, `tools/trace/e215_latency.py` | probes part 5 | the commit that adds E215 |
| The format words (`+0x514`, `+0x518`, `+0x534`), the start delay `+0x654`, `+0x800[31]` | E215 | each writable word, then each bit and field of the words that moved a time, written by us before the commands; times compared | as above | `e215_latency.py` `words`, `bits`, `field` | probes parts 6 to 8 | the commit that adds E215 |
| What each format word is | E215 | the measured steps (8 us per count, 1 us per count) read against the Core specification's LE 1M packet; marked inferred | none | Core specification | entry E215 | the commit that adds E215 |
| Packet read from RAM at `+0x844` plus `+0x830`; byte 1 is the length | E215 | our own buffer filled with a known byte, its address written to each of 60 words; `+0x844` picked for its reset default `3fc00000` and its 12 writable top bits (E213 table); then single buffer bytes changed | as above | `e215_latency.py` `pointer`, `tools/trace/e215_length.py` | probes parts 9, 10 | the commit that adds E215 |
| What a second packet needs; event `+0x108` | E215 | command sequences written by us, times and event words read | as above | `tools/trace/e215_repeat.py` | probes part 11 | the commit that adds E215 |
| The board is on air on the `+0x000` start; `+0x508` = 0 is channel 37's frequency | E216 | our own packets back to back; the sniffer's count of the room's weak advertisements per channel, 20 windows per value, against windows with nothing sent | vendor PHY enabled; MAC block at reset default plus our writes | `tools/trace/e215_air.py`, `tools/trace/e216_quiet.py` | `docs/reference/e216-c5-probes.txt` parts 1 to 3 | the commit that adds E216 |
| Access address in `+0x51c[31:8]` and `+0x524[7:0]` | E216 | the Core specification's advertising access address written in 256 ways; the sniffer's bad-CRC count per way; then the bytes of our own frames | as above | `tools/trace/e216_addr.py`, `e216_onair.py` | probes parts 6, 7, 10 | the commit that adds E216 |
| On air: the PDU as written and the specification's CRC | E216 | the sniffer's bytes with channel 37's whitening redone (Core specification), majority over 377 frames of ours | as above | `tools/trace/e216_onair.py` | probes part 10 | the commit that adds E216 |
| Whitening `+0x518[25]` and `+0x554`; bit order `+0x518[24]`; `+0x728[0]` | E216 | every writable MAC word and every bit of the format words inverted by us, the bytes on air compared; the sequence applied compared with the Core specification's | as above | `tools/trace/e216_whiten.py`, `e216_onair.py` | probes parts 10 to 12 | the commit that adds E216 |
| A valid advertisement on channels 37, 38, 39; `+0x508` in MHz above 2402; the level per value of `+0x50c` | E216 | frames of ours with a good CRC as the sniffer reports them, and their level, per value written by us | as above | `tools/trace/e216_adv.py`, parser of `tools/sniff.py` | probes parts 8, 9 | the commit that adds E216 |
| The `+0x004` start, its time-out `+0x854`, what sets `+0x13c` | E216 | command sequences and each word inverted by us; time to the end event counted on the chip | as above | `tools/trace/e216_rx.py`, `e216_window.py` | probes parts 4, 5 | the commit that adds E216 |
| Receive needs the baseband call (for weak senders only: E250) | E217 | ESP-IDF's public source: `bt.c` calls `esp_btbb_enable()` after `esp_phy_enable`; then our own count of packets received with and without the call, the baseband block reset each time | vendor PHY and baseband libraries through ESP-IDF's public calls; what they write is not recorded | `tools/trace/e217_rx.py` (`nobb`) | `docs/reference/e217-c5-probes.txt` parts 2, 3 | the commit that adds E217 |
| Receive enable `+0x530[0]` and receive pointer `+0x834` | E217 | every writable MAC word inverted by us with the address event awaited; each 20-bit word pointed at its own part of our RAM buffer | as above | `tools/trace/e217_find.py` | probes part 1 | the commit that adds E217 |
| The room's advertisements in our RAM on channels 37, 38, 39; `+0x130`, `+0x400`, `+0x40c`, `+0x860` | E217 | the CRC of the bytes in RAM computed as the Core specification says, against the chip's words; the packets against those an nRF Sniffer heard in the same run (counts only) | as above | `tools/trace/e217_rx.py` | probes part 4 | the commit that adds E217 |
| Send then receive, and receive then send, inside the 150 us of the specification through `+0x200` | E218 | our own writes of `+0x200` and `+0x830`; judged by the Bluetooth controller of a Mac scanning actively: its scan requests in our RAM (counts only), our response byte in its reports, and no such byte in control runs that do not send | vendor PHY and baseband libraries through ESP-IDF's public calls; what they write is not recorded | `tools/trace/e218_scan.py` | `docs/reference/e218-c5-probes.txt` | the commit that adds E218 |
| Gap of 106 to 107 us between two chained packets of ours | E218 | the period of the end event `+0x10c` timed on the chip for two packet lengths, minus the time on air the Core specification gives | as above | `tools/trace/e218_scan.py` | part 3 of the same file | the commit that adds E218 |
| An armed response can be kept or taken back by firmware at the end event of the request; advertising events on channels 37, 38, 39 | E219 | our own firmware command `a` (own writes of `+0x200`, `+0x830`, `+0x010`, `+0x508`, `+0x554`); its counts, and the reports of a Mac scanning actively, with a control run that cannot receive | vendor PHY and baseband libraries through ESP-IDF's public calls; what they write is not recorded | `fw/poke/main/main.c` (`advertise`), `tools/trace/e219_adv.py` | `docs/reference/e219-c5-probes.txt` | the commit that adds E219 |
| `+0x53c` is the CRC start value of a connection; the access address and channel words serve data channels; connection events received and replied to | E220 | our own firmware command `c`, written from the Core specification (Vol 6 Part B 4.5); the fields of a CONNECT_IND a Mac sent to our own advertiser; counts of events with a good CRC and of the central's sequence number advancing | vendor PHY and baseband libraries through ESP-IDF's public calls; what they write is not recorded | `fw/poke/main/main.c` (`connectable`), `tools/trace/e220_conn.py` | `docs/reference/e220-c5-probes.txt` | the commit that adds E220 |
| Without the baseband call only a strong sender is received; `+0x82c`, `+0x844`, `+0x8a0`, `+0x8a8` each bring weak ones back; words that stop receive | E250 | each of 152 writable baseband words written by us from the reset default, packets counted by sender on the chip; interleaved turns with the default and a control word | vendor PHY enabled, baseband block at reset default; the vendor baseband call only as the last arm, nothing read after it from that block | `tools/trace/e250_bb.py` | `docs/reference/e250-c5-baseband-probes.txt` | the commit that adds E250 |
| Answer gap on air against `+0x650[9:0]`; output level against `+0x50c` and every baseband word; receive with our own write against the call | E252 | our own writes, judged by an nRF Sniffer's levels and time stamps | vendor PHY enabled, baseband block at reset default; the vendor baseband call only as a last arm, nothing read after it from that block | `tools/trace/e252_gap.py`, `e252_level.py`, `e252_rx.py` | `docs/reference/e252-c5-sniffer.txt` | the commit that adds E252 |
| C6: the four baseband settings that replace the vendor baseband call: `+0x00c[29:24]`, `+0x008[19]`, `+0x050[9]`, `+0x8c8[31:16]` | E253 | each writable baseband word written by us alone; judged by packets received on the chip, our packets at the nRF Sniffer, requests of a scanning Mac | vendor PHY enabled; what it left in a word was put back after each test without being printed or kept; the vendor baseband call only as a control arm, nothing recorded after it | `tools/trace/e253_c6.py`, `e253_turn.py`, `e253_weak.py`, `e252_level.py`, `e252_rx.py` | `docs/reference/e253-c6-probes.txt`, `e253-c6-bt-baseband-table.txt` | the commit that adds E253 |
| C5 detection threshold `+0x8a0[21:16]`; C6 `+0x8c0` | E255 | our own writes, judged by packets from our other board at a level we set | vendor PHY enabled, our own writes after it; the vendor baseband call only as a control arm, nothing read from the block after it | `tools/trace/e255_rx_level.py` | `docs/reference/e255-c5-detection-threshold.txt`, `e255-c6-detection-threshold.txt` | the commit that adds E255 |
| Which MAC words stop or change a working link; `+0x850`, `+0xb20` | E256 | every writable word written by us, judged by packets to and from our other board | vendor PHY enabled, our own writes after it | `tools/trace/e256_mac_words.py` | `docs/reference/e256-c5-mac-words.txt` | the commit that adds E256 |
| Link encryption at `+0x700..+0x730`, check result `+0x72c`, `+0x860[5]` | E257 | bytes on air against AES-CCM of the Core specification (Vol 6 Part E) computed on the host | vendor PHY enabled, our own writes after it | `tools/trace/e257_ccm.py`, `e257_mic.py` | `docs/reference/e257-link-encryption.txt` | the commit that adds E257 |
| PHY selection `+0x510[3:0]`, `+0x514` preamble and coding fields | E258 | time on air against the Core specification (Vol 6 Part B 2), packets received by our other board and by an nRF Sniffer | vendor PHY enabled, our own writes after it | `tools/trace/e258_mode.py`, `e258_phys.py`, `e258_sniffer.py` | `docs/reference/e258-phy-modes.txt` | the commit that adds E258 |
| Eight access addresses, device address filter `+0x600..+0x640`, chain bits 7:4 | E259 | our own writes, judged by our other board and by words that change | vendor PHY enabled, our own writes after it | `tools/trace/e259_rest.py` | `docs/reference/e259-addresses-and-chain.txt` | the commit that adds E259 |
| Signal level `+0x548`, events `+0x11c`, `+0x13c`; `BTBB+0x82c[11:0]` | E261 | our own writes, judged by the level our other board sends at | vendor PHY enabled, our own writes after it; the vendor baseband call only as a control arm, after it only the event words and `+0x548` are read | `tools/trace/e261_rssi.py`, `e261_enable.py`, `e261_bits.py`, `e261_levels.py`, `e261_c6_call.py` | `docs/reference/e261-signal-level.txt` | the commit that adds E261 |
| C6 MAC block: reset values, writable bits, address slots and filter | E262 | block read after its reset bits, own writes, own firmware | clock on, PHY off for the table; as E259 for the rest | `tools/trace/e213_mac_table.py`, `e259_rest.py` | `docs/reference/e262-c6-bt-mac-table.txt`, `e262-c6-addresses-and-chain.txt` | the commit that adds E262 |
| C6: packet timeline, format fields, interrupts, resets, timer block, output level, gap register, every baseband and MAC word on a working link | E263 | our own writes; event times counted on the chip, packets to and from our other board, levels at an nRF Sniffer, the CRC against the Core specification (Vol 6 Part B 3.1.1) | vendor PHY enabled for the link tests, our own writes after it; a baseband word's earlier content is put back without being printed | `tools/trace/e263_c6_words.py`, `e263_c6_rest.py`, `e213_cmd_bits.py`, `e214_*.py`, `e215_*.py`, `e216_window.py`, `e252_level.py`, `e258_mode.py` with `POKE_CHIP=esp32c6` | `docs/reference/e263-c6-probes.txt`, `e263-c6-words.txt`, `e263-c6-ble-timer-table.txt` | the commit that adds E263 |
| C6 Wi-Fi MAC: receive list `+0x084`, `+0x080`, receive layout; transmit `+0xd6c`, `+0x1488`; done bit `+0xc44[7]` | E264 | our own writes with null arms, judged by a C5 with stock ESP-IDF. **Which words to try came from an access log of the stock driver on the simulator** (written down in issue #68, 2026-12-23), a source the Bluetooth rows do not use; no value from that log is recorded | vendor PHY in RF-test receive (ESP-IDF's public calls) | `fw/poke`, `fw/wifipeer` | local (`c6-wifi-*.txt`): the files hold values from that log | the commit that adds E264 |
| C6: gap word `+0x650[9:0]`; resets before the PHY library | E267 | our own writes, judged by a Mac as scanner and central | vendor PHY enabled, our own writes after it | `tools/trace/e267_turn.py` | not kept | the commit that adds E267 |
| C6 analog bus clock select, RF power bits, synthesiser blocks 0x62 and 0x63 (search, forced codes), blocks 0x6B and 0x67 at rest | E243 | our own reads and writes over the analog bus from the host; the clock select bit named by ESP-IDF's published `regi2c_ctrl_ll_master_configure_clock()` | download mode after a bridge reset, no firmware; synthesiser and 0x6B powered by us from off. An application had run before the reset: the bytes of 0x66 and 0x6D are not recorded | `tools/phy_poke.py`, `tools/trace/e243_bus.py`, `e243_synth.py` | `docs/reference/e243-c6-*.txt` | the commit that adds E243 |
| 802.11 station (`fw/openwifi/main/sta.c`) | E265 | IEEE 802.11-2020 | none: no hardware | `tests/host/test_sta.c` | none | the commit that adds E265 |
| WPA2-PSK station (`fw/openwifi/main/wpa.c`) | E266 | IEEE 802.11-2020 clause 12.7; cryptography from `wpa_supplicant` (BSD licence, ESP-IDF v5.4.4) | none: no hardware | `tests/host/test_sta.c`, `tools/trace/e266_ccmp_check.py` | none | the commit that adds E266 |

ESP32-S31 rows. Board: Korvo-1, ESP32-S31 rev v0.0, 40 MHz crystal.

| fact | entry | how it was learned | state the block was in | tool or script | raw output | commit |
|---|---|---|---|---|---|---|
| MAC block at `0x20101000`; default values and writable bits | E234 | the C5's place in the window tried first; the two Core specification constants of E213 at the same offsets; each word written all ones and zero | after both MAC reset bits | `tools/trace/e234_s31_mac_table.py` | `docs/reference/e234-s31-bt-mac-table.txt` | the commit that adds E234 |
| Command, event and chain words | E234 | bit 0 and all ones written to every word that holds nothing, the block compared; each writable word inverted before our own start | vendor PHY enabled; MAC block at reset default | `e234_s31_mac_table.py`, `e234_s31_start.py`, `e234_s31_restart.py` | table file, `docs/reference/e234-s31-bt-mac-probes.txt` | the commit that adds E234 |
| Packet address in 4-byte words, upper part in `+0x074` | E234 | our own buffer's length byte against the time to the end event, address written in bytes and in words | as above | `e234_s31_start.py` | probes file | the commit that adds E234 |
| CRC good, CRC bad, CRC received | E234 | the CRC of the bytes in RAM computed as the Core specification says, against every word that changed on a receive | as above, `esp_btbb_enable()` called | `e234_s31_rx.py` | probes file | the commit that adds E234 |
| Advertising, scan response, connection events, a held connection | E234, E235 | our own firmware; the reports and the GATT reads of a Mac, with the board in reset as the control | as above | `experiments/c6adv`, `fw/poke` command `c`, `experiments/s31conn` | probes file, `docs/reference/e235-s31-connection.txt` | the commit that adds E234 |
| ESP32-S3: a leftover event end puts every later event an interval late | E237 | our own controller, one wait skipped on purpose, raw interrupt word and wait times recorded | our controller running | temporary code, described in the entry | `docs/reference/e237-s3-leftover-event-end.txt` | the commit that adds E237 |
| ESP32-S3: calibration result registers against a live receiver; DC and I/Q correction switches in `+0x104`, `+0x110`, `+0x07c` | E244 | our own values written, judged by statistics of the samples the capture engine of E225 stores | vendor PHY and its receive test running; what a register held before is restored and not recorded | `fw/poke` command `g`, `tools/trace/e244_cal.py`, `e244_table.py` | `docs/reference/e244-s3-*.txt` | the commit that adds E244 |

Labels in the entries carry their own weight: `MEASURED` is a row above, `INFERRED` (the address list at `+0x600`, the
timed entries at `+0x9a0`, "baseband" and "MAC" as names) is a reading of a measured table and is not used as a fact
until an experiment tests it.

## Open provenance items

- `docs/reference/e198-c6-bt-block.txt` (C6) and `e184-s31-modem-window.txt` (S31) were read as found, not after the
  block's reset bits. Only their writable masks are used here. Their values are not used until the tables are read
  again after the reset bits on an attached board (issues #109 and #65).
- E200's clock words were not in the cold state. The couplings do not depend on a value, but the run has not been
  repeated from a power-on reset.
- The test side of generation 2 (`tools/conformance_c5.py`, PR #94) was written from the Core specification and public
  ESP-IDF documentation by a separate agent that did not read `components/`, `main/` or any model source. Its record
  belongs in that PR.

## What backs this record

- **The scripts.** Every row can be run again on a C5 with `fw/poke` flashed. A row that does not reproduce is wrong and
  is removed with the fact it carried.
- **The raw files.** Each has a header with the board, the date, the tool line and the reset state.
- **The history.** The commits above are dated, and each adds the raw file with the entry that reads it.
- **The local captures.** Runs are kept by date outside the repository, including the ones that may not be published.
- **The working sessions.** Their transcripts are kept by the owner outside the repository.

A vendor binary was looked at for the document named under "Inputs used once". What this record shows is that no
fact in the ledger needs it.
