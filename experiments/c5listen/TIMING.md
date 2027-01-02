# ESP32-C5 channel requests and analog command memory

**The C5 can execute an explicit analog write without prior PHY startup.**
All 64 I²C1 burst slots changed block `0x63` offset 5 in both directions.
With the same commands loaded, a manual channel request and automatic RX
left the byte unchanged at the sampled endpoints. Directly staging both
bytes before RX gave the requested word at READY in 1,440/1,440 windows.
There were no address matches.

[Memory measurements](../../docs/reference/c5-rx-memory.txt) ·
[Timing measurements](../../docs/reference/c5-rx-timing.txt) ·
[Earlier marker tests](GAIN.md#power-on-and-two-usb-reloads)

## Conditions

One ESP32-C5 v1.0, 48 MHz crystal, 240 MHz CPU setting. These were RAM
reloads through native USB after the earlier power-on experiment.
The recorded ROM and RAM reset reasons were `15` and both power readings
were `0C000000`. They are not independent power cycles. No image called
PHY startup or linked an allocated libphy.a section. The probes used
`PMU_RF_PWC = EC000000` during the tests, with TXRF off. No vendor writes
or packet contents were recorded.

## I²C1 burst commands

The [C6 command experiment](https://github.com/simantic-dev/esp-open-radio/pull/321)
suggested the slot addresses. ESP-IDF v6.1.1
[phy_common.c](https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_phy/src/phy_common.c)
supplies the C5 range encoding. We tested these inputs on the C5.

| Register or input | Use in this experiment |
|---|---|
| `0x600AFC00 + 4 × i`, i = 0…63 | Store `(data << 16) \| (offset << 8) \| 0x63` and check readback |
| `0x600AF810` | Write `0x80000000 \| (last << 22) \| (first << 16)`, wait 100 µs, clear, wait 20 µs |
| `0x600AF814[0]` | High before and after all single-slot commands. A high sample alone cannot indicate a new completion |
| `0x600AF81C[23:0]` | Select 4 (`FFFFEF`) for the direct marker writes and readbacks |
| `0x600AF804` | Software command register, distinct from command memory |

[BURST](main/burst.h) stored `660563` in one slot at a time from 0 to 63,
then `670563` from 63 to 0. Each trial began with the opposite byte
written directly. Manual channel control used `5400004E` and a bit 17
pulse. After a separate reset and marker write, automatic RX used
BTMAC input 78 and complemented access address. Both requests completed.
The manual sample, READY and post-disable samples retained the initial
byte in 128/128 trials. Under channel reset we rewrote that initial
byte, set both range endpoints to the selected slot and tested bit 31
low then high. With bit 31 low all 128 retained the marker. With it high
all 128 read the slot byte instead. Each slot was restored.

### Two bytes through READY

[STAGE](main/stage.h) used slot 0 for offset 4 and slot 1 for offset 5,
then wrote `80400000` to the burst control. Each group reads back the
pair and its +32 alias, then opens 40 windows on one advertising channel.
The digital result was BTMAC input + 4, giving 4, 28 and 82.
The two test series use the low 16 bits of `floor(code × 65536 / d)`.
60 comes from the C6 comparison. 72 scales that test input by the
48/40 crystal ratio. Neither is an established C5 divider.

| Groups | Input | Channel 37 | 38 | 39 | Address | Windows per image |
|---|---|---|---|---|---|---:|
| 0, 5 | Entry pair | 6667 | 6667 | 6667 | Ordinary | 480 |
| 1 | d = 60 | 1111 | 7777 | 5DDD | Ordinary | 240 |
| 2 | d = 72 | 0E38 | 638E | 238E | Ordinary | 240 |
| 3 | d = 60 | 1111 | 7777 | 5DDD | Complemented | 240 |
| 4 | d = 72 | 0E38 | 638E | 238E | Complemented | 240 |

Each image ran groups 0–5 on 37–39, then reversed both orders. In the
first image all pre-RX and READY samples agreed. The second image added
`staged`, a count of READY pairs equal to the exact word requested.
All 36 groups returned 40. Across both images DONE was high at READY
and END and low after disable. None of the 1,920 ordinary or 960
complemented windows matched an address. Readback cannot establish
oscillator frequency, lock or ADC activity.

## Channel-frequency memory

[modem_lpcon_reg.h](https://github.com/espressif/esp-idf/blob/v6.1.1/components/soc/esp32c5/include/modem/modem_lpcon_reg.h)
names `0x600AF038[0]` CHAN_FREQ_MEM_EN and `0x600AF01C[4]` CLK_FE_MEM_FO.
We held channel reset low throughout the temporary patterns.

- [BANK](main/bank.h) compared reads with the selector clear, set and
  clear again. At offsets `E000–EFFF` relative to `0x600A0000`, 1,021
  of 1,024 words changed and all 1,024 returned to their first read.
  This repeated with the clock force bit clear, set and clear. A slot-0
  marker at `0x600AFC00` was visible there and at FC00 + 100, 200 and
  300 hex in both selector states. Only slot 0 was tested for aliases.
- The first width attempt stopped when 103 reads differed after
  restoration. With the clock forced on, repeated scans **without any
  writes to the window** also varied. In the two runs that recorded
  locations, the first 832 stayed stable. In the final 192 positions,
  192 and 191 respectively changed at least once in twelve rereads.
  We exclude that tail from the pattern test.
- [WIDTH](main/width.h) wrote zero, all ones, then the low and high
  parts of the index in separate passes, ascending and descending.
  At `0x600AE000 + 4 × i` for i = 0…831 the selected reads returned
  00, FF, i & 255 and i >> 8 respectively. All 6,656 checks passed.
  With the selector cleared all 6,656 reads were zero. The last
  selected address tested was `0x600AECFC`. All 832 original bytes
  matched after restoration. The [follow-up RX test](TABLE.md) selects
  records at starts 0, 6 and 12.

## Separating hardware timing from software reads

[TIMING](main/timing.h) varies SCL pulse duration codes from
[i2c_ana_mst_reg.h](https://github.com/espressif/esp-idf/blob/v6.1.1/components/soc/esp32c5/include/modem/i2c_ana_mst_reg.h).
Both control registers began at `42` hex. The table gives median CPU
cycles from `rdcycle`, including MMIO and polling overhead. The software
column includes selection, reading offset 5 and restoring the selector.
Manual and RX measure from initiating the operation to observing DONE.

| Hardware `0x600AF82C[5:0]` | Software `0x600AF828[5:0]` | Trials | Software read | Manual | RX |
|---:|---:|---:|---:|---:|---:|
| 2 | 2 | 144 | 492 | 11,382 | 11,872 |
| 4 | 2 | 144 | 492 | 16,950 | 17,608 |
| 8 | 2 | 144 | 492 | 28,086 | 29,104 |
| 2 | 4 | 144 | 654 | 11,382 | 11,872 |
| 2 | 8 | 144 | 1,014 | 11,382 | 11,872 |

Each timing pair crossed four `0x600A0034` words (0, 180, 3160, 20E0
hex) and three selector states (FFFEFF, FFFFEF, FFFFFF), six repeats
in each order. The direct read temporarily selects block 0x63. The
channel operations run with the test selector restored.

COUNT tested a baseline, each bit at `0x600A0024` and bits 7–16 of
`0x600A001C` individually. STEPS tested bit 0 at `0x600AF038`, every
bit at `0x600A0034` and `0x600A002C`, and bits 16–31 at `0x600A0020`.
Both used hardware durations 2 and 8. Manual cycle counts were constant
within each image and duration. Across TIMING, COUNT and STEPS, all
2,088 paired trials kept `6666` after the manual request and `6667`
at READY. Automatic trials used channel 39 with a complemented address.

### Reading during a request

[OVERLAP, START and QUIET](main/overlap.h) issue a direct read at
201 delays, stepping by 60 CPU cycles for hardware code 2 and 150 for
code 8. Software duration stays at 2. Probe order is ascending delay
with control first, then descending delay with request first. Each
pair uses low bytes 66 then 67 hex. The swapped run reverses these.
All 16,080 direct reads across the five images returned the expected
marker. The per-trial fields are the actual issue time, read duration,
elapsed time after the optional DONE wait, DONE before and after the
read and the observed byte. The elapsed time is not a timestamp of
the DONE edge when the read finishes after DONE.

![Direct read timing at two hardware pulse settings](timing.svg)

The plot uses the first marker in the ascending QUIET sweep. Each line
joins 201 individual samples. The horizontal scales differ.

Count a jump when read duration increases by more than 180 CPU cycles
between adjacent samples sorted by requested delay. This is a descriptive
threshold. Each cell lists forward first/second byte, then reverse
first/second byte.

| Image | Request, code 2 | Request, code 8 | No request, each code |
|---|---|---|---|
| OVERLAP, manual | 31/31, 31/31 | 31/32, 31/31 | 0/0, 0/0 |
| START, automatic | 32/32, 32/28 | 32/32, 32/30 | 0/0, 0/1 |
| Same binary repeated | 32/32, 32/28 | 32/32, 32/30 | 0/0, 0/1 |
| START with bytes swapped | 32/32, 32/28 | 32/32, 32/30 | 0/0, 0/1 |
| QUIET, automatic | 32/32, 32/32 | 32/32, 32/32 | 0/0, 0/0 |

The reverse-sweep variation followed read position across the swap.
QUIET used a FreeRTOS critical section from just before the start
timestamp through the second DONE sample. It ended before the DONE
wait. The jumps establish a repeatable timing dependence. They do
not count confirmed bus transactions or identify command contents.

## Reproduce

Use the [C5 ROM reload procedure](README.md#reproduce-the-three-entries)
on a dedicated C5 after [power removal](README.md#listening-after-power-removal).
Keep the board out of the installed app. Build from this directory
with ESP-IDF v6.1.1. For each probe wait for DONE, then return to ROM
before loading another with esptool 4.12.0.

```sh
for probe in TIMING COUNT STEPS OVERLAP START QUIET BURST BANK WIDTH STAGE; do
    idf.py -B "build-$probe" -D IDF_TARGET=esp32c5 -D PHY_CONTROL=OFF \
        -D COLD_RX=ON -D REVERSE=OFF -D RX_PROBE="$probe" build
done
idf.py -B build-swap -D IDF_TARGET=esp32c5 -D PHY_CONTROL=OFF \
    -D COLD_RX=ON -D REVERSE=ON -D RX_PROBE=START build
python ../../tools/trace/c5_listen.py --cold PORT build-TIMING/c5listen.bin
python3 check_timing.py
python3 check_memory.py
```

Replace PORT and the image path for each run. Run START twice,
then use build-swap before QUIET. Logs keep the stopped WIDTH attempt
and intermediate width and staging formats. The current source uses
the final WIDTH and STAGE checks. Binary hashes identify the measured
builds. Compiler layout and interrupt timing can affect cycle counts.
