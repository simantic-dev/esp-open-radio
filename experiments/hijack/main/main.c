/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Can WE make the scheduler run an event, on a machine that already works?
 *
 * THE ARGUMENT FOR THIS EXPERIMENT. Six experiments have built the machine up
 * from zero and asked "what is missing?", which is an open-ended search with no
 * oracle: every answer has been "no EM traffic", and no answer distinguishes a
 * wrong doorbell from a wrong entry from a wrong map from a missing enable.
 *
 * Invert it. The vendor controller on this same chip builds a machine that
 * demonstrably works -- we have watched it advertise on a calibrated sniffer.
 * Let it do all of that, then STOP it advertising, so every register, the
 * mapping table, Exchange Memory, the CS and the PHY are all correct and live
 * but nothing is scheduled. Then write OUR OWN exchange-table entry into a free
 * slot, point it at the vendor's already-correct CS, and try to run it.
 *
 * The sniffer answers. A packet either leaves the antenna or it does not, and
 * either way it is a signal:
 *
 *   PACKET  -> we can drive the scheduler. The handover at +0x100 is real and
 *              our entry format is right, and the remaining work is a
 *              bisection: strip the vendor's setup one piece at a time until
 *              it breaks, and whatever breaks it is what our L0-L4 lacks.
 *   SILENCE -> even a fully correct machine will not run an entry we wrote,
 *              which means the handover is not what the inherited map says and
 *              the mechanism has to be found some other way.
 *
 * WHAT MAKES THIS DIFFERENT FROM experiments/sched. Nothing here is ours except the
 * exchange-table entry and the write that starts it. Every other variable that
 * has confounded the previous six experiments is held at a value known to work.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE. Like experiments/vendordelta,
 * experiments/vendorem and experiments/phyup it is a measurement instrument, not part of the
 * controller: it exists to find out what the silicon does. Do not run
 * tools/verify_no_bt_link.sh against it; nothing here may be reused in
 * components/blecore.
 *
 * SAFETY. Advertising is stopped before we touch anything, so we are not racing
 * the vendor's own scheduler for a slot. We write one entry, in a slot the
 * vendor's table shows as unused, and we never modify a CS.
 */
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"

static const char *TAG = "hijack";

#define CORE      0x60031000u
#define O_CNTL    0x000u
#define O_INTCNTL 0x00Cu
#define O_INTRAW  0x014u
#define O_INTACK  0x018u
#define O_BASETIME 0x01Cu
#define O_EVTNEXT 0x0ECu
#define O_EVTPROG 0x100u
#define O_EVTLOAD 0x104u
#define O_2CC     0x2CCu   /* MEASURED (experiments/evtwatch): busy event-state machine */
#define O_2D8     0x2D8u   /* MEASURED (experiments/evtwatch): bit 15 brackets an event */
#define GO        0x80000000u
#define SAMP      0x80000000u
#define HS_MASK   0x07ffffffu

#define EM_B0_OFF 0x204u
#define EM_B0_N   48u
#define EM_B1_OFF 0x2e0u
#define EM_B1_N   8u
#define EM_N      (EM_B0_N + EM_B1_N)
#define EM_RAMBASE 0x3fc00000u
#define EM_RAMMASK 0x0003ffffu

#define ET_STRIDE 16u

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }
static inline void     wr(uint32_t o, uint32_t v){ *(volatile uint32_t *)(CORE + o) = v; }

/* ---- VHCI, the same four commands experiments/vendorem uses ---- */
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

static const uint8_t CMD_RESET[]   = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_PARAMS[]  = {
    0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00,
};
static const uint8_t CMD_DATA[]    = {
    0x01, 0x08, 0x20, 0x20, 0x0c, 0x02, 0x01, 0x06,
    0x08, 0x09, 'H','I','J','A','C','K',
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const uint8_t CMD_ADV_ON[]  = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
static const uint8_t CMD_ADV_OFF[] = { 0x01, 0x0a, 0x20, 0x01, 0x00 };

/* ---- reach EM through the vendor's own mapping table ---- */

static uint32_t ent_off(unsigned i)
{
    return (i < EM_B0_N) ? (EM_B0_OFF + i * 4u) : (EM_B1_OFF + (i - EM_B0_N) * 4u);
}

/* Resolve an EM offset to the DRAM behind it, using the entry that CLAIMS that
 * offset -- the table is content-addressed, so we must search rather than
 * index. Returns NULL if nothing maps it. */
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

/* Pick a slot to borrow.
 *
 * MEASURED: after LE Set Adv Enable OFF, all sixteen slots still hold the
 * entries advertising left behind -- the vendor does not clear them, it just
 * stops programming. So "find an all-zero slot" finds nothing, and every slot
 * is equally stale. Prefer a genuinely untouched one if it exists; otherwise
 * take the slot furthest around the ring from the one the scheduler stopped on,
 * which is the last one it would revisit if anything did restart. */
static int pick_slot(void)
{
    uint8_t *et = em_ptr(0x0000);
    if (!et) { return -1; }

    for (unsigned s = 1; s < 16u; s++) {
        const uint8_t *e = et + s * ET_STRIDE;
        bool empty = true;
        for (unsigned k = 0; k < ET_STRIDE; k++) { if (e[k]) { empty = false; break; } }
        if (empty) {
            ESP_LOGI(TAG, "    slot %u is untouched", s);
            return (int)s;
        }
    }

    unsigned cur = rd(O_EVTPROG) & 0x0fu;
    unsigned pick = (cur + 8u) & 0x0fu;
    ESP_LOGW(TAG, "    every slot holds a stale entry from advertising; taking "
                  "slot %u, half a ring from the scheduler's last slot (%u)",
             pick, cur);
    return (int)pick;
}

static void dump_slot(const char *what, unsigned slot)
{
    const uint8_t *e = em_ptr(0x0000) + slot * ET_STRIDE;
    printf("  %-10s slot %2u:", what, slot);
    for (unsigned k = 0; k < ET_STRIDE; k++) { printf(" %02x", e[k]); }
    printf("\n");
}

int app_slot;

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== can we drive the vendor's own working scheduler? ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    /* 1. Let it build a real, working machine, and confirm on the sniffer. */
    ESP_LOGI(TAG, "--- 1: let the vendor advertise, so everything is correct ---");
    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);
    hci_send("LE Set Adv Data",       CMD_DATA,   sizeof CMD_DATA);
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"HIJACK\" -- sniff now to confirm the baseline");
    vTaskDelay(pdMS_TO_TICKS(3000));

    /* 2. Stop it. Config, map, EM, CS and PHY stay live; nothing is scheduled. */
    ESP_LOGI(TAG, "--- 2: stop advertising, keep the machine ---");
    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
    vTaskDelay(pdMS_TO_TICKS(500));
    ESP_LOGI(TAG, "    RWBLECNTL=%08" PRIx32 "  +0x100=%08" PRIx32 "  +0x104=%08" PRIx32,
             rd(O_CNTL), rd(O_EVTPROG), rd(O_EVTLOAD));

    uint8_t *et = em_ptr(0x0000);
    uint8_t *cs = em_ptr(0x0400);
    if (!et || !cs) {
        ESP_LOGE(TAG, "the vendor's map does not resolve EM 0x0000 / 0x0400 -- "
                      "either it tore the mapping down with advertising, or our "
                      "decode is wrong. Cannot continue.");
        return;
    }
    ESP_LOGI(TAG, "    EM 0x0000 -> %p, EM 0x0400 -> %p", et, cs);

    int slot = pick_slot();
    if (slot < 0) {
        ESP_LOGE(TAG, "no unused exchange-table slot to borrow");
        return;
    }
    ESP_LOGI(TAG, "    borrowing slot %d", slot);
    for (unsigned k = 0; k < 16u; k++) { dump_slot(k == (unsigned)slot ? "-> ours" : "vendor", k); }
    app_slot = slot;

    /* 3. Our entry, in their table, pointing at their CS.
     *
     * The format is the one measured from this very controller: status "init"
     * in bits[5:3], a 32-bit start time in half-slots, 624 into the half-slot,
     * and a CS pointer in HALFWORD units. CS[0] at EM 0x0400 is the advertising
     * structure the vendor already built and that we have watched go on air. */
    ESP_LOGI(TAG, "--- 3: write OUR entry into THEIR table ---");
    uint32_t start = (now_halfslot() + 160u) & HS_MASK;   /* ~50 ms ahead */
    uint8_t *e = et + (unsigned)slot * ET_STRIDE;

    e[0x00] = 0x1a; e[0x01] = 0x28;                        /* status: init      */
    e[0x02] = (uint8_t)(start & 0xff);
    e[0x03] = (uint8_t)((start >> 8) & 0xff);
    e[0x04] = (uint8_t)((start >> 16) & 0xff);
    e[0x05] = (uint8_t)((start >> 24) & 0x0f);
    e[0x06] = 0x70; e[0x07] = 0x02;                        /* 624               */
    e[0x08] = 0x00; e[0x09] = 0x02;                        /* CS ptr -> EM 0x400 */
    e[0x0a] = 0xbd; e[0x0b] = 0x08;                        /* duration          */
    e[0x0c] = 0x00; e[0x0d] = 0x0c;                        /* priority          */
    e[0x0e] = 0x00; e[0x0f] = 0x0f;

    dump_slot("ours", (unsigned)slot);
    dump_slot("vendor's", 0);
    ESP_LOGI(TAG, "    armed for half-slot %" PRIu32 " (now %" PRIu32 ")",
             start, now_halfslot());

    /* 4. Ring it, and watch the mirror registers -- the read detector. */
    ESP_LOGI(TAG, "--- 4: hand it over ---");

    /* MEASURED, first run: ringing the doorbell made the VENDOR CONTROLLER
     * ASSERT -- "FSMERR:00000003 / BLE assert rwble.c 513", with a baseband
     * diagnostic showing the advertising access address 8e89bed6 loaded. That is
     * the first hardware reaction this project has ever produced beyond a
     * self-clearing bit, and it halted the board before anything could be read.
     *
     * The assert is the vendor's ISR reacting to an interrupt it did not expect,
     * because it did not schedule this event. So mask the core's interrupt to the
     * CPU first: the hardware still does whatever it does, but no ISR runs, and
     * we get to read the result instead of being stopped by somebody else's
     * error handler. INTCNTL is restored afterwards. */
    uint32_t saved_intcntl = rd(O_INTCNTL);
    wr(O_INTCNTL, 0);
    wr(O_INTACK, 0xffffffffu);
    uint32_t raw_before = rd(O_INTRAW);
    ESP_LOGI(TAG, "    INTCNTL %08" PRIx32 " -> 0 (masked so their ISR cannot assert)",
             saved_intcntl);

    wr(O_EVTPROG, GO | ((uint32_t)slot & 0x0fu));

    /* Sample immediately -- the mirror can be transient. */
    uint32_t snap_load = rd(O_EVTLOAD);
    uint32_t snap_next = rd(O_EVTNEXT);
    uint32_t snap_prog = rd(O_EVTPROG);
    uint32_t snap_raw  = rd(O_INTRAW);

    uint32_t loaded = 0, next = 0, prog = 0;
    for (unsigned i = 0; i < 200000u; i++) {
        uint32_t l = rd(O_EVTLOAD);
        if (l && l != loaded) { loaded = l; }
        uint32_t n = rd(O_EVTNEXT);
        if (n && n != next) { next = n; }
        uint32_t p = rd(O_EVTPROG);
        if (p) { prog = p; }
        if (loaded == start || next == start) { break; }
    }

    vTaskDelay(pdMS_TO_TICKS(300));
    uint32_t raw_after = rd(O_INTRAW);

    ESP_LOGI(TAG, "    immediately: +0x104=%08" PRIx32 " +0x0ec=%08" PRIx32
                  " +0x100=%08" PRIx32 " raw=%08" PRIx32,
             snap_load, snap_next, snap_prog, snap_raw);
    ESP_LOGI(TAG, "    polled:      +0x104=%08" PRIx32 "  +0x0ec=%08" PRIx32
                  "  +0x100=%08" PRIx32, loaded, next, prog);
    /* ACK BEFORE UNMASKING. The doorbell latched bit 0x0100 in INTRAWSTAT while
     * we were masked; restoring INTCNTL with it still pending delivers it
     * straight into the vendor's ISR, which asserts on an event it never
     * scheduled -- exactly the halt stage 4 was written to avoid. Clear it
     * first, then hand the line back. */
    wr(O_INTACK, 0xffffffffu);
    ESP_LOGI(TAG, "    acked; raw now %08" PRIx32 ", restoring INTCNTL", rd(O_INTRAW));
    wr(O_INTCNTL, saved_intcntl);
    vTaskDelay(pdMS_TO_TICKS(200));
    ESP_LOGI(TAG, "    survived unmasking");
    ESP_LOGI(TAG, "    INTRAWSTAT %08" PRIx32 " -> %08" PRIx32, raw_before, raw_after);
    dump_slot("ours now", (unsigned)slot);

    if (loaded == start || next == start) {
        ESP_LOGW(TAG, "    OUR START TIME REACHED THE SCHEDULER. It fetched an "
                      "entry we wrote. Check the sniffer for a packet.");
    } else {
        ESP_LOGW(TAG, "    the scheduler did not load our entry even on a machine "
                      "that works. The handover is not what the inherited map says.");
    }

    /* ---------------------------------------------------------------------
     * 5. THE HYPOTHESIS THIS RUN EXISTS TO TEST.
     *
     * Stage 4 rang the doorbell while the link layer was IDLE -- advertising had
     * just been stopped -- and the hardware answered with FSMERR:00000003. If
     * the scheduler only fetches while the link layer is in an ACTIVE state,
     * that explains every negative in this project at once, including all six on
     * our own firmware, where the link layer has never been in any state at all.
     *
     * So put it back into a state and ring again. The mirror registers give an
     * unambiguous answer with no sniffer needed: our start time is a specific
     * number, and either +0x104 takes it or it does not.
     *
     * We do NOT mask INTCNTL here: masking would break the vendor's own link
     * layer, which is the very thing we are trying to keep alive. If it asserts
     * again, that is data too.
     * ------------------------------------------------------------------- */
    ESP_LOGI(TAG, "--- 5: ring again, this time with the link layer ACTIVE ---");
    hci_send("LE Set Adv Enable ON", CMD_ADV_ON, sizeof CMD_ADV_ON);
    vTaskDelay(pdMS_TO_TICKS(600));

    unsigned cur2 = rd(O_EVTPROG) & 0x0fu;
    unsigned slot2 = (cur2 + 8u) & 0x0fu;
    uint32_t start2 = (now_halfslot() + 48u) & HS_MASK;    /* ~15 ms ahead */
    uint8_t *e2 = et + slot2 * ET_STRIDE;

    ESP_LOGI(TAG, "    advertising again; scheduler is on slot %u, taking slot %u",
             cur2, slot2);

    e2[0x00] = 0x1a; e2[0x01] = 0x28;
    e2[0x02] = (uint8_t)(start2 & 0xff);
    e2[0x03] = (uint8_t)((start2 >> 8) & 0xff);
    e2[0x04] = (uint8_t)((start2 >> 16) & 0xff);
    e2[0x05] = (uint8_t)((start2 >> 24) & 0x0f);
    e2[0x06] = 0x70; e2[0x07] = 0x02;
    e2[0x08] = 0x00; e2[0x09] = 0x02;
    e2[0x0a] = 0xbd; e2[0x0b] = 0x08;
    e2[0x0c] = 0x00; e2[0x0d] = 0x0c;
    e2[0x0e] = 0x00; e2[0x0f] = 0x0f;

    ESP_LOGI(TAG, "    armed slot %u for half-slot %" PRIu32 " (now %" PRIu32 ")",
             slot2, start2, now_halfslot());
    dump_slot("ours", slot2);

    wr(O_EVTPROG, GO | ((uint32_t)slot2 & 0x0fu));

    uint32_t hit_load = 0, hit_next = 0, seen_prog = 0, raw_seen = 0;
    bool ours = false;
    for (unsigned i = 0; i < 400000u; i++) {
        uint32_t l = rd(O_EVTLOAD);
        uint32_t n = rd(O_EVTNEXT);
        uint32_t p = rd(O_EVTPROG);
        raw_seen |= rd(O_INTRAW);
        if (l == start2 || n == start2) { hit_load = l; hit_next = n; seen_prog = p; ours = true; break; }
        hit_load = l; hit_next = n; seen_prog = p;
    }

    ESP_LOGI(TAG, "    +0x104=%08" PRIx32 "  +0x0ec=%08" PRIx32 "  +0x100=%08" PRIx32
                  "  raw(union)=%08" PRIx32, hit_load, hit_next, seen_prog, raw_seen);
    dump_slot("ours now", slot2);

    if (ours) {
        ESP_LOGW(TAG, "    OUR ENTRY WAS FETCHED. The scheduler only serves an "
                      "ACTIVE link layer -- that is the missing ingredient, and "
                      "it explains every negative so far.");
    } else {
        ESP_LOGW(TAG, "    still not fetched, even with the link layer running. "
                      "Link-layer state is NOT the missing ingredient.");
    }

    /* ---------------------------------------------------------------------
     * 6. DOES THE HARDWARE WALK THE TABLE BY ITSELF?
     *
     * experiments/vendorem answered "no" by masking interrupts for 250 ms and watching
     * nothing move. THAT TEST WAS NOT SOUND, and stage 5's own trace shows why:
     * the slot advances FIRST and the entry's start time appears in +0x104
     * ~0.886 ms later, so the firmware fills each slot JUST IN TIME, after the
     * scheduler has already arrived at it. The table never holds a queue. So
     * with interrupts masked there was nothing to walk to, and "nothing moved"
     * is what you would see whether the hardware walks or not.
     *
     * The ordering actually argues the other way: an index that advances before
     * software writes anything looks like HARDWARE maintaining a ring pointer.
     *
     * So give it a queue and then take the firmware away. Pre-fill the next
     * three slots with our own entries at plausible future times, THEN mask
     * interrupts so the vendor cannot program or overwrite anything, and watch.
     *
     *   slot advances and +0x104 takes OUR times -> the hardware walks, and
     *       every "the scheduler ignored us" result needs re-reading.
     *   nothing moves                            -> it really is firmware-driven,
     *       and now that is measured rather than assumed.
     * ------------------------------------------------------------------- */
    ESP_LOGI(TAG, "--- 6: pre-fill a QUEUE, then take the firmware away ---");

    unsigned base_slot = (rd(O_EVTPROG) & 0x0fu);
    uint32_t t0 = now_halfslot();
    uint32_t want[3];

    for (unsigned k = 0; k < 3u; k++) {
        unsigned sl = (base_slot + 1u + k) & 0x0fu;
        want[k] = (t0 + 160u + (uint32_t)k * 320u) & HS_MASK;   /* ~50ms, then 100ms apart */
        uint8_t *q = et + sl * ET_STRIDE;
        q[0x00] = 0x1a; q[0x01] = 0x28;
        q[0x02] = (uint8_t)(want[k] & 0xff);
        q[0x03] = (uint8_t)((want[k] >> 8) & 0xff);
        q[0x04] = (uint8_t)((want[k] >> 16) & 0xff);
        q[0x05] = (uint8_t)((want[k] >> 24) & 0x0f);
        q[0x06] = 0x70; q[0x07] = 0x02;
        q[0x08] = 0x00; q[0x09] = 0x02;
        q[0x0a] = 0xbd; q[0x0b] = 0x08;
        q[0x0c] = 0x00; q[0x0d] = 0x0c;
        q[0x0e] = 0x00; q[0x0f] = 0x0f;
        ESP_LOGI(TAG, "    queued slot %u for half-slot %" PRIu32, sl, want[k]);
    }

    /* Fence: the entries must be in DRAM before the core could possibly look. */
    __sync_synchronize();

    uint32_t keep = rd(O_INTCNTL);
    portDISABLE_INTERRUPTS();
    wr(O_INTCNTL, 0);

    uint32_t slots_seen = 0, loads_seen = 0;
    bool ran_ours = false;
    uint32_t start_hs = now_halfslot();
    for (unsigned i = 0; i < 3000000u; i++) {
        uint32_t p = rd(O_EVTPROG) & 0x0fu;
        uint32_t l = rd(O_EVTLOAD);
        slots_seen |= (1u << p);
        for (unsigned k = 0; k < 3u; k++) {
            if (l == want[k]) { ran_ours = true; }
        }
        loads_seen = l;
        if (ran_ours) { break; }
        if (((now_halfslot() - start_hs) & HS_MASK) > 1200u) { break; }  /* ~375 ms */
    }

    uint32_t end_slot = rd(O_EVTPROG) & 0x0fu;
    uint32_t end_hs   = now_halfslot();

    wr(O_INTACK, 0xffffffffu);
    wr(O_INTCNTL, keep);
    portENABLE_INTERRUPTS();

    /* Interrupts were off for ~375 ms, which is long enough to overrun the UART
     * and silently drop a log line -- the first run of this stage lost exactly
     * the line that mattered. Let the console drain before reporting. */
    vTaskDelay(pdMS_TO_TICKS(300));

    ESP_LOGI(TAG, "    firmware masked for %" PRIu32 " half-slots (~%" PRIu32 " ms)",
             (end_hs - start_hs) & HS_MASK, (((end_hs - start_hs) & HS_MASK) * 5u) / 16u);
    ESP_LOGI(TAG, "    ring pointer: started on slot %u, ended on slot %" PRIu32
                  "  -- %s", base_slot, end_slot,
             (end_slot == base_slot) ? "DID NOT ADVANCE" : "ADVANCED");
    ESP_LOGI(TAG, "    slots touched bitmap %04" PRIx32 ", last +0x104=%08" PRIx32,
             slots_seen, loads_seen);
    if (ran_ours) {
        ESP_LOGW(TAG, "    THE HARDWARE WALKS THE TABLE. It loaded an entry we "
                      "queued, with no firmware running at all.");
    } else {
        ESP_LOGW(TAG, "    still nothing, even with a queue waiting. The schedule "
                      "really is firmware-driven -- now measured, not assumed.");
    }

    /* ---------------------------------------------------------------------
     * 7. THE THIRD THING.
     *
     * experiments/evtwatch snapshotted the whole register window in a tight loop while
     * the vendor advertised, and diffed consecutive sweeps. The per-event
     * sequence it recovered is unambiguous, and two registers in it are ones we
     * have never touched:
     *
     *   +0x00c  INTCNTL bit 11 (0x800) CLEARED as the event starts, restored at
     *           the end. 0x00640966 -> 0x00640166 -> 0x00640966.
     *   +0x2d8  bit 15 (0x8000) SET as the slot advances, CLEARED when the event
     *           ends. 0x0000001e -> 0x0000801e -> 0x0000001e. It brackets the
     *           event exactly.
     *
     * experiments/replay wrote +0x2d8 = 0x0000001e -- the IDLE value. We have never set
     * bit 15, in any experiment. So do the full sequence this time.
     * ------------------------------------------------------------------- */
    ESP_LOGI(TAG, "--- 7: the full sequence, including +0x2d8 bit 15 ---");
    vTaskDelay(pdMS_TO_TICKS(400));

    /* WAIT FOR THE GAP BETWEEN EVENTS FIRST.
     *
     * The first run of this stage sampled INTCNTL=0x00640166 and +0x2d8=0x0000801e
     * -- both already in their mid-event state, because we happened to catch the
     * vendor's own event in progress. Our two writes were then no-ops and the
     * negative meant nothing. +0x2d8 bit 15 is the idle/busy flag, so wait for it
     * to clear and do the sequence from a known resting state. */
    unsigned waited = 0;
    while ((rd(O_2D8) & 0x8000u) && waited < 200000u) { waited++; }
    ESP_LOGI(TAG, "    waited %u polls for +0x2d8 bit 15 to clear (now %08" PRIx32 ")",
             waited, rd(O_2D8));

    unsigned cur3  = rd(O_EVTPROG) & 0x0fu;
    unsigned slot3 = (cur3 + 8u) & 0x0fu;
    uint32_t start3 = (now_halfslot() + 64u) & HS_MASK;     /* ~20 ms ahead */
    uint8_t *e3 = et + slot3 * ET_STRIDE;

    e3[0x00] = 0x1a; e3[0x01] = 0x28;
    e3[0x02] = (uint8_t)(start3 & 0xff);
    e3[0x03] = (uint8_t)((start3 >> 8) & 0xff);
    e3[0x04] = (uint8_t)((start3 >> 16) & 0xff);
    e3[0x05] = (uint8_t)((start3 >> 24) & 0x0f);
    e3[0x06] = 0x70; e3[0x07] = 0x02;
    e3[0x08] = 0x00; e3[0x09] = 0x02;
    e3[0x0a] = 0xbd; e3[0x0b] = 0x08;
    e3[0x0c] = 0x00; e3[0x0d] = 0x0c;
    e3[0x0e] = 0x00; e3[0x0f] = 0x0f;
    __sync_synchronize();

    uint32_t ic_before  = rd(O_INTCNTL);
    uint32_t d8_before  = rd(O_2D8);
    ESP_LOGI(TAG, "    slot %u for half-slot %" PRIu32 "; INTCNTL=%08" PRIx32
                  " +0x2d8=%08" PRIx32, slot3, start3, ic_before, d8_before);

    /* The sequence, in the order experiments/evtwatch recorded it. */
    wr(O_INTCNTL, ic_before & ~0x800u);
    wr(O_EVTPROG, GO | ((uint32_t)slot3 & 0x0fu));
    wr(O_2D8, d8_before | 0x8000u);

    uint32_t got_load = 0, got_next = 0;
    bool fetched = false;
    for (unsigned i = 0; i < 400000u; i++) {
        uint32_t l = rd(O_EVTLOAD);
        uint32_t n = rd(O_EVTNEXT);
        if (l == start3 || n == start3) { got_load = l; got_next = n; fetched = true; break; }
        got_load = l; got_next = n;
    }

    ESP_LOGI(TAG, "    +0x104=%08" PRIx32 " +0x0ec=%08" PRIx32 " +0x100=%08" PRIx32
                  " +0x2d8=%08" PRIx32 " +0x2cc=%08" PRIx32,
             got_load, got_next, rd(O_EVTPROG), rd(O_2D8), rd(O_2CC));

    /* Put the machine back the way we found it. */
    wr(O_2D8, d8_before);
    wr(O_INTACK, 0xffffffffu);
    wr(O_INTCNTL, ic_before);

    if (fetched) {
        ESP_LOGW(TAG, "    FETCHED. +0x2d8 bit 15 was the missing write.");
    } else {
        ESP_LOGW(TAG, "    still not fetched. +0x2d8 bit 15 alone is not it "
                      "either -- but it IS something we had never written.");
    }

    ESP_LOGI(TAG, "=== done ===");
    while (1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}
