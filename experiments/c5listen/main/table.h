/* SPDX-License-Identifier: MIT */
/* Channel memory only. No explicit I2C burst. Program while held in reset. */
#define MEM_SEL REG(0x600af038)
#define CELL(i) REG(0x600ae000 + 4u * (i))
#define CONFIG REG(0x600a0024)
#define SLOTS REG(0x600a0034)

static const unsigned codes[] = {4, 28, 82};

static bool table_load(unsigned divisor)
{
    static uint8_t data[832];
    for (unsigned i = 0; i < 832; i++) data[i] = 5;
    for (unsigned i = 0; i < 3; i++) {
        unsigned word = (codes[i] << 16) / divisor;
        uint8_t pair[] = {0x63, 4, word >> 8, 0x63, 5, word};
        for (unsigned j = 0; j < 6; j++) data[6*i+j] = pair[j];
    }
    MEM_SEL = 1;
    esp_rom_delay_us(10);
    for (unsigned i = 0; i < 832; i++) CELL(i) = data[i];
    unsigned errors = 0;
    for (unsigned i = 0; i < 832; i++) errors += CELL(i) != data[i];
    MEM_SEL = 0;
    esp_rom_delay_us(10);
    return !errors && !MEM_SEL;
}

static bool table_pass(int sentinel)
{
    static uint8_t old[832];
    unsigned clock = REG(0x600af01c), sel = REG(0x600af81c);
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    if (MEM_SEL || REG(0x600af810) || CONFIG || SLOTS || fraction(0) != 0x6667) return false;
    REG(0x600af01c) = clock | 16;
    MEM_SEL = 1;
    esp_rom_delay_us(10);
    for (unsigned i = 0; i < 832; i++) old[i] = CELL(i);
    bool ok = true;
    for (unsigned i = 0; i < 832; i++) if (old[i] != CELL(i)) ok = false;
#ifdef REVERSE
    const int pass = 1;
#else
    const int pass = 0;
#endif
    for (int n = 0; ok && n < 2; n++) {
        unsigned d = (pass ^ n) ? 72 : 60;
        ok = table_load(d);
        for (int g = 0; ok && g < 7; g++) {
            int mode = pass ? 6 - g : g;
            for (int k = 0; ok && k < 3; k++) {
                int ch = pass ? 2 - k : k;
                unsigned other = (ch + 1) % 3;
                unsigned start = mode == 0 ? 24 : 6 * (mode == 3 ? other : ch);
                unsigned back = mode == 6 ? 24 : 6 * other;
                unsigned cfg = (start << 22) | (back << 12) |
                               ((mode == 1 ? 1u : 2u) << 6) | 2u;
                CONFIG = cfg;
                SLOTS = mode == 2 ? 0 : 1;
                if (CONFIG != cfg || SLOTS != (mode != 2) || PWC != 0xec000000 ||
                    REG(0x600af810) || !prime_pair()) {
                    ok = false;
                    break;
                }
                int manual = -1;
                if (mode < 4) {
                    unsigned base = AUTO | RELEASE | codes[ch];
                    CHANNEL = base;
                    esp_rom_delay_us(10);
                    if (ACK) { ok = false; break; }
                    CHANNEL = base | REQUEST;
                    CHANNEL = base;
                    esp_rom_delay_us(200);
                    manual = fraction(0);
                    ok = ACK && manual >= 0 && manual == fraction(32) && read63(1) == sentinel;
                }
                unsigned word = ((codes[ch] << 16) / d) & 65535;
                expected_pair = word;
                printf("table %d %u %d %08x %u %04x %04x\n", pass, d, mode, cfg,
                       (unsigned)SLOTS, manual < 0 ? 0xffff : manual, word);
                ok = ok && observe(ch, mode == 5, sentinel);
                CHANNEL = AUTO;
                esp_rom_delay_us(10);
            }
        }
    }
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    CONFIG = SLOTS = 0;
    MEM_SEL = 1;
    esp_rom_delay_us(10);
    for (unsigned i = 0; i < 832; i++) CELL(i) = old[i];
    unsigned restored = 0;
    for (unsigned i = 0; i < 832; i++) restored += CELL(i) == old[i];
    printf("restored %u\n", restored);
    MEM_SEL = 0;
    REG(0x600af01c) = clock;
    bool fixed = prime_pair();
    REG(0x600af81c) = sel;
    return ok && fixed && restored == 832 && !MEM_SEL && !CONFIG && !SLOTS &&
           !REG(0x600af810) && read63(1) == sentinel;
}
