/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E14 rung A: re-run the trigger candidates we have already tried, with the
 * sequencer oracle watching.
 *
 * WHAT CHANGED. E13 rung B established that +0x2cc reports an event sequencer,
 * that it is read-only (rung A), and that entry into the 0x01xx state group is
 * the signature of an event ACTUALLY STARTING. Resolution 0.16 us, local, no
 * radio involved.
 *
 * Every trigger experiment this project has run asked the sniffer "did anything
 * go on air?" -- seconds per trial, and a negative that cannot separate
 *
 *     (a) no event ever started, from
 *     (b) an event started and the radio did not transmit.
 *
 * The oracle splits exactly that. So before spending another boot on a NEW
 * candidate, re-read the ones we already have.
 *
 * CANDIDATES, one per boot (set CANDIDATE below and rebuild):
 *   1  +0x100 <- slot | 0x80000000    the bit-31 doorbell
 *   2  +0x100 <- slot                 the bare nibble
 *   3  +0x0ec <- start - 3            the time compare
 *
 * THE CONTROL THAT MAKES A NEGATIVE MEAN ANYTHING. A "the sequencer did not
 * move" is worth nothing unless the oracle is shown to WORK on the same boot,
 * on the same machine. So stage 2 watches a real vendor event go past and
 * refuses to continue unless it saw one. Rule 3: an instrument that cannot see
 * the thing returns the same answer whether or not the thing happened.
 *
 * THEN the machine is quieted (advertising stopped) so that we are the only
 * writer, an entry the hardware has itself accepted is placed in a free slot,
 * and the candidate is fired. NOTHING may touch the UART between computing the
 * start time and the write.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE. Like experiments/hijack,
 * experiments/clone and experiments/e13 it is a measurement instrument, not part of the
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

#ifndef CANDIDATE
#define CANDIDATE 3
#endif
/* 0 = fire on a quiet (advertising stopped) machine.
 * 1 = fire with the link layer ACTIVE, and count burst episodes. */
#define ACTIVE 1
/* 1 = skip the firing stages; instead take the WRITABILITY MASK of every
 * candidate register in one boot. Cheap, reversible, and decisive about what
 * these registers ARE. */
#define MASKSWEEP 0
/* 1 = E16. Move the START TIME of an entry the hardware has ALREADY accepted,
 * and write no register at all. */
#define WALK 1
/* 1 = also write the slot index to +0x100 after programming the entry. */
#define ALSO_INDEX 1

static const char *TAG = "e14";

#define CORE       0x60031000u
#define O_INTCNTL  0x00Cu
#define O_INTRAW   0x014u
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
#define O_EVTNEXT  0x0ECu
#define O_EVTPROG  0x100u
#define O_EVTLOAD  0x104u
#define O_2CC      0x2CCu
#define O_2D8      0x2D8u

#define SAMP       0x80000000u
#define HS_MASK    0x07ffffffu
#define BUSY15     0x00008000u
#define INT_B11    0x00000800u   /* INTCNTL bit 11: the scheduler's own enable */

#define EM_B0_OFF  0x204u
#define EM_B0_N    48u
#define EM_B1_OFF  0x2e0u
#define EM_B1_N    8u
#define EM_N       (EM_B0_N + EM_B1_N)
#define EM_RAMBASE 0x3fc00000u
#define EM_RAMMASK 0x0003ffffu
#define ET_STRIDE  16u

/* MEASURED (experiments/e13): idle states are 0x00xx; every state inside an event burst
 * has a non-zero high byte (0x01xx setup, 0x05xx setup, 0x09xx channel).
 *
 * Classify on the HIGH half. The two halves are separately latched and disagree
 * for ~0.2 us across a transition, so a skewed read like 0x05000040 has a burst
 * state in one half and an idle state in the other; classifying on the low half
 * called that one "idle". */
#define BURST(v)   ((((v) >> 24) & 0xffu) != 0u)
#define SETUP(v)   ((((v) >> 24) & 0xffu) == 0x01u)

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }
static inline void     wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE + o) = v; }

/* ---- VHCI ---- */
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
    0x08, 0x09, 'E','1','4','R','U','N',
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[]  = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
__attribute__((unused))
static const uint8_t CMD_ADV_OFF[] = { 0x01, 0x0a, 0x20, 0x01, 0x00 };

/* ---- EM through the vendor's own content-addressed mapping table ---- */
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
    printf("  %-18s", what);
    for (unsigned k = 0; k < ET_STRIDE; k++) { printf(" %02x", e[k]); }
    printf("\n");
}

/* ------------------------------------------------------------------ *
 * The oracle. Sample +0x2cc alone and report every state it passed through.
 * ------------------------------------------------------------------ */
#define NROW 128
struct row { uint32_t idx, cc; };
static struct row row[NROW];
static unsigned  nrow;
static double    us_per;

static void calibrate(void)
{
    int64_t t0 = esp_timer_get_time();
    volatile uint32_t sink = 0;
    for (uint32_t s = 0; s < 1000000u; s++) { sink ^= rd(O_2CC); }
    int64_t t1 = esp_timer_get_time();
    (void)sink;
    us_per = (double)(t1 - t0) / 1000000.0;
    /* Calibrated on a tighter loop body than the one it times, so absolute
     * figures are a systematic under-estimate (~14% against the known
     * advertising interval). Relative structure is unaffected. */
    ESP_LOGI(TAG, "  sample period %.4f us", us_per);
}

/* Watch +0x2cc for `budget` samples. Returns true if the sequencer entered a
 * burst state at any point. Records the trajectory. */
static bool watch(uint32_t budget)
{
    uint32_t cc = rd(O_2CC);
    bool burst = BURST(cc);
    nrow = 0;
    row[nrow++] = (struct row){ 0, cc };
    for (uint32_t s = 1; s < budget && nrow < NROW; s++) {
        uint32_t c = rd(O_2CC);
        if (c != cc) {
            row[nrow++] = (struct row){ s, c };
            cc = c;
            if (BURST(c)) { burst = true; }
        }
    }
    return burst;
}

/* How many separate EVENTS are in the recorded trajectory?
 *
 * MEASURED (run 3 of this binary): counting every idle -> burst transition
 * gives FOUR per advertising event, because the inter-channel gap states
 * (0x0043, 0x0049, 0x0040) have a zero high byte and so read as idle. The
 * instrument's guard caught this and voided the boot rather than reporting
 * four events -- which is the guard doing its job, but the definition was
 * wrong.
 *
 * The two idle spans are two orders of magnitude apart: 532 us between
 * channels, ~90 ms between events. Segment on that gap and the definition
 * stops depending on which state groups we have named. */
#define EVENT_GAP_US 5000.0
static unsigned episodes(void)
{
    /* Measure the gap since the last BURST sample, not since the previous row:
     * MEASURED (run 4) there is an idle -> idle step 736 us before the burst
     * (the idle counter stepping back by 3), so the row immediately before the
     * first burst row is only 736 us away and a previous-row test scored a real
     * event as none. */
    unsigned n = 0;
    bool have_last = false;
    uint32_t last = 0;
    for (unsigned i = 0; i < nrow; i++) {
        if (!BURST(row[i].cc)) { continue; }
        if (!have_last || (row[i].idx - last) * us_per > EVENT_GAP_US) { n++; }
        last = row[i].idx;
        have_last = true;
    }
    return n;
}

static void dump(const char *what)
{
    ESP_LOGI(TAG, "  %s: %u states", what, nrow);
    printf("       t_us      d_us  +0x2cc     group\n");
    for (unsigned i = 0; i < nrow; i++) {
        uint32_t gap = i ? (row[i].idx - row[i-1].idx) : 0;
        printf("  %9.1f %9.1f  %08" PRIx32 "   %s\n",
               row[i].idx * us_per, gap * us_per, row[i].cc,
               SETUP(row[i].cc) ? "SETUP 0x01xx" : (BURST(row[i].cc) ? "burst" : "idle"));
    }
    if (nrow >= NROW) { ESP_LOGW(TAG, "  ring FULL -- trajectory truncated"); }
}

/* Check the machine is in the state we think it is BEFORE a transition on it. */
static bool quiet_check(const char *when)
{
    unsigned p0 = rd(O_EVTPROG) & 0x0fu;
    bool moved = false;
    for (unsigned s = 0; s < 400000u; s++) {
        if ((rd(O_EVTPROG) & 0x0fu) != p0 || BURST(rd(O_2CC))) { moved = true; break; }
    }
    ESP_LOGI(TAG, "  [%s] +0x100 nibble %u, +0x2cc %08" PRIx32 ", +0x2d8 %08" PRIx32
                  ", INTRAW %08" PRIx32 " -- %s",
             when, p0, rd(O_2CC), rd(O_2D8), rd(O_INTRAW),
             moved ? "ACTIVE" : "quiet");
    return !moved;
}

/* The entry the hardware itself accepts, captured off a real event. */
static uint8_t accepted[ET_STRIDE];
static bool    have_accepted;

static void capture_accepted(void)
{
    uint8_t *et = em_ptr(0x0000);
    if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }
    unsigned prev = rd(O_EVTPROG) & 0x0fu;
    for (unsigned s = 0; s < 4000000u; s++) {
        unsigned cur = rd(O_EVTPROG) & 0x0fu;
        if (cur != prev) {
            memcpy(accepted, et + cur * ET_STRIDE, ET_STRIDE);
            have_accepted = true;
            print_entry("accepted entry", accepted);
            return;
        }
    }
    ESP_LOGW(TAG, "  no slot advance seen; nothing captured");
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E14 rung A: candidate %d against the sequencer oracle ===", CANDIDATE);
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    ESP_LOGI(TAG, "--- 1: let the vendor build a working machine ---");
    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"E14RUN\"");
    vTaskDelay(pdMS_TO_TICKS(500));
    calibrate();
    capture_accepted();

    /* --- 2: THE CONTROL. Show the oracle sees a real event, on this boot. --- */
    ESP_LOGI(TAG, "--- 2: control -- can the oracle see a REAL event right now? ---");
    {
        /* ~150 ms at 0.16 us/sample comfortably spans one 100 ms interval. */
        bool saw = watch(1200000u);
        dump("reference itinerary");
        if (!saw) {
            ESP_LOGE(TAG, "  ORACLE SAW NO EVENT while advertising. The instrument is not");
            ESP_LOGE(TAG, "  working on this boot, so a negative below would mean nothing.");
            ESP_LOGE(TAG, "  THIS BOOT IS VOID.");
            return;
        }
        ESP_LOGI(TAG, "  oracle CONFIRMED: it enters 0x01xx on a real event");
    }

#if WALK
    /* --- E16: DOES THE CORE READ THE ENTRY, OR WERE WE TOLD IT DOES? --------
     *
     * There is no start register (mask sweep, 2026-08-27: +0x100's writable
     * mask is four bits, bit 31 is not implemented). If the core has no
     * doorbell then it walks the exchange table itself, and the only thing that
     * decides when an event runs is the TIMESTAMP IN THE ENTRY.
     *
     * That is directly testable, and the test writes NO REGISTER:
     *
     *   wait for a vendor event to END -- at that moment the vendor has already
     *   programmed its next entry, and will not touch that slot again for 16
     *   events (~1.5 s);
     *   read that entry's start time T_v;
     *   overwrite ONLY the four timestamp bytes with a time EARLIER than T_v;
     *   press nothing;
     *   watch when the next burst actually happens.
     *
     * The two hypotheses give different answers, in the same units:
     *   burst at our time    -> the core read the entry. The walk is real, the
     *                           entry is the interface, and there was never a
     *                           button to press.
     *   burst at T_v         -> the entry was already latched, or the core does
     *                           not take its timing from the table at all.
     *
     * This is a SUBSTITUTION, not an addition, so the episode count stays 1
     * either way and cannot be the discriminator. The discriminator is WHEN.
     *
     * Nothing is invented: the time we write is the hardware's own units on the
     * hardware's own clock, and every other byte of the entry is left exactly
     * as the vendor wrote it. */
    ESP_LOGI(TAG, "--- E16: move an accepted entry's start time, press nothing ---");
    {
        uint8_t *et = em_ptr(0x0000);
        if (!et) { ESP_LOGE(TAG, "EM 0x0000 does not resolve"); return; }

        /* Wait for an event to run and finish. */
        uint32_t cc = rd(O_2CC);
        bool seen = false;
        for (uint32_t k = 0; k < 30000000u; k++) {
            cc = rd(O_2CC);
            if (BURST(cc)) { seen = true; }
            else if (seen) { break; }
        }
        if (!seen) { ESP_LOGE(TAG, "  no event seen; VOID"); return; }

        unsigned nib  = rd(O_EVTPROG) & 0x0fu;
        unsigned idx  = (rd(O_2CC) & 0xffffu) >> 2;      /* the index witness */

        /* WHAT THE TABLE ACTUALLY LOOKS LIKE (measured, runs 1-2 of this stage):
         *
         *   slot  0..11  status 1a, times ascending ~330-350 half-slots apart
         *   slot 12      status 1a, due in 1 half-slot   <- the current event
         *   slot 13..15  status 18, time 0               <- never used yet
         *
         * So the exchange table is a RING OF HISTORY, one entry per event in
         * ascending slot order, and the vendor programs the next event only a
         * few half-slots before it is due -- not 120, which is why run 2's
         * window found nothing and voided itself. There is no long programming
         * window to slot into; the lead is ~3 half-slots, the same lead
         * +0x0ec was already measured to carry.
         *
         * And the status byte moves: entries read 0x0a when freshly programmed
         * (experiments/clone captured that at the instant of a slot advance) and 0x1a
         * once the event has run. Bit 4 looks like DONE, set by the hardware.
         * That gives a SECOND, independent witness here: if the core reads our
         * entry at all it should set that bit, whether or not anything reaches
         * the antenna.
         *
         * So: write a fresh entry into the NEXT slot in ring order, status
         * 0x0a, a time ~10 ms out -- well past the one-half-slot prefetch
         * (+0x0f0 = 0x270) and well before the vendor's next event -- and press
         * nothing. */
        /* SCAN SILENTLY. The table print is sixteen lines, ~83 ms at 115200 --
         * long enough that the event due "in 1 half-slot" had already run
         * before the window opened, which is why runs 3-5 had no vendor burst
         * to compare ours against. Buffer it and print after. */
        uint32_t now = now_halfslot();
        unsigned cur = 0xffu;
        uint32_t curdue = 0;
        static uint8_t  tbl_st[16];
        static uint32_t tbl_t[16];
        for (unsigned k = 0; k < 16u; k++) {
            const uint8_t *p = et + k * ET_STRIDE;
            uint32_t t = (uint32_t)p[2] | ((uint32_t)p[3] << 8) |
                         ((uint32_t)p[4] << 16) | (((uint32_t)p[5] & 0x0fu) << 24);
            uint32_t d = (t - now) & HS_MASK;
            tbl_st[k] = p[0]; tbl_t[k] = t;
            if (d < 0x04000000u && (cur == 0xffu || d < curdue)) { cur = k; curdue = d; }
        }
        if (cur == 0xffu) {
            ESP_LOGW(TAG, "  no future entry in the table at all. VOID.");
            return;
        }
        unsigned slot = (cur + 1u) & 0x0fu;
        uint8_t *e = et + slot * ET_STRIDE;
        uint8_t before[ET_STRIDE];
        memcpy(before, e, ET_STRIDE);

        /* Every byte but the status and the time comes from an entry the
         * hardware has itself run -- the most recently completed one. */
        const uint8_t *src = et + cur * ET_STRIDE;


        /* BLOCK THE VENDOR FIRMWARE AT THE CPU, not just at INTCNTL.
         *
         * MEASURED (runs 3-4): masking INTCNTL is not enough. The vendor's
         * sch_prog.c asserts with param 0000000d -- our slot -- as soon as its
         * own scheduler task runs and finds a slot it did not program, and that
         * kills the run before any result prints. Masking the core's interrupt
         * lines does not stop a task on the CPU.
         *
         * So take the CPU's interrupt mask for the window. The hardware
         * sequencer is unaffected by this; only the vendor's software is. The
         * cost is that the vendor cannot program its own next event for 33 ms,
         * which is stated rather than hidden: in this window the only entry
         * anyone has programmed for the future is OURS. */
        uint32_t saved_int = rd(O_INTCNTL);
        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, INT_B11);
        unsigned int lvl = portSET_INTERRUPT_MASK_FROM_ISR();

        now = now_halfslot();
        uint32_t ours = (now + 32u) & HS_MASK;      /* 10 ms */
        memcpy(e, src, ET_STRIDE);
        e[0x00] = 0x0a;                             /* freshly programmed */
        e[0x02] = (uint8_t)(ours & 0xff);
        e[0x03] = (uint8_t)((ours >> 8) & 0xff);
        e[0x04] = (uint8_t)((ours >> 16) & 0xff);
        e[0x05] = (uint8_t)((e[0x05] & 0xf0) | ((ours >> 24) & 0x0f));
        __sync_synchronize();
#if ALSO_INDEX
        /* E17. E16 wrote a correct entry into the next ring slot and pressed
         * nothing, and the core never read it -- the status byte stayed 0x0a.
         * The vendor does two things per event, and we have now done each of
         * them separately and neither worked: it programs the entry, AND it
         * writes the slot index to +0x100 (mask 0x0000000f, the only four bits
         * that exist there). Do both, in that order, with the ring slot and the
         * short lead the table itself showed. */
        wr(O_EVTPROG, slot);
#endif

        watch(200000u);                  /* ~33 ms: our time is 10 ms out */

        uint8_t after[ET_STRIDE];
        memcpy(after, e, ET_STRIDE);
        uint32_t ld = rd(O_EVTLOAD);
        uint32_t cc_now = rd(O_2CC);

        /* PUT THE SLOT BACK BEFORE LETTING THE VENDOR RUN AGAIN.
         *
         * MEASURED (run 3): leaving our entry in slot 13 and restoring
         * interrupts made the vendor's own sch_prog.c assert with param
         * 0000000d -- slot 13, ours. Its bookkeeping does not expect a slot it
         * did not program to be occupied. That is the vendor firmware noticing,
         * not the hardware, and it kills the run before the result prints.
         * Restore the slot, then release interrupts, then print. */
        memcpy(e, before, ET_STRIDE);
        __sync_synchronize();
        portCLEAR_INTERRUPT_MASK_FROM_ISR(lvl);
        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, saved_int);

        ESP_LOGI(TAG, "  exchange table as found, now = %" PRIu32 " half-slots:", now);
        for (unsigned k = 0; k < 16u; k++) {
            uint32_t d = (tbl_t[k] - now) & HS_MASK;
            printf("    slot %2u  status %02x  t %8" PRIu32 "  %" PRId32 " half-slots%s\n",
                   k, tbl_st[k], tbl_t[k],
                   (d < 0x04000000u) ? (int32_t)d : (int32_t)(d - 0x08000000),
                   (k == cur) ? "   <- current" : (k == slot ? "   <- OURS" : ""));
        }
        ESP_LOGI(TAG, "  current event slot %u (due in %" PRIu32 "); we took slot %u",
                 cur, curdue, slot);
        ESP_LOGI(TAG, "  slot %u (nibble %u, index witness %u)", slot, nib, idx);
        print_entry("slot before", before);
        print_entry("slot now",    e);   /* after our restore */
        print_entry("slot after",  after);
        ESP_LOGI(TAG, "  our start %" PRIu32 " = now + 32 half-slots (10 ms)", ours);
        if (after[0] != 0x0a) {
            ESP_LOGW(TAG, "  *** STATUS CHANGED %02x -> %02x. THE CORE READ OUR ENTRY.",
                     0x0a, after[0]);
        } else {
            ESP_LOGI(TAG, "  status still 0a -- the core did not touch our entry");
        }

        /* When did the burst actually happen? One half-slot is 312.5 us. */
        double hs_per_sample = us_per / 312.5;
        unsigned nep = episodes();
        ESP_LOGI(TAG, "  %u event(s) in the window; the vendor's was due in %" PRIu32
                      " half-slots, ours in 32", nep, curdue);
        for (unsigned i = 0; i < nrow; i++) {
            if (!BURST(row[i].cc)) { continue; }
            ESP_LOGI(TAG, "    burst at ~%.0f half-slots after the write",
                     row[i].idx * hs_per_sample);
            while (i < nrow && BURST(row[i].cc)) { i++; }
        }
        if (nep == 0) {
            ESP_LOGE(TAG, "  NO EVENT AT ALL, not even the vendor's, which was due");
            ESP_LOGE(TAG, "  inside this window. No proof the sequencer could have run.");
            ESP_LOGE(TAG, "  THIS BOOT IS VOID.");
        } else if (nep >= 2) {
            ESP_LOGW(TAG, "  *** TWO EVENTS. One is the vendor's. The other is OURS.");
        } else {
            ESP_LOGI(TAG, "  one event, the vendor's, at its own time. The sequencer was");
            ESP_LOGI(TAG, "  demonstrably running and did not run our entry.");
        }
        ESP_LOGI(TAG, "  +0x104 now %08" PRIx32 " (ours would be %08" PRIx32 ")", ld, ours);
        ESP_LOGI(TAG, "  +0x2cc at end of window %08" PRIx32, cc_now);
        dump("window");
    }
    quiet_check("after E16");
    ESP_LOGI(TAG, "=== E16 done ===");
    return;
#elif MASKSWEEP
    /* --- 3'': WHAT ARE THESE REGISTERS? ------------------------------------
     *
     * docs/rw-ble-public-map.md publishes the RW-BLE map from a third-party
     * datasheet. It has NO activity-scheduler register anywhere in 0x000-0x10C.
     * What it does have at 0x100 is COEXIFCNTL0, a coexistence control -- and
     * the "event-program doorbell" at 0x100 comes only from the INHERITED map,
     * which is Tier 3, a search hint, never fact. The two disagree outright and
     * the doc says so.
     *
     * The two readings predict DIFFERENT WRITABLE MASKS, and one boot separates
     * them:
     *     doorbell      bits [3:0] slot index + bit 31 start  -> 0x8000000f
     *     COEXIFCNTL0   21:20, 17:16, 7:6, 5:4, 1, 0          -> 0x003300f3
     *
     * Same probe for the rest of the block while we are here. Advertising is
     * stopped, each register is restored immediately, and the machine is
     * re-checked after every one. */
    ESP_LOGI(TAG, "--- 3'': writability masks (advertising stopped) ---");
    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
    vTaskDelay(pdMS_TO_TICKS(300));
    wr(O_INTACK, 0xffffffffu);
    if (!quiet_check("before the mask sweep")) {
        ESP_LOGW(TAG, "  machine still ACTIVE; a probe would race a writer. VOID.");
        return;
    }
    {
        static const struct { uint32_t off; const char *name; } CAND[] = {
            { 0x100u, "0x100 (doorbell? COEXIFCNTL0?)" },
            { 0x104u, "0x104" },
            { 0x108u, "0x108" },
            { 0x10cu, "0x10c" },
            { 0x110u, "0x110" },
            { 0x0f0u, "0x0f0" },
            { 0x0ecu, "0x0ec" },
            { 0x32cu, "0x32c" },
            { 0x370u, "0x370" },
        };
        /* Writing 0xffffffff to 0x100 raises the vendor ISR, which asserts and
         * kills the run before a single mask is printed. Mask it, keeping bit
         * 11 (the scheduler's own enable), exactly as the firing stages do. */
        uint32_t saved_int = rd(O_INTCNTL);
        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, INT_B11);
        for (unsigned i = 0; i < sizeof CAND / sizeof CAND[0]; i++) {
            uint32_t off = CAND[i].off;
            uint32_t save = rd(off);
            wr(off, 0xffffffffu);
            uint32_t ones = rd(off);
            wr(off, 0x00000000u);
            uint32_t zeros = rd(off);
            wr(off, save);
            uint32_t back = rd(off);
            ESP_LOGI(TAG, "  %-32s %08" PRIx32 " ones %08" PRIx32 " zeros %08" PRIx32
                          " MASK %08" PRIx32 " %s",
                     CAND[i].name, save, ones, zeros, ones ^ zeros,
                     (back == save) ? "" : "<-- DID NOT RESTORE");
        }
        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, saved_int);
        ESP_LOGI(TAG, "  doorbell would be 8000000f; COEXIFCNTL0 would be 003300f3");
    }
    quiet_check("after the mask sweep");
    ESP_LOGI(TAG, "=== E14 mask sweep done ===");
    return;
#elif ACTIVE
    /* --- 3': FIRE WITH THE LINK LAYER ACTIVE -------------------------------
     *
     * WHY. Firing on a stopped machine and finding the sequencer still in idle
     * does NOT separate "the candidate does not start an event" from "this
     * machine runs no events at all" -- a stopped machine has nothing scheduled,
     * so idle is what it does regardless. Rule 3: the instrument returns the
     * same answer under both hypotheses. Every quiet-machine negative in run 2
     * of this binary carries that caveat.
     *
     * With advertising ACTIVE the sequencer is demonstrably running, and the
     * measurement becomes a COUNT. In a 90 ms window the vendor produces
     * exactly one event (measured interval 88-95 ms). So:
     *     control window, no write   -> expect 1 episode
     *     fire window, candidate     -> 1 means nothing happened, 2 means OURS
     *
     * The vendor ISR is masked (bit 11 kept) for the fire window only. That
     * stops the vendor PROGRAMMING further events, but the already-scheduled
     * one still runs in hardware -- which is exactly the in-window proof that
     * the sequencer is alive. If the control window shows 0 episodes the boot
     * is void and says so. */
    ESP_LOGI(TAG, "--- 3': control window, advertising active, NO write ---");
    {
        watch(560000u);                       /* ~90 ms */
        unsigned n = episodes();
        dump("control window");
        ESP_LOGI(TAG, "  control: %u episode(s) in the window", n);
        if (n == 0) {
            ESP_LOGE(TAG, "  NO EVENT in the control window -- the count has no");
            ESP_LOGE(TAG, "  baseline. THIS BOOT IS VOID.");
            return;
        }
        if (n > 1) {
            ESP_LOGW(TAG, "  control window already holds %u episodes; the 1-vs-2", n);
            ESP_LOGW(TAG, "  test does not discriminate on this boot. VOID.");
            return;
        }
    }

    if (!have_accepted) { ESP_LOGE(TAG, "no accepted entry to replay; stopping"); return; }

    ESP_LOGI(TAG, "--- 4': fire candidate %d, link layer ACTIVE ---", CANDIDATE);
    {
        uint8_t *et = em_ptr(0x0000);
        unsigned prev = rd(O_EVTPROG) & 0x0fu, cur = prev;
        /* Go the instant the vendor advances a slot, so we sit at the START of
         * its ~90 ms gap and take a slot half a ring away that it will not
         * reach for many events. One writer per slot. */
        for (unsigned k = 0; k < 4000000u; k++) {
            cur = rd(O_EVTPROG) & 0x0fu;
            if (cur != prev) { break; }
        }
        unsigned slot = (cur + 8u) & 0x0fu;
        uint8_t *e = et + slot * ET_STRIDE;
        memcpy(e, accepted, ET_STRIDE);

        uint32_t ld0 = rd(O_EVTLOAD), nx0 = rd(O_EVTNEXT), cc0 = rd(O_2CC);

        /* Nothing may touch the UART from here to the write. */
        uint32_t saved_int = rd(O_INTCNTL);
        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, INT_B11);

        uint32_t start = (now_halfslot() + 166u) & HS_MASK;   /* ~52 ms, mid-gap */
        e[0x02] = (uint8_t)(start & 0xff);
        e[0x03] = (uint8_t)((start >> 8) & 0xff);
        e[0x04] = (uint8_t)((start >> 16) & 0xff);
        e[0x05] = (uint8_t)((e[0x05] & 0xf0) | ((start >> 24) & 0x0f));
        __sync_synchronize();

#if CANDIDATE == 1
        wr(O_EVTPROG, slot | 0x80000000u);
#elif CANDIDATE == 2
        wr(O_EVTPROG, slot);
#elif CANDIDATE == 3
        wr(O_EVTNEXT, (start - 3u) & HS_MASK);
#endif
        uint32_t rang = rd(O_BASETIME) & HS_MASK;

        watch(560000u);                       /* same ~90 ms window */
        unsigned n = episodes();

        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, saved_int);

        print_entry("replayed", e);
        ESP_LOGI(TAG, "    vendor at slot %u; we took slot %u", cur, slot);
        ESP_LOGI(TAG, "    start half-slot %" PRIu32 " (wrote at ~%" PRIu32 ")", start, rang);
        dump("fire window");
        ESP_LOGI(TAG, "    +0x104 %08" PRIx32 " -> %08" PRIx32, ld0, rd(O_EVTLOAD));
        ESP_LOGI(TAG, "    +0x0ec %08" PRIx32 " -> %08" PRIx32, nx0, rd(O_EVTNEXT));
        ESP_LOGI(TAG, "    +0x2cc %08" PRIx32 " -> %08" PRIx32, cc0, rd(O_2CC));
        ESP_LOGI(TAG, "    episodes: control 1, fire %u", n);
        if (n >= 2) {
            ESP_LOGW(TAG, "  *** AN EXTRA EVENT RAN. Candidate %d STARTED SOMETHING.",
                     CANDIDATE);
        } else {
            ESP_LOGI(TAG, "  one episode, same as the control. Candidate %d did not",
                     CANDIDATE);
            ESP_LOGI(TAG, "  start an event on a machine that was demonstrably running one.");
        }
    }
#else
    /* --- 3: quiet the machine so we are the only writer --- */
    ESP_LOGI(TAG, "--- 3: stop advertising ---");
    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
    vTaskDelay(pdMS_TO_TICKS(300));
    wr(O_INTACK, 0xffffffffu);
    if (!quiet_check("before firing, stopped")) {
        ESP_LOGW(TAG, "  still ACTIVE with advertising stopped -- we would race a writer");
        ESP_LOGW(TAG, "  we cannot see. NOT FIRED; this boot is void.");
        return;
    }
    if (!have_accepted) { ESP_LOGE(TAG, "no accepted entry to replay; stopping"); return; }

    /* --- 4: place an accepted entry in a free slot and fire the candidate --- */
    ESP_LOGI(TAG, "--- 4: fire candidate %d ---", CANDIDATE);
    {
        uint8_t *et = em_ptr(0x0000);
        unsigned slot = ((rd(O_EVTPROG) & 0x0fu) + 8u) & 0x0fu;
        uint8_t *e = et + slot * ET_STRIDE;
        memcpy(e, accepted, ET_STRIDE);

        uint32_t ld0 = rd(O_EVTLOAD), nx0 = rd(O_EVTNEXT), rw0 = rd(O_INTRAW);
        uint32_t cc0 = rd(O_2CC);

        /* NOTHING below may touch the UART: a log line costs ~6 ms and would put
         * the start time in the past before the write landed (MEASURED,
         * experiments/clone run 6). Compute, write, then log. */
        /* MASK THE VENDOR ISR, KEEPING BIT 11.
         *
         * MEASURED (run 1 of this binary): candidate 1 fired with interrupts
         * live raises FSMERR:00000003 and the vendor's rwble.c assert, on a
         * STOPPED machine -- which earlier work, having masked, recorded as
         * inert. The assert kills the run before the oracle can report.
         *
         * Masking used to be expensive because the vendor's assert was our ONLY
         * decoder for a refusal. It is not any more: the sequencer is. So mask
         * everything EXCEPT bit 11, which experiments/clone measured to be the
         * scheduler's own enable and part of the state we are reproducing. */
        uint32_t saved_int = rd(O_INTCNTL);
        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, INT_B11);

        uint32_t start = (now_halfslot() + 16u) & HS_MASK;   /* ~5 ms out */
        e[0x02] = (uint8_t)(start & 0xff);
        e[0x03] = (uint8_t)((start >> 8) & 0xff);
        e[0x04] = (uint8_t)((start >> 16) & 0xff);
        e[0x05] = (uint8_t)((e[0x05] & 0xf0) | ((start >> 24) & 0x0f));
        __sync_synchronize();

#if CANDIDATE == 1
        wr(O_EVTPROG, slot | 0x80000000u);
#elif CANDIDATE == 2
        wr(O_EVTPROG, slot);
#elif CANDIDATE == 3
        wr(O_EVTNEXT, (start - 3u) & HS_MASK);
#else
#error "CANDIDATE must be 1, 2 or 3"
#endif
        uint32_t rang = rd(O_BASETIME) & HS_MASK;

        /* Watch straight through the armed time. ~80 ms of samples. */
        bool saw = watch(500000u);

        wr(O_INTACK, 0xffffffffu);
        wr(O_INTCNTL, saved_int);

        print_entry("replayed", e);
        ESP_LOGI(TAG, "    slot %u, start half-slot %" PRIu32 " (wrote at ~%" PRIu32 ")",
                 slot, start, rang);
        dump("after the candidate fired");
        ESP_LOGI(TAG, "    +0x104 %08" PRIx32 " -> %08" PRIx32, ld0, rd(O_EVTLOAD));
        ESP_LOGI(TAG, "    +0x0ec %08" PRIx32 " -> %08" PRIx32, nx0, rd(O_EVTNEXT));
        ESP_LOGI(TAG, "    INTRAW %08" PRIx32 " -> %08" PRIx32, rw0, rd(O_INTRAW));
        ESP_LOGI(TAG, "    +0x2cc %08" PRIx32 " -> %08" PRIx32, cc0, rd(O_2CC));

        if (saw) {
            ESP_LOGW(TAG, "  *** THE SEQUENCER ENTERED A BURST STATE. Candidate %d",
                     CANDIDATE);
            ESP_LOGW(TAG, "  *** started something. Compare the trajectory above with");
            ESP_LOGW(TAG, "  *** the reference itinerary.");
        } else {
            ESP_LOGI(TAG, "  sequencer never left idle. Candidate %d fails STRICTLY", CANDIDATE);
            ESP_LOGI(TAG, "  BEFORE the sequencer -- not 'started but did not transmit'.");
        }
    }

#endif

    vTaskDelay(pdMS_TO_TICKS(500));
    quiet_check("after firing");
    ESP_LOGI(TAG, "=== E14 rung A, candidate %d, done ===", CANDIDATE);
}
