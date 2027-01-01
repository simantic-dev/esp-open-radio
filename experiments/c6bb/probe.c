// SPDX-License-Identifier: MIT
// Copyright 2026 The esp-open-radio contributors
// ESP32-C6 standalone receiver diagnostics, UART0 ROM loader handoff.
// E272 dump fields. ESP-IDF v5.4.4 sleep_modem_state.c names BB bit 1 and AGC_DIS.
// No radio library, IDF startup or ROM call. Do not enable any analog power control.
#include "capture.h"

void probe(void)
{
    for (unsigned i = 0; i < 16000000; ++i) __asm__ volatile ("nop");
    unsigned sp;
    __asm__ volatile ("mv %0, sp" : "=r"(sp));
    unsigned power = POWER, clk = CLK, fo = CLK_FO, clk1 = CLK1, fo1 = CLK1_FO;
    unsigned sys = SYSCLK, cpu = CPU_FREQ, map = MAP, reset = RST, owner = OWNER;
    // 0x10000 omits APB force-on, 0x20000 omits APB enable.
    const unsigned clocks = CLOCK_CASE & 0xffff;
    const unsigned enable = (CLOCK_CASE & 0x20000) ? clocks & ~0x400u : clocks;
    const unsigned force = (CLOCK_CASE & 0x10000) ? clocks & ~0x400u : clocks;
#if (CLOCK_CASE & ~0x366c0) || CLOCK_CASE == 0
#error "Unsupported clock mask"
#endif
    emit('P'); field(CLOCK_CASE,5); field(sp,8); field(power,8); field(map,8); field(sys,8); field(reset,8);
    field(REG(0x600b0410),8); field(REG(0x600b0194),8); field(clk1,8); field(fo1,8); emit('\n');
    if (clk1 || fo1 || map || (power & MASK) || (owner & 0x10f00) || (sp >= 0x40840000 && sp < 0x40860004)
        || REG(0x600a9020) != 0x02202221 || (reset & 0x80004100)) {
        emit('X'); emit('\n'); for (;;) {}
    }
    CPU_FREQ = (cpu & ~0x1ff00u) | 1u << 8;
    SYSCLK = (sys & ~(3u << 16)) | 1u << 16;
    CLK = clk | 1u << 31;
    CLK_FO = fo | 1u << 31;
    CLK1 = clk1 | enable;
    CLK1_FO = fo1 | force;
    RST = reset | (1u << 31);
    RST = reset;
    unsigned lanes = LANES;
    wait_cycles();
    unsigned bb = BB, agc = AGC;
    int ok = !(bb & 2) && !(agc & (1u << 29));
    // 0..3 BB off/on/off/on, 4..5 AGC disable/restore, 6..9 BB then FE reset and release.
    for (unsigned s = 0; ok && s < 10; s++) {
        if (s == 1 || s == 3) BB = bb | 2;
        if (s == 2) BB = bb;
        if (s == 4) AGC = agc | (1u << 29);
        if (s == 5) AGC = agc;
        if (s == 6) RST = reset | (1u << 8);
        if (s == 7 || s == 9) RST = reset;
        if (s == 8) RST = reset | (1u << 14);
        wait_cycles();
        emit('G'); field(s,1); field(CLOCK_CASE,5); field(MAP,8); field(POWER,8);
        field(CLK1,8); field(CLK1_FO,8); field(BB,8); field(AGC,8); field(RST,8); emit('\n');
        if (POWER != power) { ok = 0; break; }
        shot(s,0,1,0xc2040);
        shot(s,1,1,0xc2040);
    }
    RST = reset;
    BB = bb;
    LANES = lanes;
    ok = ok && BB == bb && AGC == agc && LANES == lanes;
    CLK1_FO = fo1;
    CLK1 = clk1;
    CLK_FO = fo;
    CLK = clk;
    SYSCLK = sys;
    CPU_FREQ = cpu;
    ok = ok && SYSCLK == sys && CPU_FREQ == cpu && POWER == power && CLK1 == clk1 && CLK == clk
        && CLK_FO == fo && CLK1_FO == fo1 && RST == reset && OWNER == owner && MAP == map;
    emit(ok ? 'Z' : 'X'); emit('\n');
    for (;;) __asm__ volatile ("nop");
}
