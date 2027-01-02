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
    if (*ref < 0) *ref = ready;
    printf(" %d%d", idle != ready, ready == *ref);
    vTaskDelay(1);
    return true;
}

static bool walk_pass(int sentinel)
{
    int ref[] = {-1, -1, -1};
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    CHANNEL = BASE;
    esp_rom_delay_us(10);
    unsigned saved = TARGET;
    bool ok = true;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int i = -1; ok && i <= 33; i++) {
            int bit = pass && i >= 0 && i < 32 ? 31 - i : i;
            unsigned value = saved;
            if (bit >= 0 && bit < 32) {
                value &= ~(1u << bit);
            }
            if (bit == 32) value = 0;
            printf("walk %d %d", pass, bit);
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
