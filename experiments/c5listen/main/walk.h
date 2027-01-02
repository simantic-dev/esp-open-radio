/* SPDX-License-Identifier: MIT */
/* Test channel-control +0x18 under reset, with a complemented address. */
#define TARGET REG(0x600a0034)
#define BASE (AUTO | (1u << 26))

static bool walk_trial(unsigned value, int ch, int sentinel, int *ref)
{
    const unsigned offsets[] = {0, 24, 78};
    CHANNEL = BASE;
    esp_rom_delay_us(10);
    TARGET = value;
    esp_rom_delay_us(10);
    if (TARGET != value) return false;
    CHANNEL = BASE | RELEASE;
    esp_rom_delay_us(500);
    MAC(0x508) = offsets[ch];
    MAC(0x554) = 0x40 | (37 + ch);
    MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
    int idle = fraction(0);
    MAC(4) = 1;
    bool ok = wait_event(0x100, 1000);
    int ready = fraction(0);
    unsigned sum = (REG(0x600a0020) >> 8) & 127;
    ok = ok && ACK && sum == offsets[ch] + 4 && idle >= 0 && ready >= 0 &&
         ready == fraction(32) && read63(1) == sentinel && wait_event(0x10c, 30000) && ACK;
    MAC(0x10) = 1;
    if (!wait_event(0x110, 200) || ACK || !ok || MAC(0x104)) return false;
#ifdef COLD_RX
    printf(" %04x/%04x", idle, ready);
#else
    if (*ref < 0) *ref = ready;
    printf(" %d%d", idle != ready, ready == *ref);
#endif
    vTaskDelay(1);
    return true;
}

#ifdef RX_MARKER
#define AUX REG(0x600a0024)

static bool walk_pass(int sentinel)
{
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    CHANNEL = BASE;
    esp_rom_delay_us(10);
    if (AUX || TARGET || fraction(0) != 0x6667) return false;
    const unsigned words[] = {0, 0x180, 0x3160, 0x20e0};
    unsigned select = REG(0x600af81c);
    bool ok = true;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int i = 0; ok && i < 4; i++) {
            unsigned word = words[pass ? 3 - i : i];
            for (int j = -1; ok && j < 32; j++) {
                int bit = pass && j >= 0 ? 31 - j : j;
                unsigned aux = bit < 0 ? 0 : 1u << bit;
                CHANNEL = BASE;
                esp_rom_delay_us(10);
                AUX = aux;
                esp_rom_delay_us(10);
                printf("marker %d %04x %d %08x", pass, word, bit, (unsigned)AUX);
                for (int k = 0; ok && k < 3; k++) {
                    int ch = pass ? 2 - k : k;
                    int low = 0x66 + ((pass + j + 1) & 1);
                    ok = analog(0x63, 4, 5, low) >= 0 && fraction(0) == 0x6600 + low &&
                         walk_trial(word, ch, sentinel, NULL);
                }
                puts("");
            }
        }
    }
    CHANNEL = BASE;
    esp_rom_delay_us(10);
    AUX = TARGET = 0;
    bool restored = analog(0x63, 4, 5, 0x67) >= 0 && fraction(0) == 0x6667;
    REG(0x600af81c) = select;
    return ok && restored && !AUX && !TARGET;
}
#else
static bool walk_pass(int sentinel)
{
    int ref[] = {-1, -1, -1};
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    CHANNEL = BASE;
    esp_rom_delay_us(10);
    unsigned saved = TARGET;
    bool ok = true;
#ifdef COLD_RX
    if (saved) return false;
    // Four isolated five-bit inputs, followed by adjacent pairs in both orders.
    const unsigned pairs[] = {0x20e0, 0x1d00, 0x3160, 0x2d80};
#endif
    for (int pass = 0; ok && pass < 2; pass++) {
#ifdef COLD_RX
        for (unsigned i = 0; ok && i < 140; i++) {
            unsigned n = pass ? 139 - i : i;
            unsigned value = n < 128 ? (n % 32) << (5 + 5 * (n / 32))
                                     : pairs[n % 4] << (5 * ((n - 128) / 4));
            printf("slots %d %08x", pass, value);
#else
        for (int i = -1; ok && i <= 33; i++) {
            int bit = pass && i >= 0 && i < 32 ? 31 - i : i;
            unsigned value = saved;
            if (bit >= 0 && bit < 32) {
                value &= ~(1u << bit);
            }
            if (bit == 32) value = 0;
            printf("walk %d %d", pass, bit);
#endif
            for (int k = 0; ok && k < 3; k++) {
                int ch = pass ? 2 - k : k;
                ok = walk_trial(value, ch, sentinel, &ref[ch]);
            }
            puts("");
        }
    }
    CHANNEL = BASE;
    esp_rom_delay_us(10);
    TARGET = saved;
    return ok && TARGET == saved;
}
#endif
