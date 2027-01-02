/* SPDX-License-Identifier: MIT */
/* C5 idle-to-READY comparison. Use the same boundary as the C6 pair test.
 * Report equality only, never the initialized configuration or received data. */
#define AUTO (1u << 28)
#define HOLD (1u << 29)
#define ACK (!!(STATUS & 256))

static int read63(int offset)
{
    unsigned saved = REG(0x600af81c);
    int value = analog(0x63, 4, offset, -1);
    REG(0x600af81c) = saved;
    return value;
}

static int fraction(int page)
{
    int hi = read63(page + 4);
    int lo = read63(page + 5);
    return hi < 0 || lo < 0 ? -1 : hi * 256 + lo;
}

#if defined(RX_GAIN) || defined(RX_TUNE)
#define GAIN_CLOCKS REG(0x600a9c14)
#define AGC_CONF REG(0x600a7030)
#define AGC_DIS (1u << 29)
#define FE_ADC (1u << 20)
#define PWDET (1u << 19)
#endif

#ifdef RX_ACTIVITY
#include "activity.h"
#endif

#if defined(RX_STAGE) || defined(RX_TABLE)
static unsigned expected_pair;
#endif

#if defined(RX_TABLE) && !defined(RX_TUNE)
static bool prime_pair(void)
{
    return analog(0x63, 4, 4, 0x66) >= 0 && analog(0x63, 4, 5, 0x67) >= 0 &&
           fraction(0) == 0x6667;
}
#endif

#ifdef RX_SEQUENCE
#define STRIDE 6
#define TARGETS (1u << 5 | 2u << 10 | 3u << 15 | 4u << 20 | 5u << 25)
#elif defined(RX_TUNE)
#define STRIDE 2
#define TARGETS 1
#endif

#ifdef RX_SEQUENCE
/* Pack the measured control, offset 7 and both response bytes. */
static unsigned read68(void)
{
    unsigned sel = REG(0x600af81c);
    const unsigned offsets[] = {0, 7, 2, 3};
    unsigned value = 0;
    for (int i = 0; i < 4; i++) {
        int b = analog(0x68, 5, offsets[i], -1);
        if (b < 0) { value = ~0u; break; }
        value = (value << 8) | b;
    }
    REG(0x600af81c) = sel;
    return value;
}
#endif

static bool observe(int ch, int group, int sentinel)
{
    static const unsigned offsets[] = {0, 24, 78};
    unsigned freq = offsets[ch];
    bool wrong = group == 1;
#ifdef RX_SUM
    static int reference[3] = {-1, -1, -1};
    unsigned hold = 0, matched = 0, summed = 0;
    unsigned low = 0, flag = 0, high = 0;
#ifdef RX_GAIN
    unsigned agc_off = 0, adc_on = 0, pwdet_on = 0;
#endif
#if defined(RX_GAIN) || defined(RX_NEIGHBOR) || defined(RX_PAIR78) || defined(RX_STAGE) || defined(RX_TABLE)
    int add = 4;
#else
    static const int correction[] = {4, 0, 0, 0, 4, -4};
    static const unsigned shift[] = {0, 4, 0, 4, 4, 8};
    int add = correction[group];
    freq += shift[group];
#endif
    unsigned control = AUTO | ((add & 15u) << 24);
    CHANNEL = control;
    esp_rom_delay_us(10);
    CHANNEL = control | RELEASE;
    esp_rom_delay_us(500);
    if (CHANNEL != (control | RELEASE)) return false;
#else
    unsigned hold = group == 3 ? HOLD : 0;
#endif
    if ((CHANNEL & (REQUEST | HOLD | AUTO | RELEASE)) != (RELEASE | AUTO | hold)) return false;
    MAC(0x51c) = wrong ? 0x76412900 : 0x89bed600;
    MAC(0x524) = wrong ? 0x71 : 0x8e;
    MAC(0x508) = freq;
    MAC(0x554) = 0x40 | (37 + ch);
#ifdef RX_ROUTE
    unsigned marker_count = 0;
#endif
#if defined(RX_STAGE) || defined(RX_TABLE)
    unsigned staged = 0;
#endif
#ifdef RX_TABLE
    int first = -1, final = -1;
    unsigned same = 0, at_end = 0, settled = 0, late = 0;
#endif
#ifdef RX_TUNE
    unsigned adc = 0, indexed = 0;
#endif
#ifdef RX_SEQUENCE
    unsigned first68 = 0, last68 = 0, on = 0, back = 0, gate = 0;
#endif
    unsigned changed = 0, returned = 0, alias = 0, stable = 0, mirror = 0;
    unsigned idle = 0, ready = 0, end = 0, off = 0, addr = 0, good = 0;
    for (int n = 0; n < 40; n++) {
        rx[1] = 255;
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = MAC(0x130) = 0;
#ifdef RX_ACTIVITY
        if (wrong) sample_activity(0);
#endif
#if defined(RX_TABLE) && !defined(RX_TUNE)
        if (!prime_pair()) return false;
#endif
        int before = fraction(0);
        idle += ACK;
        MAC(4) = 1;
        if (!wait_event(0x100, 1000)) {
            MAC(0x10) = 1;
            return false;
        }
        ready += ACK;
        mirror += ((REG(0x600a206c) >> 6) & 127) == freq;
#ifdef RX_SUM
        unsigned state = REG(0x600a0020);
        summed += ((state >> 8) & 127) == freq + add;
        low += (state & 255) != 0;
        flag += (state >> 15) & 1;
        high += (state >> 16) != 0;
#ifdef RX_GAIN
        agc_off += !!(AGC_CONF & AGC_DIS);
        adc_on += !!(GAIN_CLOCKS & FE_ADC);
        pwdet_on += !!(GAIN_CLOCKS & PWDET);
#endif
#endif
#ifdef RX_TUNE
        adc += !!(GAIN_CLOCKS & FE_ADC);
        indexed += STATUS == ((STRIDE << 9) | 256) && REG(0x600a0034) == TARGETS &&
                   !REG(0x600a0024);
#endif
#ifdef RX_SEQUENCE
        unsigned r = read68();
        if (!n) first68 = r;
        on += r == first68;
        gate += read63(19) == 0x91;
#endif
        int word = fraction(0);
#if defined(RX_STAGE) || defined(RX_TABLE)
        staged += word == expected_pair;
#endif
#ifdef RX_SUM
        if (reference[ch] < 0 && group == 0) reference[ch] = word;
        matched += word == reference[ch];
#endif
#ifdef RX_ROUTE
        if (before != 0x6666 || word != 0x6666) marker_count++;
#endif
        int copy = fraction(32);
        int check = read63(1);
#ifdef RX_ACTIVITY
        if (wrong) sample_activity(1);
#endif
        bool ended = wait_event(0x10c, 30000);
        end += ACK;
#ifdef RX_TABLE
        at_end += fraction(0) == word;
#endif
        MAC(0x10) = 1;
        if (!wait_event(0x110, 200) || !ended) return false;
        off += ACK;
        int after = fraction(0);
        if (before < 0 || word < 0 || copy < 0 || check < 0 || after < 0 ||
            (CHANNEL & HOLD) != hold) return false;
#ifdef RX_TABLE
        if (!n) first = word;
        same += word == first;
        esp_rom_delay_us(200);
        int last = fraction(0);
        if (last < 0 || last != fraction(32)) return false;
        if (!n) final = last;
        settled += last == final;
        late += ACK;
#ifdef RX_SEQUENCE
        unsigned v = read68();
        if (!n) last68 = v;
        back += v == last68;
#endif
#endif
        alias += word == copy;
        stable += check == sentinel;
        changed += before != word;
        returned += after == before;
        addr += !!MAC(0x104);
        int len = rx[1];
        good += MAC(0x104) && MAC(0x130) && !MAC(0x860) && len >= 6 && len <= 37 &&
                (rx[0] & 15) <= 6 && crc24(len + 2) == MAC(0x40c);
        vTaskDelay(1);
    }
#ifdef RX_ROUTE
    printf("marker_misses %u\n", marker_count);
#endif
#ifdef RX_SUM
    if (reference[ch] < 0 || alias != 40 || stable != 40) return false;
#ifdef RX_GAIN
#ifdef RX_ACTIVITY
    if (wrong) report_activity();
#endif
    printf("gates %u %u %u\n", agc_off, adc_on, pwdet_on);
#endif
#if defined(RX_STAGE) || defined(RX_TABLE)
    printf("staged %u\n", staged);
#endif
#ifdef RX_TABLE
    printf("pair %04x %u %u %04x %u %u\n", first, same, at_end, final, settled, late);
#endif
#ifdef RX_TUNE
    printf("lookup %u %u\n", indexed, adc);
#endif
#ifdef RX_SEQUENCE
    printf("route68 %08x %u %08x %u %u\n", first68, on, last68, back, gate);
#endif
    printf("sum %u %d %u %u %u %u %u\n", freq, add, summed, matched, low, flag, high);
#endif
    printf("RX %d %d %u %u %u %u %u %u %u %u %u %u %u\n", group, 37 + ch,
           idle, ready, end, off, changed, returned, alias, stable, mirror, addr, good);
    return true;
}

#if defined(RX_TIMING) || defined(RX_OVERLAP)
#define HW_CTRL REG(0x600af82c)
#define SW_CTRL REG(0x600af828)
#define SELECT REG(0x600af81c)

static inline unsigned cycles(void)
{
    unsigned n;
    __asm__ volatile ("rdcycle %0" : "=r"(n) :: "memory");
    return n;
}

#endif

#ifdef RX_WALK
#include "walk.h"
#elif defined(RX_PAIR78)
#include "pair78.h"
#elif defined(RX_NEIGHBOR)
#include "neighbor.h"
#elif defined(RX_GAIN)
#include "gain.h"
#elif defined(RX_PATH)
#include "path.h"
#elif defined(RX_FRONT)
#include "front.h"
#elif defined(RX_INDEX)
#include "index.h"
#elif defined(RX_TABLE)
#include "table.h"
#elif defined(RX_WIDTH)
#include "width.h"
#elif defined(RX_BANK)
#include "bank.h"
#elif defined(RX_STAGE)
#include "stage.h"
#elif defined(RX_BURST)
#include "burst.h"
#elif defined(RX_OVERLAP)
#include "overlap.h"
#elif defined(RX_TIMING)
#include "timing.h"
#elif defined(RX_REQUEST)
#include "request.h"
#elif defined(RX_ROUTE)
// Repeat the cold 0x68 experiment with bit 26 set and a one-bit readback marker.
static bool route_pass(void)
{
    unsigned select = REG(0x600af81c);
    bool ok = true;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int n = 0; ok && n < 4; n++) {
            int stage = pass ? 3 - n : n;
            int sentinel = stage == 3 ? 0xaa : 0xab;
            PWC = 0x6c000000;
            esp_rom_delay_us(2000);
            PWC = 0xec000000;
            esp_rom_delay_us(2000);
            ok = PWC == 0xec000000 && fraction(0) == 0x6667 && put(0x63, 4, 5, 0x66);
            if (ok && stage) ok = put(0x63, 4, 19, 0x91);
            if (ok && stage >= 2) {
                ok = put(0x63, 4, 1, sentinel) && put(0x68, 5, 7, 8) && put(0x68, 5, 0, 0x20);
                esp_rom_delay_us(200);
                if (ok) ok = put(0x68, 5, 0, 0x30);
                esp_rom_delay_us(2000);
            }
            if (!ok || read63(1) != sentinel) { ok = false; break; }
            int hi = analog(0x68, 5, 2, -1);
            int lo = analog(0x68, 5, 3, -1);
            REG(0x600af81c) = select;
            if (hi < 0 || lo < 0) { ok = false; break; }
            printf("route %d %d %02x%02x\n", pass, stage, hi, lo);
            CHANNEL = AUTO | (1u << 26);
            esp_rom_delay_us(10);
            CHANNEL |= RELEASE;
            esp_rom_delay_us(500);
            for (int k = 0; ok && k < 3; k++) ok = observe(pass ? 2 - k : k, 0, sentinel);
            if (ok && stage == 2) ok = observe(0, 1, sentinel);
        }
    }
    REG(0x600af81c) = select;
    return ok;
}
#elif defined(RX_POWER)
static bool power_pass(int sentinel)
{
    const unsigned full = 0xff800000, rx_only = 0xec000000;
    if (PWC != full) return false;
    // Drop one control at a time, then all three and finally peripheral power.
    const unsigned low[] = {full, rx_only, 0xcc000000, 0xac000000, 0x6c000000,
                            0x0c000000, 0x04000000, full};
    bool ok = true;
    for (unsigned n = 0; ok && n < sizeof(low) / sizeof(low[0]); n++) {
        unsigned i = n;
#ifdef REVERSE
        if (n >= 2 && n <= 4) i = 6 - n;
#endif
        unsigned target = low[i] == full ? full : rx_only;
        PWC = low[i];
        esp_rom_delay_us(2000);
        ok = PWC == low[i];
        PWC = target;
        esp_rom_delay_us(2000);
        ok = ok && PWC == target;
        printf("power %u %08x %08x\n", i, low[i], target);
        for (int k = 0; ok && k < 3; k++) {
#ifdef REVERSE
            int ch = 2 - k;
#else
            int ch = k;
#endif
            ok = observe(ch, 0, sentinel) && PWC == target;
        }
        if (ok && (i == 1 || i == 6)) ok = observe(0, 1, sentinel) && PWC == target;
    }
    PWC = full;
    esp_rom_delay_us(2000);
    return ok && PWC == full;
}
#elif defined(RX_FIELDS) || defined(RX_BITS) || defined(RX_PAIR)
static bool mask_pass(int sentinel, unsigned saved)
{
    const unsigned initial = PWC;
#ifdef COLD_RX
    if (initial != 0xec000000) return false;
#else
    if (initial != 0xff800000) return false;
#endif
    PWC = 0xec000000;
    esp_rom_delay_us(2000);
    bool ok = PWC == 0xec000000;
#ifdef RX_PAIR
    const unsigned base = AUTO | RELEASE;
    const unsigned pair = base | (1u << 26);
    const unsigned words[] = {base, pair, base, pair};
    const unsigned count = sizeof(words) / sizeof(words[0]);
#else
    // Reset with the other fields preserved, then test the cold listener word.
    const unsigned clear[] = {0, 0, ~(AUTO | RELEASE), 0,
#ifdef RX_BITS
                              1u << 23, 1u << 24, 1u << 25, 1u << 26, 1u << 27,
#else
                              0xff, 0x1ff00, 0x7c0000, 0x0f800000, 0x80000000,
#endif
                              0};
    const unsigned count = sizeof(clear) / sizeof(clear[0]);
#endif
    for (int pass = 0; ok && pass < 2; pass++) {
        for (unsigned n = 0; ok && n < count; n++) {
#ifdef RX_PAIR
            unsigned stage = n;
            unsigned word = words[stage];
            bool reset_channel = true;
#else
            unsigned stage = pass && n >= 4 && n <= 8 ? 12 - n : n;
            unsigned word = saved & ~clear[stage];
            bool reset_channel = stage != 0;
#endif
            if (reset_channel) {
                CHANNEL = word & ~RELEASE;
                esp_rom_delay_us(10);
                CHANNEL = word;
                esp_rom_delay_us(500);
            }
            printf("mask %d %u\n", pass, stage);
            for (int k = 0; ok && k < 3; k++)
                ok = CHANNEL == word && observe(pass ? 2 - k : k, 0, sentinel) &&
                     PWC == 0xec000000 && CHANNEL == word;
#ifdef RX_PAIR
            if (ok && stage == 3)
                for (int k = 0; ok && k < 3; k++) ok = observe(k, 1, sentinel);
#else
            if (ok && stage == 2) ok = observe(0, 1, sentinel);
#endif
        }
    }
#ifdef RX_PAIR
    CHANNEL = saved & ~RELEASE;
    esp_rom_delay_us(10);
    CHANNEL = saved;
#endif
    PWC = initial;
    esp_rom_delay_us(2000);
    return ok && PWC == initial;
}
#endif

static bool transition(void)
{
    unsigned saved = CHANNEL;
#ifdef COLD_RX
    if (saved != RELEASE) return false;
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    CHANNEL = AUTO | RELEASE;
#endif
    int sentinel = read63(1);
    bool ok = sentinel > 0 && sentinel < 255 &&
              (CHANNEL & (REQUEST | HOLD | AUTO | RELEASE)) == (RELEASE | AUTO);
    MAC(0x844) = (uintptr_t)rx & 0xfff00000;
    MAC(0x834) = (uintptr_t)rx & 0xfffff;
    MAC(0x53c) = 0x555555;
    MAC(0x518) = 0x020300ff;
    MAC(0x530) = 1;
    MAC(0x854) = 21000;
    MAC(0x200) = 1;
#ifdef RX_SUM
    const unsigned power = PWC;
#ifndef COLD_RX
    if (power != 0xff800000) return false;
#endif
    PWC = 0xec000000;
    esp_rom_delay_us(2000);
#ifdef RX_GAIN
    ok = ok && gain_pass(sentinel);
#elif defined(RX_WALK)
    ok = ok && walk_pass(sentinel);
#elif defined(RX_TUNE)
    ok = ok && index_pass(sentinel);
#elif defined(RX_TABLE)
    ok = ok && table_pass(sentinel);
#elif defined(RX_STAGE)
    ok = ok && stage_pass(sentinel);
#elif defined(RX_PAIR78)
    ok = ok && pair78_pass(sentinel);
#elif defined(RX_NEIGHBOR)
    ok = ok && neighbor_pass(sentinel);
#elif defined(RX_UPPER)
    // Only change the upper half while the channel FSM is held in reset.
    unsigned high = REG(0x600a0020) & 0xffff0000;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int stage = 0; ok && stage < 4; stage++) {
            CHANNEL = AUTO | (1u << 26);
            esp_rom_delay_us(10);
            bool before = (REG(0x600a0020) >> 16) != 0;
            if (stage == 1) REG(0x600a0020) &= 0xffff;
            if (stage == 2) REG(0x600a0020) = (REG(0x600a0020) & 0xffff) | high;
            esp_rom_delay_us(10);
            bool after = (REG(0x600a0020) >> 16) != 0;
            printf("upper %d %d %d %d %d\n", pass, stage, !!high, before, after);
            for (int k = 0; ok && k < 3; k++)
                ok = observe(pass ? 2 - k : k, stage == 3, sentinel);
        }
    }
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    REG(0x600a0020) = (REG(0x600a0020) & 0xffff) | high;
#else
    const int groups[] = {0, 2, 3, 4, 5, 1, 0};
    const unsigned count = sizeof(groups) / sizeof(groups[0]);
    for (int pass = 0; ok && pass < 2; pass++) {
        printf("order %d\n", pass);
        for (unsigned n = 0; ok && n < count; n++)
            for (int k = 0; ok && k < 3; k++)
                ok = PWC == 0xec000000 && observe(pass ? 2 - k : k, groups[pass ? count - 1 - n : n], sentinel);
    }
#endif
    CHANNEL = saved & ~RELEASE;
    esp_rom_delay_us(10);
    CHANNEL = saved;
    PWC = power;
    esp_rom_delay_us(2000);
    ok = ok && PWC == power;
#elif defined(RX_PATH)
    ok = ok && path_pass(sentinel);
#elif defined(RX_FRONT)
    ok = ok && front_pass(sentinel);
#elif defined(RX_INDEX)
    ok = ok && index_pass(sentinel);
#elif defined(RX_WIDTH)
    ok = ok && width_pass(sentinel);
#elif defined(RX_BANK)
    ok = ok && bank_pass(sentinel);
#elif defined(RX_BURST)
    ok = ok && burst_pass(sentinel);
#elif defined(RX_OVERLAP)
    ok = ok && overlap_pass(sentinel);
#elif defined(RX_TIMING)
    ok = ok && timing_pass(sentinel);
#elif defined(RX_REQUEST)
    ok = ok && request_pass(sentinel);
#elif defined(RX_ROUTE)
    ok = ok && route_pass();
#elif defined(RX_POWER)
    ok = ok && power_pass(sentinel);
#elif defined(RX_FIELDS) || defined(RX_BITS) || defined(RX_PAIR)
    ok = ok && mask_pass(sentinel, saved);
#else
    for (int pass = 0; ok && pass < 2; pass++) {
        printf("order %d\n", pass);
        for (int group = 0; ok && group < 5; group++) {
            if (group == 3) CHANNEL |= HOLD;
            for (int i = 0; ok && i < 3; i++)
                ok = observe(pass ? 2 - i : i, group, sentinel);
            if (group == 3) CHANNEL &= ~HOLD;
        }
    }
#endif
    CHANNEL = saved;
    return ok && CHANNEL == saved;
}
