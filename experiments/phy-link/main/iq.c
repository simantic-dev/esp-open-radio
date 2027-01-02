// SPDX-License-Identifier: MIT
/* E223/E225 single-shot capture. RX controls from h0m3us3r/eSpDR
 * (0BSD, esp32s3/src/board.h and radio.c). No vendor PHY startup. */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_rom_sys.h"
#include "esp_private/periph_ctrl.h"
#include "heap_memory_layout.h"
#include "esp_cpu.h"
#include "esp_private/regi2c_ctrl.h"
#include "soc/regi2c_bbpll.h"
#include "soc/syscon_reg.h"
#include "tune.h"

#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_APP_BUILD_TYPE_RAM || !CONFIG_FREERTOS_UNICORE || CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE
#error S3 RAM bench only
#endif

SOC_RESERVE_MEMORY_REGION(0x3fcd0000, 0x3fce0000, iq);
#define BANK 0x600c101c
#define LANES 0x60033d90
#define CTRL 0x60033d5c
#define BB 0x6002600c
#define WIDTH 0x60006100
#define TRIM 0x60006074
#define OFFSET 0x60006078
#define FIELDS ((63u << 12) | (63u << 3))
#define N 4096

static int signed10(unsigned v)
{
    return (int)((v & 1023) ^ 512) - 512;
}

static bool baseline(unsigned base)
{
    volatile uint32_t *buf = (volatile uint32_t *)0x3fcd0000;
    for (unsigned i = 0; i <= N; i++)
        buf[i] = 0xdeadbeef;
    unsigned cfg = 0x80000000u | N;
    REG_WRITE(TRIM, base);
    esp_rom_delay_us(50);
    REG_WRITE(BANK, 4);
    REG_WRITE(CTRL, cfg);
    REG_WRITE(CTRL, cfg | (1u << 19));
    unsigned t = esp_cpu_get_cycle_count();
    esp_rom_delay_us(20);
    REG_WRITE(TRIM, base);
    while (!(REG_READ(CTRL) & (1u << 18)) && esp_cpu_get_cycle_count() - t < 1600000) {}
    bool done = REG_READ(CTRL) & (1u << 18);
    REG_WRITE(CTRL, 0);
    REG_WRITE(BANK, 0);
    unsigned written = 0, delta = 0, first = N, prev = 0;
    for (unsigned i = 0; i < N; i++) {
        unsigned w = buf[i], iq = w & 0xfffff;
        written += w != 0xdeadbeef;
        if (i && iq != prev) {
            delta++;
            if (first == N)
                first = i;
        }
        prev = iq;
    }
    bool ok = done && buf[N] == 0xdeadbeef && written == N && check_window() && !misses;
    printf("IQ 0 ok=%d us=20 begin=%d,%d end=%d,%d first=%u changes=%u\n", ok,
           signed10(buf[0]), signed10(buf[0] >> 10), signed10(prev), signed10(prev >> 10), first, delta);
    return ok;
}

extern bool adc_test(bool *restored);

void dump_pairs(unsigned stage, const volatile uint32_t *buf, unsigned count)
{
    for (unsigned i = 0; i < count; i += 32) {
        char data[161];
        for (unsigned j = 0; j < 32; j++) {
            unsigned v = buf[i+j];
            for (unsigned k = 0; k < 5; k++, v >>= 4)
                data[5*j + 4-k] = "0123456789abcdef"[v & 15];
        }
        data[160] = 0;
        printf("D %u %u %s\n", stage, i, data);
    }
}

bool adc_capture(unsigned stage)
{
    extern bool receive_peer(unsigned stage);
    return check_window() && !misses && receive_peer(stage) && check_window() && !misses;
}

static void probe(void)
{
    unsigned bank = REG_READ(BANK), ctrl = REG_READ(CTRL), lanes = REG_READ(LANES);
    unsigned bb = REG_READ(BB), width = REG_READ(WIDTH);
    unsigned trim = REG_READ(TRIM), offset = REG_READ(OFFSET);
    if ((ctrl >> 31) || (bank & 15)) {
        puts("IQ busy");
        return;
    }
    unsigned base = trim & ~FIELDS;
    REG_WRITE(LANES, 0xc2040);
    REG_WRITE(OFFSET, offset & ~((511u << 13) | (511u << 2)));
    bool ok = baseline(base);
    REG_CLR_BIT(WIDTH, 0x3f0000);
    REG_WRITE(BB, (bb & ~14u) | (1u << 28));
    esp_rom_delay_us(1);
    REG_SET_BIT(BB, 2);
    esp_rom_delay_us(300);
    bool restored = true;
    REG_WRITE(TRIM, base | FIELDS);
    REG_WRITE(OFFSET, REG_READ(OFFSET) | (80u << 13) | (80u << 2));
    ok = ok && adc_test(&restored);
    REG_WRITE(TRIM, trim);
    REG_WRITE(OFFSET, offset);
    REG_WRITE(WIDTH, width);
    REG_WRITE(BB, bb);
    REG_WRITE(LANES, lanes);
    REG_WRITE(CTRL, ctrl);
    REG_WRITE(BANK, bank);
    printf("IQ complete=%d restored=%d\n", ok, restored && REG_READ(LANES) == lanes && REG_READ(BANK) == bank &&
           !((REG_READ(CTRL) ^ ctrl) & 0x80080000) && REG_READ(BB) == bb && REG_READ(WIDTH) == width &&
           REG_READ(TRIM) == trim && REG_READ(OFFSET) == offset);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(750));
    printf("ROLE 40 %s\n", CONFIG_IDF_TARGET);
    extern char _heap_start;
    if ((uintptr_t)&_heap_start >= 0x3fcd0000) {
        puts("heap overlap");
        return;
    }
    unsigned pw = REG_READ(RTC_CNTL_DIG_PWC_REG), iso = REG_READ(RTC_CNTL_DIG_ISO_REG);
    REG_CLR_BIT(RTC_CNTL_DIG_PWC_REG, RTC_CNTL_WIFI_FORCE_PD);
    esp_rom_delay_us(10);
    REG_CLR_BIT(RTC_CNTL_DIG_ISO_REG, RTC_CNTL_WIFI_FORCE_ISO);
    if (prepare_window()) {
        wifi_module_enable();
        unsigned clock = REG_READ(SYSTEM_WIFI_CLK_EN_REG);
        REG_SET_BIT(SYSTEM_WIFI_CLK_EN_REG, 1u << 6);
        probe();
        REG_WRITE(SYSTEM_WIFI_CLK_EN_REG, clock);
        wifi_module_disable();
    }
    restore_window();
    REG_WRITE(RTC_CNTL_DIG_ISO_REG, iso);
    REG_WRITE(RTC_CNTL_DIG_PWC_REG, pw);
    puts("END iq");
}
