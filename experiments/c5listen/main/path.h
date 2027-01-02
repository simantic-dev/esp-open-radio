/* SPDX-License-Identifier: MIT */
#define PATH_WORD REG(0x600a0020)

static bool path_trial(unsigned base, unsigned low, unsigned freq)
{
    unsigned word = base | low;
    CHANNEL = word;
    esp_rom_delay_us(10);
    CHANNEL = word | RELEASE;
    if (ACK || PATH_WORD) return false;
    CHANNEL |= REQUEST;
    CHANNEL &= ~REQUEST;
    esp_rom_delay_us(500);
    unsigned pulse = PATH_WORD, manual_done = ACK;
    CHANNEL = word;
    esp_rom_delay_us(10);
    CHANNEL = word | RELEASE;
    if (ACK || PATH_WORD) return false;
    MAC(0x508) = freq;
    MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
    MAC(4) = 1;
    bool ok = wait_event(0x100, 1000);
    unsigned ready = PATH_WORD, ready_done = ACK;
    unsigned mirror = (REG(0x600a206c) >> 6) & 127;
    int sample = fraction(0);
    ok = ok && wait_event(0x10c, 30000);
    unsigned end = PATH_WORD, end_done = ACK;
    MAC(0x10) = 1;
    if (!wait_event(0x110, 200) || !ok || sample < 0) return false;
    unsigned off = PATH_WORD, off_done = ACK;
    esp_rom_delay_us(500);
    unsigned later = PATH_WORD, late_done = ACK;
    printf("path %08x %u %u %u %08x %08x %08x %08x %08x %u%u%u%u%u %04x\n",
           word | RELEASE, low, freq, mirror, pulse, ready, end, off, later,
           manual_done, ready_done, end_done, off_done, late_done, sample);
    return true;
}

static bool path_pass(int sentinel)
{
    const unsigned offsets[] = {0, 1, 2, 4, 8, 16, 24, 32, 39, 64, 78};
    const unsigned masks[] = {0, AUTO, AUTO | (1u << 26), AUTO | (1u << 26) | HOLD};
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    MAC(0x554) = 0x40 | 37;
    for (int pass = 0; pass < 2; pass++) {
        printf("order %d\n", pass);
        for (unsigned m = 0; m < 4; m++) {
            unsigned mask = masks[pass ? 3 - m : m];
            for (unsigned n = 0; n < sizeof(offsets) / sizeof(offsets[0]); n++) {
                unsigned x = offsets[pass ? sizeof(offsets) / sizeof(offsets[0]) - 1 - n : n];
                if (!path_trial(mask, x, 24) || !path_trial(mask, 24, x)) return false;
            }
        }
        printf("field %d\n", pass);
        for (unsigned n = 0; n < 32; n++) {
            unsigned code = pass ? 31 - n : n;
            unsigned base = AUTO | (code << 23);
            if (!path_trial(base, 24, 0) || !path_trial(base, 24, 24) ||
                !path_trial(base, 24, 78)) return false;
        }
    }
    CHANNEL = AUTO | (1u << 26);
    esp_rom_delay_us(10);
    CHANNEL |= RELEASE;
    return observe(0, 0, sentinel) && observe(0, 1, sentinel);
}
