/* SPDX-License-Identifier: MIT */
/* INDEX labels adjacent bytes. TUNE and SEQUENCE use channel records.
 * Software writes the analog pair only during cleanup. */
#define MEM_SEL REG(0x600af038)
#define CELL(i) REG(0x600ae000 + 4u * (i))
#define AUX REG(0x600a0030)
#define SLOTS REG(0x600a0034)

#ifndef RX_TUNE
static unsigned tag(unsigned i)
{
    const uint8_t header[] = {0x63, 4, 0x63, 5};
    if (i < 4) return header[i];
    return i & 1 ? 0x20 + ((i / 2) % 32) : 0x10 + (i / 64);
}
#endif

#ifdef REVERSE
static const bool reverse = true;
#else
static const bool reverse = false;
#endif

#ifdef RX_TUNE
/* The first two rows hold block and offset pairs. The next row
 * supplies code zero after disable. Only three RX codes are used. */
static bool load_words(unsigned d, bool swap)
{
    static uint8_t data[832];
    const unsigned codes[] = {0, 4, 28, 82};
    const uint8_t head[] = {0x63, 4, 0x63, 5, 0x63, 19, 0x68, 7, 0x68, 0, 0x68, 0};
    for (unsigned i = 0; i < 832; i++) data[i] = i < 2 * STRIDE ? head[i] : 5;
    for (unsigned i = 0; i < 4; i++) {
        unsigned pos = STRIDE * (codes[i] + 2);
        unsigned word = i ? (codes[i] << 16) / d : 0x6667;
        data[pos] = word >> 8;
        data[pos+1] = word;
#ifdef RX_SEQUENCE
        data[pos+2] = 0x91;
        data[pos+3] = 8;
        data[pos+4] = 0x20;
        data[pos+5] = (i != 0) != swap ? 0x30 : 0x20;
#endif
    }
    MEM_SEL = 1;
    esp_rom_delay_us(10);
    for (unsigned i = 0; i < 832; i++) CELL(i) = data[i];
    unsigned errors = 0;
    for (unsigned i = 0; i < 832; i++) errors += CELL(i) != data[i];
    MEM_SEL = 0;
    esp_rom_delay_us(10);
    return !errors && !MEM_SEL;
}

static bool tune_pass(int sentinel)
{
    const unsigned codes[] = {4, 28, 82};
    unsigned saved = GAIN_CLOCKS;
    unsigned clocks = saved | 0x5ff | FE_ADC | PWDET;
    GAIN_CLOCKS = clocks;
    esp_rom_delay_us(100);
    unsigned old = AGC_CONF & AGC_DIS;
    AGC_CONF &= ~AGC_DIS;
    bool ok = GAIN_CLOCKS == clocks && read63(19) == 0x10;
    int count = STRIDE == 6 ? 4 : 2;
    for (int n = 0; ok && n < count; n++) {
        int index = reverse ? count - 1 - n : n;
        unsigned d = index < count / 2 ? 60 : 72;
        bool swap = STRIDE == 6 && (index & 1);
        ok = load_words(d, swap);
        STATUS = STRIDE << 9;
        SLOTS = TARGETS;
#ifdef RX_SEQUENCE
        printf("sequence %d %08x\n", swap, (unsigned)SLOTS);
#endif
        for (int g = 0; ok && g < 4; g++) {
            int stage = reverse && g ? 4 - g : g;
            GAIN_CLOCKS = stage == 1 ? clocks & ~FE_ADC : clocks;
            esp_rom_delay_us(100);
            for (int k = 0; ok && k < 3; k++) {
                int ch = reverse ? 2 - k : k;
                expected_pair = ((codes[ch] << 16) / d) & 65535;
                printf("tune %u %d %d %04x\n", d, stage, !!(GAIN_CLOCKS & FE_ADC), expected_pair);
                ok = STATUS == (STRIDE << 9) && SLOTS == TARGETS && !REG(0x600a0024) && !MEM_SEL &&
                     !REG(0x600af810) && PWC == 0xec000000 && !(AGC_CONF & AGC_DIS) &&
                     observe(ch, stage == 3, sentinel);
                CHANNEL = AUTO;
                esp_rom_delay_us(10);
            }
        }
        GAIN_CLOCKS = clocks;
    }
    AGC_CONF = (AGC_CONF & ~AGC_DIS) | old;
    GAIN_CLOCKS = saved;
#ifdef RX_SEQUENCE
    PWC = 0x6c000000;
    esp_rom_delay_us(2000);
    PWC = 0xec000000;
    esp_rom_delay_us(2000);
    ok = ok && read63(19) == 0x10 && read63(1) == sentinel;
#endif
    return ok && GAIN_CLOCKS == saved;
}
#else
static bool index_trial(unsigned input, unsigned add, int sentinel)
{
    unsigned manual = (input ^ 64) & 127;
    unsigned base = AUTO | (add << 24) | manual;
    CHANNEL = base;
    esp_rom_delay_us(10);
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(10);
    if (ACK || PWC != 0xec000000 || MEM_SEL || REG(0x600af810)) return false;
    CHANNEL = base | RELEASE | REQUEST;
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(200);
    int pulse = fraction(0);
    unsigned code = (REG(0x600a0020) >> 8) & 127;
    if (!ACK || pulse < 0 || pulse != fraction(32)) return false;
    CHANNEL = base;
    esp_rom_delay_us(10);
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(10);
    if (ACK) return false;
    MAC(0x508) = input;
    if (MAC(0x508) != input) return false;
    MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
    MAC(4) = 1;
    bool ok = wait_event(0x100, 1000) && ACK;
    unsigned mirror = (REG(0x600a206c) >> 6) & 127;
    unsigned sum = (REG(0x600a0020) >> 8) & 127;
    int ready = fraction(0);
    ok = ok && ready >= 0 && ready == fraction(32) && read63(1) == sentinel &&
         wait_event(0x10c, 30000) && ACK && fraction(0) == ready;
    MAC(0x10) = 1;
    if (!wait_event(0x110, 200) || ACK || !ok || MAC(0x104)) return false;
    esp_rom_delay_us(200);
    int late = fraction(0);
    unsigned back = (REG(0x600a0020) >> 8) & 127;
    printf("code %u %u %u %04x %u %u %04x %u %04x\n",
           input, manual, code, pulse, mirror, sum, ready, back, late);
    vTaskDelay(1);
    return ACK && late >= 0 && late == fraction(32);
}
#endif

static bool index_pass(int sentinel)
{
    static uint8_t old[832];
    unsigned clock = REG(0x600af01c), sel = REG(0x600af81c);
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    if (MEM_SEL || REG(0x600af810) || STATUS || REG(0x600a0024) || SLOTS ||
        AUX != 0x800000 || fraction(0) != 0x6667) return false;
    REG(0x600af01c) = clock | 16;
    MEM_SEL = 1;
    esp_rom_delay_us(10);
    for (unsigned i = 0; i < 832; i++) old[i] = CELL(i);
    bool ok = true;
    for (unsigned i = 0; i < 832; i++) if (old[i] != CELL(i)) ok = false;
#ifndef RX_TUNE
    if (ok) {
        for (unsigned i = 0; i < 832; i++) CELL(i) = tag(i);
    }
    for (unsigned i = 0; i < 832; i++) if (CELL(i) != tag(i)) ok = false;
#endif
    MEM_SEL = 0;
    esp_rom_delay_us(10);
#ifdef RX_TUNE
    ok = ok && tune_pass(sentinel);
#else
    SLOTS = 1;
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    MAC(0x554) = 0x40 | 37;
    const unsigned stride[] = {2, 3, 4, 6, 4, 2, 2};
    for (unsigned g = 0; ok && g < 7; g++) {
        unsigned j = reverse ? 6 - g : g;
        CHANNEL = AUTO;
        esp_rom_delay_us(10);
        STATUS = stride[j] << 9;
        AUX = 0x800000 | (j == 4 ? 128 : 0);
        unsigned add = j == 0 ? 0 : 4;
        printf("group %u %08x %08x %u\n", j, (unsigned)STATUS, (unsigned)AUX, add);
        for (unsigned n = 0; ok && n < 128; n++) {
            unsigned input = reverse ? 127 - n : n;
            ok = index_trial(input | (j == 5 ? 256 : 0), add, sentinel);
        }
    }
#endif
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    AUX = 0x800000;
    STATUS = SLOTS = 0;
    MEM_SEL = 1;
    esp_rom_delay_us(10);
    for (unsigned i = 0; i < 832; i++) CELL(i) = old[i];
    unsigned restored = 0;
    for (unsigned i = 0; i < 832; i++) restored += CELL(i) == old[i];
    printf("restored %u\n", restored);
    MEM_SEL = 0;
    REG(0x600af01c) = clock;
    bool fixed = analog(0x63, 4, 4, 0x66) >= 0 && analog(0x63, 4, 5, 0x67) >= 0;
    REG(0x600af81c) = sel;
    return ok && fixed && restored == 832 && !MEM_SEL && !SLOTS && !STATUS &&
           AUX == 0x800000 && fraction(0) == 0x6667 && read63(1) == sentinel;
}
