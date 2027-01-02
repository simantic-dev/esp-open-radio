// SPDX-License-Identifier: MIT
// C6 modem bus. Restore the selection after each transaction.
#define BUS REG(0x600af804u)
#define SELECT REG(0x600af81cu)

static unsigned analog(unsigned block, unsigned addr, int byte)
{
    unsigned saved = SELECT;
    SELECT = 0xffffffu & ~(1u << (block == 0x62 ? 5 : 4));
    BUS = block | addr << 8 | (byte < 0 ? 0u : (unsigned)byte << 16 | 1u << 24);
    unsigned reply = 256;
    for (unsigned i = 0; i < 100000; i++) {
        unsigned result = BUS;
        if (!(result & (1u << 25))) { reply = (result >> 16) & 255; break; }
    }
    SELECT = saved;
    return reply;
}
