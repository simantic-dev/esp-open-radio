// SPDX-License-Identifier: MIT
// C6 E245/E247/E284. Only the receiver-side supplies, never TXRF.
#if !AIR_NO_PHY || !CONFIG_IDF_TARGET_ESP32C6
#error "The manual radio test must not link the PHY"
#endif
#define POWER REG(0x600b0154u)
#define CHANNEL REG(0x600a00c0u)
#define DONE (REG(0x600a00ccu) & 256)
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

static int put(unsigned block, unsigned addr, unsigned byte)
{
    return analog(block, addr, byte) < 256 && analog(block, addr, -1) == byte;
}

static int prepare(unsigned mhz)
{
    if ((POWER & (1u << 28)) || (mhz != 2402 && mhz != 2426)) return 0;
    REG(0x600a9814u) |= 0x1e000;
    REG(0x600a9818u) |= 0x1e000;
    REG(0x600af018u) |= 4;
    REG(0x600af01cu) |= 4;
    REG(0x600af010u) |= 1;
    POWER |= 0xe0000000u;
    esp_rom_delay_us(200);
    if ((POWER >> 28) != 14) return 0;
    // E247's N = 40 model. The cold oscillator frequency is an open question.
    unsigned word = ((mhz - 2400) * 65536 + 30) / 60;
    if (!put(0x62, 0, 0x10) || !put(0x63, 4, word >> 8) ||
        !put(0x63, 5, word & 255) || !put(0x62, 0, 0xe0)) return 0;
    esp_rom_delay_us(500);
    CHANNEL = 1u << 25;
    esp_rom_delay_us(10);
    CHANNEL = 0x42000000;
    if (DONE || CHANNEL != 0x42000000) return 0;
    CHANNEL = 0x42004000;
    CHANNEL = 0x42000000;
    esp_rom_delay_us(250);
    printf("SET %u %04x %u %02x %02x\n", mhz, word, !!DONE,
           analog(0x62, 5, -1), analog(0x62, 12, -1));
    return DONE && (POWER >> 28) == 14 && analog(0x63, 4, -1) == (word >> 8)
           && analog(0x63, 5, -1) == (word & 255);
}
