/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E13: is +0x2cc the thing that actually starts an event?
 *
 * WHY THIS REGISTER. Of the eleven core registers experiments/evtwatch saw move during a
 * vendor event, +0x2cc moves 25 times -- more than the other ten combined. Our
 * bit-31 doorbell toggles its bit 5 and THE NEW VALUE HOLDS, the only
 * persistent effect any write of ours has ever had on this block. And we have
 * never written it.
 *
 * A CORRECTION TO AN EARLIER GUESS IN THIS PROJECT. +0x2cc was read as a
 * current/next pair. Every value we have observed has both 16-bit halves EQUAL
 * (00340034, 003c003c, 001c001c, 00070007, 00040004, 00200020, 00100010,
 * 00030003). One 16-bit field, mirrored -- not a pair.
 *
 * TWO RUNGS, IN THIS ORDER, IN ONE BOOT:
 *
 *   B (read-only, advertising LIVE) -- sample +0x2cc through several real
 *     events and report the value the hardware holds AT THE INSTANT AN EVENT
 *     BEGINS, bracketed by +0x2d8 bit 15. Read-only, so it cannot alter the
 *     machine rung A then probes. Per Rule 3 it carries its own aliasing guard:
 *     it reports the sample rate and the smallest gap between transitions, so a
 *     value changing faster than the loop can see is visible as such instead of
 *     silently becoming a clean-looking trace.
 *
 *   A (one write set, advertising STOPPED) -- read, write all-ones, read, write
 *     all-zeros, read, restore. This yields the writable bit mask.
 *     FALSIFIER: if it reads back unchanged, +0x2cc is status like +0x2d8 bit
 *     15, E13 is dead in one boot, and the next candidate gets the slot.
 *
 * Rungs C and D (driving it) are NOT in this binary. They depend on B's answer
 * -- the value to write is the one the hardware holds, never one we invent --
 * and on A saying the register is writable at all.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE. Like experiments/hijack,
 * experiments/clone and experiments/evtwatch it is a measurement instrument, not part of the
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

static const char *TAG = "e13";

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

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }
static inline void     wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE + o) = v; }

/* ---- VHCI, the same commands experiments/clone uses ---- */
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
    0x08, 0x09, 'E','1','3','R','U','N',
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[]  = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
static const uint8_t CMD_ADV_OFF[] = { 0x01, 0x0a, 0x20, 0x01, 0x00 };

/* ------------------------------------------------------------------ *
 * RUNG B: the state trajectory of +0x2cc across a real event.
 *
 * MEASURED (run 1 of this binary): +0x2cc is not a flag, it is a SEQUENCER.
 * Across four advertising events it walked a repeatable itinerary -- a fast
 * 0x01xx run, then 0x05xx, then THREE near-identical 0x09xx blocks 523 us
 * apart, then back to a slowly-incrementing 0x00xx idle value. Three blocks,
 * one advertising event: those are the three advertising channels.
 *
 * Run 1's loop read three registers per iteration and its smallest observed gap
 * was ONE SAMPLE, i.e. it was at its own resolution floor and was certainly
 * missing states inside the fast run; its ring also filled and truncated. Both
 * guards fired and said so. This is that instrument sharpened to the one
 * question it turned out to be good at:
 *
 *   - read ONLY +0x2cc in the hot loop, so the sample period is as short as the
 *     bus allows;
 *   - TRIGGER on the burst (high half becomes non-zero) and capture one whole
 *     event, instead of free-running and truncating;
 *   - calibrate the sample period with esp_timer, so gaps are microseconds
 *     rather than an uncalibrated index.
 *
 * THE BRACKET IS THE SEQUENCER ITSELF, NOT +0x2d8 BIT 15. Run 1 bracketed on
 * +0x2d8 bit 15 and found it set for a SINGLE sample, at the END of the burst,
 * and absent from three of the four events -- so the line it printed as "EVENT
 * BEGINS" was the event ending. Whatever bit 15 is, it does not bracket an
 * event, and this project has believed that it does.
 * ------------------------------------------------------------------ */
#define NROW 400
struct row { uint32_t idx, cc; };
#define BURST(v) ((((v) >> 8) & 0xffu) != 0u)   /* state high byte non-zero */
static struct row row[NROW];
static unsigned nrow;

static void rung_b(void)
{
    /* Calibrate: how long does one iteration of the hot loop take? */
    int64_t t0 = esp_timer_get_time();
    volatile uint32_t sink = 0;
    for (uint32_t s = 0; s < 1000000u; s++) { sink ^= rd(O_2CC); }
    int64_t t1 = esp_timer_get_time();
    (void)sink;
    double us_per = (double)(t1 - t0) / 1000000.0;
    ESP_LOGI(TAG, "  sample period %.4f us (%" PRId64 " us for 1e6 reads)",
             us_per, t1 - t0);
    /* THE TIMEBASE IS CALIBRATED ON A DIFFERENT LOOP BODY than the one it
     * times: the capture loop does a compare and a store the calibration loop
     * does not, so it is slower and every absolute figure below is a SYSTEMATIC
     * UNDER-ESTIMATE. Cross-checked against the 100 ms advertising interval the
     * shortfall in run 2 was about 14%. Relative structure -- which state is
     * long, which is short, which repeat -- is unaffected. */

    /* Arm: wait for the sequencer to leave idle.
     *
     * MEASURED (run 2): this predicate was WRONG and the run says so. Idle is
     * 0x00XX00XX, so "the high HALF is non-zero" is true in idle too -- the
     * trigger fired at once and the loop free-ran. It captured nine consecutive
     * events cleanly and the ring did not fill, so run 2's data stands; but it
     * is data from an instrument that was not doing what its comment said.
     * The state number is the low half; idle states are 0x0000-0x0049 and every
     * burst state has a non-zero high BYTE (0x01xx, 0x05xx, 0x09xx). */
    uint32_t cc = rd(O_2CC);
    uint32_t idle_before = cc;
    uint32_t armed = 0;
    for (uint32_t s = 0; s < 30000000u; s++) {
        cc = rd(O_2CC);
        if (BURST(cc)) { armed = 1; break; }
        idle_before = cc;
    }
    if (!armed) {
        ESP_LOGW(TAG, "  no burst seen in the arming window -- nothing captured");
        return;
    }

    /* Capture until the sequencer has been back in idle for a clear margin. */
    row[nrow++] = (struct row){ 0, cc };
    uint32_t quiet = 0;
    for (uint32_t s = 1; s < 30000000u && nrow < NROW; s++) {
        uint32_t c = rd(O_2CC);
        if (c != cc) { row[nrow++] = (struct row){ s, c }; cc = c; quiet = 0; }
        else if (!BURST(c) && ++quiet > 20000u) { break; }
    }

    ESP_LOGI(TAG, "  idle before the burst: %08" PRIx32, idle_before);
    ESP_LOGI(TAG, "  %u rows captured", nrow);
    printf("       t_us      d_us  +0x2cc     hi    lo   halves\n");
    uint32_t mingap = 0xffffffffu;
    for (unsigned i = 0; i < nrow; i++) {
        uint32_t gap = i ? (row[i].idx - row[i-1].idx) : 0;
        if (i && gap < mingap) { mingap = gap; }
        uint32_t hi = row[i].cc >> 16, lo = row[i].cc & 0xffffu;
        printf("  %9.1f %9.1f  %08" PRIx32 "  %04" PRIx32 "  %04" PRIx32 "   %s\n",
               row[i].idx * us_per, gap * us_per, row[i].cc, hi, lo,
               (hi == lo) ? "equal" : "DIFFER");
    }

    /* ALIASING GUARD (Rule 3: name what the instrument cannot see).
     * The loop cannot resolve anything faster than one iteration. A smallest
     * gap of 1 sample means the trace is at the instrument's floor and states
     * are certainly being missed -- a lower bound on the activity, not a
     * record of it. */
    if (nrow < 2) {
        ESP_LOGW(TAG, "  nothing moved; no trajectory to report");
        return;
    }
    ESP_LOGI(TAG, "  smallest gap between rows: %" PRIu32 " samples (%.2f us)",
             mingap, mingap * us_per);
    if (mingap <= 2u) {
        ESP_LOGW(TAG, "  AT THE INSTRUMENT FLOOR -- states are being missed;"
                      " treat this trace as a lower bound, not a record");
    }
    if (nrow >= NROW) {
        ESP_LOGW(TAG, "  ring FULL -- the trace is truncated, not complete");
    } else {
        ESP_LOGI(TAG, "  ring not full -- one whole event, start to idle");
    }

    /* The number a future rung would need: the first state of the burst. */
    ESP_LOGI(TAG, "  SEQUENCER ENTERS AT %08" PRIx32 ", from idle %08" PRIx32,
             row[0].cc, idle_before);
}

/* ------------------------------------------------------------------ *
 * RUNG A: the writable bit mask. One write set, advertising stopped.
 * ------------------------------------------------------------------ */
static void rung_a(void)
{
    uint32_t save = rd(O_2CC);

    wr(O_2CC, 0xffffffffu);
    uint32_t ones = rd(O_2CC);
    wr(O_2CC, 0x00000000u);
    uint32_t zeros = rd(O_2CC);
    wr(O_2CC, save);
    uint32_t back = rd(O_2CC);

    ESP_LOGI(TAG, "  +0x2cc was      %08" PRIx32, save);
    ESP_LOGI(TAG, "  wrote ffffffff, read %08" PRIx32, ones);
    ESP_LOGI(TAG, "  wrote 00000000, read %08" PRIx32, zeros);
    ESP_LOGI(TAG, "  restored %08" PRIx32 ", read %08" PRIx32 " -- %s",
             save, back, (back == save) ? "restored" : "DID NOT RESTORE");

    uint32_t writable = ones ^ zeros;
    if (writable == 0u) {
        ESP_LOGW(TAG, "  WRITABLE MASK 00000000 -- +0x2cc IS READ-ONLY STATUS.");
        ESP_LOGW(TAG, "  E13 IS DEAD. Rungs C and D cannot be run: there is no write to");
        ESP_LOGW(TAG, "  make. The next candidate gets the slot.");
    } else {
        ESP_LOGI(TAG, "  WRITABLE MASK %08" PRIx32 " -- E13 survives rung A;"
                      " rung C writes the value rung B measured, never an invented one",
                 writable);
    }
}

/* Check the machine is in the state we think it is BEFORE a transition on it.
 * experiments/hijack stage 7 tested a machine that earlier stages had already wedged and
 * its negative meant nothing. Never again without looking. */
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

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E13: is +0x2cc what actually starts an event? ===");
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
    ESP_LOGI(TAG, "    advertising as \"E13RUN\"");
    vTaskDelay(pdMS_TO_TICKS(500));
    quiet_check("before rung B, advertising");

    ESP_LOGI(TAG, "--- 2 (rung B): trajectory of +0x2cc across real events, READ-ONLY ---");
    rung_b();

    ESP_LOGI(TAG, "--- 3: stop advertising, so nobody else writes this block ---");
    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
    vTaskDelay(pdMS_TO_TICKS(300));
    bool quiet = quiet_check("before rung A, stopped");
    if (!quiet) {
        ESP_LOGW(TAG, "  machine still ACTIVE with advertising stopped -- rung A would"
                      " race a writer we cannot see. NOT RUN; this boot is void.");
        return;
    }

    ESP_LOGI(TAG, "--- 4 (rung A): is +0x2cc writable at all? ---");
    rung_a();

    vTaskDelay(pdMS_TO_TICKS(500));
    quiet_check("after rung A");
    ESP_LOGI(TAG, "=== E13 rungs A and B done ===");
}
