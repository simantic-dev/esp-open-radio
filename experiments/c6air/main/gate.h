// SPDX-License-Identifier: MIT
// C5 request+9 predicted bit 23 here. Reset before each three-channel group.
#define PLUS9 (1u << 23)
#define RELEASE (1u << 30)
#define BASE (RELEASE | (1u << 25))
#define POWER REG(0x600b0154u)

static int select_word(unsigned value)
{
    CONTROL = value & ~RELEASE;
    esp_rom_delay_us(10);
    CONTROL = value;
    esp_rom_delay_us(500);
    return CONTROL == value && !ACK;
}

static int compare_words(int reverse, unsigned entry)
{
    struct comparison trial;
    if (!start_comparison(&trial)) return 0;
    const unsigned words[] = {entry, entry & ~PLUS9, entry,
                              BASE, BASE | PLUS9, BASE, BASE | PLUS9,
                              BASE | PLUS9, entry,
                              BASE, BASE, BASE, BASE, BASE | PLUS9};
    // Offset compensation with bit 23 clear. Keep whitening fixed.
    const unsigned adjust[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 4, 6, 4, 0};
    for (unsigned group = 0; group < sizeof words / sizeof words[0]; group++) {
#if AIR_NO_PHY
        if (group < 3 || group == 8) continue;
#endif
        unsigned stage = reverse && group >= 3 && group <= 6 ? 9 - group : group;
        if (reverse && group >= 9 && group <= 11) stage = 20 - group;
        if (!select_word(words[stage])) return 0;
        for (unsigned i = 0; i < 3; i++) {
            if (!observe_group(&trial, reverse ? 2-i : i, stage, stage == 7 || stage == 12,
                               words[stage], adjust[stage])) return 0;
#if AIR_NO_PHY
            if (POWER != 0xec000000) return 0;
#endif
        }
    }
    return 1;
}

#if AIR_NO_PHY
// Vary the two sources independently. Read the channel code after a manual
// pulse, then reset and start receive without a manual pulse.
static int offsets(int reverse)
{
    for (unsigned n = 0; n < 14; n++) {
        unsigned bit = reverse ? 13-n : n;
        unsigned value = BASE | (1u << bit);
        CONTROL = value & ~RELEASE;
        esp_rom_delay_us(10);
        CONTROL = value;
        esp_rom_delay_us(500);
        unsigned accepted = CONTROL;
        if (ACK || (accepted != BASE && accepted != value)) return 0;
        CONTROL = accepted | (1u << 14);
        CONTROL = accepted;
        esp_rom_delay_us(500);
        if (CONTROL != accepted || POWER != 0xec000000) return 0;
        printf("BIT %u %u %u %u\n", bit, accepted == value, !!ACK, (unsigned)(REG(0x600a00c4u) >> 8) & 255);
    }
    const unsigned input[] = {0, 1, 24, 78, 127};
    for (unsigned i = 0; i < 32; i++) {
        unsigned arm = reverse ? 31-i : i;
        unsigned field = arm & 15;
        for (unsigned j = 0; j < 5; j++) {
            unsigned index = reverse ? 4-j : j;
            unsigned manual = arm < 16 ? 0 : input[(index+2)%5];
            unsigned automatic = input[index];
            unsigned word = BASE | (field << 21) | (manual << 7);
            MAC(0x508) = automatic;
            MAC(0x554) = 0x40 | 37;
            if (!select_word(word)) {
                printf("FAIL reset %u %u %08x %u\n", field, manual, (unsigned)CONTROL, !!ACK);
                return 0;
            }
            CONTROL = word | (1u << 14);
            CONTROL = word;
            esp_rom_delay_us(500);
            if (!ACK || CONTROL != word) {
                printf("FAIL pulse %u %u %08x %u\n", field, manual, (unsigned)CONTROL, !!ACK);
                return 0;
            }
            unsigned pulse = (REG(0x600a00c4u) >> 8) & 255;
            unsigned after_pulse = read_fraction(0);
            if (!select_word(word)) {
                printf("FAIL reset %u %u %08x %u\n", field, manual, (unsigned)CONTROL, !!ACK);
                return 0;
            }
            MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
            MAC(4) = 1;
            int ready = event(0x100, 1000) && ACK;
            unsigned code = (REG(0x600a00c4u) >> 8) & 255;
            unsigned mirror = (BB(0x6c) >> 6) & 127;
            unsigned at_ready = read_fraction(0);
            int ended = event(0x10c, 30000);
            MAC(0x10) = 1;
            if (!event(0x110, 200) || !ready || !ended || ACK || CONTROL != word || POWER != 0xec000000) {
                printf("FAIL RX %u %u %d %d %u\n", field, manual, ready, ended, !!ACK);
                return 0;
            }
            if ((after_pulse | at_ready) > 65535) return 0;
            printf("STEP %u %u %u %u %u %u %04x %04x\n", field, manual, automatic,
                   pulse, code, mirror, after_pulse, at_ready);
            vTaskDelay(1);
        }
    }
    return 1;
}
#endif

enum probe { PROBE_DEFAULT, PROBE_DRIVE, PROBE_BURST };
#include "path.h"

#if AIR_NO_PHY
static int independent(int reverse, enum probe mode)
{
    modem_clock_module_enable(PERIPH_PHY_MODULE);
    REG(0x600a9814u) |= 0x1e000;
    REG(0x600a9818u) |= 0x1e000;
    REG(0x600af018u) |= 4;
    REG(0x600af01cu) |= 4;
    REG(0x600af010u) |= 1;
    unsigned power = POWER;
    if (power != 0x0c000000 || CONTROL != RELEASE) return 0;
    POWER = power | 0xe0000000u;
    esp_rom_delay_us(2000);
    int ok = POWER == 0xec000000 && read_fraction(0) == 0xdddd;
    if (ok && mode == PROBE_BURST) ok = burst_run(reverse);
    else if (ok) ok = mode == PROBE_DRIVE ? drive_bits(reverse) : compare_words(reverse, RELEASE) && offsets(reverse);
    int restored = select_word(RELEASE);
    POWER = power;
    return ok && restored && POWER == power;
}

static int burst_probe(int reverse) { return independent(reverse, PROBE_BURST); }
static int drive_run(int reverse) { return independent(reverse, PROBE_DRIVE); }
static int pair_run(int reverse) { return independent(reverse, PROBE_DEFAULT); }
#else
static int pair_run(int reverse)
{
    unsigned entry = CONTROL;
    if ((entry & (BASE | PLUS9 | (1u << 14))) != (BASE | PLUS9)) return 0;
    int ok = compare_words(reverse, entry);
    return select_word(entry) && ok;
}
#endif
