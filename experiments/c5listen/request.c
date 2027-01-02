// SPDX-License-Identifier: MIT
// C5 manual channel request. No SDK, PHY call, power change or RX start.
// Report one count per arm over eight attempts, in both orders.
#include <stdint.h>

#define REG(a) (*(volatile uint32_t *)(a))
#define CLOCKS REG(0x600a9c14)
#define I2C_EN REG(0x600af018)
#define I2C_FO REG(0x600af01c)
#define POWER REG(0x600b0158)
#define CHANNEL REG(0x600a001c)
#define STATUS REG(0x600a0028)
#define RELEASE (1u << 30)
#define REQUEST (1u << 17)
#define DONE (1u << 8)

__asm__(".section .text.start,\"ax\"\n.global _start\n_start:\n"
        "li sp, 0x40860000\ntail probe\n.previous");

static int trial(unsigned arm)
{
    unsigned mask = arm < 2 ? 0 : arm < 4 ? 1u << 25 : arm < 6 ? 1u << 28 : 3u << 28;
    CHANNEL = mask;
    for (int i = 0; i < 256; i++) __asm__ volatile ("nop");
    CHANNEL = mask | RELEASE;
    if (CHANNEL != (mask | RELEASE) || (STATUS & DONE)) return -1;
    if (arm & 1) {
        CHANNEL |= REQUEST;
        CHANNEL &= ~REQUEST;
    }
    for (int i = 0; i < 10000; i++) if (STATUS & DONE) return 1;
    return 0;
}

void probe(void)
{
    static char result[] = "C5 0000000000000000\nDONE\n";
    unsigned power = POWER, clocks = CLOCKS;
    CLOCKS = clocks | 0x003fe000;
    unsigned en = I2C_EN, force = I2C_FO;
    I2C_EN = en | 4;
    I2C_FO = force | 4;
    unsigned saved = CHANNEL;
    int ok = (saved & (RELEASE | REQUEST)) == RELEASE;
    if (ok) {
        for (unsigned i = 0; i < 16 && ok; i++) {
            for (unsigned j = 0; j < 8; j++) {
                int hit = trial(i < 8 ? i : 15 - i);
                if (hit < 0 || POWER != power) { ok = 0; break; }
                result[3 + i] += hit;
            }
        }
        CHANNEL = 0;
        CHANNEL = saved;
        ok = ok && CHANNEL == saved && !(STATUS & DONE);
    }
    I2C_FO = force;
    I2C_EN = en;
    CLOCKS = clocks;
    if (!ok || POWER != power || CLOCKS != clocks) result[0] = 'X';
    // Same short result on UART0 and the ROM loader's native USB console.
    for (unsigned i = 0; i < sizeof(result) - 1; i++) {
        REG(0x60000000) = result[i];
        REG(0x6000f000) = result[i];
    }
    REG(0x6000f004) = 1;
    for (;;) {}
}
