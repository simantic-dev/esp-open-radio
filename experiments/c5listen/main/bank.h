/* SPDX-License-Identifier: MIT */
/* Compare APB visibility with CHAN_FREQ_MEM_EN clear and set. */
#define MEM_SEL REG(0x600af038)
#define FE_CLOCK REG(0x600af01c)
#define WORD(o) REG(0x600a0000u + (o))
static bool bank_pass(int sentinel)
{
    if (MEM_SEL || REG(0x600af810) || PWC != 0xec000000) return false;
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    unsigned saved = FE_CLOCK;
    const unsigned bases[] = {0, 0x9000, 0xa000, 0xb000, 0xc000, 0xd000, 0xe000, 0xf000};
    for (unsigned stage = 0; stage < 3; stage++) {
        FE_CLOCK = saved | (stage == 1 ? 16 : 0);
        esp_rom_delay_us(10);
        printf("clock %u %08x\n", stage, (unsigned)FE_CLOCK);
        for (unsigned b = 0; b < sizeof(bases) / sizeof(bases[0]); b++) {
            unsigned base = bases[b];
            for (unsigned page = base; page < base + 0x1000; page += 0x80) {
                unsigned sample[32], changed = 0, stable = 0, occupied = 0;
                for (unsigned i = 0; i < 32; i++) sample[i] = WORD(page + 4 * i);
                MEM_SEL = 1;
                esp_rom_delay_us(10);
                for (unsigned i = 0; i < 32; i++) {
                    unsigned v = WORD(page + 4 * i);
                    changed += v != sample[i];
                    occupied += !!v;
                }
                MEM_SEL = 0;
                esp_rom_delay_us(10);
                for (unsigned i = 0; i < 32; i++) stable += sample[i] == WORD(page + 4 * i);
                if (changed || occupied) printf("page %04x %u %u %u\n", page, occupied, changed, stable);
            }
        }
    }
    if (FE_CLOCK != saved) return false;
    for (int p = 0; p < 2; p++) {
        MEM_SEL = p;
        unsigned old = WORD(0xfc00);
        unsigned token = (0x66 + p) << 16 | 0x0563;
        WORD(0xfc00) = token;
        for (int j = 0; j < 3; j++) {
            MEM_SEL = p ^ (j & 1);
            esp_rom_delay_us(10);
            printf("view %d %d", p, (int)MEM_SEL);
            for (int i = 0; i < 4; i++) printf(" %d", WORD(0xfc00 + i * 256) == token);
            puts("");
        }
        WORD(0xfc00) = old;
        bool ok = WORD(0xfc00) == old;
        MEM_SEL = 0;
        if (!ok) return false;
    }
    return !MEM_SEL && read63(1) == sentinel && fraction(0) == 0x6667;
}
