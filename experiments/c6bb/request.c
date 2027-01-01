// SPDX-License-Identifier: MIT
// Isolate channel completion with the RF power controls unchanged.
#include "capture.h"

// Case bits 0..16 = FE clock mask, 17 = reverse order, 18 = CPU PLL,
// 19 = omit CLK1 (force only), 20/21 = I2C master enable/force.
#define I2C_EN REG(0x600af018)
#define I2C_FO REG(0x600af01c)
#define CHANNEL REG(0x600a00c0)
#define STATUS REG(0x600a00cc)
#define RELEASE (1u << 30)
#define QUALIFY (1u << 25)
#define REQUEST (1u << 14)
#define DONE (1u << 8)

static int trial(unsigned arm)
{
    unsigned base = (arm & 2) ? QUALIFY : 0;
    CHANNEL = base;
    for (unsigned i = 0; i < 32; i++) __asm__ volatile ("nop");
    CHANNEL = base | RELEASE;
    if (CHANNEL != (base | RELEASE) || (STATUS & DONE)) return -1;
    if (arm & 1) {
        CHANNEL = base | RELEASE | REQUEST;
        CHANNEL = base | RELEASE;
    }
    for (unsigned i = 0; i < 10000; i++) if (STATUS & DONE) return 1;
    return 0;
}

void probe(void)
{
    wait_cycles();
    unsigned power = POWER;
    emit('P'); field(REQUEST_CASE, 6); field(power, 8); field(0xc6ac, 4); emit('\n');
    if ((power & MASK) || CLK1 || CLK1_FO || MAP) {
        emit('X'); emit('\n'); for (;;) {}
    }
    unsigned sys = SYSCLK, cpu = CPU_FREQ;
    if (REQUEST_CASE & 0x40000) {
        CPU_FREQ = (cpu & ~0x1ff00u) | 1u << 8;
        SYSCLK = (sys & ~(3u << 16)) | 1u << 16;
    }
    unsigned clocks = REQUEST_CASE & 0x1ffff;
    if (!(REQUEST_CASE & 0x80000)) CLK1 = clocks;
    CLK1_FO = clocks;
    wait_cycles();
    unsigned en = I2C_EN, fo = I2C_FO;
    if (REQUEST_CASE & 0x100000) I2C_EN = en | 4;
    if (REQUEST_CASE & 0x200000) I2C_FO = fo | 4;
    unsigned start = CHANNEL;
    if ((I2C_EN & 4) != ((REQUEST_CASE & 0x100000) ? 4 : (en & 4)) ||
        (I2C_FO & 4) != ((REQUEST_CASE & 0x200000) ? 4 : (fo & 4))) start = 0;
    int ok = start == RELEASE;
    for (unsigned step = 0; ok && step < 4; step++) {
        unsigned arm = REQUEST_CASE & 0x20000 ? 3 - step : step;
        unsigned count = 0;
        for (unsigned i = 0; i < 32; i++) {
            int flag = trial(arm);
            if (flag < 0 || POWER != power) { ok = 0; break; }
            count += flag;
        }
        emit('G'); field(step, 1); field(arm, 1); field(count, 2); emit('\n');
    }
    if (start == RELEASE) {
        CHANNEL = 0;
        wait_cycles();
        CHANNEL = start;
        ok = ok && CHANNEL == start && !(STATUS & DONE);
    }
    if (REQUEST_CASE & 0x200000) I2C_FO = fo;
    if (REQUEST_CASE & 0x100000) I2C_EN = en;
    ok = ok && I2C_EN == en && I2C_FO == fo;
    CLK1_FO = 0;
    CLK1 = 0;
    if (REQUEST_CASE & 0x40000) {
        SYSCLK = sys;
        CPU_FREQ = cpu;
    }
    ok = ok && SYSCLK == sys && CPU_FREQ == cpu && !CLK1 && !CLK1_FO && POWER == power;
    emit(ok ? 'Z' : 'X'); emit('\n');
    for (;;) {}
}
