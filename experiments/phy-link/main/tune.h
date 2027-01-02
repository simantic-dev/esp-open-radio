// SPDX-License-Identifier: MIT
/* Passive RX only. The bench owns the analog bus during tuning. */
#include "soc/rtc_cntl_reg.h"
#include "soc/system_reg.h"
#if CONFIG_PM_ENABLE || CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ != 160
#error Use the fixed 160 MHz RAM configuration
#endif

static unsigned analog(unsigned block, unsigned reg, int data)
{
    volatile uint32_t *select = (volatile uint32_t *)0x6000e044;
    volatile uint32_t *cmd = (volatile uint32_t *)0x6000e004;
    uint32_t save = *select;
    *select = (save | (0x7ffu << 8)) & ~(1u << (block == 0x62 ? 11 : 9));
    *cmd = block | reg << 8 | (data < 0 ? 1u << 26 : (unsigned)data << 16 | 1u << 24);
    unsigned left = 100000;
    while ((*cmd & (1u << 25)) && left)
        left--;
    unsigned result = left ? (*cmd >> 16) & 255 : 256;
    *select = save;
    return result;
}

static unsigned report_word(void)
{
    unsigned a = analog(0x63, 3, -1), b = analog(0x63, 4, -1), c = analog(0x63, 5, -1);
    unsigned code = analog(0x62, 5, -1), stat = analog(0x62, 12, -1);
    printf("PLL %02x %02x %02x code=%02x stat=%02x\n", a, b, c, code, stat);
    if ((a | b | c | code | stat) >= 256)
        return UINT32_MAX;
    return a << 16 | b << 8 | c;
}

#include "window.h"
