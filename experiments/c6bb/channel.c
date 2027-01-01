// SPDX-License-Identifier: MIT
// No PHY library. ESP-IDF v6.1.1 sleep_phy.c names the C6 SET_FREQ controls.
// Cases: bit 0 requests, 1 resets before power, 2 sets FE/Wi-Fi maps, 3 runs the E275 search.
// Bit 4 releases the request immediately instead of holding it through one capture.
#include "capture.h"

#define CHANNEL REG(0x600a00c0)
#define STATUS REG(0x600a00cc)
#define RXBLOCK REG(0x600a4ca8)
// Bit 5 selects the four FE clocks from modem_clock_hal.c plus Wi-Fi clocks.
// Bit 6 forces on just these FE clocks and the three previously verified digital clocks.
#define RX_CLOCKS ((CHANNEL_CASE & 32) ? 0x1e7ffu : 0x00f9ffffu)
#define FORCE_CLOCKS ((CHANNEL_CASE & 64) ? 0x1e4c0u : RX_CLOCKS)
#define TX_POWER (1u << 28)
#define RX_POWER 0xe0000000u
#define SYNTH_SELECT REG(0x600af81c)
#define SYNTH_CMD REG(0x600af804)

// Negative data reads, 256 indicates timeout.
#if CHANNEL_CASE & 512
static unsigned analog(unsigned block, unsigned reg, int data)
{
#else
static unsigned synth(unsigned reg, int data)
{
    const unsigned block = 0x62;
#endif
    SYNTH_SELECT = 0xffffffu & ~(1u << (block == 0x62 ? 5 : 4));
    SYNTH_CMD = block | reg << 8 | (data < 0 ? 0 : (unsigned)data << 16 | 1u << 24);
    for (int i = 0; i < 100000; i++) {
        unsigned word = SYNTH_CMD;
        if (!(word & 1u << 25)) return word >> 16 & 255;
    }
    return 256;
}

// Bit 9 checks the E247 fractional word across a request. Bit 10 reverses order.
#if CHANNEL_CASE & 512
#define synth(r, d) analog(0x62, r, d)
static unsigned fraction(void)
{
    unsigned high = analog(0x63, 4, -1), low = analog(0x63, 5, -1);
    return (high | low) >= 256 ? 65536 : high << 8 | low;
}

static int put_fraction(unsigned word)
{
    return analog(0x63, 4, word >> 8) < 256 && analog(0x63, 5, word & 255) < 256
        && fraction() == word;
}
#endif

static void fingerprint(unsigned base, unsigned count)
{
    unsigned nz = 0, h = 0;
    for (unsigned i = 0; i < count; i++) {
        unsigned word = REG(base + 4*i);
        nz += word != 0;
        h = h * 31 + word;
    }
    field(nz, 2);
    field(h, 8);
}

void probe(void)
{
    for (unsigned i = 0; i < 16000000; ++i) __asm__ volatile ("nop");
    unsigned sp;
    __asm__ volatile ("mv %0, sp" : "=r"(sp));
    unsigned power = POWER, clk = CLK, fo = CLK_FO, clk1 = CLK1, fo1 = CLK1_FO;
    unsigned sys = SYSCLK, cpu = CPU_FREQ, map = MAP, reset = RST, owner = OWNER;
    unsigned c0 = REG(0x600af018), c1 = REG(0x600af01c), c2 = REG(0x600af010), sel = SYNTH_SELECT;
    emit('P'); field(CHANNEL_CASE,CHANNEL_CASE > 255 ? 3 : 2); field(sp,8); field(power,8); field(map,8); field(sys,8); field(reset,8);
    field(REG(0x600b0410),8); field(REG(0x600b0194),8); field(clk1,8); field(fo1,8); field(0xc6fe,4); emit('\n');
    if (map || clk1 || fo1 || (power & MASK) || (owner & 0x10f00) || (sp >= 0x40840000 && sp < 0x40860004)
        || REG(0x600a9020) != 0x02202221 || (reset & 0x80004100)) {
        emit('X'); emit('\n'); for (;;) {}
    }
    // Bit 7 uses the public 160 MHz CPU divider on the 480 MHz PLL.
    CPU_FREQ = (cpu & ~0x1ff00u) | ((CHANNEL_CASE & 128) ? 0 : 1u << 8);
    SYSCLK = (sys & ~(3u << 16)) | 1u << 16;
    CLK = clk | 1u << 31;
    CLK_FO = fo | 1u << 31;
    CLK1 = clk1 | RX_CLOCKS;
    CLK1_FO = fo1 | FORCE_CLOCKS;
    RST = reset | (1u << 31);
    RST = reset;
    wait_cycles();
    unsigned lanes = LANES;
    unsigned bb = BB, agc = AGC, chan = CHANNEL;
    // Bit 8 tests the one clear that blocked the initialized channel request.
    unsigned saved_chan = chan;
    if (CHANNEL_CASE & 256) chan |= 1u << 25;
    int ok = !(bb & 2) && !(agc & 0x20000000) && (chan & 0x40004000) == 0x40000000;
    if (ok && (CHANNEL_CASE & 4)) MAP = map | 0x00f0f000;
    if (ok && (CHANNEL_CASE & 2)) CHANNEL = chan & ~(1u << 30);
    REG(0x600af018) = c0 | 4;
    REG(0x600af01c) = c1 | 4;
    REG(0x600af010) = c2 | 1;
    if (ok && (CHANNEL_CASE & 8)) {
        POWER = power | RX_POWER;
        wait_cycles();
        ok = ok && (POWER & MASK) == RX_POWER && synth(0,-1) == 0x70
            && synth(0,0x10) < 256 && synth(0,-1) == 0x10 && synth(0,0xe0) < 256;
    }
#if CHANNEL_CASE & 512
    unsigned original = ok ? fraction() : 65536;
    ok = original < 65536;
#endif
    for (unsigned s = 0; ok && s < 10; s++) {
        unsigned seen, first, last;
#if CHANNEL_CASE & 512
        if (s == 1 || s == 5) {
            if (!put_fraction(((s == 1) ^ !!(CHANNEL_CASE & 1024)) ? 0xa000 : 0xb000)) {
                ok = 0;
                break;
            }
            SYNTH_SELECT = sel;
        }
#endif
        if (s == 1) CHANNEL = chan;
        if ((s == 2 || s == 6) && (CHANNEL_CASE & 1)) {
            CHANNEL = chan | 0x4000;
            if (CHANNEL_CASE & 16) CHANNEL = chan;
        }
        if (s == 3 || s == 7) CHANNEL = chan;
        if (s == 4) BB = bb | 2;
        if (s == 5) AGC = agc | (1u << 29);
        if (s == 8) AGC = agc;
        if (s == 9) BB = bb;
        first = STATUS;
        seen = first;
        for (unsigned j=0; j<10000; j++) seen |= STATUS;
        wait_cycles();
        last = STATUS;
        emit('G'); field(s,1); field(CHANNEL_CASE,CHANNEL_CASE > 255 ? 3 : 2); field(MAP,8); field(POWER,8);
        field(CHANNEL,8); field(first,8); field(seen,8); field(last,8);
        field(BB,8); field(AGC,8); field(RXBLOCK,8);
        if (CHANNEL_CASE & 8) {
            field(synth(0,-1),3); field(synth(5,-1),3); field(synth(12,-1),3);
        }
#if CHANNEL_CASE & 512
        unsigned word = fraction();
        field(word,5);
        if (word > 65535) ok = 0;
        SYNTH_SELECT = sel;
#endif
        fingerprint(0x600a0000,58); fingerprint(0x600a0400,41); fingerprint(0x600a0800,87);
        emit('\n');
        if (POWER & TX_POWER) { ok = 0; break; }
        shot(s,0,1,0xc2040);
        shot(s,1,1,0xc2040);
    }
#if CHANNEL_CASE & 512
    if (original < 65536 && !put_fraction(original)) ok = 0;
#endif
    CHANNEL = saved_chan;
    AGC = agc;
    BB = bb;
    ok = ok && CHANNEL == saved_chan && BB == bb && AGC == agc;
    LANES = lanes;
    SYNTH_SELECT = sel;
    POWER = power;
    REG(0x600af010) = c2;
    REG(0x600af01c) = c1;
    REG(0x600af018) = c0;
    MAP = map;
    CLK1_FO = fo1;
    CLK1 = clk1;
    CLK_FO = fo;
    CLK = clk;
    SYSCLK = sys;
    CPU_FREQ = cpu;
    ok = ok && SYSCLK == sys && CPU_FREQ == cpu && POWER == power && CLK1 == clk1 && CLK == clk
        && CLK_FO == fo && CLK1_FO == fo1 && RST == reset && OWNER == owner && MAP == map
        && REG(0x600af018) == c0 && REG(0x600af01c) == c1 && REG(0x600af010) == c2 && SYNTH_SELECT == sel;
    emit(ok ? 'Z' : 'X'); emit('\n');
    for (;;) __asm__ volatile ("nop");
}
