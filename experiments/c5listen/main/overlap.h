/* SPDX-License-Identifier: MIT */
/* Time a direct analog read issued during a manual request or automatic RX.
 * Leave the selector and both timing controls fixed during each pair. */
#define CMD REG(0x600af804)

static bool overlap_trial(unsigned delay, bool request, int marker, int sentinel)
{
    const unsigned base = AUTO | (1u << 26) | 78;
    CHANNEL = base;
    esp_rom_delay_us(10);
    CHANNEL = base | RELEASE;
    esp_rom_delay_us(100);
    if (ACK || analog(0x63, 4, 5, marker) < 0 || fraction(0) != 0x6600 + marker ||
        (SELECT & 0xffffff) != 0xffffef || PWC != 0xec000000) return false;
#ifdef RX_START
    MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
#ifdef RX_QUIET
    static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    portENTER_CRITICAL(&lock);
#endif
    unsigned start = cycles();
    if (request) MAC(4) = 1;
#else
    unsigned pulse = base | RELEASE | (request ? REQUEST : 0);
    unsigned start = cycles();
    CHANNEL = pulse;
    CHANNEL = base | RELEASE;
#endif
    while (cycles() - start < delay) {}
    unsigned ahead = ACK;
    unsigned issued = cycles();
    CMD = 0x0563;
    unsigned result;
    do {
        result = CMD;
        if (cycles() - issued > 240000) break;
    } while (result & (1u << 25));
    unsigned elapsed = cycles() - issued;
    unsigned after = ACK;
#ifdef RX_QUIET
    portEXIT_CRITICAL(&lock);
#endif
    if (result & (1u << 25)) {
        if (request) MAC(0x10) = 1;
        return false;
    }
    if (request) {
        while (!ACK && cycles() - start < 240000) {}
    }
    unsigned end = cycles() - start;
    bool ok = ACK == request;
#ifdef RX_START
    if (request) {
        ok = ok && wait_event(0x100, 1000) && ACK &&
             ((REG(0x600a0020) >> 8) & 127) == 82 && fraction(0) == 0x6600 + marker &&
             wait_event(0x10c, 30000) && ACK;
        MAC(0x10) = 1;
        if (!wait_event(0x110, 200) || ACK || MAC(0x104)) return false;
    }
#endif
    printf(" %u/%u/%u/%u%u/%02x", issued - start, elapsed, end, ahead, after,
           (result >> 16) & 255);
    return ok && read63(1) == sentinel && fraction(32) == 0x6600 + marker;
}

static bool overlap_pass(int sentinel)
{
    unsigned saved = HW_CTRL, sel = SELECT;
    if (saved != 0x42 || SW_CTRL != 0x42 || fraction(0) != 0x6667) return false;
#ifdef RX_START
    MAC(0x51c) = 0x76412900;
    MAC(0x524) = 0x71;
    MAC(0x508) = 78;
    MAC(0x554) = 0x40 | 39;
#endif
#ifdef REVERSE
    const int first = 1;
#else
    const int first = 0;
#endif
    bool ok = true;
    for (int pass = 0; ok && pass < 2; pass++) {
        for (int j = 0; ok && j < 2; j++) {
            unsigned h = (pass ^ j) ? 8 : 2;
            HW_CTRL = 0x40 | h;
            for (int n = 0; ok && n <= 200; n++) {
                unsigned d = (pass ? 200 - n : n) * (h == 2 ? 60 : 150);
                printf("phase %d %u %u", pass, h, d);
                for (int i = 0; ok && i < 2; i++)
                    for (int k = 0; ok && k < 2; k++)
                        ok = HW_CTRL == (0x40 | h) &&
                             overlap_trial(d, pass ^ i, 0x66 + (first ^ k), sentinel);
                puts("");
                vTaskDelay(1);
            }
        }
    }
    CHANNEL = AUTO;
    esp_rom_delay_us(10);
    HW_CTRL = saved;
    bool restored = analog(0x63, 4, 5, 0x67) >= 0 && fraction(0) == 0x6667;
    SELECT = sel;
    return ok && restored && SELECT == sel && HW_CTRL == saved;
}
