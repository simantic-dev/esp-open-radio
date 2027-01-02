// SPDX-License-Identifier: MIT
// C6 coarse tuning from UART reset. No vendor startup, TX or ROM calls.
#include "capture.h"

#define EN REG(0x600af018)
#define FO REG(0x600af01c)
#define SRC REG(0x600af010)
#define SELECT REG(0x600af81c)
#define BUS REG(0x600af804)
#define RX 0xe0000000u

static unsigned bus(unsigned block, unsigned reg, int data)
{
    SELECT = 0xffffffu & ~(1u << (block == 0x62 ? 5 : 4));
    BUS = block | reg << 8 | (data < 0 ? 0 : (unsigned)data << 16 | 1u << 24);
    for (unsigned i = 0; i < 100000; ++i) {
        unsigned v = BUS;
        if (!(v & 1u << 25)) return v >> 16 & 255;
    }
    return 256;
}

static int put(unsigned block, unsigned reg, unsigned data)
{
    return (POWER & MASK) == RX && data < 256 && bus(block, reg, data) < 256
        && bus(block, reg, -1) == data;
}

#define rd(reg) bus(0x62, reg, -1)
#define wr(reg, value) put(0x62, reg, value)

// Bit 0 reverses both orders. Bit 1 clears 0x62.2[4]. Bit 2 leaves
// 0x62.11[6] clear. Bit 3 extends the measurement to the N=40 grid.
static int tune(unsigned word, unsigned stage)
{
    if (!wr(0, 0x10) || !put(0x63, 4, word >> 8) ||
        !put(0x63, 5, word & 255) || !wr(0, 0xe0)) return 0;
    wait_cycles();
    unsigned code = rd(5), ready = rd(7), status = rd(12);
    emit('G'); field(stage, (WINDOW_CASE & 8) ? 2 : 1); field(word, 4); field(code, 3);
    field(ready, 3); field(status, 3); field(POWER, 8); emit('\n');
    if ((code | ready | status) > 255 || !wr(1, 0xc0) ||
        !wr(2, (WINDOW_CASE & 2) ? 0x08 : 0x18) ||
        !wr(11, (WINDOW_CASE & 4) ? 0x24 : 0x64)) return 0;
    // As in eSpDR's S3 experiment, look for a bounded 00 interval on both passes.
    unsigned lo = 0, hi = 0;
    for (unsigned pass = 0; pass < 2; pass++) {
        unsigned start = 0, best = 0;
        emit('D'); field(pass, 1); emit(' ');
        for (unsigned j = 0; j <= 96; j++) {
            unsigned c = (pass ^ (WINDOW_CASE & 1)) ? 0xf0 - j : 0x90 + j;
            if (!wr(1, c)) return 0;
            for (unsigned k = 0; k < 2000; k++) __asm__ volatile ("nop");
            unsigned v = rd(12);
            if (v > 15) return 0;
            hex(v, 1);
            if (v & 12) start = j + 1;
            if (j + 1 - start > best) {
                best = j + 1 - start;
                if (!pass) {
                    lo = (WINDOW_CASE & 1) ? 0xf0 - j : 0x90 + start;
                    hi = lo + best - 1;
                }
            }
        }
        emit('\n');
    }
    unsigned center = lo > 0x90 && hi < 0xf0 ? (lo + hi) / 2 : 0;
    if (!wr(1, center ? center : code)) return 0;
    wait_cycles();
    emit('G'); field(stage, (WINDOW_CASE & 8) ? 2 : 1); field(center, 2); field(rd(7), 3); field(rd(12), 3);
    field(bus(0x63, 4, -1), 3); field(bus(0x63, 5, -1), 3); emit('\n');
    if (!(WINDOW_CASE & 8)) {
        shot(stage, 0, 1, 0xc2040);
        shot(stage, 1, 1, 0xc2040);
    }
    return wr(11, 0x24) && wr(2, 0x18) && wr(1, 0);
}

void probe(void)
{
    wait_cycles();
    unsigned sp;
    __asm__ volatile ("mv %0, sp" : "=r"(sp));
    unsigned p = POWER, cpu = CPU_FREQ, sys = SYSCLK, clk = CLK, fo = CLK_FO;
    emit('P'); field(WINDOW_CASE, 1); field(p, 8); field(sp, 8); emit('\n');
    if (CLK1 || CLK1_FO || MAP || (p & MASK) || (OWNER & 0x10f00) ||
        (sp >= 0x40840000 && sp < 0x40860004) || REG(0x600a9020) != 0x02202221) {
        emit('X'); emit('\n'); for (;;) {}
    }
    CPU_FREQ = (cpu & ~0x1ff00u) | 1u << 8;
    SYSCLK = (sys & ~(3u << 16)) | 1u << 16;
    CLK = clk | 1u << 31;
    CLK_FO = fo | 1u << 31;
    CLK1 = CLK1_FO = 0x1e4c0;
    wait_cycles();
    unsigned lanes = LANES, bb = BB, en = EN, force = FO, src = SRC, sel = SELECT;
    EN = en | 4;
    FO = force | 4;
    SRC = src | 1;
    BB = bb | 2;
    POWER = p | RX;
    wait_cycles();
    unsigned h = bus(0x63, 4, -1), l = bus(0x63, 5, -1);
    int ok = POWER == (p | RX) && BB == (bb | 2) && (h | l) < 256 &&
        rd(0) == 0x70 && rd(1) == 0 && rd(2) == 0x18 && rd(11) == 0x24;
    if (ok) {
#if WINDOW_CASE & 8
        for (unsigned s = 0; ok && s < 29; s++) {
            unsigned offset = (WINDOW_CASE & 1) ? 58 - 2*s : 2 + 2*s;
            ok = tune((offset * 65536 + 30) / 60, s);
        }
#else
        for (unsigned s = 0; ok && s < 4; s++) {
            unsigned i = (s == 3 ? 0 : s);
            if (WINDOW_CASE & 1) i = 2 - i;
            ok = tune(i == 0 ? 0x0889 : i == 1 ? 0x6eef : 0xd555, s);
        }
#endif
        int restored = wr(0, 0x10) && wr(11, 0x24) && wr(2, 0x18) && wr(1, 0) &&
            put(0x63, 4, h) && put(0x63, 5, l) && wr(0, 0x70);
        ok = ok && restored;
    }
    POWER = p;
    SELECT = sel;
    SRC = src;
    FO = force;
    EN = en;
    BB = bb;
    LANES = lanes;
    ok = ok && POWER == p && SELECT == sel && SRC == src && FO == force &&
        EN == en && BB == bb && LANES == lanes && !(OWNER & 0x10f00);
    CLK1_FO = CLK1 = 0;
    CLK_FO = fo;
    CLK = clk;
    SYSCLK = sys;
    CPU_FREQ = cpu;
    ok = ok && !CLK1 && !CLK1_FO && CLK == clk && CLK_FO == fo && SYSCLK == sys && CPU_FREQ == cpu;
    emit(ok ? 'Z' : 'X'); emit('\n');
    for (;;) {}
}
