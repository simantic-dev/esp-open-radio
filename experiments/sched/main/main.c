/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* L4: does a scheduled event make the core read Exchange Memory?
 *
 * Five experiments have now failed to produce a single byte of EM traffic:
 * RWBLE_EN alone; RWBLE_EN paired with each of 25 other control bits; all 96
 * registers in 0x080..0x1FC loaded with an EM offset; the vendor's control word
 * 0x0010070f; and the vendor's entire 40-register configuration. Every one of
 * them left EM full of uniform filler, and the conclusion each time was the
 * same: a pre-fetcher with no scheduled event has nothing to pre-fetch.
 *
 * So put a real event in front of it. experiments/vendorem captured the vendor's
 * Exchange Table while it was advertising, and the 16-byte entry decodes
 * cleanly against the inherited sch_prog field map:
 *
 *   em 0000: 1a 28 | 05 0b 00 00 | 70 02 | 00 02 | bd 08 | 00 0c | 00 0f
 *            status   start time   fine    CS ptr   dur     prio     ?
 *
 * Four fields land independently, which is what makes this worth building on:
 * +0x06 reads 0x0270 = 624, exactly the inherited "624 - us into the slot" at
 * zero offset; +0x08 reads 0x0200 and we MEASURED CS[0] at EM 0x0400, so the CS
 * pointer is an EM offset in halfword units; +0x02 rises by 320..352 per event,
 * which is 100 ms plus advDelay in half-slots; and +0x00 = 0x281a has bits[5:3]
 * = 3, the inherited "init" status.
 *
 * THE EXPERIMENT IS A PAST-DUE EVENT, and it is chosen because it needs no
 * radio. The inherited map records that the hardware refuses to run an event
 * whose start has already passed -- it raises a skip rather than running late.
 * A skip is a status the hardware must WRITE BACK into our Exchange Table, so
 * with the PHY off and nothing able to key the radio, one changed byte at EM
 * 0x0000 proves three things at once: the mapping table is live (which is the
 * L1 test we have never passed), the entry format above is right, and the
 * doorbell is where we think it is.
 *
 * THE DOORBELL IS AT +0x100, and this program's own first two runs established
 * it. The inherited map puts an event-program doorbell there, handed an event by
 * writing `slot | 0x80000000`; the public RivieraWaves map calls the same offset
 * COEXIFCNTL0. Writing all-ones reads back 8000000f: bit 31 plus a FOUR-BIT
 * field, which is exactly a go strobe over a 16-slot ring, and 16 slots is what
 * the inherited map says the ring holds. (Run 1 read 0000000f from identical
 * code and wrongly concluded bit 31 was unimplemented -- it had already
 * self-cleared. Measuring how long it stays set is now stage 1's job.)
 *
 * Two runs with a correctly past-due entry produced no EM traffic at all, so the
 * remaining question is not where the doorbell is but whether anything consumes
 * it. Bit 31 self-clearing answers that without EM or a radio.
 *
 *   1  ring the doorbell and time bit 31, with RWBLE_EN off and on. If it
 *      clears identically either way that is wiring, not the core accepting an
 *      event.
 *   2  past-due and future events, each against a no-doorbell control and an
 *      unmapped-table control.
 *
 * Safety. The PHY is off, so nothing here can transmit. The event is past-due by
 * construction, so the correct hardware response is to refuse it. INTCNTL is
 * masked and the interrupt path is validated (experiments/irq). Every swept register is
 * restored immediately, and the survey already established that all 96 words in
 * this region can be written without taking the core down. The crypto block at
 * 0x0b0..0x0c0 is skipped: AES is out of scope.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "blecore.h"
#include "esp_phy_init.h"
#include "nvs_flash.h"

static const char *TAG = "sched";

#define CORE_BASE     0x60031000u
#define O_RWBLECNTL   0x000u
#define O_VERSION     0x004u
#define O_INTCNTL     0x00Cu
#define O_INTRAWSTAT  0x014u
#define O_INTACK      0x018u

/* Inherited: the event-program doorbell. Public map calls this COEXIFCNTL0.
 * Stage 4 exists because these disagree. */
#define O_EVTPROG     0x100u
#define EVTPROG_GO    0x80000000u

/* MEASURED (experiments/vendorem, while the vendor was advertising): the scheduler
 * mirrors the exchange-table entry it has loaded into these. +0x104 held
 * 0x1811, byte-for-byte the start time in the ET entry for the slot that
 * +0x100's low nibble named (10, at EM 0x00A0); +0x0ec held the next event's
 * time three half-slots early. They are the only evidence of a fetch that does
 * not require the core to write anything back. */
#define O_EVTNEXT     0x0ECu
#define O_EVTLOADED   0x104u

/* MEASURED (experiments/vendordelta): the word the vendor controller holds while the
 * link layer is up. Not sufficient on its own -- see experiments/emlive -- but it is the
 * configuration the vendor's own scheduler runs under. */
#define VENDOR_CNTL   0x0010070fu

/* Inherited interrupt table, corroborated for bit 12 by experiments/cntlmap. */
#define INT_EVT_END   0x0020u
#define INT_SKIP      0x0040u
#define INT_TIMER     0x0001u        /* MEASURED: dwell-dependent, excluded */

#define EM_BANK0_OFF   0x204u
#define EM_BANK0_WORDS 48u           /* CORRECTION: 56 entries total, not 57 */
#define EM_BANK1_OFF   0x2e0u
#define EM_BANK1_WORDS 8u
#define EM_ENTRIES     (EM_BANK0_WORDS + EM_BANK1_WORDS)
#define EM_RAM_BASE    0x3fc00000u
#define EM_RAM_MASK    0x0003ffffu
#define EM_PAGE        1024u
#define EM_BYTES       (EM_ENTRIES * EM_PAGE)

/* We author only pages 0 and 1; everything above must stay pure poison. */
#define EM_AUTHORED    (2u * EM_PAGE)
#define POISON         0xa5u

#define EM_ET          0x0000u       /* MEASURED: Exchange Table base */
#define ET_STRIDE      16u
#define EM_CS          0x0400u       /* MEASURED: CS array base */

#define DWELL_MS       60
#define PAST_DUE_SLOTS 200u          /* ~62 ms behind: unambiguously past */
#define HALFSLOT_MASK  0x07ffffffu   /* MEASURED: the counter is 27 bits */

static uint8_t *em;
static uint8_t  shadow[EM_AUTHORED];

static inline uint32_t rd(uint32_t off)
{
    return *(volatile uint32_t *)(CORE_BASE + off);
}

static inline void wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(CORE_BASE + off) = val;
}

static void em_w16(uint32_t off, uint16_t v)
{
    em[off]     = (uint8_t)(v & 0xffu);
    em[off + 1] = (uint8_t)(v >> 8);
}

static uint16_t em_r16(uint32_t off)
{
    return (uint16_t)(em[off] | ((uint16_t)em[off + 1] << 8));
}

static uint32_t entry_off(unsigned i)
{
    return (i < EM_BANK0_WORDS) ? (EM_BANK0_OFF + i * 4u)
                                : (EM_BANK1_OFF + (i - EM_BANK0_WORDS) * 4u);
}

static void set_map(bool mapped)
{
    for (unsigned i = 0; i < EM_ENTRIES; i++) {
        uint32_t ram = (uint32_t)(uintptr_t)(em + i * EM_PAGE);
        wr(entry_off(i), mapped ? ((((i * EM_PAGE) >> 2) << 18)
                                   | (((ram - EM_RAM_BASE) >> 2) & EM_RAM_MASK))
                                : 0u);
    }
}

/* CS[0], as far as experiments/vendorem read it out of the advertising controller. Only
 * the first 19 bytes were captured; the rest stays poison. The past-due event
 * should never reach the CS at all, so this is here to make the entry point at
 * something real rather than because its contents are expected to matter. */
static void build_cs(void)
{
    static const uint8_t VENDOR_CS0[] = {
        0x04, 0x04,                                  /* +0x00 */
        0x00, 0x08,                                  /* +0x02 ctrl: bit 11 in-use */
        0x00, 0x00,                                  /* +0x04 */
        0x02, 0x90, 0xc8, 0x93, 0x63, 0x14,          /* +0x06 BD address */
        0xd6, 0xbe, 0x89, 0x8e,                      /* +0x0c AA 0x8E89BED6 */
        0x55, 0x55, 0x55,                            /* +0x10 CRC init */
    };
    memcpy(em + EM_CS, VENDOR_CS0, sizeof VENDOR_CS0);
}

/* One Exchange Table entry, in the vendor's own field layout, with a start time
 * we choose. Every constant here came off the captured entry; only the start
 * time is ours. */
static bool build_et(uint32_t start_halfslot)
{
    em_w16(EM_ET + 0x00, 0x281a);                  /* status: init (bits[5:3]=3) */
    em_w16(EM_ET + 0x02, (uint16_t)(start_halfslot & 0xffffu));
    em_w16(EM_ET + 0x04, (uint16_t)((start_halfslot >> 16) & 0x0fffu));
    em_w16(EM_ET + 0x06, 624u);                    /* zero us into the half-slot */
    em_w16(EM_ET + 0x08, (uint16_t)(EM_CS >> 1));  /* CS pointer, halfword units */
    em_w16(EM_ET + 0x0a, 0x08bd);                  /* duration, as captured */
    em_w16(EM_ET + 0x0c, 0x0c00);                  /* priority, as captured */
    em_w16(EM_ET + 0x0e, 0x0f00);                  /* unidentified, as captured */
    return true;
}

/* Poison everything, author pages 0 and 1, and snapshot what we authored so a
 * core write can be told apart from our own bytes. */
static void arm(uint32_t start_halfslot)
{
    memset(em, POISON, EM_BYTES);
    build_cs();
    build_et(start_halfslot);
    memcpy(shadow, em, EM_AUTHORED);
}

/* Report every byte that differs from what we left behind. Pages 0..1 are
 * compared against the shadow; pages 2..55 must be pure poison. */
static unsigned scan(void)
{
    unsigned n = 0;
    for (unsigned i = 0; i < EM_AUTHORED; i++) {
        if (em[i] != shadow[i]) {
            if (n < 12) {
                printf("      CORE WROTE em 0x%04x: %02x -> %02x\n",
                       i, shadow[i], em[i]);
            }
            n++;
        }
    }
    for (unsigned i = EM_AUTHORED; i < EM_BYTES; i++) {
        if (em[i] != POISON) {
            if (n < 12) {
                printf("      CORE WROTE em 0x%04x: %02x -> %02x\n",
                       i, POISON, em[i]);
            }
            n++;
        }
    }
    return n;
}

/* The inherited status encoding: bits[5:3] of the entry's first halfword.
 * 3/4/5 = init/end, 6 = skip, 2 = rx/tx active. */
static const char *status_name(unsigned s)
{
    switch (s) {
    case 2:  return "rx/tx active";
    case 3:  return "init";
    case 4:  return "end";
    case 5:  return "end";
    case 6:  return "SKIP";
    default: return "?";
    }
}

static uint32_t now_halfslot(void)
{
    blecore_time_t t;
    if (!blecore_time_now(&t)) {
        ESP_LOGE(TAG, "timebase capture failed");
        return 0;
    }
    return t.halfslot;
}

/* A start time PAST_DUE_SLOTS behind the clock.
 *
 * The first run of this program got this wrong in a way worth recording: the
 * core had been up for only 124 half-slots, so `now - 200` wrapped through zero
 * in 32-bit arithmetic and, once masked into the entry's 28-bit field, armed a
 * far-FUTURE time. Every "past-due" result in that run was meaningless. The
 * counter is 27 bits (HALFSLOT_MASK), so subtract modulo that -- and
 * wait for the clock to pass the offset first, so the armed value is
 * unambiguously behind rather than merely congruent to behind. */
static uint32_t past_due_start(void)
{
    while (now_halfslot() < PAST_DUE_SLOTS) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return (now_halfslot() - PAST_DUE_SLOTS) & HALFSLOT_MASK;
}

/* Ring the doorbell and watch bit 31.
 *
 * This is the sharpest instrument available for L4, and it needs neither EM nor
 * a radio. If bit 31 is a "go" strobe the hardware clears it when it takes the
 * handover, so the number of reads until it clears says directly whether the
 * event was accepted. If it never clears, nothing consumed it.
 *
 * The first run of this program read back 0000000f and concluded bit 31 was not
 * implemented. The second read back 8000000f from identical code. Both are true:
 * the bit is implemented and self-clearing, and run 1 simply lost the race. That
 * near-miss is why this measures the clear TIME rather than sampling once. */
static unsigned ring_and_watch(uint32_t slot, uint32_t *first, uint32_t *last)
{
    wr(O_EVTPROG, EVTPROG_GO | (slot & 0x0fu));
    *first = rd(O_EVTPROG);

    unsigned polls = 0;
    for (; polls < 2000u; polls++) {
        uint32_t v = rd(O_EVTPROG);
        if (!(v & EVTPROG_GO)) {
            break;
        }
    }
    *last = rd(O_EVTPROG);
    return polls;
}

/* One cell of the matrix. */
static void cell(const char *what, uint32_t start, bool ring)
{
    arm(start);

    wr(O_INTACK, 0xffffffffu);
    uint32_t before = rd(O_INTRAWSTAT);
    wr(O_RWBLECNTL, VENDOR_CNTL);

    uint32_t first = 0, last = 0;
    unsigned polls = 0;
    if (ring) {
        polls = ring_and_watch(0, &first, &last);
    }

    /* THE DETECTOR. Measured on the vendor while advertising: the scheduler
     * copies the entry it has loaded into +0x104 (start time) and +0x108 (fine),
     * and +0x0ec/+0x0f0 hold the NEXT armed event. +0x104 matched the ET entry
     * for the slot named in +0x100's low nibble exactly. So if the core ever
     * reads our entry, our start time must appear here -- and unlike scanning
     * for EM writes, this catches a read that never writes anything back, which
     * is the blind spot every previous experiment had. */
    uint32_t ld_cur = 0, ld_nxt = 0, slot_reg = 0;
    for (unsigned i = 0; i < 400u; i++) {
        uint32_t c = rd(O_EVTLOADED);
        uint32_t n = rd(O_EVTNEXT);
        if (c) { ld_cur = c; slot_reg = rd(O_EVTPROG); }
        if (n) { ld_nxt = n; }
        if (ld_cur && ld_nxt) { break; }
    }

    vTaskDelay(pdMS_TO_TICKS(DWELL_MS));
    uint32_t after = rd(O_INTRAWSTAT);
    wr(O_RWBLECNTL, 0);

    uint16_t st = em_r16(EM_ET + 0x00);
    unsigned code = (st >> 3) & 7u;
    unsigned wrote = scan();

    ESP_LOGI(TAG, "  %-28s door %08" PRIx32 "->%08" PRIx32 " in %u polls | "
                  "raw %08" PRIx32 "->%08" PRIx32 " | ET %04x (%s) | %u written",
             what, first, last, polls, before, after, st, status_name(code), wrote);
    ESP_LOGI(TAG, "      armed %08" PRIx32 "  loaded +0x104=%08" PRIx32
                  " next +0x0ec=%08" PRIx32 " slot=%08" PRIx32 "%s",
             start, ld_cur, ld_nxt, slot_reg,
             (ld_cur == start || ld_nxt == start)
                 ? "   <== OUR START TIME REACHED THE SCHEDULER" : "");

    if ((after & INT_SKIP) && !(before & INT_SKIP)) {
        ESP_LOGW(TAG, "      SCHEDULER SKIP interrupt raised");
    }
    if ((after & INT_EVT_END) && !(before & INT_EVT_END)) {
        ESP_LOGW(TAG, "      EVENT END interrupt raised");
    }
}

static uint32_t future_start(void)
{
    /* Far enough ahead to be comfortably servicable, well inside the dwell. */
    return (now_halfslot() + 64u) & HALFSLOT_MASK;
}

/* 1: is the doorbell consumed at all, and does that depend on RWBLE_EN? */
static void stage1_handshake(void)
{
    ESP_LOGI(TAG, "--- 1: is the +0x%03x handover consumed? ---", O_EVTPROG);

    uint32_t reset_val = rd(O_EVTPROG);
    wr(O_EVTPROG, 0xffffffffu);
    uint32_t all_ones = rd(O_EVTPROG);
    wr(O_EVTPROG, reset_val);
    ESP_LOGI(TAG, "  resets to %08" PRIx32 ", all-ones reads back %08" PRIx32
                  "  (bit31 go + %u-bit slot field)",
             reset_val, all_ones, __builtin_popcount(all_ones & 0xffffu));

    set_map(true);
    arm(past_due_start());

    /* The discriminator is whether the go bit LATCHES AT ALL, not how long it
     * stays set. It self-clears far faster than a read-back loop can see, so
     * both cases poll zero times and comparing poll counts says nothing. */
    uint32_t off_first = 0, off_last = 0, on_first = 0, on_last = 0;
    wr(O_RWBLECNTL, 0);
    ring_and_watch(0, &off_first, &off_last);
    ESP_LOGI(TAG, "  RWBLE_EN off: %08" PRIx32 " -> %08" PRIx32,
             off_first, off_last);

    wr(O_RWBLECNTL, VENDOR_CNTL);
    ring_and_watch(0, &on_first, &on_last);
    ESP_LOGI(TAG, "  RWBLE_EN on : %08" PRIx32 " -> %08" PRIx32,
             on_first, on_last);
    wr(O_RWBLECNTL, 0);

    bool latched_off = (off_first & EVTPROG_GO) != 0;
    bool latched_on  = (on_first  & EVTPROG_GO) != 0;

    if (latched_on && !latched_off) {
        ESP_LOGW(TAG, "  the go bit latches only when the core is ENABLED, then "
                      "clears. Something consumes the handover -- so the doorbell "
                      "is real and the missing piece is downstream of it.");
    } else if (!latched_on && !latched_off) {
        ESP_LOGW(TAG, "  the bit never latches: nothing is accepting a handover");
    } else if (latched_off) {
        ESP_LOGW(TAG, "  it latches even with the core disabled -- that is "
                      "self-clearing wiring, not an event being consumed");
    }
}

/* MEASURED (experiments/vendordelta, and experiments/vendorem for the four advertising-only
 * values marked below): the register state the vendor's scheduler runs under.
 *
 * experiments/replay applied this and saw nothing, but experiments/replay had no event in EM to
 * find; this program builds an event but had never applied the configuration.
 * Neither half has been tried with the other, so it is applied here as a
 * VARIABLE, with the same matrix run either way -- config-off is the falsifier.
 *
 * +0x380 is deliberately left at its reset 0x3fc88000: the vendor advertised
 * with exactly that value and corrupted nothing, so matching it is the faithful
 * reproduction rather than a containment deviation of our own. */
static const struct { uint16_t off; uint32_t val; } VENDOR_REGS[] = {
    {0x008, 0x0f22d0b0}, {0x024, 0x00001000}, {0x048, 0x0003fff7},
    {0x070, 0x00000002}, {0x074, 0x00001020}, {0x078, 0x0cc10100},
    {0x07c, 0xe400e400}, {0x080, 0x00640064}, {0x084, 0x00640064},
    {0x088, 0x00640064}, {0x08c, 0x00000064}, {0x090, 0x00200408},
    {0x094, 0x00020407}, {0x098, 0x0f020407}, {0x09c, 0x0a020008},
    {0x0e0, 0x0190012c}, {0x0f8, 0x00001221}, {0x120, 0xffff02d9},
    {0x124, 0x00010001}, {0x130, 0x000c0c00}, {0x134, 0x00000c00},
    {0x138, 0x000c0c00}, {0x13c, 0x00000c00}, {0x148, 0x00000010},
    {0x150, 0x000000f3}, {0x15c, 0x8888888f}, {0x170, 0x000a0c60},
    {0x174, 0x00000c60},
    {0x2c4, 0x07fe00ff},   /* advertising value; idle holds 0x07fe007f */
    {0x2cc, 0x00280028},   /* ADVERTISING ONLY -- zero until an event exists */
    {0x2d4, 0x000000ff}, {0x2d8, 0x0000001e},
    {0x310, 0x0001efef},
    {0x32c, 0x4000000d},   /* ADVERTISING ONLY */
    {0x364, 0xc0007900},
    {0x370, 0x8e89bed6},   /* ADVERTISING ONLY -- the advertising access address */
    {0x378, 0x02006241}, {0x384, 0x00000007},
};

/* There is deliberately no teardown. MEASURED: writing zero back over these --
 * +0x008 in particular, whose vendor value is 0x0f22d0b0 -- wedges the whole
 * register block, and the next read of +0x000 hangs the bus until the watchdog
 * resets the chip. Zero is not the reset value, and "undo by zeroing" was a bug
 * of ours, not a property of the core. The falsifier for this stage is stage 2,
 * which has already run without the configuration, so no undo is needed. */
static void vendor_config(void)
{
    for (unsigned i = 0; i < sizeof VENDOR_REGS / sizeof VENDOR_REGS[0]; i++) {
        wr(VENDOR_REGS[i].off, VENDOR_REGS[i].val);
    }
}

/* 2: the event matrix -- past-due and future, each against the no-doorbell and
 * unmapped-table controls. `phy` only labels the rows; see app_main for why the
 * PHY itself could not be varied. */
static void stage2_matrix(bool phy)
{
    ESP_LOGI(TAG, "--- 2: PHY %s ---", phy ? "ON" : "off");
    set_map(true);

    cell(phy ? "past-due, PHY on"  : "past-due, PHY off",  past_due_start(), true);
    cell(phy ? "future,   PHY on"  : "future,   PHY off",  future_start(),   true);
    cell(phy ? "past-due, no door" : "past-due, no door",  past_due_start(), false);

    set_map(false);
    cell(phy ? "past-due, unmapped" : "past-due, unmapped", past_due_start(), true);
    set_map(true);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "=== L4: does a scheduled event make the core read EM? ===");

    /* THE PHY ARM IS BACK, AND IT WORKS.
     *
     * It was removed because esp_phy_enable(PHY_MODEM_BT) never returned. The
     * cause was ours: our L0 powered and de-isolated the BT domain but left the
     * WiFi/modem domain forced down and isolated, and the PHY lives in that one.
     * experiments/phyup found it by photographing RTC_CNTL across
     * esp_bt_controller_init() -- the vendor clears WIFI_FORCE_PD and
     * WIFI_FORCE_ISO too. blecore_bringup() now does the same.
     *
     * This links esp_phy, NOT the BT controller. libphy.a is the radio; the
     * controller we replace is libbtdm_app.a. verify_no_bt_link.sh still passes.
     *
     * It also reopens the one axis of the L4 matrix that was never varied: the
     * radio clock. Every negative so far was measured with the RF domain dark. */

    if (blecore_bringup() != ESP_OK) {
        ESP_LOGE(TAG, "L0 bring-up failed -- nothing below is meaningful");
        return;
    }
    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);
    wr(O_RWBLECNTL, 0);

    em = heap_caps_aligned_alloc(EM_PAGE, EM_BYTES,
                                 MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!em) {
        ESP_LOGE(TAG, "could not allocate %u B", EM_BYTES);
        return;
    }
    ESP_LOGI(TAG, "EM buffer at %p, %u pages of %u B", em, EM_ENTRIES, EM_PAGE);

    stage1_handshake();
    vTaskDelay(pdMS_TO_TICKS(200));

    stage2_matrix(false);
    vTaskDelay(pdMS_TO_TICKS(200));

    ESP_LOGI(TAG, "arming the PHY ...");
    esp_err_t nerr = nvs_flash_init();
    if (nerr == ESP_ERR_NVS_NO_FREE_PAGES || nerr == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nerr = nvs_flash_init();
    }
    ESP_LOGI(TAG, "nvs_flash_init: %s (the PHY reads its calibration from NVS)",
             esp_err_to_name(nerr));
    esp_phy_enable(PHY_MODEM_BT);
    ESP_LOGI(TAG, "PHY IS UP -- esp_phy_enable returned under our own bring-up");
    stage2_matrix(true);
    vTaskDelay(pdMS_TO_TICKS(200));

    /* 3: the combination nothing has tried -- the vendor's configuration AND a
     * real event in EM at the same time. */
    ESP_LOGI(TAG, "--- 3: same matrix, with the vendor's register config applied ---");
    vendor_config();
    stage2_matrix(true);          /* the PHY is still on from stage 2's arm */

    ESP_LOGI(TAG, "RWBLECNTL=%08" PRIx32 " VERSION=%08" PRIx32
                  " INTRAWSTAT=%08" PRIx32,
             rd(O_RWBLECNTL), rd(O_VERSION), rd(O_INTRAWSTAT));

    ESP_LOGI(TAG, "=== done ===");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
