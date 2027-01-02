/* SPDX-License-Identifier: MIT */
/* ESP-IDF v6.1.1 sleep_phy.c and modem_syscon_reg.h. No Wi-Fi MAC start. */
static bool gain_pass(int sentinel)
{
    unsigned saved = GAIN_CLOCKS;
    unsigned clocks = saved | 0x5ff | FE_ADC | PWDET;
    GAIN_CLOCKS = clocks;
    esp_rom_delay_us(100);
    unsigned old = AGC_CONF & AGC_DIS;
    bool ok = GAIN_CLOCKS == clocks;
#ifdef RX_ACTIVITY
    const int stages[] = {0, 4, 1, 2, 3, 4, 0};
#else
    const int stages[] = {0, 1, 0, 2, 0, 3, 0, 4};
#endif
    for (int pass = 0; ok && pass < 2; pass++) {
        for (unsigned n = 0; ok && n < sizeof(stages) / sizeof(stages[0]); n++) {
            int stage = stages[n];
            if (pass && stage >= 1 && stage <= 3) stage = 4 - stage;
            unsigned disable = stage == 1 ? AGC_DIS : 0;
            unsigned drop = stage == 2 ? FE_ADC : stage == 3 ? PWDET : 0;
            AGC_CONF = (AGC_CONF & ~AGC_DIS) | disable;
            GAIN_CLOCKS = clocks & ~drop;
            esp_rom_delay_us(100);
#ifdef RX_ACTIVITY
            bool wrong = stage != 0;
#else
            bool wrong = stage == 4;
#endif
            printf("gain %d %d\n", pass, stage);
            for (int k = 0; ok && k < 3; k++) {
                ok = GAIN_CLOCKS == (clocks & ~drop) && (AGC_CONF & AGC_DIS) == disable &&
                     PWC == 0xec000000 && observe(pass ? 2 - k : k, wrong, sentinel);
            }
            GAIN_CLOCKS = clocks;
        }
    }
    AGC_CONF = (AGC_CONF & ~AGC_DIS) | old;
    ok = ok && (AGC_CONF & AGC_DIS) == old;
    GAIN_CLOCKS = saved;
    return ok && GAIN_CLOCKS == saved;
}
