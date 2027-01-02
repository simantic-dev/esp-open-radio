// SPDX-License-Identifier: MIT
// Compare C5's request+11 and request+12 controls on the C6.
// Reuse this experiment's C6 baseband setup, with no PHY startup.
#define RELEASE (1u << 30)
#define REQUEST (1u << 14)
#define ENABLE (1u << 25)

static unsigned fraction(void)
{
    unsigned h = analog(0x63, 4, -1), l = analog(0x63, 5, -1);
    return (h | l) > 255 ? 65536 : h * 256 + l;
}

static int requests(unsigned mask, int pulse)
{
    unsigned hits = 0;
    for (int i = 0; i < 32; i++) {
        CHANNEL = mask;
        esp_rom_delay_us(10);
        CHANNEL = mask | RELEASE;
        if (DONE || (POWER >> 28) != 14) return 0;
        if (pulse) {
            CHANNEL = mask | RELEASE | REQUEST;
            CHANNEL = mask | RELEASE;
        }
        esp_rom_delay_us(500);
        if (CHANNEL != (mask | RELEASE)) return 0;
        hits += !!DONE;
    }
    printf("MASK %08x %d %u\n", mask, pulse, hits);
    return 1;
}

static int observe(unsigned offset, unsigned white, unsigned count)
{
    unsigned r = 0, e = 0, d = 0, addr = 0, timeout = 0, bb = 0, frac = 0, same = 0;
    MAC(0x508) = offset;
    MAC(0x554) = 0x40 | white;
    if (MAC(0x508) != offset || MAC(0x554) != (0x40 | white)) return 0;
    for (unsigned i = 0; i < count; i++) {
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
        MAC(4) = 1;
        if (!event(0x100, 1000)) { MAC(0x10) = 1; return 0; }
        r += !!DONE;
        unsigned b = BB(0x6c), f = fraction();
        if (!i) { bb = b; frac = f; }
        same += b == bb && f == frac;
        int ended = event(0x10c, 30000);
        e += !!DONE;
        addr += !!MAC(0x104);
        timeout += MAC(0x860) == 1;
        MAC(0x10) = 1;
        if (!event(0x110, 200) || !ended || f > 65535 || (POWER >> 28) != 14) return 0;
        d += !!DONE;
        vTaskDelay(1);
    }
    printf("OBS %u %u %u %u %u %u %08x %04x %u %u %u\n",
           offset, white, count, r, e, d, bb, frac, same, addr, timeout);
    return 1;
}

static int measure(int reverse)
{
    const unsigned masks[] = {0, 1u<<28, ENABLE, ENABLE | (1u<<26),
                              ENABLE | (1u<<29), 1u<<26, ENABLE | (1u<<28)};
    const unsigned offsets[] = {0, 24, 78};
    unsigned arms = 2 * sizeof masks / sizeof masks[0];
    for (unsigned n = 0; n < arms; n++) {
        unsigned i = reverse ? arms - 1 - n : n;
        if (!requests(masks[i/2], i & 1)) return 0;
        for (unsigned ch = 0; ch < 3; ch++)
            if (!observe(offsets[ch], 37 + ch, 20)) return 0;
    }
    // Change each bit independently while keeping whitening at 37.
    if (!requests(ENABLE, 0)) return 0;
    const unsigned steps[] = {0, 1, 2, 4, 8, 16, 32, 64, 78};
    for (int n = 0; n < 9; n++)
        if (!observe(steps[reverse ? 8-n : n], 37, 4)) return 0;
    if (!observe(24, 37, 4) || !observe(24, 38, 4) || !observe(24, 39, 4)) return 0;
    // Positive control for detecting fraction changes at the very same boundary.
    const unsigned words[] = {0x0889, 0x6eef, 0xdddd};
    for (int n = 0; n < 3; n++) {
        unsigned w = words[reverse && n < 2 ? 1-n : n];
        if (!put(0x63, 4, w >> 8) || !put(0x63, 5, w & 255) || !observe(24, 38, 4)) return 0;
    }
    return fraction() == 0xdddd;
}

static int pair_run(int reverse)
{
    static uint8_t rx[264] __attribute__((aligned(4)));
    modem_clock_module_enable(PERIPH_PHY_MODULE);
    REG(0x600a9814u) |= 0x1e000;
    REG(0x600a9818u) |= 0x1e000;
    REG(0x600af018u) |= 4;
    REG(0x600af01cu) |= 4;
    REG(0x600af010u) |= 1;
    unsigned initial = POWER;
    if (initial != 0x0c000000 || CHANNEL != RELEASE) return 0;
    POWER = initial | 0xe0000000u;
    esp_rom_delay_us(2000);
    MAC(0x844) = (uintptr_t)rx & 0xfff00000;
    MAC(0x834) = (uintptr_t)rx & 0xfffff;
    MAC(0x854) = 21000;
    MAC(0x200) = 1;
    printf("POWER %08x %08x %d\n", initial, (unsigned)POWER, reverse);
    int ok = (POWER >> 28) == 14 && fraction() == 0xdddd && measure(reverse);
    CHANNEL = 0;
    esp_rom_delay_us(10);
    CHANNEL = RELEASE;
    POWER = initial;
    return ok && POWER == initial && CHANNEL == RELEASE;
}
