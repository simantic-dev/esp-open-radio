/* SPDX-License-Identifier: MIT */
/* ESP32-C5 RAM-only BLE listener. See docs/chips/esp32c5.md sections 4 and 6.
 * Only summary counts leave the board. The PHY control is a separate build. */
#include <stdio.h>
#include <stdint.h>
#include "esp_private/esp_modem_clock.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/periph_defs.h"
#ifdef PHY_CONTROL
#include "esp_phy_init.h"
#endif

#define REG(a) (*(volatile uint32_t *)(a))
#define MAC(o) REG(0x600a1000u + (o))
#define RST REG(0x600a9c10u)
#define PWC REG(0x600b0158u)
static volatile uint8_t rx[260] __attribute__((aligned(4)));

static void reset(uint32_t bits)
{
    uint32_t v = RST;
    RST = v | bits;
    RST = v;
}

static int analog(int block, int sel, int reg, int value)
{
    REG(0x600af81c) = 0xffffff ^ (1u << sel);
    REG(0x600af804) = block | (reg << 8) | (value < 0 ? 0 : 0x1000000 | (value << 16));
    for (int i = 0; i < 1000; i++) {
        uint32_t cmd = REG(0x600af804);
        if (!(cmd & (1u << 25))) return (cmd >> 16) & 255;
    }
    return -1;
}

static uint32_t crc24(int count)
{
    uint32_t crc = 0x555555;
    for (int i = 0; i < count; i++) {
        unsigned byte = rx[i];
        for (int j = 0; j < 8; j++, byte >>= 1) {
            unsigned bit = (byte ^ (crc >> 23)) & 1;
            crc = (crc << 1) ^ (bit ? 0x65b : 0);
        }
    }
    return crc & 0xffffff;
}

static bool wait_event(int off, int us)
{
    while (!MAC(off) && us-- > 0) esp_rom_delay_us(1);
    return MAC(off) != 0;
}

#if defined(COLD_RX) || defined(RX_TRANSITION)
/* C5-specific addresses from ESP-IDF v6.1.1 sleep_phy.c. */
#define CHANNEL REG(0x600a001cu)
#define STATUS REG(0x600a0028u)
#define REQUEST (1u << 17)
#define RELEASE (1u << 30)

#endif

#if defined(COLD_RX) && (!defined(RX_TRANSITION) || defined(RX_ROUTE) || defined(RX_REQUEST))
static bool put(int block, int sel, int reg, int value)
{
    return analog(block, sel, reg, value) >= 0 && analog(block, sel, reg, -1) == value;
}
#endif

#ifdef RX_TRANSITION
#include "transition.h"
#else
#ifdef COLD_RX
static int request(unsigned set, bool pulse)
{
    CHANNEL = set;
    esp_rom_delay_us(10);
    CHANNEL = set | RELEASE;
    unsigned before = STATUS;
    if (pulse) {
        CHANNEL |= REQUEST;
        CHANNEL &= ~REQUEST;
    }
    esp_rom_delay_us(500);
    if ((before & 256) || CHANNEL != (set | RELEASE)) return -1;
    return !!(STATUS & 256);
}
#endif

static void listen(const char *stage, bool control)
{
    static const int freq[] = {0, 24, 78};
    reset(3u << 15);
    MAC(0x844) = (uintptr_t)rx & 0xfff00000;
    MAC(0x834) = (uintptr_t)rx & 0xfffff;
    MAC(0x51c) = control ? 0x76412900 : 0x89bed600;
    MAC(0x524) = control ? 0x71 : 0x8e;
    MAC(0x53c) = 0x555555;
    MAC(0x518) = 0x020300ff;
    MAC(0x530) = 1;
    MAC(0x854) = 21000;
    MAC(0x200) = 1;
    for (int ch = 0; ch < 3; ch++) {
        int end = 0, address = 0, good = 0, verified = 0, off = 0;
#ifdef COLD_RX
        unsigned ready = 0, timeout = 0, complete = 0, at_end = 0, at_off = 0;
        int g = -1, frac = -1, r = -1;
        unsigned bb = 0, st = 0;
#endif
        MAC(0x508) = freq[ch];
        MAC(0x554) = 0x40 | (37 + ch);
#ifdef COLD_RX
        const int windows = 20;
#else
        const int windows = 60;
#endif
        for (int n = 0; n < windows; n++) {
            rx[1] = 255;
#ifdef COLD_RX
            MAC(0x100) = 0;
#endif
            MAC(0x104) = 0;
            MAC(0x10c) = 0;
            MAC(0x110) = 0;
            MAC(0x130) = 0;
            MAC(4) = 1;
#ifdef COLD_RX
            if (wait_event(0x100, 500)) {
                ready++;
                complete += !!(STATUS & 256);
                if (!n) {
                    st = STATUS;
                    bb = REG(0x600a206c);
                    g = analog(0x63, 4, 19, -1);
                    frac = analog(0x63, 4, 4, -1) * 256 + analog(0x63, 4, 5, -1);
                    r = analog(0x68, 5, 0, -1);
                }
            }
#endif
            bool done = wait_event(0x10c, 30000);
#ifdef COLD_RX
            at_end += done && (STATUS & 256);
            timeout += done && MAC(0x860) == 1;
#endif
            end += done;
            address += !!MAC(0x104);
            if (done && MAC(0x130)) {
                good++;
                int len = rx[1];
                if (MAC(0x104) && len >= 6 && len <= 37 && (rx[0] & 15) <= 6 &&
                    crc24(2 + len) == MAC(0x40c)) verified++;
            }
            MAC(0x010) = 1;
            bool stopped = wait_event(0x110, 200);
            off += stopped;
#ifdef COLD_RX
            at_off += stopped && (STATUS & 256);
#endif
            vTaskDelay(1);
        }
#ifdef COLD_RX
        printf("ready=%u timeout=%u donebit=%u/%u/%u status=%08x bb=%08x gate=%02x frac=%04x 68=%02x\n",
               ready, timeout, complete, at_end, at_off, st, bb, g, frac, r);
#endif
        printf("%s ch=%d end=%d address=%d hw=%d verified=%d off=%d\n",
               stage, 37 + ch, end, address, good, verified, off);
    }
}

#endif

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(1000));
#ifdef COLD_RX
    printf("C5 RAM reset=%02x strap=%04x entry=%08x\n", (unsigned)REG(0x600b0410) & 31,
           (unsigned)REG(0x60091000) & 0xffff, (unsigned)PWC);
    if (PWC != 0x0c000000) {
        puts("unexpected initial power");
        return;
    }
    modem_clock_module_enable(PERIPH_PHY_MODULE);
#endif
    modem_clock_module_enable(PERIPH_BT_MODULE);
    reset(3u << 17);
    reset(3u << 15);
#ifdef PHY_CONTROL
    printf("PHY control\n");
    esp_phy_enable(PHY_MODEM_BT);
#else
    printf("No PHY call\n");
#endif
    REG(0x600a282c) = 0;
    REG(0x600af018) |= 4;
    REG(0x600af01c) |= 4;
#ifdef COLD_RX
    /* Enable RX, clock generation and PLL. Keep TXRF off. */
    PWC = 0xec000000;
    esp_rom_delay_us(2000);
    if (PWC != 0xec000000) {
        puts("unexpected RX power");
        return;
    }
#ifndef RX_TRANSITION
    printf("baseline 63.19=%02x 68=%02x 65=%02x\n", analog(0x63, 4, 19, -1),
           analog(0x68, 5, 0, -1), analog(0x65, 12, 0, -1));
#endif
#endif
#ifdef RX_TRANSITION
    bool ok = transition();
#ifdef COLD_RX
    PWC = 0x0c000000;
#endif
    puts(ok ? "DONE" : "unexpected transition check");
#else
    printf("start power=%08x\n", (unsigned)PWC);
#ifdef COLD_RX
    printf("clocks=%08x force=%08x channel=%08x status=%08x\n",
           (unsigned)REG(0x600a9c14), (unsigned)REG(0x600a9c08),
           (unsigned)CHANNEL, (unsigned)STATUS);
    unsigned original = CHANNEL;
    if (original != RELEASE) {
        printf("unexpected channel %08x\n", original);
        return;
    }
    /* Compare the C6 candidate (25), C5 candidate (28), and adjacent bit 29. */
    const unsigned masks[] = {0, 1u << 25, 1u << 28, 3u << 28};
    for (unsigned n = 0; n < 8; n++) {
#ifdef REVERSE
        unsigned i = 7 - n;
#else
        unsigned i = n;
#endif
        unsigned bit = masks[i / 2];
        unsigned hits = 0, errors = 0;
        for (int k = 0; k < 32; k++) {
            int done = request(bit, i & 1);
            hits += done == 1;
            errors += done < 0;
        }
        printf("mask=%08x pulse=%u done=%u errors=%u gate=%02x\n", bit, i & 1, hits, errors,
               analog(0x63, 4, 19, -1));
        listen("trial", false);
    }
    if (request(1u << 28, false) != 0) {
        puts("unexpected request status");
        return;
    }
    listen("wrong-AA", true);
    /* Repeat the 0x68 response check at both values of 0x63 offset 1 bit 0. */
    for (unsigned n = 0; n < 4; n++) {
#ifdef REVERSE
        unsigned i = 3 - n;
#else
        unsigned i = n;
#endif
        int value = i & 1 ? 0xaa : 0xab;
        PWC = 0x6c000000;
        esp_rom_delay_us(2000);
        PWC = 0xec000000;
        esp_rom_delay_us(2000);
        if (!put(0x63, 4, 19, 0x91) || !put(0x63, 4, 1, value) ||
            !put(0x68, 5, 7, 8) || !put(0x68, 5, 0, 0x20)) {
            puts("unexpected route");
            return;
        }
        esp_rom_delay_us(200);
        if (!put(0x68, 5, 0, 0x30)) {
            puts("unexpected trigger");
            return;
        }
        esp_rom_delay_us(2000);
        printf("route 63.1=%02x pair=%02x%02x\n", value, analog(0x68, 5, 2, -1),
               analog(0x68, 5, 3, -1));
        listen("route", false);
    }
    request(0, false);
    PWC = 0x0c000000;
    printf("exit power=%08x\n", (unsigned)PWC);
#else
    listen("initial", false);
    listen("wrong-AA", true);
    if (PWC != 0xff800000) {
        puts("unexpected power");
        return;
    }
    /* Cycle separately for each case. A previous RX start may change the analog state. */
    for (int n = 0; n < 4; n++) {
#ifdef REVERSE
        int v = 0x13 - n;
#else
        int v = 0x10 + n;
#endif
        PWC = 0x7f800000;
        esp_rom_delay_us(2000);
        PWC = 0xff800000;
        esp_rom_delay_us(2000);
        int old = analog(0x63, 4, 19, -1);
        if (old != 0x10) {
            printf("unexpected offset 19 = %d\n", old);
            return;
        }
        if (analog(0x63, 4, 19, v) < 0 || analog(0x63, 4, 19, -1) != v) {
            puts("unexpected gate");
            return;
        }
        esp_rom_delay_us(2000);
        printf("gate=%02x 68=%02x 65=%02x\n", analog(0x63, 4, 19, -1),
               analog(0x68, 5, 0, -1), analog(0x65, 12, 0, -1));
        listen("cycled", false);
        printf("after=%02x 68=%02x 65=%02x\n", analog(0x63, 4, 19, -1),
               analog(0x68, 5, 0, -1), analog(0x65, 12, 0, -1));
        analog(0x63, 4, 19, old);
    }
    listen("wrong-AA", true);
#endif
    puts("DONE");
#endif
}
