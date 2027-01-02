/* SPDX-License-Identifier: MIT */
/* Slot hypothesis from the C6 comparison. C5 I2C1 range encoding from
 * ESP-IDF v6.1.1 components/esp_phy/src/phy_common.c. */
#define SLOT(i) REG(0x600afc00u + 4u * (i))
#define BURST REG(0x600af810)
#define BURST_STATUS REG(0x600af814)

static bool mark(int low)
{
    return analog(0x63, 4, 5, low) >= 0 && fraction(0) == 0x6600 + low;
}

static bool burst_trial(unsigned i, int marker, int sentinel)
{
    unsigned base = AUTO | (1u << 26) | 78;
    CHANNEL = base;
    esp_rom_delay_us(10);
    unsigned command = ((unsigned)marker << 16) | 0x0563;
    SLOT(i) = command;
    if (SLOT(i) != command || PWC != 0xec000000) return false;
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(100);
    if (ACK || !mark(marker ^ 1)) return false;
    CHANNEL |= REQUEST;
    CHANNEL &= ~REQUEST;
    esp_rom_delay_us(500);
    int manual = fraction(0);
    if (!ACK || manual < 0) return false;
    CHANNEL = base;
    esp_rom_delay_us(10);
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(100);
    if (ACK || !mark(marker ^ 1)) return false;
    MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
    MAC(4) = 1;
    bool ok = wait_event(0x100, 1000);
    int ready = fraction(0);
    ok = ok && ACK && ready >= 0 && ready == fraction(32) &&
         ((REG(0x600a0020) >> 8) & 127) == 82 && wait_event(0x10c, 30000) && ACK;
    MAC(0x10) = 1;
    if (!wait_event(0x110, 200) || ACK || !ok || MAC(0x104)) return false;
    int off = fraction(0);
    CHANNEL = base;
    esp_rom_delay_us(10);
    if (!mark(marker ^ 1) || BURST || SLOT(i) != command || off < 0) return false;
    unsigned pre = BURST_STATUS & 1;
    BURST = (i << 22) | (i << 16);
    esp_rom_delay_us(100);
    int disabled = fraction(0);
    BURST |= 1u << 31;
    esp_rom_delay_us(100);
    unsigned post = BURST_STATUS & 1;
    BURST = 0;
    esp_rom_delay_us(20);
    int enabled = fraction(0);
    printf("slot %u %02x %04x %04x %04x %04x %04x %u%u\n",
           i, marker, manual, ready, off, disabled, enabled, pre, post);
    vTaskDelay(1);
    return disabled >= 0 && enabled >= 0 && enabled == fraction(32) && read63(1) == sentinel;
}

static bool burst_pass(int sentinel)
{
    unsigned sel = REG(0x600af81c);
    if (BURST || fraction(0) != 0x6667) return false;
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    MAC(0x508) = 78;
    MAC(0x554) = 0x40 | 39;
    bool ok = true;
    for (int p = 0; ok && p < 2; p++) {
        for (unsigned n = 0; ok && n < 64; n++) {
            unsigned i = p ? 63 - n : n;
            unsigned saved = SLOT(i);
            ok = burst_trial(i, 0x66 + p, sentinel);
            CHANNEL = AUTO;
            esp_rom_delay_us(10);
            SLOT(i) = saved;
            ok = ok && SLOT(i) == saved;
        }
    }
    bool restored = mark(0x67);
    REG(0x600af81c) = sel;
    return ok && restored && !BURST;
}
