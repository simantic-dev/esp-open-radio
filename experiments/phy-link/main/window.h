// SPDX-License-Identifier: MIT
/* Passive, RAM-only tuning test. Full word and manual capacitor control
 * from h0m3us3r/eSpDR docs/RADIO.md. A bounded window is a status test,
 * not independent evidence of a locked carrier. */
#define PLL_OWNER 0x6000e0c4
#define PLL_ROUTE 0x6000e048
#define DOMAINS (RTC_CNTL_TXRF_I2C_PU | RTC_CNTL_RFRX_PBUS_PU | RTC_CNTL_CKGEN_I2C_PU | RTC_CNTL_PLL_I2C_PU)
static uint32_t power, route, owner;
static unsigned selected, expected, samples, misses;

static bool set_byte(unsigned block, unsigned reg, unsigned value)
{
    return analog(block, reg, value) < 256 && analog(block, reg, -1) == value;
}

static unsigned field(void)
{
    unsigned v = analog(0x62, 12, -1);
    return v < 256 ? (v >> 2) & 3 : 4;
}

static bool check_window(void)
{
    unsigned s = field();
    samples++;
    if (s != 0)
        misses++;
    return s < 4;
}

static bool find_window(unsigned mhz)
{
    /* Normal conversion with a 40 MHz reference. Use manual mode directly.
     * The domain reset establishes 0x62.11=24 and 0x62.2=18. */
    unsigned word = ((mhz - 960) * 65536 + 15) / 30;
    if (!set_byte(0x63, 0, 7) || !set_byte(0x63, 3, word >> 16) ||
        !set_byte(0x63, 4, (word >> 8) & 255) || !set_byte(0x63, 5, word & 255) ||
        !set_byte(0x63, 0, 23) || !set_byte(0x62, 0, 0x30) ||
        !set_byte(0x62, 11, 0x64) || !set_byte(0x62, 2, 8))
        return false;

    unsigned start = 0, length = 0, run = 0, low = 4, high = 4, total = 0;
    for (unsigned k = 144; k <= 248; k++) {
        if (!set_byte(0x62, 1, k))
            return false;
        esp_rom_delay_us(30);
        unsigned s = field();
        if (s >= 3)
            return false;
        if (k == 144)
            low = s;
        high = s;
        total += s == 0;
        run = s == 0 ? run + 1 : 0;
        if (run > length) {
            length = run;
            start = k + 1 - length;
        }
    }
    printf("CAP mhz=%u word=%06x edges=%u,%u first=%u length=%u\n", mhz, word, low, high, start, length);
    if (low != 1 || high != 2 || length < 3 || total != length)
        return false;
    selected = start + (length - 1) / 2;
    expected = word;
    if (!set_byte(0x62, 1, selected))
        return false;
    esp_rom_delay_us(100);
    unsigned good = 0;
    for (unsigned i = 0; i < 32; i++) {
        esp_rom_delay_us(100);
        good += field() == 0;
    }
    printf("CAP selected=%u accepted=%u/32\n", selected, good);
    return good == 32 && report_word() == word;
}

static bool prepare_window(void)
{
    wifi_bt_common_module_enable();
    phy_module_enable();
    power = REG_READ(RTC_CNTL_ANA_CONF_REG);
    route = REG_READ(PLL_ROUTE);
    owner = REG_READ(PLL_OWNER);
    REG_CLR_BIT(PLL_ROUTE, 0xa0u);
    REG_CLR_BIT(RTC_CNTL_ANA_CONF_REG, DOMAINS);
    esp_rom_delay_us(100);
    bool off = !(REG_READ(RTC_CNTL_ANA_CONF_REG) & DOMAINS);
    REG_SET_BIT(RTC_CNTL_ANA_CONF_REG, DOMAINS);
    esp_rom_delay_us(300);
    if (!off || (REG_READ(RTC_CNTL_ANA_CONF_REG) & DOMAINS) != DOMAINS ||
        report_word() != 0x296666 || analog(0x62, 11, -1) != 0x24 || analog(0x62, 2, -1) != 0x18)
        return false;
    REG_SET_BIT(PLL_OWNER, 1u << 25);
    return REG_GET_BIT(PLL_OWNER, 1u << 25) && find_window(2426) && find_window(2402) &&
           find_window(2480);
}

static void restore_window(void)
{
    bool held = expected && report_word() == expected && analog(0x62, 1, -1) == selected &&
                analog(0x62, 11, -1) == 0x64 && field() == 0;
    printf("CAP samples=%u misses=%u held=%d\n", samples, misses, held);
    REG_CLR_BIT(RTC_CNTL_ANA_CONF_REG, DOMAINS);
    esp_rom_delay_us(100);
    REG_SET_BIT(RTC_CNTL_ANA_CONF_REG, DOMAINS);
    esp_rom_delay_us(300);
    bool reset = report_word() == 0x296666 && analog(0x63, 0, -1) == 0x37 &&
                 analog(0x62, 0, -1) == 0x70 && analog(0x62, 1, -1) == 0 &&
                 analog(0x62, 2, -1) == 0x18 && analog(0x62, 11, -1) == 0x24;
    REG_WRITE(PLL_OWNER, owner);
    REG_WRITE(PLL_ROUTE, route);
    REG_WRITE(RTC_CNTL_ANA_CONF_REG, power);
    printf("RESTORE defaults=%d control=%d route=%d power=%d\n", reset, REG_READ(PLL_OWNER) == owner,
           REG_READ(PLL_ROUTE) == route, REG_READ(RTC_CNTL_ANA_CONF_REG) == power);
    phy_module_disable();
    wifi_bt_common_module_disable();
}
