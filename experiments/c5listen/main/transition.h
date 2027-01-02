/* SPDX-License-Identifier: MIT */
/* C5 idle-to-READY comparison. Use the same boundary as the C6 pair test.
 * Report equality only, never the initialized configuration or received data. */
#define AUTO (1u << 28)
#define HOLD (1u << 29)
#define ACK (!!(STATUS & 256))

static int read63(int offset)
{
    unsigned saved = REG(0x600af81c);
    int value = analog(0x63, 4, offset, -1);
    REG(0x600af81c) = saved;
    return value;
}

static int fraction(int page)
{
    int hi = read63(page + 4);
    int lo = read63(page + 5);
    return hi < 0 || lo < 0 ? -1 : hi * 256 + lo;
}

static bool observe(int ch, int group, int sentinel)
{
    static const unsigned offsets[] = {0, 24, 78};
    bool wrong = group == 1;
    unsigned hold = group == 3 ? HOLD : 0;
    if ((CHANNEL & (REQUEST | HOLD | AUTO | RELEASE)) != (RELEASE | AUTO | hold)) return false;
    MAC(0x51c) = wrong ? 0x76412900 : 0x89bed600;
    MAC(0x524) = wrong ? 0x71 : 0x8e;
    MAC(0x508) = offsets[ch];
    MAC(0x554) = 0x40 | (37 + ch);
    unsigned changed = 0, returned = 0, alias = 0, stable = 0, mirror = 0;
    unsigned idle = 0, ready = 0, end = 0, off = 0, addr = 0, good = 0;
    for (int n = 0; n < 40; n++) {
        rx[1] = 255;
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = MAC(0x130) = 0;
        int before = fraction(0);
        idle += ACK;
        MAC(4) = 1;
        if (!wait_event(0x100, 1000)) {
            MAC(0x10) = 1;
            return false;
        }
        ready += ACK;
        mirror += ((REG(0x600a206c) >> 6) & 127) == offsets[ch];
        int word = fraction(0);
        int copy = fraction(32);
        int check = read63(1);
        bool ended = wait_event(0x10c, 30000);
        end += ACK;
        MAC(0x10) = 1;
        if (!wait_event(0x110, 200) || !ended) return false;
        off += ACK;
        int after = fraction(0);
        if (before < 0 || word < 0 || copy < 0 || check < 0 || after < 0 ||
            (CHANNEL & HOLD) != hold) return false;
        alias += word == copy;
        stable += check == sentinel;
        changed += before != word;
        returned += after == before;
        addr += !!MAC(0x104);
        int len = rx[1];
        good += MAC(0x104) && MAC(0x130) && !MAC(0x860) && len >= 6 && len <= 37 &&
                (rx[0] & 15) <= 6 && crc24(len + 2) == MAC(0x40c);
        vTaskDelay(1);
    }
    printf("RX %d %d %u %u %u %u %u %u %u %u %u %u %u\n", group, 37 + ch,
           idle, ready, end, off, changed, returned, alias, stable, mirror, addr, good);
    return true;
}

static bool transition(void)
{
    unsigned saved = CHANNEL;
#ifdef COLD_RX
    if (saved != RELEASE) return false;
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    CHANNEL = AUTO | RELEASE;
#endif
    int sentinel = read63(1);
    bool ok = sentinel > 0 && sentinel < 255 &&
              (CHANNEL & (REQUEST | HOLD | AUTO | RELEASE)) == (RELEASE | AUTO);
    MAC(0x844) = (uintptr_t)rx & 0xfff00000;
    MAC(0x834) = (uintptr_t)rx & 0xfffff;
    MAC(0x53c) = 0x555555;
    MAC(0x518) = 0x020300ff;
    MAC(0x530) = 1;
    MAC(0x854) = 21000;
    MAC(0x200) = 1;
    for (int pass = 0; ok && pass < 2; pass++) {
        printf("order %d\n", pass);
        for (int group = 0; ok && group < 5; group++) {
            if (group == 3) CHANNEL |= HOLD;
            for (int i = 0; ok && i < 3; i++)
                ok = observe(pass ? 2 - i : i, group, sentinel);
            if (group == 3) CHANNEL &= ~HOLD;
        }
    }
    CHANNEL = saved;
    return ok && CHANNEL == saved;
}
