// SPDX-License-Identifier: MIT
// Passive C6 comparison with or without PHY startup. Aggregate counts
// only. Compare fractions for equality, without recording their values.
#include "bus.h"

static int crc_ok(volatile uint8_t *data)
{
    unsigned len = data[1], crc = 0x555555;
    if (len < 6 || len > 37 || (data[0] & 15) > 6) return 0;
    for (unsigned n = 0; n < 2 + len; n++) {
        unsigned byte = data[n];
        for (int j = 0; j < 8; j++, byte >>= 1)
            crc = (crc << 1) ^ (((byte ^ (crc >> 23)) & 1) ? 0x65b : 0);
    }
    return (crc & 0xffffff) == MAC(0x40c);
}

#define CONTROL REG(0x600a00c0u)
#define ACK (REG(0x600a00ccu) & 256)

static unsigned read_fraction(unsigned page)
{
    unsigned h = analog(0x63, page + 4, -1), l = analog(0x63, page + 5, -1);
    return (h | l) > 255 ? 65536 : h * 256 + l;
}

struct comparison {
    unsigned first[3];
    unsigned initial;
    unsigned groups;
    unsigned windows;
};

static volatile uint8_t rx[264] __attribute__((aligned(4)));

static int observe_group(struct comparison *trial, unsigned idx, unsigned label,
                         int wrong, unsigned expected, unsigned adjustment)
{
    const unsigned freq[] = {0, 24, 78};
    unsigned *first = trial->first;
#if AIR_GATE
    unsigned first_code = 0, equal = 0;
#endif
    MAC(0x51c) = wrong ? 0x76412900 : 0x89bed600;
    MAC(0x524) = wrong ? 0x71 : 0x8e;
    unsigned offset = freq[idx] + adjustment;
    MAC(0x508) = offset;
    MAC(0x554) = 0x40 | (37 + idx);
    unsigned ready = 0, end = 0, off = 0;
    unsigned idle = 0, alias = 0, sentinel = 0, blank = 0;
    unsigned matched = 0, good = 0, stable = 0, distinct = 0, mirror = 0;
    for (unsigned i = 0; i < trial->windows; i++) {
        unsigned before = read_fraction(0);
        rx[1] = 255;
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = MAC(0x130) = 0;
        MAC(4) = 1;
        if (!event(0x100, 1000)) { MAC(0x10) = 1; return 0; }
        ready += !!ACK;
#if AIR_GATE
        unsigned code = REG(0x600a00c4u) & 0xffff;
        if (!i) first_code = code;
        equal += code == first_code;
#endif
        mirror += ((BB(0x6c) >> 6) & 127) == offset;
        unsigned word = read_fraction(0);
        unsigned copy = read_fraction(32);
        unsigned check = analog(0x63, 1, -1);
        int ended = event(0x10c, 30000);
        end += !!ACK;
        MAC(0x10) = 1;
        if (!event(0x110, 200) || !ended || check > 255 ||
            (before | word | copy) > 65535) return 0;
        off += !!ACK;
        if (CONTROL != expected) return 0;
        idle += word == before;
        alias += word == copy;
        sentinel += trial->initial == check;
        blank += word == 0 || word == 65535;
        if (first[idx] == 65536) first[idx] = word;
        stable += first[idx] == word;
        distinct += trial->groups >= 3 && word != first[(idx+1)%3] && word != first[(idx+2)%3];
        matched += !!MAC(0x104);
        good += MAC(0x104) && MAC(0x130) && !MAC(0x860) && crc_ok(rx);
        vTaskDelay(1);
    }
    trial->groups++;
#if AIR_GATE
    printf("CODE %u %u %04x %u\n", 37+idx, label, first_code, equal);
#endif
    printf("REF %u %d %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
           37+idx, wrong, label, mirror, stable, distinct, matched, good, ready, end, off,
           idle, alias, sentinel, blank);
    return 1;
}

static int start_comparison(struct comparison *trial)
{
    trial->groups = 0;
    trial->windows = 40;
    for (int i = 0; i < 3; i++) trial->first[i] = 65536;
    trial->initial = analog(0x63, 1, -1);
    if (!trial->initial || trial->initial >= 255) return 0;
    MAC(0x844) = (uintptr_t)rx & 0xfff00000;
    MAC(0x834) = (uintptr_t)rx & 0xfffff;
    MAC(0x854) = 21000;
    MAC(0x200) = 1;
    MAC(0x53c) = 0x555555;
    return 1;
}

#if AIR_GATE
#include "gate.h"
#else
static int reference(int reverse)
{
    struct comparison trial;
    if (!start_comparison(&trial)) return 0;
    for (unsigned arm = 0; arm < 21; arm++) {
        unsigned group = arm / 3;
        unsigned bit = group == 3 ? (reverse ? 28 : 26) : group == 5 ? (reverse ? 26 : 28) : 0;
        unsigned mask = bit ? 1u << bit : 0;
        if (CONTROL & ((1u << 14) | mask)) return 0;
        if (mask) CONTROL |= mask;
        unsigned idx = reverse ? 2 - arm % 3 : arm % 3;
        int wrong = arm >= 3 && arm < 6;
        if (!observe_group(&trial, idx, bit, wrong, CONTROL, 0)) return 0;
        if (mask) CONTROL &= ~mask;
        if (CONTROL & mask) return 0;
    }
    return 1;
}

// Change only the selected bit between groups and restore it even on failure.
static int pair_run(int reverse)
{
    unsigned tested = (1u << 26) | (1u << 28);
    if ((CONTROL & tested) || !(CONTROL & (1u << 25))) return 0;
    int ok = reference(reverse);
    if (CONTROL & tested) CONTROL &= ~tested;
    return ok && !(CONTROL & tested);
}
#endif
