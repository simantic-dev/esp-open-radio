// SPDX-License-Identifier: MIT
// Test Nordic RADIO offset hypotheses on the C6. No packet bytes leave the board.
static int count_group(unsigned chain, unsigned threshold, int bad, int wrong, unsigned input)
{
    unsigned addr = 0, good = 0, error = 0, error_good = 0, match = 0, match_good = 0;
    unsigned sw = 0, sw_good = 0, sw_error = 0, rssi = 0, noaddr = 0;
    unsigned emask = 0, mmask = 0, bad_crc = 0, disagree = 0;
    unsigned baseband = 0, code = 0, fraction = 0, stable = 0;
    MAC(0x508) = input;
    MAC(0x51c) = wrong ? 0x76412900 : 0x89bed600;
    MAC(0x524) = wrong ? 0x71 : 0x8e;
    MAC(0x200) = chain;
    MAC(0x560) = threshold;
    MAC(0x53c) = 0x555555 ^ bad;
    for (unsigned i = 0; i < 48; i++) {
        rx[1] = 255;
        MAC(0x100) = MAC(0x104) = MAC(0x10c) = MAC(0x110) = 0;
        MAC(0x11c) = MAC(0x128) = MAC(0x130) = MAC(0x134) = MAC(0x13c) = 0;
        if (MAC(0x508) != input || MAC(0x128) || MAC(0x130) || MAC(0x134) || MAC(0x104) ||
            MAC(0x560) != threshold || MAC(0x200) != chain ||
            MAC(0x53c) != (0x555555u ^ bad) || (POWER & (1u << 28))) return 0;
        MAC(4) = 1;
        if (!event(0x100, 1000)) { MAC(0x10) = 1; return 0; }
        unsigned b = (BB(0x6c) >> 6) & 127;
        unsigned c = (REG(0x600a00c4u) >> 8) & 127;
        unsigned f = read_fraction(0);
        if (!i) { baseband = b; code = c; fraction = f; }
        stable += b == baseband && c == code && f == fraction && f <= 65535 && ACK;
        int ended = event(0x10c, 30000);
        MAC(0x10) = 1;
        if (!event(0x110, 200) || !ended || MAC(0x13c)) return 0;
        unsigned a = !!MAC(0x104), m = !!MAC(0x128), g = !!MAC(0x130), e = !!MAC(0x134);
        unsigned status = MAC(0x860);
        emask |= MAC(0x134);
        mmask |= MAC(0x128);
        bad_crc += status == 0x10;
        disagree += e != (status == 0x10);
        int packet = a && (status == 0 || status == 0x10) && crc_ok(rx);
        addr += a;
        good += g;
        error += e;
        error_good += e && g;
        match += m;
        match_good += m && packet;
        noaddr += !a && (m || e || g);
        sw += packet;
        sw_good += packet && g;
        sw_error += packet && e;
        rssi += !!MAC(0x11c);
        vTaskDelay(1);
    }
    printf("TUNE %03x %u %u %04x %u\n", input, baseband, code, fraction, stable);
    printf("FLAGS %x %x %u %u\n", mmask, emask, bad_crc, disagree);
    printf("COUNT %02x %u %d %d %u %u %u %u %u %u %u %u %u %u %u\n",
           chain, threshold, bad, wrong, addr, good, error, error_good, match, match_good,
           noaddr, sw, sw_good, sw_error, rssi);
    return 1;
}

static int count_run(int reverse)
{
    struct comparison trial;
    if (!start_comparison(&trial)) return 0;
    unsigned power = POWER;
    POWER = power & ~(1u << 28);
    esp_rom_delay_us(2000);
    unsigned initial = MAC(0x508);
    unsigned white = MAC(0x554);
    MAC(0x554) = 0x66;
    unsigned saved = MAC(0x560);
    // Keep BLE channel 38 whitening throughout. Test Nordic's -40 MHz prediction.
    const unsigned requests[] = {24, 0x118, 0x140, 64, 24};
    int ok = 1;
    for (int i = 0; i < 5 && ok; i++)
        ok = count_group(0x11, 8, 0, 0, requests[reverse ? 4-i : i]);
    for (int i = 0; i < 6 && ok; i++) {
        int j = reverse ? 5-i : i;
        ok = count_group(j == 5 ? 0x11 : 0x51, j == 1 ? 4095 : 8, j == 2, j == 3, 24);
    }
    MAC(0x508) = initial;
    MAC(0x554) = white;
    MAC(0x200) = 1;
    MAC(0x560) = saved;
    MAC(0x53c) = 0x555555;
    MAC(0x51c) = 0x89bed600;
    MAC(0x524) = 0x8e;
    POWER = power;
    return ok && POWER == power && MAC(0x560) == saved;
}
