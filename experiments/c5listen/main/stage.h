/* SPDX-License-Identifier: MIT */
/* Only use our own two adjacent commands. Read the pair back before RX. */
#define SLOT(i) REG(0x600afc00u + 4u * (i))
#define BURST REG(0x600af810)

static bool stage_word(unsigned word)
{
    unsigned hi = ((word >> 8) << 16) | 0x0463;
    unsigned lo = ((word & 255) << 16) | 0x0563;
    SLOT(0) = hi;
    SLOT(1) = lo;
    if (SLOT(0) != hi || SLOT(1) != lo || BURST) return false;
    BURST = 0x80400000;
    esp_rom_delay_us(100);
    BURST = 0;
    esp_rom_delay_us(20);
    return fraction(0) == word && fraction(32) == word;
}

static bool stage_pass(int sentinel)
{
    unsigned select = REG(0x600af81c);
    if (BURST || fraction(0) != 0x6667) return false;
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    unsigned a = SLOT(0), b = SLOT(1);
    const unsigned codes[] = {4, 28, 82};
    const unsigned divisors[] = {0, 60, 72, 60, 72, 0};
    bool ok = true;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int i = 0; ok && i < 6; i++) {
            int n = pass ? 5 - i : i;
            unsigned d = divisors[n];
            for (int k = 0; ok && k < 3; k++) {
                int ch = pass ? 2 - k : k;
                unsigned word = d ? ((codes[ch] << 16) / d) & 65535 : 0x6667;
                CHANNEL = AUTO;
                esp_rom_delay_us(10);
                if (!stage_word(word) || PWC != 0xec000000) {
                    ok = false;
                    break;
                }
                expected_pair = word;
                printf("stage %d %d %04x\n", pass, n, word);
                ok = observe(ch, n == 3 || n == 4, sentinel) && fraction(0) == word;
            }
        }
    }
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    bool restored = stage_word(0x6667);
    SLOT(0) = a;
    SLOT(1) = b;
    REG(0x600af81c) = select;
    return ok && restored && SLOT(0) == a && SLOT(1) == b && !BURST;
}
