/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Clone the vendor's accepted exchange-table entry instead of authoring one.
 *
 * THE ARGUMENT. experiments/hijack borrowed the vendor's CS, its map, its PHY and its
 * registers -- and then HAND-WROTE the sixteen bytes of the exchange-table
 * entry from the inherited register map:
 *
 *     e[0x00] = 0x1a; e[0x01] = 0x28;   status: init
 *     e[0x0a] = 0xbd; e[0x0b] = 0x08;   duration
 *     e[0x0c] = 0x00; e[0x0d] = 0x0c;   priority
 *     e[0x0e] = 0x00; e[0x0f] = 0x0f;   no name at all
 *
 * Only the start time and the CS pointer there are grounded in a measurement.
 * The rest are guesses sitting next to a known-good entry -- exactly the fitted
 * constants CLAUDE.md says never to rest on. The hardware already supplies
 * every one of those fields, in the entry it accepts on each of its own events.
 * So: read that entry, and replay it verbatim.
 *
 * NO RACING. The vendor's firmware writes +0x100 on every event (the schedule
 * is firmware-driven -- experiments/hijack stage 6). Rather than detect that collision,
 * remove it: capture while advertising, then stop advertising, which leaves the
 * config, the mapping table, EM, the CS, the PHY and RWBLE_EN all live and
 * correct while NOTHING is scheduled and nobody else writes +0x100.
 *
 * WHAT SPLITS THE SEARCH SPACE. Replay a captured entry changing only the start
 * time:
 *   ACCEPTED -> our entry format was wrong all along. The capture also prints a
 *               field-by-field diff against hijack's guesses, so the bisection
 *               list comes for free.
 *   FSMERR   -> the entry data is exonerated and the problem is the handover
 *               protocol or its timing. Everything about EM layout stops
 *               mattering.
 *
 * ON LETTING IT ASSERT. FSMERR:00000003 and the BB DIAG dump are printed by the
 * VENDOR's assert handler in rwble.c, not by us. That handler is currently our
 * only decoder for why the FSM refused. Masking INTCNTL to survive the failure
 * also destroys the only explanation of it -- so we do both, arm A masked (we
 * read the outcome), then arm B live (the assert explains it, and halts).
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE. Like experiments/hijack,
 * experiments/vendorem and experiments/evtwatch it is a measurement instrument, not part of the
 * controller. Do not run tools/verify_no_bt_link.sh against it; nothing here
 * may be reused in components/blecore.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "esp_timer.h"

static const char *TAG = "clone";

#define CORE       0x60031000u
#define O_CNTL     0x000u
#define O_INTCNTL  0x00Cu
#define O_INTRAW   0x014u
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
#define O_FINETIME 0x020u
#define O_EVTNEXT  0x0ECu
#define O_EVTPROG  0x100u
#define O_EVTLOAD  0x104u
#define O_2CC      0x2CCu   /* MEASURED (experiments/evtwatch): busy event-state machine */
#define O_2D8      0x2D8u   /* MEASURED (experiments/evtwatch): bit 15 brackets an event */

#define SAMP       0x80000000u
#define HS_MASK    0x07ffffffu
#define BUSY15     0x00008000u   /* +0x2d8 bit 15 */
#define INT_B11    0x00000800u   /* INTCNTL bit 11, cleared for an event's span */

#define EM_B0_OFF  0x204u
#define EM_B0_N    48u
#define EM_B1_OFF  0x2e0u
#define EM_B1_N    8u
#define EM_N       (EM_B0_N + EM_B1_N)
#define EM_RAMBASE 0x3fc00000u
#define EM_RAMMASK 0x0003ffffu

#define ET_STRIDE  16u

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }
static inline void     wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE + o) = v; }

/* ---- VHCI, the same commands experiments/hijack uses ---- */
static void hci_notify(void) {}
static int  hci_rx(uint8_t *d, uint16_t n)
{
    printf("  HCI evt:");
    for (unsigned i = 0; i < n && i < 12; i++) { printf(" %02x", d[i]); }
    printf("\n");
    return 0;
}
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };

static void hci_send(const char *what, const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (s > 100) { ESP_LOGE(TAG, "VHCI unavailable"); return; }
    }
    ESP_LOGI(TAG, "  -> %s", what);
    esp_vhci_host_send_packet((uint8_t *)c, n);
    vTaskDelay(pdMS_TO_TICKS(120));
}

static const uint8_t CMD_RESET[]  = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_PARAMS[] = {
    0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00,
};
static const uint8_t CMD_DATA[]   = {
    0x01, 0x08, 0x20, 0x20, 0x0c, 0x02, 0x01, 0x06,
    0x08, 0x09, 'C','L','O','N','E','1',
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[]  = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
static const uint8_t CMD_ADV_OFF[] = { 0x01, 0x0a, 0x20, 0x01, 0x00 };

/* ---- reach EM through the vendor's own mapping table (content-addressed) ---- */
static uint32_t ent_off(unsigned i)
{
    return (i < EM_B0_N) ? (EM_B0_OFF + i * 4u) : (EM_B1_OFF + (i - EM_B0_N) * 4u);
}

static uint8_t *em_ptr(uint32_t em_off)
{
    for (unsigned i = 0; i < EM_N; i++) {
        uint32_t reg = rd(ent_off(i));
        if (!reg) { continue; }
        uint32_t base = (reg >> 18) << 2;
        if (em_off >= base && em_off < base + 1024u) {
            uint32_t ram = ((reg & EM_RAMMASK) << 2) | EM_RAMBASE;
            return (uint8_t *)(uintptr_t)(ram + (em_off - base));
        }
    }
    return NULL;
}

static uint32_t now_halfslot(void)
{
    wr(O_BASETIME, rd(O_BASETIME) | SAMP);
    for (unsigned s = 0; (rd(O_BASETIME) & SAMP) && s < 100000u; s++) { }
    return rd(O_BASETIME) & HS_MASK;
}

static void print_entry(const char *what, const uint8_t *e)
{
    printf("  %-22s", what);
    for (unsigned k = 0; k < ET_STRIDE; k++) { printf(" %02x", e[k]); }
    printf("\n");
}


/* ---- what does "link layer active" mean, in register terms? ----
 *
 * MEASURED (this binary, run 4): ringing the doorbell on a machine whose
 * advertising is STOPPED raises INTRAW bit 8 and moves +0x2cc, but +0x104 never
 * loads and no event runs. docs/measured-behaviour.md already had this: the
 * doorbell behaves differently with the link layer idle versus active. So
 * stopping advertising to remove the competing writer also removed the state in
 * which the scheduler runs events at all.
 *
 * What we want is a machine that is ACTIVE but not SCHEDULING. Before we can
 * ask for one we have to know which bits carry "active", so: photograph every
 * register in three states and diff them. */
#define NW 256
static uint32_t snapA[NW], snapB[NW], snapC[NW];

static void snapshot(uint32_t *d)
{
    for (unsigned i = 0; i < NW; i++) { d[i] = rd(i * 4u); }
}

static void diff3(void)
{
    ESP_LOGI(TAG, "  off    A:enabled   B:advertising  C:adv stopped");
    for (unsigned i = 0; i < NW; i++) {
        uint32_t off = i * 4u;
        /* The mapping table and the free-running clocks are not state we are
         * asking about, and they move constantly. */
        if (off >= 0x204u && off <= 0x2fcu) { continue; }
        if (off == O_BASETIME || off == O_FINETIME || off == O_EVTLOAD ||
            off == O_EVTNEXT  || off == 0x0f0u     || off == 0x10cu) { continue; }
        if (snapA[i] == snapB[i] && snapB[i] == snapC[i]) { continue; }
        printf("  +0x%03lx  %08lx   %08lx      %08lx  %s\n",
               (unsigned long)off, (unsigned long)snapA[i],
               (unsigned long)snapB[i], (unsigned long)snapC[i],
               (snapA[i] == snapC[i] && snapB[i] != snapC[i])
                   ? "<== ADVERTISING ONLY" : "");
    }
}

/* ------------------------------------------------------------------ *
 * E0: capture the entry the hardware ACCEPTS, on its own events.
 *
 * When the low nibble of +0x100 changes to N, slot N is the entry the
 * scheduler has just taken. Dump it immediately. Three consecutive events tell
 * us which fields are per-event inputs (the time) and which are structure
 * (everything that never moves).
 * ------------------------------------------------------------------ */
#define NCAP 3
static uint8_t  cap[NCAP][ET_STRIDE];
static unsigned cap_slot[NCAP];
static uint32_t cap_load[NCAP];
static unsigned ncap;

static void capture(void)
{
    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }

    unsigned prev = rd(O_EVTPROG) & 0x0fu;
    /* Advertising interval is ~100 ms; give three events plenty of room. */
    for (unsigned s = 0; s < 2000000u && ncap < NCAP; s++) {
        unsigned cur = rd(O_EVTPROG) & 0x0fu;
        if (cur != prev) {
            memcpy(cap[ncap], et + cur * ET_STRIDE, ET_STRIDE);
            cap_slot[ncap] = cur;
            cap_load[ncap] = rd(O_EVTLOAD);
            ncap++;
            prev = cur;
        }
    }

    ESP_LOGI(TAG, "  captured %u accepted entries", ncap);
    for (unsigned i = 0; i < ncap; i++) {
        char lbl[40];
        snprintf(lbl, sizeof lbl, "slot %2u (+0x104=%08" PRIx32 ")",
                 cap_slot[i], cap_load[i]);
        print_entry(lbl, cap[i]);
    }

    /* Which bytes are per-event inputs, and which are structure? */
    if (ncap >= 2) {
        printf("  varies across events: ");
        bool any = false;
        for (unsigned k = 0; k < ET_STRIDE; k++) {
            bool v = false;
            for (unsigned i = 1; i < ncap; i++) { if (cap[i][k] != cap[0][k]) { v = true; } }
            if (v) { printf("%02x ", k); any = true; }
        }
        printf("%s\n", any ? "" : "(nothing)");
    }

    /* The free bisection list: where hijack's authored entry disagrees with an
     * entry the hardware has actually accepted. Byte 02..05 is the start time
     * and 08..09 the CS pointer, both of which legitimately differ. */
    static const uint8_t GUESS[ET_STRIDE] = {
        0x1a, 0x28, 0,0,0,0, 0x70, 0x02, 0x00, 0x02, 0xbd, 0x08, 0x00, 0x0c, 0x00, 0x0f,
    };
    if (ncap) {
        print_entry("hijack authored", GUESS);
        printf("  hijack was WRONG at bytes:");
        for (unsigned k = 0; k < ET_STRIDE; k++) {
            if (k >= 0x02 && k <= 0x05) { continue; }   /* start time, expected */
            if (cap[0][k] != GUESS[k]) {
                printf(" %02x(%02x!=%02x)", k, GUESS[k], cap[0][k]);
            }
        }
        printf("\n");
    }
}

/* ------------------------------------------------------------------ *
 * E1: replay a captured entry verbatim, changing only the start time.
 *
 * The handover copies the shape experiments/evtwatch measured on the vendor's own
 * events, in that order:
 *     INTCNTL bit 11 CLEARED
 *     +0x100  <- slot          (NOTE: the vendor writes the bare nibble. It
 *                               does NOT set bit 31, which every previous
 *                               experiment of ours did.)
 *     +0x2d8  bit 15 SET
 * ------------------------------------------------------------------ */
static void arm(unsigned slot, const uint8_t *src, uint32_t lead_hs, bool masked,
                bool go, uint8_t status0)
{
    uint8_t *et = em_ptr(0x0000);
    uint8_t *e  = et + slot * ET_STRIDE;

    uint32_t start = (now_halfslot() + lead_hs) & HS_MASK;

    memcpy(e, src, ET_STRIDE);
    e[0x00] = status0;
    e[0x02] = (uint8_t)(start & 0xff);
    e[0x03] = (uint8_t)((start >> 8) & 0xff);
    e[0x04] = (uint8_t)((start >> 16) & 0xff);
    e[0x05] = (uint8_t)((e[0x05] & 0xf0) | ((start >> 24) & 0x0f));

    __sync_synchronize();

    uint32_t saved = rd(O_INTCNTL);
    if (masked) {
        /* Mask every line EXCEPT bit 11: the vendor's ISR must not run, but the
         * scheduler's own enable is the state we are trying to reproduce.
         * Zeroing INTCNTL wholesale, as earlier arms did, threw it away. */
        wr(O_INTACK, 0xffffffffu);   /* never restore INTCNTL with 0x0100 latched */
        wr(O_INTCNTL, INT_B11);
    }

    uint32_t d8_0 = rd(O_2D8), cc_0 = rd(O_2CC);
    uint32_t ld_0 = rd(O_EVTLOAD), nx_0 = rd(O_EVTNEXT), rw_0 = rd(O_INTRAW);

    /* MEASURED (this binary, run 1): +0x2d8 bit 15 is READ-ONLY STATUS. We wrote
     * rd|0x8000 and it read back 0x1e. The hardware sets it for an event's span;
     * software cannot. So it is dropped from the sequence.
     *
     * AND THE DOORBELL IS BIT 31, NOT THE BARE NIBBLE. experiments/evtwatch showed the
     * vendor's +0x100 going 0000000f -> 00000000 and I read that as "the vendor
     * writes the bare slot". That inference was unsound: evtwatch diffs STATE
     * between sweeps, and bit 31 is already measured to self-clear faster than a
     * read-back loop can see it, so a diff can never show it. Absence of
     * evidence, from an instrument structurally blind to the thing. */
    /* MEASURED (run 5): the ONLY register-state difference between advertising
     * and stopped is INTCNTL bit 11 and the +0x100 slot pointer -- +0x108,
     * +0x110, +0x32c and +0x370 all persist across the stop. And bit 11 is SET
     * in the steady advertising state; experiments/evtwatch saw the vendor CLEAR it at
     * slot advance and restore it at event end, i.e. clear is the state DURING
     * an event, not the state one starts from. Earlier arms here cleared it and
     * so rang with the live link layer's one distinguishing bit switched off. */
    /* NOTHING between here and the doorbell may touch the UART.
     *
     * MEASURED (run 6): arm() used to log the entry BEFORE ringing, and a
     * print_entry plus an ESP_LOGI at 115200 baud costs about 6 ms. With the
     * vendor's ~0.9 ms lead that put the start time 17 half-slots in the PAST
     * before the doorbell was rung -- "start half-slot 16188 (now 16205)". Every
     * short-lead arm before this one was arming an event in the past. Recompute
     * the time here, ring, and log afterwards. */
    start = (now_halfslot() + lead_hs) & HS_MASK;
    e[0x02] = (uint8_t)(start & 0xff);
    e[0x03] = (uint8_t)((start >> 8) & 0xff);
    e[0x04] = (uint8_t)((start >> 16) & 0xff);
    e[0x05] = (uint8_t)((e[0x05] & 0xf0) | ((start >> 24) & 0x0f));
    __sync_synchronize();

    wr(O_INTCNTL, rd(O_INTCNTL) | INT_B11);
    wr(O_EVTPROG, go ? (slot | 0x80000000u) : slot);
    uint32_t rang_at = rd(O_BASETIME) & HS_MASK;

    /* watch for any reaction for ~40 ms; the lead is longer than that */
    uint32_t seen_ld = ld_0, seen_nx = nx_0, seen_rw = rw_0, seen_cc = cc_0;
    for (unsigned s = 0; s < 200000u; s++) {
        uint32_t v;
        if ((v = rd(O_EVTLOAD)) != seen_ld) { seen_ld = v; }
        if ((v = rd(O_EVTNEXT)) != seen_nx) { seen_nx = v; }
        if ((v = rd(O_INTRAW))  != seen_rw) { seen_rw = v; }
        if ((v = rd(O_2CC))     != seen_cc) { seen_cc = v; }
    }

    print_entry("replayed", e);
    ESP_LOGI(TAG, "    slot %u, start half-slot %" PRIu32 " (rang at ~%" PRIu32
                  ", lead %" PRIu32 ")  status0=%02x  doorbell=%s",
             slot, start, rang_at, lead_hs, status0, go ? "slot|bit31" : "bare slot");
    ESP_LOGI(TAG, "    +0x2d8 %08" PRIx32 " -> %08" PRIx32
                  "   +0x100 %08" PRIx32, d8_0, rd(O_2D8), rd(O_EVTPROG));
    ESP_LOGI(TAG, "    +0x104 %08" PRIx32 " -> %08" PRIx32
                  "   +0x0ec %08" PRIx32 " -> %08" PRIx32,
             ld_0, seen_ld, nx_0, seen_nx);
    ESP_LOGI(TAG, "    +0x2cc %08" PRIx32 " -> %08" PRIx32
                  "   INTRAW %08" PRIx32 " -> %08" PRIx32,
             cc_0, seen_cc, rw_0, seen_rw);
    ESP_LOGI(TAG, "    %s", (seen_ld != ld_0) ? "*** +0x104 MOVED -- the entry was LOADED"
                                              : "+0x104 did not move");

    if (masked) {
        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, saved);
        vTaskDelay(pdMS_TO_TICKS(300));   /* drain UART before anything else */
    }
}

/* Check the machine is in the state we think it is BEFORE performing a
 * transition on it. experiments/hijack stage 7 tested a machine that stages 4-6 had
 * already wedged (+0x2d8 stuck at 0x801e through 200 000 polls) and its
 * negative meant nothing. Never again without looking. */
static bool quiet_check(const char *when)
{
    unsigned p0 = rd(O_EVTPROG) & 0x0fu;
    bool moved = false;
    for (unsigned s = 0; s < 400000u; s++) {
        if ((rd(O_EVTPROG) & 0x0fu) != p0 || (rd(O_2D8) & BUSY15)) { moved = true; break; }
    }
    ESP_LOGI(TAG, "  [%s] +0x100 nibble %u, +0x2d8 %08" PRIx32 ", +0x2cc %08" PRIx32
                  ", INTRAW %08" PRIx32 " -- %s",
             when, p0, rd(O_2D8), rd(O_2CC), rd(O_INTRAW),
             moved ? "ACTIVE" : "quiet");
    return !moved;
}

/* Put the machine back in the state the previous arm found it in.
 *
 * MEASURED (run 2): the first doorbell ring moved +0x2cc from 0x00340034 to
 * 0x00140014 AND IT STAYED THERE, so the second and third arms ran against a
 * machine the first arm had already altered and could not be compared with it.
 * A control that is not in the same state as the thing it controls for is not a
 * control. Cycling advertising rebuilds the state the vendor leaves behind. */
static void reset_machine(void)
{
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON,  sizeof CMD_ADV_ON);
    vTaskDelay(pdMS_TO_TICKS(400));
    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
    vTaskDelay(pdMS_TO_TICKS(300));
    wr(O_INTACK, 0xffffffffu);
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== clone an accepted entry instead of authoring one ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    ESP_LOGI(TAG, "--- 1: let the vendor build a working machine ---");
    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    snapshot(snapA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"CLONE1\"");
    vTaskDelay(pdMS_TO_TICKS(300));
    snapshot(snapB);
    vTaskDelay(pdMS_TO_TICKS(1000));

    ESP_LOGI(TAG, "--- 2 (E0): capture entries the hardware ACCEPTS ---");
    capture();

    /* ---- IS +0x0ec A TIME COMPARE WE ARE SUPPOSED TO WRITE? ----
     *
     * MEASURED so far: ringing +0x100 with bit 31 fails in BOTH link-layer
     * states, with a byte-exact clone of an entry the hardware accepted --
     * acknowledged but inert when idle, FSMERR:00000003 and an assert when
     * active. The status byte is exonerated: 0x0a and 0x1a both FSMERR.
     *
     * So question the doorbell itself. +0x0ec is already measured (experiments/vendorem)
     * to hold THE NEXT ARMED EVENT'S START TIME, leading it by about three
     * half-slots, and +0x104 to hold the LOADED event's. That is the shape of a
     * time-compare register plus its mirror -- and we have only ever WATCHED
     * +0x0ec, never written it. If the scheduler fires on a compare against
     * BASETIMECNT, then bit 31 is not a doorbell at all and every FSMERR is the
     * hardware objecting to an illegal write.
     *
     * Cheap and decisive first step: is it even writable? */
    ESP_LOGI(TAG, "--- 3a: is +0x0ec writable? ---");
    {
        uint32_t save = rd(O_EVTNEXT);
        wr(O_EVTNEXT, 0x00001234u);
        uint32_t got = rd(O_EVTNEXT);
        wr(O_EVTNEXT, save);
        ESP_LOGI(TAG, "    +0x0ec was %08" PRIx32 ", wrote 00001234, read %08" PRIx32
                      " -- %s", save, got,
                 (got == 0x00001234u) ? "WRITABLE" : "read-only / ignored");
    }

    /* ---- THE ACTIVE-LINK-LAYER RING ----
     *
     * MEASURED (this binary, runs 4-7, and the sniffer): with advertising
     * STOPPED, the doorbell is acknowledged -- INTRAW bits 0 and 8, +0x2cc bit 5
     * toggles -- but +0x104 never loads and NOTHING GOES ON AIR. The sniffer
     * shows the vendor's own CLONE1 advertisements, then the silence gap, then
     * silence through the end of the scan.
     *
     * docs/measured-behaviour.md has said all along that the doorbell behaves
     * differently with the link layer idle versus active. Stopping advertising
     * removed the competing writer AND the only state in which the scheduler
     * runs events. So ring with it ACTIVE.
     *
     * COEXIST WITHOUT COLLIDING. The vendor writes one slot per event, ~104 ms
     * apart. Wait for a slot advance -- so we are at the START of that 104 ms --
     * then take the slot half a ring away, which the vendor will not reach for
     * about 800 ms, and give it a start time ~2 ms out, long before the vendor's
     * next event. One writer per slot, and the two events do not overlap in
     * time.
     *
     * INTERRUPTS MUST STAY LIVE. Masking would stop the vendor's firmware
     * programming further events, which would destroy the very "active" state
     * this test exists to preserve. The cost is that its ISR may assert -- and
     * if it does, that assert is our only decoder for why. */
    ESP_LOGI(TAG, "--- 3: arm the TIME COMPARE while the link layer is ACTIVE ---");
    {
        uint8_t *et = em_ptr(0x0000);
        unsigned prev = rd(O_EVTPROG) & 0x0fu, cur = prev;

        /* Sit on the slot pointer and go the instant it advances. */
        for (unsigned k = 0; k < 4000000u; k++) {
            cur = rd(O_EVTPROG) & 0x0fu;
            if (cur != prev) { break; }
        }

        unsigned slot = (cur + 8u) & 0x0fu;
        uint8_t *e = et + slot * ET_STRIDE;
        memcpy(e, cap[0], ET_STRIDE);
        /* MID-GAP, so a transmission cannot hide inside a vendor burst.
         * MEASURED: at +2 ms the trace showed no extra burst, but the vendor
         * advertises every ~104 ms on three channels and the sniffer hops, so
         * an event 2 ms after one is exactly where a packet is easiest to miss.
         * 166 half-slots is ~52 ms -- halfway between two vendor events, where
         * an extra burst is unmistakable and its absence means something. */
        uint32_t start = (now_halfslot() + 166u) & HS_MASK;
        e[0x02] = (uint8_t)(start & 0xff);
        e[0x03] = (uint8_t)((start >> 8) & 0xff);
        e[0x04] = (uint8_t)((start >> 16) & 0xff);
        e[0x05] = (uint8_t)((e[0x05] & 0xf0) | ((start >> 24) & 0x0f));
        __sync_synchronize();

        uint32_t ld0 = rd(O_EVTLOAD), cc0 = rd(O_2CC), d80 = rd(O_2D8);
        uint32_t nx0 = rd(O_EVTNEXT);

        /* NO BIT 31. Name the slot with a bare nibble -- measured harmless, it
         * simply holds -- and then arm the time compare. MEASURED (stage 3a):
         * +0x0ec is writable, 00001234 written and read back. +0x0ec is already
         * measured to lead the next event by about three half-slots, which is
         * why the entry is placed 6 half-slots out and +0x0ec 3 short of it. */
        wr(O_EVTPROG, slot);
        wr(O_EVTNEXT, (start - 3u) & HS_MASK);
        uint32_t rang = rd(O_BASETIME) & HS_MASK;

        /* Nothing above may touch the UART; a log line costs ~6 ms and would put
         * the 2 ms start time in the past before the doorbell rang. */
        vTaskDelay(pdMS_TO_TICKS(50));
        print_entry("active ring", e);
        ESP_LOGI(TAG, "    vendor advanced to slot %u; we took slot %u", cur, slot);
        ESP_LOGI(TAG, "    start %" PRIu32 " (rang at ~%" PRIu32 ")", start, rang);
        ESP_LOGI(TAG, "    +0x104 %08" PRIx32 " -> %08" PRIx32 "   +0x2cc %08" PRIx32
                      " -> %08" PRIx32 "   +0x2d8 %08" PRIx32 " -> %08" PRIx32,
                 ld0, rd(O_EVTLOAD), cc0, rd(O_2CC), d80, rd(O_2D8));
        ESP_LOGI(TAG, "    +0x0ec %08" PRIx32 " -> armed %08" PRIx32 " -> now %08" PRIx32,
                 nx0, (start - 3u) & HS_MASK, rd(O_EVTNEXT));
        ESP_LOGI(TAG, "    INTRAW %08" PRIx32, rd(O_INTRAW));

        ESP_LOGI(TAG, "    advertising continues for 4 s -- sniffer looks for an "
                      "extra burst off the ~104 ms cadence");
        vTaskDelay(pdMS_TO_TICKS(4000));
        ESP_LOGI(TAG, "    survived; +0x100 now %08" PRIx32, rd(O_EVTPROG));
    }

    ESP_LOGI(TAG, "=== done; sniffer cadence decides whether our event went out ===");
}
