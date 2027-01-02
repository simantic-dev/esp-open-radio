// SPDX-License-Identifier: MIT
// C6 RAM probe. The command range follows ESP-IDF v5.4.4 phy_common.c.
// Keep the hardware channel arithmetic active while supplying both bytes.
#define MEM_CLK REG(0x600af01cu)
#define MEM_PWR REG(0x600af028u)
#define SLOT(i) REG(0x600afc00u + 4u * (i))
#define BURST REG(0x600af810u)
#define STATUS REG(0x600af814u)

static int load_pair(unsigned first, unsigned word)
{
    unsigned high = (word >> 8) << 16 | 0x0463;
    unsigned low = (word & 255) << 16 | 0x0563;
    SLOT(first) = high;
    SLOT(first + 1) = low;
    return SLOT(first) == high && SLOT(first + 1) == low;
}

static int issue(unsigned first, unsigned last, unsigned host)
{
    unsigned before = read_fraction(0);
    unsigned cmd = (0x8000u | last << 6 | first) << (host * 16);
    // DONE may already be high. Verify the actual fraction in the replay.
    unsigned pre = STATUS & 7;
    BURST = cmd;
    esp_rom_delay_us(100);
    unsigned post = STATUS & 7;
    BURST = 0;
    esp_rom_delay_us(20);
    unsigned after = read_fraction(0);
    printf("BURST %08x %u %u %04x %04x\n", cmd, pre, post, before, after);
    return (before | after) <= 65535 && post == 1;
}

static int test_pairs(int reverse, unsigned original)
{
    const unsigned starts[] = {0, 7, 31, 62};
    for (unsigned i = 0; i < 4; i++) {
        unsigned f = starts[reverse ? 3-i : i];
        unsigned w = (i & 1) ? 0x5ddd : 0x0888;
        if (!load_pair(f, w) || !issue(f, f+1, 0) || !issue(f, f, 1) || !issue(f+1, f+1, 1) ||
            !load_pair(f, 0x7777) || !issue(f, f+1, 1)) return 0;
    }
    struct comparison trial;
    if (!start_comparison(&trial)) return 0;
    const unsigned codes[] = {4, 28, 82};
    for (unsigned i = 0; i < 3; i++) {
        trial.first[i] = ((codes[i] << 16) / 60) & 0xffff;
        if (!load_pair(2*i, trial.first[i])) return 0;
    }
    // E289. Leave other channel operations in place.
    unsigned manual = original;
    for (unsigned b = 5; b <= 20; b += 5) {
        unsigned v = (original >> b) & 31;
        if (v == 7 || v == 8) manual &= ~(31u << b);
    }
#if AIR_NO_PHY
    if (original != 0) return 0;
#else
    if (manual == original) return 0;
#endif
    if (!load_pair(62, 0x0888)) return 0;
    for (unsigned g = 0; g < 6; g++) {
        unsigned stage = reverse && g >= 1 && g <= 3 ? 4-g : g;
        CONTROL = BASE & ~RELEASE;
        esp_rom_delay_us(10);
        int baseline = stage == 0 || stage == 5;
        unsigned selectors = baseline ? original : manual;
        WORD_D8 = selectors;
        for (unsigned i = 0; i < 3; i++) {
            unsigned idx = reverse ? 2-i : i;
            unsigned f = baseline ? 62 : 2 * ((idx + (stage == 2)) % 3);
            if (!select_word(BASE | PLUS9)) return 0;
            if (WORD_D8 != selectors || !issue(f, f + 1, 1)) return 0;
            if (!observe_group(&trial, idx, stage, stage == 4, BASE | PLUS9, 0) ||
                (POWER & (1u << 28)) || WORD_D8 != selectors) return 0;
        }
    }
    return 1;
}

static int burst_run(int reverse)
{
    unsigned clk = MEM_CLK, pwr = MEM_PWR, power = POWER;
    if ((power & (1u << 28)) || (pwr & 0x200) || BURST) return 0;
    unsigned saved[64], start = read_fraction(0), d8 = WORD_D8;
    if (start > 65535) return 0;
    CONTROL = BASE & ~RELEASE;
    esp_rom_delay_us(10);
    MEM_CLK = clk | 0x20;
    MEM_PWR = pwr | 0x100;
    esp_rom_delay_us(50);
    for (unsigned i = 0; i < 64; i++) saved[i] = SLOT(i);
    for (unsigned i = 0; i < 64; i++) SLOT(i) = ((0x40 + i) << 16) | 0x0563;
    unsigned n = 0;
    for (unsigned i = 0; i < 256; i++) n += SLOT(i) == (((0x40 + (i % 64)) << 16) | 0x0563);
    printf("BANK %u\n", n);
    int ok = n == 256 && test_pairs(reverse, d8);
    CONTROL = BASE & ~RELEASE;
    esp_rom_delay_us(10);
    WORD_D8 = d8;
    for (unsigned i = 0; i < 64; i++) SLOT(i) = saved[i];
    for (unsigned i = 0; i < 64; i++) if (SLOT(i) != saved[i]) ok = 0;
    MEM_PWR = pwr;
    MEM_CLK = clk;
    if (analog(0x63, 4, start >> 8) > 255 || analog(0x63, 5, start & 255) > 255 ||
        read_fraction(0) != start) ok = 0;
    return ok && POWER == power && MEM_PWR == pwr && MEM_CLK == clk && WORD_D8 == d8;
}
