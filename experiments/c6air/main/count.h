// SPDX-License-Identifier: MIT
#include "esp_cpu.h"

// Test Nordic RADIO offset hypotheses on the C6. No packet bytes leave the board.
static int count_group(unsigned chain, unsigned threshold, int bad, int wrong, unsigned input)
{
    unsigned addr = 0, good = 0, error = 0, error_good = 0, match = 0, match_good = 0;
    unsigned sw = 0, sw_good = 0, sw_error = 0, rssi = 0, noaddr = 0;
    unsigned emask = 0, mmask = 0, bad_crc = 0, disagree = 0;
    unsigned baseband = 0, code = 0, fraction = 0, stable = 0;
    MAC(0x508) = input;
    MAC(0x51c) = wrong ? 0x76412900 : 0x89bed600;
    MAC(0x524) = wrong ? 0x71 : 0x8e;
    MAC(0x200) = chain;
    MAC(0x560) = threshold;
    MAC(0x53c) = 0x555555 ^ bad;
    for (unsigned i = 0; i < 48; i++) {
        rx[1] = 255;
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
        MAC(0x11c) = MAC(0x128) = MAC(0x130) = MAC(0x134) = MAC(0x13c) = 0;
        if (MAC(0x508) != input || MAC(0x128) || MAC(0x130) || MAC(0x134) || MAC(0x104) ||
            MAC(0x560) != threshold || MAC(0x200) != chain ||
            MAC(0x53c) != (0x555555u ^ bad) || (POWER & (1u << 28))) return 0;
        MAC(4) = 1;
        if (!event(0x100, 1000)) { MAC(0x10) = 1; return 0; }
        unsigned b = (BB(0x6c) >> 6) & 127;
        unsigned c = (REG(0x600a00c4u) >> 8) & 127;
        unsigned f = read_fraction(0);
        if (!i) { baseband = b; code = c; fraction = f; }
        stable += b == baseband && c == code && f == fraction && f <= 65535 && ACK;
        int ended = event(0x10c, 30000);
        MAC(0x10) = 1;
        if (!event(0x110, 200) || !ended || MAC(0x13c)) return 0;
        unsigned a = !!MAC(0x104), m = !!MAC(0x128), g = !!MAC(0x130), e = !!MAC(0x134);
        unsigned status = MAC(0x860);
        emask |= MAC(0x134);
        mmask |= MAC(0x128);
        bad_crc += status == 0x10;
        disagree += e != (status == 0x10);
        int packet = a && (status == 0 || status == 0x10) && crc_ok(rx);
        addr += a;
        good += g;
        error += e;
        error_good += e && g;
        match += m;
        match_good += m && packet;
        noaddr += !a && (m || e || g);
        sw += packet;
        sw_good += packet && g;
        sw_error += packet && e;
        rssi += !!MAC(0x11c);
        vTaskDelay(1);
    }
    printf("TUNE %03x %u %u %04x %u\n", input, baseband, code, fraction, stable);
    printf("FLAGS %x %x %u %u\n", mmask, emask, bad_crc, disagree);
    printf("COUNT %02x %u %d %d %u %u %u %u %u %u %u %u %u %u %u\n",
           chain, threshold, bad, wrong, addr, good, error, error_good, match, match_good,
           noaddr, sw, sw_good, sw_error, rssi);
    return 1;
}

static int count_run(int reverse)
{
    struct comparison trial;
    if (!start_comparison(&trial)) return 0;
    unsigned power = POWER;
    POWER = power & ~(1u << 28);
    esp_rom_delay_us(2000);
    unsigned initial = MAC(0x508);
    unsigned white = MAC(0x554);
    MAC(0x554) = 0x66;
    unsigned saved = MAC(0x560);
    // Keep BLE channel 38 whitening throughout. Test Nordic's -40 MHz prediction.
    const unsigned requests[] = {24, 0x118, 0x140, 64, 24};
    int ok = 1;
    for (int i = 0; i < 5 && ok; i++)
        ok = count_group(0x11, 8, 0, 0, requests[reverse ? 4-i : i]);
    for (int i = 0; i < 6 && ok; i++) {
        int j = reverse ? 5-i : i;
        ok = count_group(j == 5 ? 0x11 : 0x51, j == 1 ? 4095 : 8, j == 2, j == 3, 24);
    }
    MAC(0x508) = initial;
    MAC(0x554) = white;
    MAC(0x200) = 1;
    MAC(0x560) = saved;
    MAC(0x53c) = 0x555555;
    MAC(0x51c) = 0x89bed600;
    MAC(0x524) = 0x8e;
    POWER = power;
    return ok && POWER == power && MAC(0x560) == saved;
}

// Time +0x128 relative to ADDRESS on CRC-verified packets, in CPU cycles.
// Test the proposed start and stop commands between windows and after ADDRESS.
static int edge_group(unsigned chain, unsigned threshold, unsigned idle, unsigned active, unsigned delay_us)
{
    unsigned ticks = esp_rom_get_cpu_ticks_per_us();
    unsigned valid = 0, match = 0, early = 0, seen = 0, samples[32];
    MAC(0x200) = chain;
    MAC(0x560) = threshold;
    if (idle && !active) MAC(idle) = 1;
    for (int i = 0; i < 32; i++) {
        rx[1] = 255;
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
        MAC(0x128) = MAC(0x130) = MAC(0x134) = MAC(0x13c) = 0;
        if (idle && active) MAC(idle) = 1;
        if (MAC(0x128) || MAC(0x104) || MAC(0x130) || MAC(0x200) != chain ||
            MAC(0x560) != threshold || (POWER & (1u << 28))) return 0;
        MAC(4) = 1;
        unsigned start = esp_cpu_get_cycle_count();
        while (!MAC(0x104) && !MAC(0x10c) && esp_cpu_get_cycle_count() - start < ticks * 30000) {}
        unsigned t = esp_cpu_get_cycle_count();
        int a = !!MAC(0x104), pre = !!MAC(0x128);
        if (a && active) {
            while (esp_cpu_get_cycle_count() - t < delay_us * ticks) {}
            MAC(active) = 1;
        }
        while (a && !MAC(0x128) && !MAC(0x10c) && esp_cpu_get_cycle_count() - t < ticks * 3000) {}
        unsigned dt = esp_cpu_get_cycle_count() - t;
        int hit = !!MAC(0x128);
        int ended = event(0x10c, 3000);
        MAC(0x10) = 1;
        if (!event(0x110, 200) || !ended || !MAC(0x100) || MAC(0x13c)) return 0;
        if (a && MAC(0x130) && !MAC(0x860) && crc_ok(rx)) {
            valid++;
            match += !!MAC(0x128);
            early += pre;
            if (hit && !pre) {
                unsigned j = seen++;
                while (j && samples[j-1] > dt) {
                    samples[j] = samples[j-1];
                    j--;
                }
                samples[j] = dt;
            }
        }
        vTaskDelay(1);
    }
    printf("EDGE %02x %u %02x %02x %u %u %u %u %u %u %u\n", chain, threshold, idle, active,
           delay_us, valid, match, early, seen, seen ? samples[seen/2] : 0, ticks);
    return 1;
}

static int edges(int reverse)
{
    struct comparison trial;
    if (!start_comparison(&trial)) return 0;
    unsigned power = POWER, saved = MAC(0x560), freq = MAC(0x508), white = MAC(0x554);
    POWER = power & ~(1u << 28);
    esp_rom_delay_us(2000);
    MAC(0x508) = 24;
    MAC(0x554) = 0x66;
    const unsigned levels[] = {8, 16, 32, 48, 64, 128, 256, 4095};
    int ok = edge_group(1, 32, 0, 0, 0);
    for (int i = 0; ok && i < 8; i++)
        ok = edge_group(0x41, levels[reverse ? 7-i : i], 0, 0, 0);
    if (ok) ok = edge_group(1, 32, 0, 0, 0) && edge_group(1, 32, 0x20, 0, 0) &&
                 edge_group(1, 32, 0x1c, 0, 0);
    // Disable before every manual activation. Vary delay relative to ADDRESS.
    const unsigned delays[] = {0, 16, 48};
    for (int i = 0; ok && i < 3; i++) {
        unsigned delay = delays[reverse ? 2-i : i];
        ok = edge_group(1, 32, 0x20, 0x1c, delay) && edge_group(0x41, 32, 0, 0x20, delay);
    }
    if (ok) ok = edge_group(0x41, 32, 0, 0, 0) && edge_group(1, 32, 0x20, 0, 0);
    MAC(0x508) = freq;
    MAC(0x554) = white;
    MAC(0x200) = 1;
    MAC(0x560) = saved;
    POWER = power;
    return ok && POWER == power && MAC(0x560) == saved;
}
