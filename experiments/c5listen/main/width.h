/* SPDX-License-Identifier: MIT */
/* No channel request while the temporary patterns are present. */
#define MEM_SEL REG(0x600af038)
#define CELL(i) REG(0x600ae000 + 4u * (i))

static bool width_pass(int sentinel)
{
    static unsigned old[1024];
    if (MEM_SEL || REG(0x600af810) || PWC != 0xec000000) return false;
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    unsigned clock = REG(0x600af01c);
    REG(0x600af01c) = clock | 16;
    MEM_SEL = 1;
    esp_rom_delay_us(10);
    unsigned mask = 0;
    for (int i = 0; i < 1024; i++) mask |= old[i] = CELL(i);
    printf("occupied %08x\n", mask);
    static bool unstable[1024];
    for (int pass = 0; pass < 12; pass++) {
        unsigned misses = 0, bad = 0;
        for (unsigned i = 0; i < 1024; i++) {
            unsigned v = CELL(i);
            if (v != old[i]) {
                misses++;
                unstable[i] = true;
            }
            bad += unstable[i];
        }
        printf("baseline %d %u %u\n", pass, misses, bad);
    }
    for (unsigned i = 0; i < 1024; i += 32) {
        unsigned mask = 0;
        for (unsigned j = 0; j < 32; j++)
            if (unstable[i+j]) mask |= 1u << j;
        printf("vary %u %08x\n", i, mask);
    }
    bool ok = mask == 255;
    for (int i = 0; i < 832; i++) ok = ok && !unstable[i];
    if (ok) {
        for (int pass = 0; pass < 2; pass++) {
            for (int stage = 0; stage < 4; stage++) {
                for (int j = 0; j < 832; j++) {
                    int i = pass ? 831 - j : j;
                    CELL(i) = stage == 0 ? 0 : stage == 1 ? ~0u : stage == 2 ? i & 255 : i >> 8;
                }
                MEM_SEL = 0;
                esp_rom_delay_us(10);
                unsigned hidden = 0, errors = 0;
                for (int i = 0; i < 832; i++) hidden += CELL(i) == 0;
                MEM_SEL = 1;
                esp_rom_delay_us(10);
                for (unsigned i = 0; i < 832; i++) {
                    unsigned expected = stage == 0 ? 0 : stage == 1 ? 255 : stage == 2 ? i & 255 : i >> 8;
                    errors += CELL(i) != expected;
                }
                printf("pattern %d %d %u %u\n", pass, stage, hidden, errors);
                ok = ok && !errors;
            }
        }
        for (int i = 0; i < 832; i++) CELL(i) = old[i];
        unsigned restored = 0;
        for (int i = 0; i < 832; i++) restored += CELL(i) == old[i];
        printf("restored %u\n", restored);
        ok = ok && restored == 832;
    }
    MEM_SEL = 0;
    REG(0x600af01c) = clock;
    return ok && !MEM_SEL && read63(1) == sentinel && fraction(0) == 0x6667;
}
