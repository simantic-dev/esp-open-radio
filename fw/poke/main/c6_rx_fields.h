/* SPDX-License-Identifier: MIT */
/* C6 RAM-only intervention. Public PHY startup, no RF test or vendor RX task.
 * Only clear bits in stable, reset-sensitive FE words. Never log their contents. */
#define RF_POWER RD(0x600b0154)
#define TX_BIT (1u << 28)

static int rx_changes(void)
{
    volatile uint32_t *bank = (volatile uint32_t *)0x40840000;
    const unsigned n = 512;
    if (!c6_capture(bank, n, 0x80000000u | n)) return -1;
    int changes = 0;
    for (unsigned i = 2; i < n; i++) changes += ((bank[i] ^ bank[i - 2]) & 0xfffffu) != 0;
    return changes;
}

static int rx_word(unsigned offset)
{
    if (offset & 3) return 0;
    return offset == 0x410 || offset == 0x414 || offset == 0x420 || offset == 0x44c || offset == 0x450 ||
           (offset >= 0x468 && offset <= 0x4a0) || (offset >= 0x814 && offset <= 0x828) ||
           offset == 0x834 || (offset >= 0x8c8 && offset <= 0x8d4) ||
           (offset >= 0x8e0 && offset <= 0x904) || offset == 0x958;
}

static void rx_fields(unsigned offset, unsigned reverse)
{
    static unsigned attempted, accepted, minimum = 510;
    if (!offset) {
        printf("L total %u %u %u\n", attempted, accepted, minimum);
        return;
    }
    /* Positive controls on the same time scale. Only the named bit may change. */
    unsigned control = offset == 0x981c ? 2 : offset == 0x9814 ? 1u << 14 : 0;
    if ((!control && !rx_word(offset)) || reverse > 1 || (RF_POWER & TX_BIT)) { puts("L guard"); return; }
    unsigned addr = 0x600a0000 + offset;
    uint32_t original = RD(addr), stopped = 0;
    esp_rom_delay_us(50);
    if (RD(addr) != original) { puts("L unstable"); return; }
    if (rx_changes() < 100) { puts("L baseline"); return; }
    for (unsigned i = 0; i < 32; i++) {
        uint32_t bit = 1u << (reverse ? 31 - i : i);
        if ((control && bit != control) || !(original & bit)) continue;
        if (RD(addr) != original || (RF_POWER & TX_BIT)) { puts("L guard"); return; }
        portDISABLE_INTERRUPTS();
        RD(addr) = original & ~bit;
        esp_rom_delay_us(100);
        int held = RD(addr) == (original & ~bit);
        int changed = (RF_POWER & TX_BIT) ? -1 : rx_changes();
        held &= RD(addr) == (original & ~bit);
        RD(addr) = original;
        portENABLE_INTERRUPTS();
        esp_rom_delay_us(250);
        if (RD(addr) != original || (RF_POWER & TX_BIT)) { puts("L restore"); return; }
        if (changed < 0) { puts("L capture"); return; }
        if (!control) attempted++;
        if (held) {
            if (!changed) stopped |= bit;
            if (!control) {
                accepted++;
                if ((unsigned)changed < minimum) minimum = changed;
            }
        }
        if (rx_changes() < 100) {
            esp_rom_delay_us(3000);
            if (rx_changes() < 100) { printf("L lost %u\n", reverse ? 31 - i : i); return; }
        }
    }
    printf("L ok %08" PRIx32 "\n", stopped);
}

/* Measure completion of a fresh request, separately from sample variation. */
#define SET_CHAN RD(0x600a00c0)
#define CHAN_DONE (RD(0x600a00cc) & (1u << 8))
#define CHAN_RESET_N (1u << 30)
#define CHAN_REQUEST (1u << 14)

static int channel_ack(uint32_t base, int pulse)
{
    SET_CHAN = base & ~CHAN_RESET_N;
    esp_rom_delay_us(5);
    SET_CHAN = base;
    if (CHAN_DONE || SET_CHAN != base || (RF_POWER & TX_BIT)) return -1;
    if (pulse) {
        SET_CHAN = base | CHAN_REQUEST;
        SET_CHAN = base;
    }
    esp_rom_delay_us(200);
    return SET_CHAN == base && !(RF_POWER & TX_BIT) ? !!CHAN_DONE : -1;
}

static void channel_fields(unsigned reverse)
{
    uint32_t original = SET_CHAN, blocked = 0;
    if ((original & (CHAN_REQUEST | CHAN_RESET_N)) != CHAN_RESET_N ||
        (RF_POWER & TX_BIT) || reverse > 1) { puts("L guard"); return; }
    int sham = channel_ack(original, 0);
    if (channel_ack(original, 1) != 1 || sham != 0) { puts("L baseline"); return; }
    unsigned tested = 0;
    for (unsigned i = 0; i < 32; i++) {
        uint32_t bit = 1u << (reverse ? 31 - i : i);
        if (bit == CHAN_RESET_N || !(original & bit)) continue;
        if (SET_CHAN != original || (RF_POWER & TX_BIT)) { puts("L guard"); return; }
        portDISABLE_INTERRUPTS();
        int ack = channel_ack(original & ~bit, 1);
        SET_CHAN = original;
        portENABLE_INTERRUPTS();
        if (SET_CHAN != original || (RF_POWER & TX_BIT) ||
            channel_ack(original, 1) != 1 || rx_changes() < 100) { puts("L restore"); return; }
        if (ack < 0) { puts("L unstable"); return; }
        tested++;
        if (!ack) blocked |= bit;
    }
    printf("L ack %u %08" PRIx32 "\n", tested, blocked);
}
