// SPDX-License-Identifier: MIT
// Copyright 2026 The esp-open-radio contributors
// E272-C6: ESP32-C6 data dump. RAM-only experiment, no transmitted packets or stored samples.
#include <stdio.h>
#include <stdlib.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_cpu.h"
#include "esp_rom_sys.h"
#include "esp_phy_init.h"
#include "esp_phy_cert_test.h"
#include "esp_private/esp_modem_clock.h"
#include "heap_memory_layout.h"
#include "soc/periph_defs.h"
#include "soc/hp_system_reg.h"
#include "modem/modem_syscon_reg.h"

#if !CONFIG_IDF_TARGET_ESP32C6 || !CONFIG_APP_BUILD_TYPE_RAM || CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE
#error "Use the C6 RAM build with PHY storage off"
#endif

#define REG(a) (*(volatile uint32_t *)(a))
#define OWNER REG(HP_SYSTEM_SRAM_USAGE_CONF_REG)
#define CTRL REG(0x600a9004)
#define INDEX REG(0x600a9008)
#define LANES REG(0x600a9014)
#define DONE (1u << 18)
#define GATE (15u << 15)
#define TRIGGER (1u << 19)
#define MARK 0xa5a0055au

extern char _heap_start;
SOC_RESERVE_MEMORY_REGION(0x40840000, 0x40860000, dump);
static volatile uint32_t *const bank = (volatile uint32_t *)0x40840000;

static void history(int change, int stop)
{
    // Fill the ring with four copies of byte 3, then select lanes 0..3 for about 1 us.
    unsigned saved = OWNER;
    for (unsigned i = 0; i <= 257; i++) bank[i] = MARK;
    LANES = 0xc30c3;
    OWNER = saved | (1 << 10);
    INDEX = GATE;
    CTRL = 0x80020101;
    esp_rom_delay_us(60);
    unsigned moving = INDEX & 0x7fff;
    LANES = change ? 0xc2040 : 0xc30c3;
    esp_rom_delay_us(1);
    if (stop) CTRL |= TRIGGER;
    esp_rom_delay_us(60);
    unsigned done = !!(CTRL & DONE), pos = INDEX & 0x7fff;
    CTRL = 0;
    INDEX = 0;
    OWNER = saved;
    unsigned fresh = 0, new = 0, disorder = 0;
    for (unsigned i = 0; i < 257; i++) {
        unsigned w = bank[(pos + i) % 257];
        if (w == MARK) continue;
        fresh++;
        if (w != (w & 255) * 0x01010101u) new++;
        else if (new) disorder++;
    }
    printf("history change=%d stop=%d moving=%u done=%u pos=%u written=%u guard=%d new=%u disorder=%u\n",
           change, stop, moving, done, pos, fresh, bank[257] == MARK, new, disorder);
}

// E225 candidate packing. Compare signed and unsigned steps on the same words.
static void steps(unsigned n, unsigned shift)
{
    unsigned adjacent = 0, distant = 0, raw = 0;
    for (unsigned i = 16; i < n; i++) {
        int a = (bank[i] >> shift) & 1023;
        int b = (bank[i - 1] >> shift) & 1023;
        int c = (bank[i - 16] >> shift) & 1023;
        raw += abs(a - b);
        adjacent += abs((a ^ 512) - (b ^ 512));
        distant += abs((a ^ 512) - (c ^ 512));
    }
    printf(" field%u=%u/%u/%u", shift, adjacent, distant, raw);
}

static void shot(unsigned n, unsigned div, int trigger)
{
    unsigned per = esp_rom_get_cpu_ticks_per_us();
    for (unsigned i = 0; i <= n; i++) bank[i] = MARK;
    unsigned saved = OWNER;
    LANES = 0xc2040;
    OWNER = saved | (1 << 10);
    INDEX = GATE;
    CTRL = 0x80000000u | (div << 15) | n;
    unsigned start = esp_cpu_get_cycle_count();
    if (trigger) CTRL |= TRIGGER;
    while (!(CTRL & DONE) && esp_cpu_get_cycle_count() - start < 3000 * per) ;
    unsigned cycles = esp_cpu_get_cycle_count() - start, done = !!(CTRL & DONE), index = INDEX & 0x7fff;
    CTRL = 0;
    INDEX = 0;
    OWNER = saved;
    unsigned changes = 0, written = 0, mask = 0;
    for (unsigned i = 0; i < n; i++) {
        if (bank[i] == MARK) continue;
        written++;
        if (i && bank[i - 1] != MARK) changes += bank[i] != bank[i - 1];
        mask |= bank[i] ^ bank[0];
    }
    printf("n=%u div=%u trigger=%d done=%u index=%u cycles=%u written=%u guard=%d changes=%u varying=%08x",
           n, div, trigger, done, index, cycles, written, bank[n] == MARK, changes, mask);
    if (done && written == n && n == 16000 && !div) {
        steps(n, 0);
        steps(n, 10);
    }
    putchar('\n');
}

static void receive(void *arg)
{
    esp_phy_test_start_stop(3);
    puts("RX channel 6");
    esp_phy_wifi_rx(6, 0);
    vTaskDelete(NULL);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(500));
    printf("C6 dump RAM cycles/us=%u\n", (unsigned)esp_rom_get_cpu_ticks_per_us());
    REG(MODEM_SYSCON_CLK_CONF_REG) |= MODEM_SYSCON_CLK_DATA_DUMP_EN;
    REG(MODEM_SYSCON_CLK_CONF_FORCE_ON_REG) |= MODEM_SYSCON_CLK_DATA_DUMP_FO;
    REG(MODEM_SYSCON_MODEM_RST_CONF_REG) |= MODEM_SYSCON_RST_DATA_DUMP;
    REG(MODEM_SYSCON_MODEM_RST_CONF_REG) &= ~MODEM_SYSCON_RST_DATA_DUMP;
    if ((uintptr_t)&_heap_start > (uintptr_t)bank || REG(0x600a9020) != 0x02202221 || (OWNER & 0x10f00)) {
        puts("unexpected memory layout, block or owner");
        return;
    }
    puts("before PHY");
    shot(16, 0, 0);
    for (unsigned d = 0; d < 4; d++) {
        shot(4096, d, 1);
        shot(16000, d, 1);
    }
    modem_clock_module_enable(PERIPH_WIFI_MODULE);
    esp_wifi_power_domain_on();
    esp_phy_rftest_config(1);
    esp_phy_rftest_init();
    if (xTaskCreate(receive, "rx", 20480, NULL, 0, NULL) != pdPASS) return;
    vTaskDelay(pdMS_TO_TICKS(500));
    shot(16, 0, 0);
    uint32_t clk = REG(MODEM_SYSCON_CLK_CONF_REG);
    for (unsigned run = 0; run < 4; run++) for (unsigned k = 0; k < 2; k++) {
        printf("run=%u mux=%u\n", run, k);
        REG(MODEM_SYSCON_CLK_CONF_REG) = (clk & ~MODEM_SYSCON_CLK_DATA_DUMP_MUX) | MODEM_SYSCON_CLK_DATA_DUMP_EN |
            (k ? MODEM_SYSCON_CLK_DATA_DUMP_MUX : 0);
        for (unsigned d = 0; d < 4; d++) shot(16000, d, 1);
        if (k == 1) {
            history(0, 1);
            history(1, 0);
            history(1, 1);
        }
    }
    REG(MODEM_SYSCON_CLK_CONF_REG) = clk;
    esp_phy_test_start_stop(0);
    puts("C6 dump end");
    fflush(stdout);
}
