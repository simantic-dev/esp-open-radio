// SPDX-License-Identifier: MIT
// Shared E272 capture and UART0 output for standalone C6 RAM programs.
#pragma once
#include <stdint.h>

#define REG(a) (*(volatile uint32_t *)(a))
#define OWNER REG(0x60095004)      // HP_SYSTEM_SRAM_USAGE_CONF
#define CTRL REG(0x600a9004)
#define INDEX REG(0x600a9008)
#define LANES REG(0x600a9014)
#define CLK REG(0x600a9804)        // MODEM_SYSCON_CLK_CONF
#define CLK_FO REG(0x600a9808)
#define RST REG(0x600a9810)
#define CLK1 REG(0x600a9814)       // MODEM_SYSCON_CLK_CONF1
#define CLK1_FO REG(0x600a9818)
#define POWER REG(0x600b0154)      // PMU_RF_PWC
#define MASK 0xf0000000u
#define MARK 0xa5a0055au
#define N 8192u
#define SYSCLK REG(0x60096110)     // PCR_SYSCLK_CONF, [17:16] SOC_CLK_SEL
#define CPU_FREQ REG(0x60096118)   // PCR_CPU_FREQ_CONF, [15:8] CPU_HS_DIV_NUM

static volatile uint32_t *const bank = (volatile uint32_t *)0x40840000;

static unsigned cycles(void)
{
    unsigned count;
    __asm__ volatile ("csrr %0, 0x7e2" : "=r"(count) :: "memory");
    return count;
}

static void wait_cycles(void)
{
    for (unsigned i = 0; i < 250000; ++i) __asm__ volatile ("nop");
}

static void emit(unsigned c)
{
    for (unsigned i = 0; i < 2000000; ++i) {
        if (((REG(0x6000001c) >> 16) & 255) < 120) {
            REG(0x60000000) = c;  // C6 UART0
            return;
        }
    }
}

static void hex(unsigned value, unsigned digits)
{
    for (unsigned shift = digits * 4; shift; ) {
        shift -= 4;
        unsigned n = value >> shift & 15;
        emit(n < 10 ? '0' + n : 'a' + n - 10);
    }
}

static void field(unsigned value, unsigned digits)
{
    emit(' ');
    hex(value, digits);
}

// One E272 shot. mux is MODEM_SYSCON_CLK_DATA_DUMP_MUX for this shot only. Prints the checks, then every word of the bank, run-length coded.
static inline void shot(unsigned stage, unsigned trigger, unsigned mux, unsigned lanes)
{
    for (unsigned i = 0; i <= N; i++) bank[i] = MARK;
    unsigned saved = OWNER, clk = CLK;
    CLK = mux ? clk | 1u << 21 : clk & ~(1u << 21);
    LANES = lanes;
    OWNER = saved | (1 << 10);
    INDEX = 15u << 15;
    CTRL = 0x80000000u | N;
    unsigned start = cycles(), spins = 0;
    if (trigger) CTRL |= 1u << 19;
    while (!(CTRL & (1u << 18)) && ++spins < 400000) {}
    unsigned took = cycles() - start, done = CTRL >> 18 & 1, index = INDEX & 0x7fff;
    CTRL = 0;
    INDEX = 0;
    OWNER = saved;
    CLK = clk;
    unsigned written = 0;
    for (unsigned i = 0; i < N; i++) written += bank[i] != MARK;
    emit('S'); field(stage, 1); field(trigger, 1); field(mux, 1); field(done, 1); field(index, 4);
    field(took, 8); field(written, 4); field(bank[N] == MARK, 1); field(OWNER, 8); field(lanes, 6); emit('\n');
    for (unsigned i = 0, tokens = 0; i < N; tokens++) {
        unsigned w = bank[i], run = 1;
        while (i + run < N && bank[i + run] == w) run++;
        if (tokens % 32 == 0) { if (tokens) emit('\n'); emit('D'); }
        field(w, 8);
        if (run > 1) { emit('*'); hex(run, 4); }
        i += run;
    }
    emit('\n'); emit('E'); emit('\n');
}

#define MAP REG(0x600a980c)
#define BB REG(0x600a981c)
#define AGC REG(0x600a7030)
