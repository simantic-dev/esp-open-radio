// SPDX-License-Identifier: MIT
// E254 and E261. C6 only listens. C5 sends a bounded burst on command.
#include <stdio.h>
#include <string.h>
#include "esp_phy_init.h"
#include "esp_private/esp_modem_clock.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/periph_defs.h"

#if !CONFIG_APP_BUILD_TYPE_RAM || CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE || CONFIG_ESP_PHY_ENABLE_CERT_TEST
#error "RAM only, no NVS calibration storage or RF test library"
#endif
#define REG(a) (*(volatile uint32_t *)(a))
#define MAC(o) REG(0x600a1000u + (o))
#define BB(o) REG(0x600a2000u + (o))
#if CONFIG_IDF_TARGET_ESP32C5 && !AIR_NO_PHY
#define RESET REG(0x600a9c10u)
#elif CONFIG_IDF_TARGET_ESP32C6
#define RESET REG(0x600a9810u)
#else
#error "Expected C5 reference or C6 receiver"
#endif

#if AIR_OPEN
#include "open.h"
#endif

#if !AIR_PAIR
// Nonconnectable advertisement, fixed test address, shortened name OR6-xx.
static uint8_t packet[] __attribute__((aligned(4))) = {
    0x42, 17, 0x06, 0x01, 0xc6, 0xee, 0xff, 0xc0, 2, 1, 6, 7, 8, 'O','R','6','-',0,0
};
#endif
static void reset(unsigned mask)
{
    unsigned was = RESET;
    RESET = was | mask;
    RESET = was;
}

static void init(void)
{
    modem_clock_module_enable(PERIPH_BT_MODULE);
    reset(3u << 17);
    reset(3u << 15);
#if !AIR_NO_PHY
    esp_phy_enable(PHY_MODEM_BT);
#endif
#if CONFIG_IDF_TARGET_ESP32C6
    BB(8) &= ~(1u << 19);
    BB(12) = (BB(12) & ~(63u << 24)) | 62u << 24;
    BB(0x50) &= ~(1u << 9);
    BB(0x8c8) = 0;
#endif
    MAC(0x51c) = 0x89bed600;
    MAC(0x524) = 0x8e;
    MAC(0x518) = 0x020300ff;
    MAC(0x530) = 1;
}

static int event(unsigned offset, int timeout)
{
    while (!MAC(offset) && timeout-- > 0) esp_rom_delay_us(1);
    return !!MAC(offset);
}

#if AIR_PAIR
#if AIR_REFERENCE || AIR_GATE
#include "reference.h"
#if AIR_GATE && !AIR_NO_PHY
#include "count.h"
#endif
#else
#include "pair.h"
#endif
#else
static void trial(unsigned ch, unsigned tag, int detune)
{
    static const unsigned offsets[] = {0, 24, 78};
    unsigned offset = offsets[ch - 37] + (detune ? 2 : 0);
#if AIR_OPEN
    if (!prepare(2402 + offset)) { puts("FAIL prepare"); return; }
#endif
    MAC(0x508) = offset;
    MAC(0x554) = 0x40 | ch;
    if (MAC(0x508) != offset || MAC(0x554) != (0x40 | ch)) {
        puts("FAIL channel");
        return;
    }
    packet[17] = tag;
#if CONFIG_IDF_TARGET_ESP32C5
    MAC(0x844) = (uintptr_t)packet & 0xfff00000;
    MAC(0x830) = (uintptr_t)packet & 0xfffff;
    MAC(0x50c) = 0x0b;  // Table 4-9, C5 manual
    MAC(0x200) = 1;
    for (unsigned seq = 0; seq < 24; seq++) {
        vTaskDelay(pdMS_TO_TICKS(15));
        packet[18] = 'A' + seq;
        MAC(0x10c) = MAC(0x110) = 0;
        __asm__ volatile ("fence rw,rw" ::: "memory");
        MAC(0) = 1;
        int ended = event(0x10c, 3000);
        MAC(0x10) = 1;
        if (!event(0x110, 200) || !ended) { puts("FAIL tx"); return; }
    }
    printf("TX %u %c 24\n", ch, tag);
#else
    static uint8_t rx[264] __attribute__((aligned(4)));
    MAC(0x844) = (uintptr_t)rx & 0xfff00000;
    MAC(0x834) = (uintptr_t)rx & 0xfffff;
    MAC(0x854) = 20500;
    MAC(0x200) = 0x11;
    // Sample only the public SET_CHAN_DONE bit at the packet boundaries.
    #define ACK() ((unsigned)(REG(0x600a00ccu) >> 8) & 1u)
    unsigned before = ACK(), on = 0, at_ready = 0, at_end = 0, stopped = 0;
    esp_rom_delay_us(2000);
    unsigned idle = ACK();
#if AIR_WINDOW
    unsigned held = 0;
#endif
    unsigned ready = 0, addr = 0, end = 0, good = 0, matched = 0;
    for (int i = 0; i < 42; i++) {
        memset(rx, 0xa5, sizeof rx);
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
        MAC(0x11c) = MAC(0x130) = MAC(0x13c) = 0;
        __asm__ volatile ("fence rw,rw" ::: "memory");
        MAC(4) = 1;
        on += ACK();
        if (!event(0x100, 1000)) { MAC(0x10) = 1; puts("FAIL ready"); return; }
        at_ready += ACK();
#if AIR_WINDOW
        held += analog(0x62, 1, -1) == center && analog(0x62, 12, -1) == 0;
#endif
        int ended = event(0x10c, 25000);
        at_end += ACK();
        MAC(0x10) = 1;
        if (!event(0x110, 200) || rx[260] != 0xa5) { puts("FAIL stop"); return; }
        __asm__ volatile ("fence rw,rw" ::: "memory");
        stopped += ACK();
        ready += !!MAC(0x100);
        addr += !!MAC(0x104);
        end += ended;
        if (!ended || !MAC(0x130) || !MAC(0x400) || MAC(0x860)) continue;
        good++;
        if (memcmp(rx, packet, sizeof packet - 1) || rx[18] < 'A' || rx[18] > 'X') continue;
        matched++;
        printf("P %u ", ch);
        for (unsigned j = 0; j < sizeof packet; j++) printf("%02x", rx[j]);
        printf(" %06x %d %u\n", (unsigned)MAC(0x40c), (int8_t)MAC(0x548), !!MAC(0x11c));
    }
#if AIR_OPEN
    printf("END %u %u %02x%02x", !!DONE, (unsigned)(POWER >> 28),
           analog(0x63, 4, -1), analog(0x63, 5, -1));
#if AIR_WINDOW
    printf(" %02x %u", center, held);
#endif
    putchar('\n');
#endif
    printf("ACK %u %u %u %u %u %u\n", before, idle, on, at_ready, at_end, stopped);
    printf("RX %u %c %u %u %u %u %u\n", ch, tag, ready, addr, end, good, matched);
#endif
}

#if CONFIG_IDF_TARGET_ESP32C6 && !AIR_NO_PHY
// Change only bit 25 in the idle gap. Validate the bit at both boundaries.
static void without_bit25(unsigned ch, unsigned tag)
{
    volatile uint32_t *const reg = (volatile uint32_t *)0x600a00c0u;
    const unsigned mask = 1u << 25;
    if ((*reg & (mask | 1u << 14)) != mask) { puts("FAIL original"); return; }
    *reg &= ~mask;
    int held = !(*reg & mask);
    if (held) trial(ch, tag, 0);
    held &= !(*reg & mask);
    *reg |= mask;
    if (!held || !(*reg & mask)) puts("FAIL bit25");
    else puts("RESTORED bit25");
}
#endif

#endif

void app_main(void)
{
    init();
    char line[32];
    unsigned n = 0;
    for (;;) {
        int c = fgetc(stdin);
        if (c == EOF) { vTaskDelay(1); continue; }
        if (c != '\n' && c != '\r') {
            if (n < sizeof line - 1) line[n++] = c;
            continue;
        }
        line[n] = 0;
        if (!strcmp(line, "id")) {
            printf("ID %s %s\n", CONFIG_IDF_TARGET,
#if AIR_PAIR
#if AIR_GATE
#if AIR_NO_PHY
                   "gate"
#else
                   "gate_ref"
#endif
#elif AIR_REFERENCE
                   "reference"
#else
                   "pair"
#endif
#elif AIR_WINDOW
                   "center"
#elif AIR_OPEN
                   "open"
#elif AIR_NO_PHY
                   "noinit"
#else
                   "phy"
#endif
            );
#if AIR_PAIR
#if AIR_GATE
        } else if (!strcmp(line, "burst") || !strcmp(line, "burst_reverse")) {
            if (!burst_probe(line[5] != 0)) puts("FAIL burst");
            else puts("COMPLETE");
        } else if (!strcmp(line, "drive") || !strcmp(line, "drive_reverse")) {
            if (!drive_run(line[5] != 0)) puts("FAIL drive");
            else puts("COMPLETE");
#endif
#if AIR_GATE && !AIR_NO_PHY
        } else if (!strcmp(line, "edges") || !strcmp(line, "edges_reverse")) {
            if (!edges(line[5] != 0)) puts("FAIL edges");
            else puts("COMPLETE");
        } else if (!strcmp(line, "count") || !strcmp(line, "count_reverse")) {
            if (!count_run(line[5] != 0)) puts("FAIL count");
            else puts("COMPLETE");
        } else if (!strcmp(line, "path") || !strcmp(line, "path_reverse")) {
            if (!path_run(line[4] != 0)) puts("FAIL path");
            else puts("COMPLETE");
#endif
        } else if (!strcmp(line, "forward") || !strcmp(line, "reverse")) {
            if (!pair_run(line[0] == 'r')) puts("FAIL pair");
            else puts("COMPLETE");
#else
        } else if (n == 7 && !memcmp(line, "air 3", 5) && line[5] >= '7' && line[5] <= '9'
                   && line[6] >= 'A' && line[6] <= 'Z') {
            trial(line[5] - '0' + 30, line[6], 0);
#if CONFIG_IDF_TARGET_ESP32C6 && !AIR_NO_PHY
        } else if (n == 7 && !memcmp(line, "bit 3", 5) && line[5] >= '7' && line[5] <= '8'
                   && line[6] >= 'A' && line[6] <= 'Z') {
            without_bit25(line[5] - '0' + 30, line[6]);
        } else if (n == 7 && !memcmp(line, "off 3", 5) && line[5] >= '7' && line[5] <= '8'
                   && line[6] >= 'A' && line[6] <= 'Z') {
            trial(line[5] - '0' + 30, line[6], 1);
#endif
#endif
        }
        fflush(stdout);
        n = 0;
    }
}
