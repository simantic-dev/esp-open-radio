/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Register poke server (issue #52): the host-side tools/phy_poke.py at chip speed, with the radio able to be on. Builds for any
 * ESP-IDF target; first used on the ESP32-S31 (E193).
 * Measurement instrument. Normally links the vendor PHY library (esp_phy), as experiments/phyup does.
 * The C6 no-PHY RAM build omits p, e and x. The basic RAM build uses p 1 / p 0 for Wi-Fi PHY enable / disable
 * without NVS and l OFFSET REVERSE for bounded receive tests (experiments/c6bb/CHANNEL.md).
 * One command per line on the console UART, hex arguments, one reply line each:
 *   r ADDR N          N words from ADDR                      -> "R addr w0 w1 ..."
 *   w ADDR VALUE      write a word                           -> "W addr value-read-back"
 *   d ADDR N MS       N words, wait MS (decimal), read again -> "D addr+off before after ..." for each word that changed
 *   t ADDR VALUE BASE N MS   snapshot N words at BASE, write VALUE to ADDR, wait MS, compare, write the old value back
 *                     -> "T addr+off before after ..." for each word of the range that changed (ADDR itself left out)
 *   b                 address of a 4 KB zeroed buffer in RAM -> "B addr"
 *   m [b]             modem clocks on for the Wi-Fi module, or with b the Bluetooth module  -> "M ok"
 *   p [b]             nvs_flash_init + esp_phy_enable(WIFI), or with b (BT)                 -> "P calling" then "P returned"
 *   e                 esp_btbb_enable(): ESP-IDF's public call that initialises the Bluetooth baseband (vendor library; what it
 *                     writes is not recorded), after p b. Receive on the C5 needs it (E217)      -> "E returned"
 *   z                 one second of deep sleep: the modem's power domain goes off, so every radio block starts cold (a chip reset
 *                     leaves what earlier firmware put there). No reply; the port goes away and the banner comes again
 *   k BASE            survey of the 1024 words at BASE, all on the chip: writable bits ("K +off writable mask"), then every word
 *                     zeroed and each written all ones alone ("F +off <- ffffffff: +off before->after; ..."), then "K done"
 *   u WADDR VALUE ADDR MASK   write VALUE to WADDR, then count CPU cycles until (word at ADDR & MASK) is non-zero, at most 100 ms
 *                     -> "U cycles value-read cycles-per-us"; cycles 0 means it never was (E215: how long after a command an event comes)
 *   s COUNT ADDR VALUE US [ADDR VALUE US ...]   COUNT times: each write (up to 4), then a wait of US microseconds (hex) after it
 *                     -> "S count writes" (E215: packets back to back, at a rate the console cannot reach)
 *   a COUNT MS        ESP32-C5 (E219) and ESP32-S31. COUNT scannable advertising events MS apart (plus 0 to 9 ms), each on channels 37, 38
 *                     and 39, all on the chip: the PDU at the buffer of b, a receive after it, and the PDU at buffer + 0x100 as
 *                     the response if and only if what arrived is a SCAN_REQ with a good CRC whose AdvA is ours. The host sets
 *                     up the MAC block first.     -> "A sent S requests Q responses R other O none N late L turn MIN..MAX us"
 *                     (turn: from the end event of the request to the end event of our response, on the chip)
 *   c COUNT MS EVENTS ESP32-C5 (E220), C6 and ESP32-S31 (E234). Up to COUNT connectable advertising events as for a, without the response; after a
 *                     CONNECT_IND to us up to EVENTS connection events, an empty PDU of ours after each packet of the central.
 *                     -> lines "c ..." (the CONNECT_IND's parameters, new packets by LLID, per channel), then "C advertisements N events E seen S good G replies R"
 *   g N [DIV]         ESP32-S3 (E244). One capture of N words (at most 16380) by the capture engine of E223 and E225 into the reserved
 *                     bank, divider DIV, and its statistics computed on the chip, with a word read as E225 found it ([9:0] I, [19:10] Q,
 *                     [27:20] gain index, [31:28] flags). r1, r2, r4, r8 are the sums of z[n] * conj(z[n-k]), real then imaginary.
 *                     -> "G done n sumI sumQ sumII sumQQ sumIQ gmin gmax gsum flagged railed r1 r1 r2 r2 r4 r4 r8 r8"; the words stay in the bank
 *                     C6 with POKE_C6_CAPTURE (E273): same arithmetic on candidate fields, not calibrated gain or flags.
 *                     N=1..3ffc, DIV=0..3, clock mux 1. "G error ..." on invalid request or unverified capture.
 *   g N DIV STEP      (E247) the same, and five more numbers for a narrow signal near the frequency STEP (phase per sample in 2^-32 turns):
 *                     the samples turned back by STEP and summed over segments, then the sum of S[k] * conj(S[k-1]) for segments of 64
 *                     (real, imaginary) and of 1024 (real, imaginary), and the sum of |S[k]|^2 of the 1024-sample segments
 *   i BLOCK REG [VALUE]   ESP32-S3 (E246) and ESP32-C6 (E247). One analog-bus transaction on the chip, as tools/phy_poke.py does it from the host (E178): a
 *                     write if VALUE is given, then a read.   -> "I value"
 *   n [N]             ESP32-S3 (E248). One capture of N words (default 2048) and what tells a converter that delivers from one that does
 *                     not: how many words differ from the one before in I or Q, how many of those by 12 counts or less in all
 *                     (noise moves a little, a gain step moves a lot), the range and sum of I and Q, the range of the gain index
 *                     -> "N n changed small minI maxI minQ maxQ sumI sumQ gmin gmax"
 *   v ADDR [N]        ESP32-S3 (E248). Each bit of the word at ADDR inverted alone, the capture of n after 2 ms, the bit put back
 *                     -> 32 lines "V bit held changed small minI maxI minQ maxQ sumI sumQ gmin gmax", then "V done"
 *   y BLOCK REG [N]   ESP32-S3 (E248). The same for the 8 bits of one analog register -> 8 lines "Y bit ...", then "Y done"
 *   j                 ESP32-S3 (E246) and ESP32-C6 (E247). Every analog block read once: registers 0..15 (C6: 0..31), and 0..63 of block 0x67 -> "J 61:hex.. 62:hex.. ..."
 *   h CHAN [N] [SYMBOLS]   ESP32-C6 (E249). Energy on an IEEE 802.15.4 channel (11..26: 2405 + 5 (CHAN - 11) MHz, about 2 MHz wide) by ESP-IDF's
 *                     open-source driver (esp_ieee802154_energy_detect; the vendor PHY is started by the driver). Build with
 *                     -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.ed": the driver in, the RF test calls (x) out: N readings (hex, default 8)
 *                     of SYMBOLS x 16 us each (hex, default 8), in dBm as the driver reports them -> "H chan p0 p1 ..."; CHAN 0 leaves the channel as it is
 * Built with -DPOKE_AUTO=2 (C5, C6) it runs the set-up of tools/trace/e220_conn.py and command c three times at boot.
 * Built with -DPOKE_AUTO=1 it runs m and k on the chip's Wi-Fi MAC block at boot, for a run with no console input (a simulator).
 * A read of a clock-gated block faults; the chip reboots and prints the banner "POKE ready <target>" again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "nvs_flash.h"
#include "esp_phy_init.h"
#include "soc/soc_caps.h"
#if SOC_MODEM_CLOCK_IS_INDEPENDENT
#include "esp_private/esp_modem_clock.h"
#define CLOCKS(bt) modem_clock_module_enable((bt) ? PERIPH_BT_MODULE : PERIPH_WIFI_MODULE)
#else   // C3, S3: the clock words live in SYSCON; ESP-IDF's open-source calls for them
#include "esp_private/periph_ctrl.h"
#define CLOCKS(bt) do { esp_wifi_bt_power_domain_on(); wifi_bt_common_module_enable(); if (bt) periph_module_enable(PERIPH_BT_MODULE); else wifi_module_enable(); } while (0)
#endif
#include "soc/periph_defs.h"
#if CONFIG_ESP_PHY_ENABLE_CERT_TEST   /* off in the build for command h: the test library and the 802.15.4 driver define the same names */
#include "esp_phy_cert_test.h"
#endif
#include "esp_cpu.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"

#if CONFIG_IDF_TARGET_ESP32S3
#include "heap_memory_layout.h"
SOC_RESERVE_MEMORY_REGION(0x3fcd0000, 0x3fce0000, capture);   /* E223: a RAM bank the capture engine may be given */
#endif

#if CONFIG_IDF_TARGET_ESP32S31
#include "heap_memory_layout.h"
SOC_RESERVE_MEMORY_REGION(0x2f040000, 0x2f060000, capture);   /* E227: the RAM the data dump block writes */
#endif

#if CONFIG_IEEE802154_ENABLED
#include "esp_ieee802154.h"
static volatile int ed_power;
void esp_ieee802154_energy_detect_done(int8_t power) { ed_power = power; }
#endif

#define RD(a) (*(volatile uint32_t *)(uintptr_t)(a))
#if POKE_C6_CAPTURE
#if !CONFIG_IDF_TARGET_ESP32C6 || !CONFIG_APP_BUILD_TYPE_RAM || CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE || POKE_AUTO || CONFIG_IEEE802154_ENABLED
#error "POKE_C6_CAPTURE requires a C6 RAM build with sdkconfig.c6capture"
#endif
#include "heap_memory_layout.h"
#include "soc/hp_system_reg.h"
#include "modem/modem_syscon_reg.h"
SOC_RESERVE_MEMORY_REGION(0x40840000, 0x40860000, capture);
extern char _heap_start;

/* E272-C6. Use only the reserved bank. DONE alone also fires with no SRAM assigned. */
static int c6_capture(volatile uint32_t *bank, uint32_t n, uint32_t ctl)
{
    const uint32_t mark = 0xa5a0055a, trigger = 1u << 19, done = 1u << 18;
    uint32_t owner = RD(HP_SYSTEM_SRAM_USAGE_CONF_REG);
    if ((uintptr_t)&_heap_start > (uintptr_t)bank || (owner & 0x10f00)) return 0;
    uint32_t clk = RD(MODEM_SYSCON_CLK_CONF_REG), force = RD(MODEM_SYSCON_CLK_CONF_FORCE_ON_REG);
    RD(MODEM_SYSCON_CLK_CONF_REG) = clk | MODEM_SYSCON_CLK_DATA_DUMP_EN | MODEM_SYSCON_CLK_DATA_DUMP_MUX;
    RD(MODEM_SYSCON_CLK_CONF_FORCE_ON_REG) = force | MODEM_SYSCON_CLK_DATA_DUMP_FO;
    int ok = 0;
    if (RD(0x600a9020) == 0x02202221 && !(RD(0x600a9004) & 0x80000000u)) {
        RD(MODEM_SYSCON_MODEM_RST_CONF_REG) |= MODEM_SYSCON_RST_DATA_DUMP;
        RD(MODEM_SYSCON_MODEM_RST_CONF_REG) &= ~MODEM_SYSCON_RST_DATA_DUMP;
        for (uint32_t i = 0; i <= n; i++) bank[i] = mark;
        RD(0x600a9014) = 0xc2040;
        RD(HP_SYSTEM_SRAM_USAGE_CONF_REG) = owner | 1u << 10;
        RD(0x600a9008) = 15u << 15;
        RD(0x600a9004) = ctl;
        RD(0x600a9004) = ctl | trigger;
        uint32_t start = esp_cpu_get_cycle_count(), limit = 3000 * esp_rom_get_cpu_ticks_per_us();
        while (!(RD(0x600a9004) & done) && esp_cpu_get_cycle_count() - start < limit) ;
        ok = (RD(0x600a9004) & done) && (RD(0x600a9008) & 0x7fff) == n;
        RD(0x600a9004) = 0;
        RD(0x600a9008) = 0;
        RD(HP_SYSTEM_SRAM_USAGE_CONF_REG) = owner;
        if (bank[n] != mark) ok = 0;
        for (uint32_t i = 0; i < n && ok; i++) if (bank[i] == mark) ok = 0;
    }
    RD(MODEM_SYSCON_CLK_CONF_FORCE_ON_REG) = force;
    RD(MODEM_SYSCON_CLK_CONF_REG) = clk;
    return ok;
}
#if !POKE_C6_NO_PHY && !CONFIG_ESP_PHY_ENABLE_CERT_TEST
#include "c6_rx_fields.h"
#endif
#endif
static uint32_t snap[1024];
static uint32_t buf[1024];

#if CONFIG_ESP_PHY_ENABLE_CERT_TEST
#if CONFIG_IDF_TARGET_ESP32S31
#define X_CORE(k) ((k) == 'i' ? 0 : 1)   /* E231: the init stops the first core; the calls after it run under the console on the second */
#else
#define X_CORE(k) 0
#endif
static void xtask(void *arg)
{
    char *l = arg, *end; uint32_t c = strtoul(l + 3, &end, 10), r = strtoul(end, &end, 16), n = strtoul(end, &end, 10), m = strtoul(end, &end, 10);
    if (l[2] == 'i') { esp_wifi_power_domain_on(); esp_phy_rftest_config(1); esp_phy_rftest_init(); vTaskDelete(NULL); }   /* S31: on the first core */
    if (l[2] >= 'a') esp_phy_test_start_stop(3); else l[2] |= 0x20;   /* a capital letter leaves the start call out (E231: it stops the S31) */
    if (l[2] == 'b') esp_phy_bt_tx_tone(1, c, r);     /* x b K [POWER]: a tone at 2402 + 2K MHz by the Bluetooth test call */
    else if (l[2] == 'o') esp_phy_wifi_tx_tone(1, c, r);   /* x o CHAN [BACKOFF]: a single tone at the channel's centre (E229); BACKOFF in the call's own units */
    else if (l[2] == 'r') esp_phy_wifi_rx(c, r); else esp_phy_wifi_tx(c, r, 0, n, 1000, m);
    vTaskDelete(NULL);
}
#endif

#if CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32S3
#define WIFI_MAC_BASE 0x60033000u
#elif CONFIG_IDF_TARGET_ESP32S31
#define WIFI_MAC_BASE 0x20104000u
#else   // C6, C5
#define WIFI_MAC_BASE 0x600a4000u
#endif

static void survey(uint32_t base)
{
    for (uint32_t i = 0; i < 1024; i++) {
        uint32_t a = base + 4 * i, was = RD(a), hi, lo;
        RD(a) = 0xffffffff; hi = RD(a); RD(a) = 0; lo = RD(a); RD(a) = was;
        if (hi ^ lo) printf("K +0x%03" PRIx32 " writable %08" PRIx32 "\n", 4 * i, hi ^ lo);
    }
    for (uint32_t i = 0; i < 1024; i++) RD(base + 4 * i) = 0;
    for (uint32_t i = 0; i < 1024; i++) {
        int any = 0;
        for (uint32_t j = 0; j < 1024; j++) snap[j] = RD(base + 4 * j);
        RD(base + 4 * i) = 0xffffffff;
        for (uint32_t j = 0; j < 1024; j++) {
            uint32_t v = RD(base + 4 * j);
            if (j == i || v == snap[j]) continue;
            if (!any) printf("F +0x%03" PRIx32 " <- ffffffff:", 4 * i);
            printf("%s +0x%03" PRIx32 " %08" PRIx32 "->%08" PRIx32, any ? ";" : "", 4 * j, snap[j], v); any = 1;
        }
        RD(base + 4 * i) = snap[i];
        if (any) printf("\n");
    }
    printf("K done\n");
}

#if CONFIG_IDF_TARGET_ESP32C5 || CONFIG_IDF_TARGET_ESP32C6 || CONFIG_IDF_TARGET_ESP32S31
#include "esp_random.h"
#if CONFIG_IDF_TARGET_ESP32S31
/* the block is at the C5's place in the modem window; its command, event and chain words are elsewhere in it, the format words are not (E234) */
#define S31_OFF(o) ((o) < 0x040 ? (o) + 0x400 : (o) == 0x110 ? 0x450 : (o) == 0x13c ? 0x444 : (o) == 0x130 ? 0x470 : (o) >= 0x100 && (o) <= 0x10c ? (o) + 0x330 : \
                    (o) == 0x200 ? 0x4b0 : (o) == 0x844 ? 0x074 : (o))
#define BM(o) RD(0x20101000u + S31_OFF(o))
#define LOW(a) (((a) & 0x3fffff) >> 2)   /* the packet address: ten top bits, the rest in words */
#else
#define BM(o) RD(0x600a1000u + (o))   /* the Bluetooth MAC block; every offset and value below is from E214 to E218 */
#define LOW(a) ((a) & 0xfffff)
#endif
static int until(uint32_t off, uint32_t us)
{
    uint32_t t0 = esp_cpu_get_cycle_count(), lim = us * esp_rom_get_cpu_ticks_per_us();
    while (!BM(off)) if (esp_cpu_get_cycle_count() - t0 > lim) return 0;
    return 1;
}

/* Our packet at the buffer on channel 37 + ch, then a receive (+0x200 = 0xb, E218). 1 when the receive is starting. */
static int adv_then_receive(int ch)
{
    static const uint8_t freq[3] = { 0, 24, 78 };
    esp_rom_delay_us(20);   /* the caller's stop takes up to 10 us (E234) */
    BM(0x508) = freq[ch]; BM(0x554) = 0x40 | (37 + ch); BM(0x830) = LOW((uint32_t)(uintptr_t)buf);
    BM(0x104) = 0; BM(0x10c) = 0; BM(0x110) = 0; BM(0x130) = 0; buf[0x100] = 0;
    BM(0x200) = 0xb; BM(0x000) = 1;
    if (!until(0x10c, 2000) || !until(0x110, 200)) return 0;
    BM(0x104) = 0; BM(0x10c) = 0; return 1;
}

/* The chain word +0x200 does the turnarounds (E218): 7 written during the receive arms the response for whatever arrives. The
 * decision is ours: unless the packet is a request to us, the armed response is taken back with +0x010 before it is on air.
 * "late" counts the times a packet started all the same. */
static void advertise(uint32_t count, uint32_t ms)
{
    volatile uint8_t *tx = (uint8_t *)buf, *rx = (uint8_t *)buf + 0x400;
    uint32_t sent = 0, req = 0, rsp = 0, other = 0, none = 0, late = 0;
    uint32_t per = esp_rom_get_cpu_ticks_per_us(), tmin = ~0u, tmax = 0;   /* end event of the request to end event of the response */
    for (uint32_t i = 0; i < count; i++) {
        for (int ch = 0; ch < 3; ch++) {
            portDISABLE_INTERRUPTS();
            if (adv_then_receive(ch)) {
                sent++;
                BM(0x830) = LOW((uint32_t)(uintptr_t)buf + 0x100); BM(0x200) = 7;
                int end = until(0x10c, 600), match = end && BM(0x130) && (rx[0] & 0xf) == 3;
                for (int k = 0; match && k < 6; k++) match = rx[8 + k] == tx[2 + k];
                if (match) {
                    uint32_t t0 = esp_cpu_get_cycle_count(), ok; BM(0x200) = 3; BM(0x10c) = 0; req++; rsp += ok = until(0x10c, 1000);
                    uint32_t dt = (esp_cpu_get_cycle_count() - t0) / per;
                    if (ok) { if (dt < tmin) tmin = dt; if (dt > tmax) tmax = dt; }
                } else {
                    BM(0x200) = 1; BM(0x010) = 1; BM(0x104) = 0;
                    if (end) other++; else none++;
                    esp_rom_delay_us(600); late += BM(0x104) != 0;
                }
            }
            BM(0x200) = 1; BM(0x010) = 1;
            portENABLE_INTERRUPTS();
        }
        vTaskDelay(pdMS_TO_TICKS(ms + esp_random() % 10));
    }
    printf("A sent %" PRIu32 " requests %" PRIu32 " responses %" PRIu32 " other %" PRIu32 " none %" PRIu32 " late %" PRIu32 " turn %" PRIu32 "..%" PRIu32 " us\n", sent, req, rsp, other, none, late, rsp ? tmin : 0, tmax);
}

/* E220: connectable advertising until a CONNECT_IND to us arrives, then connection events as the Core specification lays them
 * out (Vol 6 Part B 4.5.1, 4.5.3, 4.5.8.2: channel selection algorithm #1, 4.5.9: acknowledgement). Per event a receive on the
 * event's channel with the connection's access address (+0x51c, +0x524) and CRC start value (+0x53c), opened 400 us before the
 * packet is due, and an empty PDU of ours armed after it (+0x200 = 7). No control PDU is answered: this is the radio side only. */
static void connectable(uint32_t count, uint32_t ms, uint32_t events)
{
    volatile uint8_t *tx = (uint8_t *)buf, *rx = (uint8_t *)buf + 0x400, *d = (uint8_t *)buf + 0x200;
    uint8_t ll[22], used[37], op[8] = { 0 }; uint32_t per = esp_rom_get_cpu_ticks_per_us(), t0 = 0, adv = 0, nop = 0;
    int got = 0, chsel = 0;
    for (uint32_t i = 0; i < count && !got; i++) {
        for (int ch = 0; ch < 3 && !got; ch++) {
            portDISABLE_INTERRUPTS();
            if (adv_then_receive(ch)) {
                adv++; BM(0x200) = 3;
                got = until(0x10c, 900) && BM(0x130) && (rx[0] & 0xf) == 5 && rx[1] == 34; t0 = esp_cpu_get_cycle_count();
                for (int k = 0; got && k < 6; k++) got = rx[8 + k] == tx[2 + k];
                for (int k = 0; got && k < 22; k++) ll[k] = rx[14 + k];
                chsel = rx[0] >> 5 & 1;
            }
            BM(0x200) = 1; BM(0x010) = 1;
            portENABLE_INTERRUPTS();
        }
        if (!got) vTaskDelay(pdMS_TO_TICKS(ms + esp_random() % 10));
    }
    if (!got) { printf("C no CONNECT_IND to us after %" PRIu32 " advertisements\n", adv); return; }
    uint32_t aa = ll[0] | ll[1] << 8 | ll[2] << 16 | (uint32_t)ll[3] << 24, winsize = ll[7], winoff = ll[8] | ll[9] << 8, interval = ll[10] | ll[11] << 8;
    uint32_t hop = ll[21] & 0x1f, nused = 0, unmapped = 0, nesn = 0, sn = 0, synced = 0, missed = 0;
    uint32_t seen = 0, good = 0, replies = 0, llid[4] = { 0 }, ev;
    static uint8_t evk[37], seenk[37]; memset(evk, 0, sizeof evk); memset(seenk, 0, sizeof seenk);
    for (int k = 0; k < 37; k++) if (ll[16 + k / 8] >> (k % 8) & 1) used[nused++] = k;
    BM(0x51c) = aa << 8; BM(0x524) = aa >> 24; BM(0x53c) = ll[4] | ll[5] << 8 | ll[6] << 16; BM(0x834) = LOW((uint32_t)(uintptr_t)buf + 0x400);
    uint32_t next = t0 + (1250 + winoff * 1250 - 400) * per, open = winsize * 1250 + 800;
    for (ev = 0; ev < events && nused && missed < (synced ? 50 : 8); ev++) {
        unmapped = (unmapped + hop) % 37;
        uint32_t k = (ll[16 + unmapped / 8] >> (unmapped % 8) & 1) ? unmapped : used[unmapped % nused];
#if CONFIG_IDF_TARGET_ESP32C6   /* no vTaskDelay here: on the C6 the cycle counter this loop times by loses time while the CPU idles (E267) */
        while ((int32_t)(next - esp_cpu_get_cycle_count()) > (int32_t)(3000 * per)) esp_rom_delay_us(500);
#else
        while ((int32_t)(next - esp_cpu_get_cycle_count()) > (int32_t)(3000 * per)) vTaskDelay(1);
#endif
        portDISABLE_INTERRUPTS();
        BM(0x508) = k < 11 ? 2 + 2 * k : 4 + 2 * k; BM(0x554) = 0x40 | k; BM(0x830) = LOW((uint32_t)(uintptr_t)buf + 0x200);
        d[0] = 1 | nesn << 2 | sn << 3; d[1] = 0;
        BM(0x104) = 0; BM(0x10c) = 0; BM(0x130) = 0; buf[0x100] = 0; BM(0x200) = 7;
        while ((int32_t)(esp_cpu_get_cycle_count() - next) < 0) ;
        BM(0x004) = 1; evk[k]++;
        if (until(0x104, open)) {
            uint32_t anchor = esp_cpu_get_cycle_count(); seen++; seenk[k]++; missed = 0;
            if (until(0x10c, 2500) && BM(0x130)) {
                good++;
                if ((rx[0] >> 3 & 1) == nesn) { nesn ^= 1; llid[rx[0] & 3]++; if ((rx[0] & 3) == 3 && nop < 8) op[nop++] = rx[2]; }
                if ((rx[0] >> 2 & 1) != sn) sn ^= 1;
            }
            d[0] = 1 | nesn << 2 | sn << 3;
            BM(0x200) = 3; BM(0x10c) = 0; replies += until(0x10c, 600);
            next = anchor + (interval * 1250 - 440) * per; open = 800; synced = 1;
        } else { missed++; next += interval * 1250 * per; }
        BM(0x200) = 1; BM(0x010) = 1;
        portENABLE_INTERRUPTS();
    }
    /* short lines with a pause between them: one long line was lost or held back on the USB serial/JTAG console */
    printf("c interval %" PRIu32 " latency %u timeout %u winoffset %" PRIu32 " winsize %" PRIu32 " hop %" PRIu32 " channels %" PRIu32 " chsel %d\n",
           interval, ll[12] | ll[13] << 8, ll[14] | ll[15] << 8, winoff, winsize, hop, nused, chsel);
    fflush(stdout); vTaskDelay(pdMS_TO_TICKS(20));
    printf("c new packets: llid1 %" PRIu32 " llid2 %" PRIu32 " llid3 %" PRIu32 " opcodes", llid[1], llid[2], llid[3]);
    for (uint32_t k = 0; k < nop; k++) printf(" %02x", op[k]);
    printf("\n"); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(20));
    for (int k = 0, n = 0; k < 37; k++) if (evk[k]) {
        printf("%s %d:%u/%u", n % 8 ? "" : "c seen/events per channel", k, seenk[k], evk[k]);
        if (++n % 8 == 0) { printf("\n"); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(20)); }
    }
    printf("\n"); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(20));
    printf("C advertisements %" PRIu32 " events %" PRIu32 " seen %" PRIu32 " good %" PRIu32 " replies %" PRIu32 "\n", adv, ev, seen, good, replies);
}
#endif

#if CONFIG_IDF_TARGET_ESP32S31
/* z MS: after MS ms (hex), on the second core, one capture of 16380 words with the sequence of E227, then one line "Z ..." through
 * the ROM's polled print. For a capture while a vendor test call holds the console (x r). */
static int z_dump;
static void ztask(void *arg)
{
    static uint8_t seen[4][32];
    for (uint32_t ms = (uint32_t)(uintptr_t)arg; ms; ms--) esp_rom_delay_us(1000);   /* busy: the vendor call may stop the tick */
    RD(0x20109c04) |= 1u << 31; RD(0x20109c08) |= 1u << 31;
    for (uint32_t k = 0; k < (z_dump ? 1u : 16u); k++) {   /* lanes 4k..4k+3 in bytes 0..3; with y only lanes 0..3, all words printed */
        uint32_t n = z_dump ? 16380 : 4096, st;
        RD(0x20109018) = 4 * k | (4 * k + 1) << 6 | (4 * k + 2) << 12 | (4 * k + 3) << 18;
        RD(0x20586114) = 0xff0000; RD(0x20109004) = 0x03c00000; RD(0x20109008) = 1u << 17;
        RD(0x20109004) = 0x83c00000 | n; RD(0x20109004) = 0x83c80000 | n; RD(0x20109004) = 0x83c00000 | n; RD(0x20109008) = 0;
        for (uint32_t i = 0; i < 2000000 && !(RD(0x20109004) & 1u << 18); i++) { }
        st = RD(0x20109004); RD(0x20109004) = 0x03c00000; RD(0x20586114) = 0;
        memset(seen, 0, sizeof seen);
        for (uint32_t i = 0; i < n; i++) { uint32_t w = RD(0x2f040000 + 4 * i); for (int b = 0; b < 4; b++) { uint8_t v = w >> (8 * b); seen[b][v >> 3] |= 1u << (v & 7); } }
        esp_rom_printf("Z lanes %u..%u ctrl %08x distinct per byte", 4 * k, 4 * k + 3, st);
        for (int b = 0; b < 4; b++) { unsigned d = 0; for (int q = 0; q < 32; q++) d += __builtin_popcount(seen[b][q]); esp_rom_printf(" %u", d); }
        esp_rom_printf(" first:");
        for (uint32_t i = 0; i < 6; i++) esp_rom_printf(" %08x", RD(0x2f040000 + 4 * i));
        esp_rom_printf("\n");
        for (uint32_t i = 0; z_dump && i < n; i++) esp_rom_printf("%08x%c", RD(0x2f040000 + 4 * i), i % 16 == 15 ? '\n' : ' ');
    }
    esp_rom_printf("\nZ done\n");
    vTaskDelete(NULL);
}
#endif

#if CONFIG_IDF_TARGET_ESP32S3
/* E246: the analog bus as E178 measured it. Select bit of ANA_CONFIG cleared, command word, wait for busy (bit 25) to clear. */
#define ANA_NREG 16u
static const uint8_t ana_blk[] = { 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x69, 0x6a, 0x6b, 0x6d }, ana_sel[] = { 8, 11, 9, 8, 16, 17, 10, 18, 13, 12, 14 };
static uint32_t ana(uint32_t block, uint32_t reg, int data)
{
    uint32_t sel = 8, v = 0, conf, conf2;
    for (unsigned k = 0; k < sizeof ana_blk; k++) if (ana_blk[k] == block) sel = ana_sel[k];
    portDISABLE_INTERRUPTS();
    conf = RD(0x6000e044); RD(0x6000e044) = (conf | 0x7ffu << 8) & ~(1u << sel);
    conf2 = RD(0x6000e048); RD(0x6000e048) = conf2 & ~0x1fff0u;   /* E246: a set bit of [16:4] hands its block to the other master (0x6000e000) */
    RD(0x6000e004) = block | reg << 8 | (data < 0 ? 0x04000000u : (uint32_t)data << 16 | 0x01000000u);
    for (int i = 0; i < 100000 && ((v = RD(0x6000e004)) & 1u << 25); i++) { }
    RD(0x6000e048) = conf2; RD(0x6000e044) = conf; portENABLE_INTERRUPTS();
    return v >> 16 & 0xff;
}
#elif CONFIG_IDF_TARGET_ESP32C6
/* E247: the analog bus as E243 and E245 measured it from the host. The three clock bits of MODEM_LPCON, ANA_CONF1 written whole with the
 * block's select bit clear, the command on the second master (I2C1_CTRL) or the one ANA_CONF2 names, wait for busy (bit 25) to clear; every word put back. */
#define ANA_NREG 32u
static const uint8_t ana_blk[] = { 0x61, 0x62, 0x63, 0x66, 0x67, 0x69, 0x6a, 0x6b, 0x6d }, ana_sel[] = { 8, 5, 4, 7, 2, 9, 6, 3, 10 };
static uint32_t ana(uint32_t block, uint32_t reg, int data)
{
    /* E271: the five published blocks use the master their bit of ANA_CONF2 [12:8] names, as ESP-IDF's
     * esp_rom_hp_regi2c_esp32c6.c reads it. */
    static const uint8_t pub[] = { 0x6a, 0x66, 0x61, 0x69, 0x6d };
    uint32_t sel = 8, v = 0, conf, c0, c1, c2, cmd = 0x600af804;
    for (unsigned k = 0; k < sizeof ana_blk; k++) if (ana_blk[k] == block) sel = ana_sel[k];
    for (unsigned k = 0; k < sizeof pub; k++) if (pub[k] == block && (RD(0x600af820) & 1u << (8 + k))) cmd = 0x600af800;
    portDISABLE_INTERRUPTS();
    c0 = RD(0x600af018); c1 = RD(0x600af01c); c2 = RD(0x600af010); RD(0x600af018) = c0 | 4; RD(0x600af01c) = c1 | 4; RD(0x600af010) = c2 | 1;
    conf = RD(0x600af81c); RD(0x600af81c) = 0x00ffffffu & ~(1u << sel);
    RD(cmd) = block | reg << 8 | (data < 0 ? 0 : (uint32_t)data << 16 | 0x01000000u);
    for (int i = 0; i < 100000 && ((v = RD(cmd)) & 1u << 25); i++) { }
    RD(0x600af81c) = conf; RD(0x600af010) = c2; RD(0x600af01c) = c1; RD(0x600af018) = c0; portENABLE_INTERRUPTS();
    return v >> 16 & 0xff;
}
#endif

#if CONFIG_IDF_TARGET_ESP32S3
/* E248: one capture as command g takes it, and one line of figures (see n in the header) */
static void grab(const char *tag, uint32_t n)
{
    uint32_t ctl = 0x80000000u | n, t0, chg = 0, small = 0, gmin = 255, gmax = 0;
    volatile uint32_t *bank = (volatile uint32_t *)0x3fcd0000; int32_t lo[2] = { 511, 511 }, hi[2] = { -512, -512 }, sum[2] = { 0 }, px = 0, py = 0;
    RD(0x600c101c) = 4; RD(0x60033d5c) = ctl; RD(0x60033d5c) = ctl | 1 << 19; t0 = esp_cpu_get_cycle_count();
    while (!(RD(0x60033d5c) & 1 << 18) && esp_cpu_get_cycle_count() - t0 < 20000 * esp_rom_get_cpu_ticks_per_us()) ;
    RD(0x60033d5c) = ctl; RD(0x60033d5c) = 0; RD(0x600c101c) = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t w = bank[i], g = w >> 20 & 0xff; int32_t x = ((int32_t)(w << 22) >> 22), y = ((int32_t)(w << 12) >> 22), d = abs(x - px) + abs(y - py);
        if (i && d) { chg++; small += d <= 12; }
        lo[0] = x < lo[0] ? x : lo[0]; hi[0] = x > hi[0] ? x : hi[0]; lo[1] = y < lo[1] ? y : lo[1]; hi[1] = y > hi[1] ? y : hi[1];
        sum[0] += x; sum[1] += y; gmin = g < gmin ? g : gmin; gmax = g > gmax ? g : gmax; px = x; py = y;
    }
    printf("%s %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRId32 " %" PRId32 " %" PRId32 " %" PRId32 " %" PRId32 " %" PRId32 " %" PRIu32 " %" PRIu32 "\n", tag, n, chg, small, lo[0], hi[0], lo[1], hi[1], sum[0], sum[1], gmin, gmax);
}
#endif

static void run(char *line);
/* q MS LINE: run LINE after MS ms (hex), from its own task. For commands that have to follow a vendor call after which the
 * console input is dead (the S31 after x i, E231). Up to four at a time. */
static void qtask(void *arg)
{
    char *q = arg; uint32_t ms = strtoul(q, &q, 16);
    for (; ms; ms--) esp_rom_delay_us(1000);
    while (*q == ' ') q++;
    run(q); vTaskDelete(NULL);
}

static void run(char *line)
{
    char *end; uint32_t a = strtoul(line + 1, &end, 16), b = strtoul(end, &end, 16);
    if (b > 1024 && (line[0] == 'r' || line[0] == 'd')) b = 1024;
    switch (line[0]) {
    case 'r': printf("R %08" PRIx32, a); for (uint32_t i = 0; i < b; i++) printf(" %08" PRIx32, RD(a + 4 * i)); printf("\n"); break;
    case 'w': RD(a) = b; printf("W %08" PRIx32 " %08" PRIx32 "\n", a, RD(a)); break;
    case 'd': {
        uint32_t ms = strtoul(end, NULL, 10);
        for (uint32_t i = 0; i < b; i++) snap[i] = RD(a + 4 * i);
        vTaskDelay(pdMS_TO_TICKS(ms));
        printf("D");
        for (uint32_t i = 0; i < b; i++) { uint32_t v = RD(a + 4 * i); if (v != snap[i]) printf(" %08" PRIx32 " %08" PRIx32 " %08" PRIx32, a + 4 * i, snap[i], v); }
        printf("\n"); break; }
    case 't': {
        uint32_t base = strtoul(end, &end, 16), n = strtoul(end, &end, 16), ms = strtoul(end, NULL, 10), old = RD(a);
        if (n > 1024) n = 1024;
        for (uint32_t i = 0; i < n; i++) snap[i] = RD(base + 4 * i);
        RD(a) = b; if (ms) vTaskDelay(pdMS_TO_TICKS(ms));
        printf("T");
        for (uint32_t i = 0; i < n; i++) { uint32_t v = RD(base + 4 * i); if (v != snap[i] && base + 4 * i != a) printf(" %08" PRIx32 " %08" PRIx32 " %08" PRIx32, base + 4 * i, snap[i], v); }
        RD(a) = old; printf("\n"); break; }
    case 'b': printf("B %08" PRIx32 "\n", (uint32_t)(uintptr_t)buf); break;
#if !CONFIG_IDF_TARGET_ESP32S31   /* there z is the interrupt-time dump */
    case 'z': esp_deep_sleep(1000000); break;
#endif
    case 'k': survey(a); break;
    case 'm': CLOCKS(strchr(line, 'b')); printf("M ok\n"); break;
#if POKE_C6_NO_PHY
#if !POKE_C6_CAPTURE || CONFIG_ESP_PHY_ENABLE_CERT_TEST
#error "POKE_C6_NO_PHY requires C6 capture with RF test off"
#endif
#elif POKE_C6_CAPTURE && !CONFIG_ESP_PHY_ENABLE_CERT_TEST
    case 'l':
        if (a == 0xc0) channel_fields(b);
        else rx_fields(a, b);
        break;
    case 'p': {  /* C6 UART RAM control: no NVS and no RF test calls. */
        if (a == 1) esp_phy_enable(PHY_MODEM_WIFI);
        else if (a == 0) esp_phy_disable(PHY_MODEM_WIFI);
        else { puts("P error"); break; }
        puts("P ok"); break; }
#elif !POKE_C6_CAPTURE  /* keep NVS out of the RAM capture image and its reserved bank */
    case 'p': {
        esp_err_t e = nvs_flash_init();
        if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); e = nvs_flash_init(); }
        printf("P calling nvs=%d\n", e); fflush(stdout); esp_phy_enable(strchr(line, 'b') ? PHY_MODEM_BT : PHY_MODEM_WIFI); printf("P returned\n"); break; }
#endif
#if !POKE_C6_NO_PHY && SOC_BT_SUPPORTED && !CONFIG_IDF_TARGET_ESP32   /* the original ESP32's ESP-IDF has no esp_btbb_enable body to link */
    case 'e': esp_btbb_enable(); printf("E returned\n"); break;   /* the second call of ESP-IDF's bt.c after esp_phy_enable(PHY_MODEM_BT) */
#endif
#if CONFIG_ESP_PHY_ENABLE_CERT_TEST
    case 'x': {   /* ESP-IDF's public RF test calls (esp_phy_cert_test.h): the vendor PHY on a chosen channel with no Wi-Fi stack.
                   * x i | x r CHAN RATE | x t CHAN RATE LEN NUM | x s | x g.  Nothing the library writes is recorded.
                   * The receive and transmit calls do not return, so each runs in its own task. */
        static char xl[48]; char k = line[2];
        if (k == 'g') { esp_phy_rx_result_t x = {0}; esp_phy_get_rx_result(&x); printf("X correct=%" PRIu32 " total=%" PRIu32 " flag=%" PRIu32 " rssi=%d\n", x.phy_rx_correct_count, x.phy_rx_total_count, x.phy_rx_result_flag, x.phy_rx_rssi); break; }
#if !CONFIG_IDF_TARGET_ESP32S31
        if (k == 'i') { esp_wifi_power_domain_on(); esp_phy_rftest_config(1); esp_phy_rftest_init(); }
        else
#endif
        if (0) { }
        else if (k == 's') esp_phy_test_start_stop(0);
        else { strlcpy(xl, line, sizeof xl); xTaskCreatePinnedToCore(xtask, "x", 20480, xl, 0, NULL, X_CORE(k))   /* below the command loop: the call spins */; }
        printf("X ok\n"); break; }
#endif
#if CONFIG_IDF_TARGET_ESP32C5 || CONFIG_IDF_TARGET_ESP32C6 || CONFIG_IDF_TARGET_ESP32S31
    case 'a': advertise(a, b); break;
    case 'c': connectable(a, b, strtoul(end, NULL, 16)); break;
#endif
#if CONFIG_IDF_TARGET_ESP32S31
    case 'y': case 'z': z_dump = line[0] == 'y'; xTaskCreatePinnedToCore(ztask, "z", 4096, (void *)(uintptr_t)a, 5, NULL, 1); printf("Z armed\n"); vTaskDelay(2); break;
#endif
#if CONFIG_IDF_TARGET_ESP32S3 || CONFIG_IDF_TARGET_ESP32C6
    case 'i': if (*end) { ana(a, b, strtoul(end, NULL, 16) & 0xff); } printf("I %02" PRIx32 "\n", ana(a, b, -1)); break;
    case 'j': printf("J");
        for (unsigned k = 0; k < sizeof ana_blk; k++) { printf(" %02x:", ana_blk[k]); for (uint32_t r = 0; r < (ana_blk[k] == 0x67 ? 64u : ANA_NREG); r++) printf("%02" PRIx32, ana(ana_blk[k], r, -1)); }
        printf("\n"); break;
#endif
#if CONFIG_IDF_TARGET_ESP32S3
    case 'n': grab("N", a ? (a > 16380 ? 16380 : a) : 2048); break;
    case 'v': { uint32_t n = b ? b : 2048, was = RD(a); char tag[16];
        for (int k = 0; k < 32; k++) { RD(a) = was ^ 1u << k; int held = RD(a) == (was ^ 1u << k); esp_rom_delay_us(2000); snprintf(tag, sizeof tag, "V %d %d", k, held); grab(tag, n); RD(a) = was; }
        printf("V done\n"); break; }
    case 'y': { uint32_t n = strtoul(end, NULL, 16), was = ana(a, b, -1); char tag[16]; if (!n) n = 2048;
        for (int k = 0; k < 8; k++) { int held = ana(a, b, was ^ 1u << k) == (was ^ 1u << k); esp_rom_delay_us(2000); snprintf(tag, sizeof tag, "Y %d %d", k, held); grab(tag, n); ana(a, b, was); }
        printf("Y done\n"); break; }
#endif
#if CONFIG_IDF_TARGET_ESP32S3 || POKE_C6_CAPTURE
    case 'g': {
        uint32_t n = a > 16380 ? 16380 : a, ctl = 0x80000000u | (b & 3) << 15 | n, done, gmin = 255, gmax = 0, gsum = 0, top = 0, rail = 0;
        int64_t s[5] = { 0 }, r[8] = { 0 };
#if POKE_C6_CAPTURE
        volatile uint32_t *bank = (volatile uint32_t *)0x40840000;
        if (!a || a > 16380 || b > 3) { puts("G error range"); break; }
        done = c6_capture(bank, n, ctl);
        if (!done) { puts("G error capture"); break; }
#else
        volatile uint32_t *bank = (volatile uint32_t *)0x3fcd0000; uint32_t t0;
        RD(0x600c101c) = 4; RD(0x60033d5c) = ctl; RD(0x60033d5c) = ctl | 1 << 19; t0 = esp_cpu_get_cycle_count();
        while (!(RD(0x60033d5c) & 1 << 18) && esp_cpu_get_cycle_count() - t0 < 20000 * esp_rom_get_cpu_ticks_per_us()) ;
        done = RD(0x60033d5c) >> 18 & 1; RD(0x60033d5c) = ctl; RD(0x60033d5c) = 0; RD(0x600c101c) = 0;
#endif
#define SX10(v) ((int32_t)((v) << 22) >> 22)
        for (uint32_t i = 0; i < n; i++) {
            uint32_t w = bank[i], g = w >> 20 & 0xff; int32_t x = SX10(w), y = SX10(w >> 10);
            s[0] += x; s[1] += y; s[2] += x * x; s[3] += y * y; s[4] += x * y;
            gsum += g; if (g < gmin) gmin = g; if (g > gmax) gmax = g; top += w >> 28 != 0; rail += x == 511 || x == -512 || y == 511 || y == -512;
            for (int k = 0; k < 4; k++) if (i >= 1u << k) {
                uint32_t v = bank[i - (1u << k)]; int32_t px = SX10(v), py = SX10(v >> 10);
                r[2 * k] += x * px + y * py; r[2 * k + 1] += y * px - x * py; }
        }
        uint32_t step = strtoul(end, NULL, 16);   /* E247: STEP is a frequency as a phase step per sample, in units of 2^-32 turns */
        double R[4] = { 0 }, pw = 0;
        if (step) {   /* the samples turned back by STEP and summed over segments of 64 and of 1024; R is the sum of S[k] * conj(S[k-1]) */
            for (int j = 0; j < 2; j++) { uint32_t len = j ? 1024 : 64; float pr = 0, pi = 0;
                for (uint32_t i0 = 0; i0 + len <= n; i0 += len) { float sr = 0, si = 0;
                    for (uint32_t i = i0; i < i0 + len; i++) {
                        uint32_t w = bank[i]; float x = SX10(w), y = SX10(w >> 10), th = (float)(int32_t)(i * step) * 1.4629180792671596e-9f, c = cosf(th), sn = sinf(th);
                        sr += x * c + y * sn; si += y * c - x * sn; }
                    if (i0) { R[2 * j] += (double)sr * pr + (double)si * pi; R[2 * j + 1] += (double)si * pr - (double)sr * pi; }
                    if (j) pw += (double)sr * sr + (double)si * si;
                    pr = sr; pi = si; } }
        }
        /* Finish the slow software floating-point work before starting a serial reply. */
        printf("G %" PRIu32 " %" PRIu32 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32, done, n, s[0], s[1], s[2], s[3], s[4], gmin, gmax, gsum, top, rail);
        for (int k = 0; k < 8; k++) printf(" %" PRId64, r[k]);
        if (step) printf(" %.0f %.0f %.0f %.0f %.0f", R[0], R[1], R[2], R[3], pw);
        printf("\n"); break; }
#endif
#if CONFIG_IEEE802154_ENABLED
    case 'h': { static int on; uint32_t n = b ? b : 8, sym = strtoul(end, NULL, 16);
        if (!on) { nvs_flash_init(); esp_ieee802154_enable(); on = 1; }
        if (a) esp_ieee802154_set_channel(a);   /* h 0: the channel as it is, so that the driver does not set it again (E268) */
        printf("H %" PRIu32, a);
        for (uint32_t i = 0; i < n; i++) { ed_power = 127; esp_ieee802154_energy_detect(sym ? sym : 8); for (int t = 0; t < 200 && ed_power == 127; t++) vTaskDelay(1); printf(" %d", ed_power); }
        printf("\n"); break; }
#endif
    case 'q': { static char ql[4][64]; static unsigned qn; char *s = ql[qn++ % 4]; strlcpy(s, line + 1, 64);
        xTaskCreatePinnedToCore(qtask, "q", 16384, s, 1, NULL, portNUM_PROCESSORS - 1); printf("Q ok\n"); break; }
    case 'u': {
        uint32_t addr = strtoul(end, &end, 16), mask = strtoul(end, NULL, 16), per = esp_rom_get_cpu_ticks_per_us(), v = 0;
        uint32_t t0 = esp_cpu_get_cycle_count(), t1 = t0; RD(a) = b;
        while (!((v = RD(addr)) & mask) && (t1 = esp_cpu_get_cycle_count()) - t0 < 100000 * per) ;
        printf("U %" PRIu32 " %08" PRIx32 " %" PRIu32 "\n", (v & mask) ? esp_cpu_get_cycle_count() - t0 : 0, v, per); break; }
    case 'f': {   /* f ADDR VALUE WATCH STOPADDR STOPVALUE: write, wait up to 1 s for the word at WATCH to change, then write the stop word at once */
        uint32_t watch = strtoul(end, &end, 16), sa = strtoul(end, &end, 16), sv = strtoul(end, NULL, 16), per = esp_rom_get_cpu_ticks_per_us();
        uint32_t was = RD(watch), t0 = esp_cpu_get_cycle_count(); RD(a) = b;
        while (RD(watch) == was && esp_cpu_get_cycle_count() - t0 < 1000000 * per) ;
        RD(sa) = sv; printf("F %08" PRIx32 "\n", RD(watch)); break; }
    case 's': {
        uint32_t ad[4] = { b }, va[4], us[4]; int n = 0;
        while (n < 4 && ad[n]) { va[n] = strtoul(end, &end, 16); us[n] = strtoul(end, &end, 16); if (++n < 4) ad[n] = strtoul(end, &end, 16); }
        for (uint32_t i = 0; i < a; i++) for (int j = 0; j < n; j++) { RD(ad[j]) = va[j]; esp_rom_delay_us(us[j]); }
        printf("S %" PRIu32 " %d\n", a, n); break; }
    default: printf("? %s\n", line);
    }
    fflush(stdout);
}

static void console(void *arg)
{
    static char line[96]; size_t n = 0;
#if POKE_AUTO == 2 && (CONFIG_IDF_TARGET_ESP32C5 || CONFIG_IDF_TARGET_ESP32C6)
    /* What tools/trace/e220_conn.py does from the host, on the chip: for a run with no console input (a simulator). */
    volatile uint32_t *rst = (volatile uint32_t *)(CONFIG_IDF_TARGET_ESP32C6 ? 0x600a9810u : 0x600a9c10u);   /* MODEM_SYSCON_MODEM_RST_CONF */
    static const uint8_t adv[] = { 0x40, 15, 0x20, 0xe2, 0xc6, 0xee, 0xff, 0xc0, 2, 1, 6, 5, 9, 'E', '2', '2', '0' };
    CLOCKS(1); uint32_t r = *rst; *rst = r | 3 << 17; *rst = r;
    nvs_flash_init(); esp_phy_enable(PHY_MODEM_BT); esp_btbb_enable(); printf("AUTO radio on\n"); fflush(stdout);
    for (int run = 1; run <= 3; run++) {
        *rst = r | 3 << 15; *rst = r; memcpy(buf, adv, sizeof adv);
        BM(0x844) = (uint32_t)(uintptr_t)buf & 0xfff00000; BM(0x834) = ((uint32_t)(uintptr_t)buf + 0x400) & 0xfffff;
        BM(0x51c) = 0x89bed600; BM(0x524) = 0x8e; BM(0x518) = 0x020300ff; BM(0x50c) = 0xf; BM(0x530) = 1;
        if (CONFIG_IDF_TARGET_ESP32C6) BM(0x650) = 0x0028008e;   /* E267 */
        printf("AUTO run %d\n", run); connectable(200, 50, 200); fflush(stdout); vTaskDelay(pdMS_TO_TICKS(500));
    }
    printf("AUTO done\n"); fflush(stdout);
#endif
    for (;;) {   /* stdin, so the same source serves a UART console and a USB serial/JTAG console */
        int c = fgetc(stdin);
        if (c == EOF) { vTaskDelay(1); continue; }
        if (c == '\n' || c == '\r') { if (n) { line[n] = 0; run(line); n = 0; } }
        else if (n < sizeof line - 1) line[n++] = (char)c;
    }
}

void app_main(void)
{
    printf("POKE ready %s\n", CONFIG_IDF_TARGET); fflush(stdout);
#if defined(POKE_AUTO) && POKE_AUTO != 2
    CLOCKS(0); printf("M ok\n"); survey(WIFI_MAC_BASE); fflush(stdout);
#endif
#if CONFIG_IDF_TARGET_ESP32S31
    /* On the S31 nothing on the first core runs after esp_phy_rftest_init() (E231): the command loop goes to the second. */
    xTaskCreatePinnedToCore(console, "console", 16384, NULL, 1, NULL, 1);
#else
    console(NULL);
#endif
}
