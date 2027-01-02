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
        MAC(0x508) = freq[ch];
        MAC(0x554) = 0x40 | (37 + ch);
        for (int n = 0; n < 60; n++) {
            rx[1] = 255;
            MAC(0x104) = 0;
            MAC(0x10c) = 0;
            MAC(0x110) = 0;
            MAC(0x130) = 0;
            MAC(4) = 1;
            bool done = wait_event(0x10c, 30000);
            end += done;
            address += !!MAC(0x104);
            if (done && MAC(0x130)) {
                good++;
                int len = rx[1];
                if (MAC(0x104) && len >= 6 && len <= 37 && (rx[0] & 15) <= 6 &&
                    crc24(2 + len) == MAC(0x40c)) verified++;
            }
            MAC(0x010) = 1;
            off += wait_event(0x110, 200);
            vTaskDelay(1);
        }
        printf("%s ch=%d end=%d address=%d hw=%d verified=%d off=%d\n",
               stage, 37 + ch, end, address, good, verified, off);
    }
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(1000));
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
    printf("start power=%08x\n", (unsigned)PWC);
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
    puts("DONE");
}
