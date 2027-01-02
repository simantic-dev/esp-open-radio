/* SPDX-License-Identifier: MIT */
/* Independent inputs after the single-bit removal experiment. */
#define TARGET REG(0x600a0034)
static bool pair78_pass(int sentinel)
{
    CHANNEL = AUTO | (1u << 26);
    esp_rom_delay_us(10);
    unsigned saved = TARGET;
#ifdef COLD_RX
    if (saved) return false;
#endif
    bool ok = true;
    const unsigned words[] = {saved, 0, 0x80, 0x100, 0x180, 0x180, saved};
    for (int pass = 0; ok && pass < 2; pass++) {
        for (unsigned i = 0; ok && i <= 6; i++) {
            unsigned index = pass ? 6 - i : i;
            unsigned stage = index == 6 ? 0 : index;
            unsigned value = words[index];
            CHANNEL = AUTO | (1u << 26);
            esp_rom_delay_us(10);
            TARGET = value;
            esp_rom_delay_us(10);
            printf("pair78 %d %u\n", pass, stage);
            for (int k = 0; ok && k < 3; k++)
                ok = TARGET == value && observe(pass ? 2 - k : k, stage == 5, sentinel)
                     && TARGET == value;
        }
    }
    CHANNEL = AUTO | (1u << 26);
    esp_rom_delay_us(10);
    TARGET = saved;
    return ok && TARGET == saved;
}
