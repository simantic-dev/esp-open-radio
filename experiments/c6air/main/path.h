// SPDX-License-Identifier: MIT
// Test single bits and pairs of candidate five-bit selectors.
#define WORD_D8 REG(0x600a00d8u)

static int drive_words(int reverse, unsigned power)
{
    const unsigned codes[] = {0, 1, 2, 4, 28, 59, 60, 82};
    const unsigned count = sizeof codes / sizeof codes[0];
    const unsigned patterns[] = {
        0x110, 0x120, 0x140, 0x180, 0x300, 0x500, 0x900, 0x1100,
        0x0f0, 0x0e0, 0x0c0, 0x1c0,
        7u << 10, 7u << 15, 7u << 20,
        7u << 5 | 8u << 10, 8u << 5 | 7u << 10,
        7u << 10 | 8u << 15, 8u << 10 | 7u << 15,
        7u << 15 | 8u << 20, 8u << 15 | 7u << 20,
    };
    const unsigned n = 16 + sizeof patterns / sizeof patterns[0];
    struct comparison trial;
    if (!start_comparison(&trial)) return 0;
    for (unsigned i = 0; i < n + 2; i++) {
        unsigned value = 0;
        if (i && i <= n) {
            unsigned k = reverse ? n-i : i-1;
            value = k < 16 ? 1u << (k + 8) : patterns[k-16];
        }
        CONTROL = BASE & ~RELEASE;
        esp_rom_delay_us(10);
        WORD_D8 = value;
        if (WORD_D8 != value) return 0;
        for (unsigned j = 0; j < count; j++) {
            unsigned input = codes[reverse ? count-1-j : j];
            MAC(0x508) = input;
            MAC(0x554) = 0x40 | 37;
            if (!select_word(BASE)) return 0;
            MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
            unsigned before = read_fraction(0);
            MAC(4) = 1;
            int ready = event(0x100, 1000) && ACK;
            unsigned code = (REG(0x600a00c4u) >> 8) & 255;
            unsigned at = read_fraction(0);
            int ended = event(0x10c, 30000);
            MAC(0x10) = 1;
            if (!event(0x110, 200) || !ready || !ended || ACK || CONTROL != BASE ||
                WORD_D8 != value || POWER != power || (before | at) > 65535) return 0;
            printf("DRIVE %08x %u %u %04x %04x\n", value, input, code, before, at);
            vTaskDelay(1);
        }
    }
    return 1;
}

static int drive_bits(int reverse)
{
    unsigned saved = WORD_D8;
#if AIR_NO_PHY
    printf("ENTRY %08x\n", saved);
#endif
    int ok = drive_words(reverse, POWER);
    CONTROL = BASE & ~RELEASE;
    esp_rom_delay_us(10);
    WORD_D8 = saved;
    return ok && WORD_D8 == saved;
}

#include "burst.h"

#if !AIR_NO_PHY
// C6 passive receiver after PHY startup. Report effects only.
static int field_clears(int reverse, unsigned word)
{
    struct comparison trial;
    const unsigned regs[] = {0xc4, 0xc8, 0xd0, 0xd4, 0xd8, 0xdc};
    const unsigned bytes[] = {0xc8, 0xd4, 0xd8};
    const unsigned whole = sizeof regs / sizeof regs[0];
    const unsigned n = whole + 4 * (sizeof bytes / sizeof bytes[0]);
    if (!start_comparison(&trial)) return 0;
    trial.windows = 12;
    int ok = 1;
    for (unsigned group = 0; ok && group < 2*n + 2; group++) {
        unsigned off = 0, mask = 0;
        if ((group & 1) && group < 2*n) {
            unsigned k = reverse ? n - 1 - group/2 : group/2;
            if (k < whole) {
                off = regs[k];
                mask = off == 0xc4 ? 0xffff0000u : ~0u;
            } else {
                off = bytes[(k - whole) / 4];
                mask = 255u << (8 * ((k - whole) % 4));
            }
        }
        volatile unsigned *reg = (volatile unsigned *)(0x600a0000u + off);
        int wrong = group == 2*n+1;
        CONTROL = word & ~RELEASE;
        esp_rom_delay_us(10);
        unsigned saved = off ? *reg & mask : 0;
        if (saved) *reg &= ~mask;
        int clear = !mask || !(*reg & mask);
        CONTROL = word;
        esp_rom_delay_us(500);
        ok = CONTROL == word && !(POWER & (1u << 28));
        for (unsigned j = 0; ok && j < 3; j++) {
            ok = observe_group(&trial, reverse ? 2-j : j, off, wrong, word, 0);
            if (off && (*reg & mask)) clear = 0;
        }
        CONTROL = word & ~RELEASE;
        esp_rom_delay_us(10);
        if (mask) *reg = (*reg & ~mask) | saved;
        int restored = !mask || (*reg & mask) == saved;
        printf("PATH %u %02x %08x %u %d %d\n", group, off, mask, !!saved, clear, restored);
        ok = ok && restored && !(POWER & (1u << 28));
    }
    return ok;
}

static int initialized(int reverse, enum probe mode)
{
    unsigned entry = CONTROL, power = POWER;
    const unsigned word = BASE | PLUS9;
    if ((entry & (word | (1u << 14))) != word) return 0;
    POWER = power & ~(1u << 28);
    esp_rom_delay_us(2000);
    int ok = POWER == (power & ~(1u << 28));
    if (ok && mode == PROBE_BURST) ok = burst_run(reverse);
    else if (ok) ok = mode == PROBE_DRIVE ? drive_bits(reverse) : field_clears(reverse, word);
    int restored = select_word(entry);
    POWER = power;
    return ok && restored && POWER == power;
}

static int burst_probe(int reverse) { return initialized(reverse, PROBE_BURST); }
static int drive_run(int reverse) { return initialized(reverse, PROBE_DRIVE); }
static int path_run(int reverse) { return initialized(reverse, PROBE_DEFAULT); }
#endif
