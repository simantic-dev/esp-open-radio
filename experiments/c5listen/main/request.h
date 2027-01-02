/* SPDX-License-Identifier: MIT */
/* C5 manual channel comparison, only in a no-PHY power session. */
#define FE_CLOCKS REG(0x600a9c14)
#define FE_FORCE REG(0x600a9c08)
#define SELECT REG(0x600af81c)

static bool manual(unsigned word, bool pulse, unsigned select)
{
    unsigned hits = 0, changed = 0;
    for (int n = 0; n < 16; n++) {
        CHANNEL = word & ~RELEASE;
        esp_rom_delay_us(10);
        CHANNEL = word;
        int marker = 0x6666 + (n & 1);
        if (!put(0x63, 4, 5, marker & 255)) return false;
        SELECT = select;
        if (fraction(0) != marker || ACK) return false;
        if (pulse) {
            CHANNEL = word | REQUEST;
            CHANNEL = word;
        }
        esp_rom_delay_us(500);
        hits += ACK;
        int after = fraction(0);
        if (after < 0 || after != fraction(32) || CHANNEL != word) return false;
        changed += after != marker;
    }
    printf("manual %08x %d %u %u\n", word, pulse, hits, changed);
    return true;
}

static bool request_pass(int sentinel)
{
    unsigned clocks = FE_CLOCKS, force = FE_FORCE, select = SELECT;
    const unsigned low[] = {0, 24, 78};
    bool ok = fraction(0) == 0x6667;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int n = 0; ok && n < 4; n++) {
            int stage = pass ? 3 - n : n;
            FE_CLOCKS = clocks | (stage & 1 ? 0x1800 : 0);
            FE_FORCE = force | (stage & 1 ? 0xf8 : 0);
            unsigned sel = stage & 2 ? 0xffffef : select;
            SELECT = sel;
            printf("bus %d %d %08x %08x %06x\n", pass, stage,
                   (unsigned)FE_CLOCKS, (unsigned)FE_FORCE, (unsigned)SELECT & 0xffffff);
            for (int i = 0; ok && i < 3; i++) {
                unsigned base = RELEASE | (1u << 26) | low[pass ? 2 - i : i];
                ok = manual(base, true, sel) && manual(base | AUTO, false, sel) &&
                     manual(base | AUTO, true, sel) && manual(base | AUTO | HOLD, true, sel);
            }
            CHANNEL = AUTO | (1u << 26);
            esp_rom_delay_us(10);
            CHANNEL |= RELEASE;
            for (int i = 0; ok && i < 3; i++) ok = observe(pass ? 2 - i : i, 0, sentinel);
            if (ok) ok = observe(0, 1, sentinel);
        }
    }
    SELECT = select;
    FE_FORCE = force;
    FE_CLOCKS = clocks;
    return ok && FE_FORCE == force && FE_CLOCKS == clocks && PWC == 0xec000000;
}
