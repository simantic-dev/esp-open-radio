// SPDX-License-Identifier: MIT
/* Role 40. The 16 Msps selector comes from h0m3us3r/eSpDR
 * (0BSD, esp32s3/src/board.h). Fixed channel 39 and stock peer role 42. */
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "esp_timer.h"
#include "esp_cpu.h"
#include "soc/soc.h"

#define BANK 0x600c101c
#define CTRL 0x60033d5c
#define LENGTH (31*512)
#define SAVE (12*512)
static volatile uint32_t *const buf = (volatile uint32_t *)0x3fcd0000;
static uint32_t raw[SAVE];
static unsigned triggers;

static bool shot(void)
{
    unsigned cfg = 0x80010000u | LENGTH;
    buf[LENGTH] = buf[LENGTH-1] = 0xdeadbeef;
    REG_WRITE(BANK, 4);
    REG_WRITE(CTRL, cfg);
    REG_WRITE(CTRL, cfg | (1u << 19));
    unsigned t = esp_cpu_get_cycle_count();
    while (!(REG_READ(CTRL) & (1u << 18)) && esp_cpu_get_cycle_count() - t < 1600000) {}
    bool done = REG_READ(CTRL) & (1u << 18);
    REG_WRITE(CTRL, 0);
    REG_WRITE(BANK, 0);
    return done && buf[LENGTH] == 0xdeadbeef && buf[LENGTH-1] != 0xdeadbeef;
}

static int signed10(unsigned v)
{
    return (int)((v & 1023) ^ 512) - 512;
}

/* Sum eight adjacent half-symbol phase comparisons. The Q polarity
 * here is inverted relative to the LE 1M on-air bit convention. */
static int bit_at(const volatile uint32_t *p, int di, int dq)
{
    int x = -di, y = -dq, u = -di, v = -dq, cross = 0;
    for (int n = 0; n < 8; n++) {
        unsigned a = p[n], b = p[n + 8];
        x += signed10(a);
        y += signed10(a >> 10);
        u += signed10(b);
        v += signed10(b >> 10);
    }
    for (int n = 0; n < 8; n++) {
        cross += x*v - y*u;
        unsigned a = p[n], b = p[n + 8], c = p[n + 16];
        x += signed10(b) - signed10(a);
        y += signed10(b >> 10) - signed10(a >> 10);
        u += signed10(c) - signed10(b);
        v += signed10(c >> 10) - signed10(b >> 10);
    }
    return cross < 0;
}

static bool decode(const volatile uint32_t *p, int di, int dq)
{
    static const uint8_t sync[] = {0xaa, 0xd6, 0xbe, 0x89, 0x8e};
    static const uint8_t peer[] = {0x33, 0x91, 0x0f, 0x61, 0x76, 0xc2,
                                   2, 1, 6, 7, 9, 'R', 'W', 'A', 'I', 'R', '?'};
    uint8_t frame[22] = {0};
    for (unsigned i = 0; i < 40; i++, p += 16)
        if (bit_at(p, di, dq) != ((sync[i/8] >> (i%8)) & 1))
            return false;
    unsigned lfsr = 64 | 39, crc = 0x555555;
    for (unsigned i = 0; i < sizeof(frame)*8; i++, p += 16) {
        unsigned bit = bit_at(p, di, dq) ^ (lfsr & 1);
        lfsr = (lfsr >> 1) ^ ((lfsr & 1) ? 0x44 : 0);
        frame[i/8] |= bit << (i%8);
        if (i < 19*8)
            crc = ((crc << 1) & 0xffffff) ^ ((bit ^ (crc >> 23)) ? 0x65b : 0);
        else if (bit != ((crc >> (175-i)) & 1))
            return false;
    }
    if ((frame[0] & 0x4f) != 0x42 || frame[1] != 17 || memcmp(frame+2, peer, sizeof peer))
        return false;
    printf("MATCH ch=39 frame=");
    for (unsigned i = 0; i < sizeof frame; i++)
        printf("%02x", frame[i]);
    puts(" crc=ok");
    return true;
}

/* Trigger on a partial match to the advertising access address and
 * whitened header/address prefix. Decode again from I/Q at nearby
 * sample phases. No trigger bits are substituted into the packet. */
static bool search(const volatile uint32_t *p, int *offset)
{
    int di = 0, dq = 0;
    for (unsigned n = 2048; n < 4096; n += 8) {
        unsigned w = p[n];
        di += signed10(w);
        dq += signed10(w >> 10);
    }
    di = (di + 16) >> 5;
    dq = (dq + 16) >> 5;
    for (int shift = 0; shift < 16; shift += 4) {
        unsigned aa = 0, prefix = 0;
        for (int n = 256 + shift; n < 3072; n += 16) {
            int x = -di, y = -dq, u = -di, v = -dq;
            for (int l = 0; l < 8; l++) {
                unsigned a = p[n+l], b = p[n+l+8];
                x += signed10(a);
                y += signed10(a >> 10);
                u += signed10(b);
                v += signed10(b >> 10);
            }
            aa = (aa >> 1) | (prefix << 31);
            prefix = (prefix >> 1) | ((unsigned)(x*v < y*u) << 31);
            if (n < 256 + 63*16 || __builtin_popcount(aa ^ 0x8e89bed6u) +
                __builtin_popcount(prefix ^ 0xce79267du) > 5)
                continue;
            triggers++;
            for (int t = n - 71*16 - 10; t <= n - 71*16 + 2; t++) {
                if (decode(p+t, di, dq)) {
                    *offset = t;
                    return true;
                }
            }
        }
    }
    return false;
}

extern void dump_pairs(unsigned stage, const volatile uint32_t *buf, unsigned count);

bool receive_peer(unsigned stage)
{
    unsigned matches = 0;
    int offset = 0;
    puts("READY");
    int64_t t0 = esp_timer_get_time();
    for (unsigned sec = 0; sec < 10; sec++) {
        unsigned count = 0;
        while (esp_timer_get_time() - t0 < (sec+1)*1000000) {
            if (!shot())
                return false;
            count++;
            unsigned active = 0;
            for (unsigned b = 0; b < LENGTH/512; b++) {
                int x = 0, y = 0, sum = 0;
                for (unsigned i = 0; i < 512; i += 16) {
                    unsigned w = buf[512*b+i];
                    int a = signed10(w), q = signed10(w >> 10);
                    x += a;
                    y += q;
                    sum += a*a + q*q;
                }
                active = sum*32 - x*x - y*y >= 1024*1024 ? active+1 : 0;
                if (active < 6 || b < 8 || b+3 >= LENGTH/512)
                    continue;
                const volatile uint32_t *p = buf + (b-8)*512;
                int start;
                if (search(p, &start)) {
                    if (++matches == 1) {
                        offset = start;
                        for (unsigned j = 0; j < SAVE; j++)
                            raw[j] = p[j];
                    }
                    break;
                }
            }
        }
        printf("RX %u count=%u triggers=%u matched=%u\n", sec, count, triggers, matches);
    }
    printf("RF matches=%u offset=%d\n", matches, offset);
    if (matches)
        dump_pairs(stage, raw, SAVE);
    return true;
}
