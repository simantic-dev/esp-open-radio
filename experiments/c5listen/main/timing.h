/* SPDX-License-Identifier: MIT */
/* C5, no PHY startup. Pulse durations from ESP-IDF v6.1.1
 * components/soc/esp32c5/include/modem/i2c_ana_mst_reg.h. */
#define AUX REG(0x600a0024)
#define SLOTS REG(0x600a0034)

static bool timing_trial(unsigned word, unsigned sel, unsigned hw, unsigned sw, int sentinel, unsigned extra)
{
    const unsigned base = AUTO | (1u << 26) | 78 | extra;
    CHANNEL = base;
    esp_rom_delay_us(10);
    SLOTS = word;
    HW_CTRL = hw;
    SW_CTRL = sw;
    if (SLOTS != word || HW_CTRL != hw || SW_CTRL != sw || PWC != 0xec000000) return false;
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(100);
    if (ACK || analog(0x63, 4, 5, 0x66) < 0 || fraction(0) != 0x6666) return false;
    SELECT = sel;
    unsigned start = cycles();
    int before = read63(5);
    unsigned read = cycles() - start;
    if (before != 0x66 || (SELECT & 0xffffff) != sel) return false;
    start = cycles();
    CHANNEL = base | RELEASE | REQUEST;
    CHANNEL = base | RELEASE;
    while (!ACK && cycles() - start < 240000) {}
    unsigned manual = cycles() - start;
    if (!ACK) return false;
    int pulse = fraction(0);
    CHANNEL = base;
    esp_rom_delay_us(10);
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(100);
    if (ACK || analog(0x63, 4, 5, 0x67) < 0 || fraction(0) != 0x6667) return false;
    SELECT = sel;
    MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
    start = cycles();
    MAC(4) = 1;
    while (!ACK && cycles() - start < 240000) {}
    unsigned automatic = cycles() - start;
    bool ok = ACK && wait_event(0x100, 1000);
    int ready = fraction(0);
    ok = ok && pulse >= 0 && ready >= 0 && ready == fraction(32) && read63(1) == sentinel &&
         ((REG(0x600a0020) >> 8) & 127) == 82 && ACK && wait_event(0x10c, 30000) && ACK;
    MAC(0x10) = 1;
    if (!wait_event(0x110, 200) || ACK || !ok || MAC(0x104)) return false;
    printf(" %u/%u/%u/%04x/%04x", read, manual, automatic, pulse, ready);
    vTaskDelay(1);
    return true;
}

static bool timing_pass(int sentinel)
{
    unsigned sel = SELECT, hw = HW_CTRL, sw = SW_CTRL;
    printf("entry %06x %08x %08x\n", sel & 0xffffff, hw, sw);
    if (SLOTS || fraction(0) != 0x6667) return false;
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    MAC(0x508) = 78;
    MAC(0x554) = 0x40 | 39;
    bool ok = true;
#ifdef RX_STEPS
    const unsigned offsets[] = {0xf038, 0x34, 0x2c, 0x20};
    const int first[] = {0, 0, 0, 16};
    const int last[] = {0, 31, 31, 31};
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int i = 0; ok && i < 4; i++) {
            unsigned idx = pass ? 3 - i : i;
            unsigned offset = offsets[idx];
            volatile uint32_t *reg = &REG(0x600a0000 + offset);
            CHANNEL = AUTO;
            esp_rom_delay_us(10);
            unsigned initial = *reg;
            if (initial) return false;
            for (int n = first[idx] - 1; ok && n <= last[idx]; n++) {
                int bit = n < first[idx] ? -1 : pass ? last[idx] - n + first[idx] : n;
                unsigned value = bit < 0 ? 0 : 1u << bit;
                CHANNEL = AUTO;
                esp_rom_delay_us(10);
                *reg = value;
                esp_rom_delay_us(10);
                printf("steps %d %04x %d %08x", pass, offset, bit, (unsigned)*reg);
                for (unsigned pulse = 2; ok && pulse <= 8; pulse += 6)
                    for (int k = 0; ok && k < 2; k++)
                        ok = timing_trial(offset == 0x34 ? value : 0, sel & 0xffffff,
                                          (hw & ~63u) | pulse, sw, sentinel, 0);
                puts("");
            }
            CHANNEL = AUTO;
            esp_rom_delay_us(10);
            *reg = initial;
            ok = ok && *reg == initial;
        }
    }
#elif defined(RX_COUNT)
    if (AUX) return false;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int i = 0; ok && i < 43; i++) {
            int b = pass ? 41 - i : i - 1;
            unsigned aux = b >= 0 && b < 32 ? 1u << b : 0;
            unsigned extra = b >= 32 ? 1u << (b - 25) : 0;
            for (unsigned pulse = 2; ok && pulse <= 8; pulse += 6) {
                CHANNEL = AUTO;
                esp_rom_delay_us(10);
                AUX = aux;
                if (AUX != aux) ok = false;
                printf("count %d %08x %08x %u", pass, aux, extra, pulse);
                for (int k = 0; ok && k < 4; k++)
                    ok = timing_trial(0, sel & 0xffffff, (hw & ~63u) | pulse, sw, sentinel, extra);
                puts("");
            }
        }
    }
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    AUX = 0;
    ok = ok && !AUX;
#else
    const unsigned words[] = {0, 0x180, 0x3160, 0x20e0};
    const unsigned selectors[] = {sel & 0xffffff, 0xffffef, 0xffffff};
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int i = 0; ok && i < 60; i++) {
            int n = pass ? 59 - i : i;
            unsigned word = words[n / 15], select = selectors[n / 5 % 3];
            unsigned h = (hw & ~63u) | (n % 5 == 1 ? 4 : n % 5 == 2 ? 8 : 2);
            unsigned s = (sw & ~63u) | (n % 5 == 3 ? 4 : n % 5 == 4 ? 8 : 2);
            printf("timing %d %04x %06x %u %u", pass, word, select, h & 63, s & 63);
            for (int k = 0; ok && k < 6; k++)
                ok = timing_trial(word, select, h, s, sentinel, 0);
            puts("");
        }
    }
#endif
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    SLOTS = 0;
    HW_CTRL = hw;
    SW_CTRL = sw;
    bool restored = analog(0x63, 4, 5, 0x67) >= 0 && fraction(0) == 0x6667;
    SELECT = sel;
    return ok && restored && !SLOTS && HW_CTRL == hw && SW_CTRL == sw && SELECT == sel;
}
