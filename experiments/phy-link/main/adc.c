// SPDX-License-Identifier: MIT
/* S3 only. PBUS interface and RX power words from
 * h0m3us3r/eSpDR (0BSD, esp32s3/src/radio.c). See README.md for controls. */
#include <stdio.h>
#include <stdbool.h>
#include "esp_rom_sys.h"
#include "esp_private/regi2c_ctrl.h"
#include "soc/regi2c_bbpll.h"
#include "soc/soc.h"

#define RX 0x6001c080
#define PBUS 0x60006104
#define MODE 0x6000610c
#define FORCE 0x60006110

extern bool adc_capture(unsigned stage);

static bool pbus(unsigned block, unsigned index, unsigned value)
{
    unsigned cmd = (REG_READ(PBUS) & ~0x1fffeu) | (block << 2) | (value << 6) | (index << 15);
    REG_WRITE(PBUS, cmd | 2);
    unsigned limit = 10000;
    while ((REG_READ(FORCE) >> 31) && limit)
        limit--;
    REG_WRITE(PBUS, cmd);
    return limit > 0;
}

bool adc_test(bool *restored)
{
    unsigned mode = REG_READ(MODE), ctrl = REG_READ(PBUS);
    unsigned rx = REG_READ(RX), force = REG_READ(FORCE);
    unsigned div = REGI2C_READ(I2C_BBPLL, I2C_BBPLL_RSTB_DIV_ADC);
    unsigned input = REGI2C_READ(I2C_BBPLL, I2C_BBPLL_BBADC_INPUT_SHORT);
    if (div == 0xff || !(div & 1) || (input & 4) || (ctrl & 1) || (force >> 31))
        return false;

    REG_SET_BIT(RX, 1);
    REG_CLR_BIT(MODE, 1u << 27);
    REG_SET_BIT(PBUS, 1);
    bool ok = pbus(4, 1, 0) && pbus(5, 1, 0);
    REG_SET_BIT(FORCE, 1u << 24);
    ok = ok && pbus(0, 1, 0x184) && pbus(1, 1, 0x189) && pbus(1, 2, 0);
    REG_SET_BIT(FORCE, 0xc000);
    REG_CLR_BIT(0x6002600c, 2);
    ok = ok && pbus(0, 1, 0x1d4) && pbus(1, 2, 0x40);
    esp_rom_delay_us(800);
    ok = ok && adc_capture(1);
    *restored = REGI2C_READ(I2C_BBPLL, I2C_BBPLL_RSTB_DIV_ADC) == div &&
                REGI2C_READ(I2C_BBPLL, I2C_BBPLL_BBADC_INPUT_SHORT) == input;
    *restored &= pbus(0, 1, 0);
    *restored &= pbus(1, 1, 0);
    *restored &= pbus(1, 2, 0);
    REG_WRITE(PBUS, ctrl);
    REG_WRITE(MODE, mode);
    REG_WRITE(FORCE, force);
    REG_WRITE(RX, rx);
    *restored &= REG_READ(PBUS) == ctrl && REG_READ(MODE) == mode && REG_READ(RX) == rx &&
                 !((REG_READ(FORCE) ^ force) & 0x3fffffffu);
    return ok;
}
