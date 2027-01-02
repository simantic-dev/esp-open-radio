/* SPDX-License-Identifier: MIT */
/* Compare FECOEX words in the C5 retention span. Only change them under
 * channel reset. Save locally for restoration, never log entry contents. */
static bool neighbor_pass(int sentinel)
{
    const unsigned offsets[] = {0x34, 0x24};
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 2; i++) {
            unsigned offset = offsets[pass ? 1 - i : i];
            volatile uint32_t *reg = &REG(0x600a0000 + offset);
            CHANNEL = AUTO | (1u << 26);
            esp_rom_delay_us(10);
            unsigned saved = *reg;
            bool ok = true;
            for (int stage = 0; ok && stage < 4; stage++) {
                CHANNEL = AUTO | (1u << 26);
                esp_rom_delay_us(10);
                if (stage == 1) *reg = 0;
                if (stage == 2) *reg = saved;
                esp_rom_delay_us(10);
                printf("neighbor %d %02x %d %d %d\n", pass, offset, stage, !!saved, !!*reg);
                ok = *reg == (stage == 1 ? 0 : saved);
                for (int k = 0; ok && k < 3; k++)
                    ok = observe(pass ? 2 - k : k, stage == 3, sentinel);
            }
            CHANNEL = AUTO | (1u << 26);
            esp_rom_delay_us(10);
            *reg = saved;
            if (*reg != saved || !ok) return false;
        }
    }
    return true;
}
