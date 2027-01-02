/* SPDX-License-Identifier: MIT */
/* Span lengths from ESP-IDF v6.1.1 esp32c5/phy_init_data.c, sleep_retention_phy_fe_init. */
#define FE_WORDS (21 + 35 + 56)
static unsigned fe_offset(unsigned i)
{
    if (i < 21) return 4 * i;
    if (i < 56) return 0x400 + 4 * (i - 21);
    return 0x800 + 4 * (i - 56);
}

static void snapshot(unsigned *values)
{
    for (unsigned i = 0; i < FE_WORDS; i++) values[i] = REG(0x600a0000 + fe_offset(i));
}

static bool front_pass(int sentinel)
{
    static const unsigned offsets[] = {0, 24, 78, 78, 24, 0};
    unsigned idle[FE_WORDS], pulse[FE_WORDS], ready[FE_WORDS], off[FE_WORDS];
    MAC(0x51c) = 0x89bed600;
    MAC(0x524) = 0x8e;
    for (unsigned n = 0; n < sizeof(offsets) / sizeof(offsets[0]); n++) {
        unsigned base = AUTO | (1u << 26);
        CHANNEL = base | offsets[n];
        esp_rom_delay_us(10);
        CHANNEL |= RELEASE;
        snapshot(idle);
        CHANNEL |= REQUEST;
        CHANNEL &= ~REQUEST;
        esp_rom_delay_us(500);
        snapshot(pulse);
        CHANNEL = base;
        esp_rom_delay_us(10);
        CHANNEL |= RELEASE;
        MAC(0x508) = offsets[n];
        MAC(0x554) = 0x40 | 37;
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
        MAC(4) = 1;
        bool ok = wait_event(0x100, 1000);
        unsigned mirror = (REG(0x600a206c) >> 6) & 127;
        snapshot(ready);
        ok = ok && wait_event(0x10c, 30000);
        MAC(0x10) = 1;
        if (!wait_event(0x110, 200) || !ok) return false;
        snapshot(off);
        printf("offset %u mirror %u\n", offsets[n], mirror);
        for (unsigned i = 0; i < FE_WORDS; i++) {
            if (!n || idle[i] != pulse[i] || idle[i] != ready[i] || idle[i] != off[i])
                printf("%03x %08x %08x %08x %08x\n", fe_offset(i), idle[i], pulse[i], ready[i], off[i]);
        }
    }
    return observe(0, 0, sentinel) && observe(0, 1, sentinel);
}
