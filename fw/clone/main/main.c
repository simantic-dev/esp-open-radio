/* Clone the vendor's accepted exchange-table entry instead of authoring one.
 *
 * THE ARGUMENT. fw/hijack borrowed the vendor's CS, its map, its PHY and its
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
 * is firmware-driven -- fw/hijack stage 6). Rather than detect that collision,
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
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE. Like fw/hijack,
 * fw/vendorem and fw/evtwatch it is a measurement instrument, not part of the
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
#define O_2CC      0x2CCu   /* MEASURED (fw/evtwatch): busy event-state machine */
#define O_2D8      0x2D8u   /* MEASURED (fw/evtwatch): bit 15 brackets an event */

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

/* ---- VHCI, the same commands fw/hijack uses ---- */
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
 * The handover copies the shape fw/evtwatch measured on the vendor's own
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
     * AND THE DOORBELL IS BIT 31, NOT THE BARE NIBBLE. fw/evtwatch showed the
     * vendor's +0x100 going 0000000f -> 00000000 and I read that as "the vendor
     * writes the bare slot". That inference was unsound: evtwatch diffs STATE
     * between sweeps, and bit 31 is already measured to self-clear faster than a
     * read-back loop can see it, so a diff can never show it. Absence of
     * evidence, from an instrument structurally blind to the thing. */
    /* MEASURED (run 5): the ONLY register-state difference between advertising
     * and stopped is INTCNTL bit 11 and the +0x100 slot pointer -- +0x108,
     * +0x110, +0x32c and +0x370 all persist across the stop. And bit 11 is SET
     * in the steady advertising state; fw/evtwatch saw the vendor CLEAR it at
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
 * transition on it. fw/hijack stage 7 tested a machine that stages 4-6 had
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

    ESP_LOGI(TAG, "--- 3: stop advertising -- quiet machine, no competing writer ---");
    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
    vTaskDelay(pdMS_TO_TICKS(500));

    snapshot(snapC);
    ESP_LOGI(TAG, "--- 3b: which registers carry \"link layer active\"? ---");
    diff3();
    quiet_check("advertising stopped");
    unsigned p0 = rd(O_EVTPROG) & 0x0fu;

    if (ncap == 0) { ESP_LOGE(TAG, "nothing captured; stopping"); return; }

    /* A slot far from where the scheduler stopped, so a restart would reach it
     * last. Every slot holds a stale entry -- the vendor stops programming but
     * does not clear. */
    unsigned slot = (p0 + 8u) & 0x0fu;

    /* THE ONE-VARIABLE TEST. fw/hijack rang the real doorbell (slot|bit31) with
     * an entry whose byte 0 was 0x1a, and got FSMERR:00000003. The hardware's own
     * accepted entries carry 0x0a. Everything else in the entry was already
     * identical. So run both, in the same machine state, back to back, masked --
     * and the only difference between them is bit 4 of byte 0. */
    /* ONE RING PER BOOT.
     *
     * MEASURED (run 3): the first bit-31 ring sets +0x2d8 bit 15 and it never
     * clears, which wedges the vendor controller -- LE Set Adv Enable then
     * returns status 0x0c, Command Disallowed. So a second arm in the same boot
     * runs against a machine the first arm altered, and cannot be compared with
     * it. Every comparison from here needs its own boot.
     *
     * THE SILENCE GAP. Advertising is stopped and we wait two seconds before
     * ringing. Our cloned entry points at the vendor's own CS, so anything it
     * transmits is byte-identical to the vendor's advertisement -- the ONLY
     * thing that can tell the two apart is when it arrives. Without a gap wide
     * enough to be unmistakable on the sniffer trace, a packet proves nothing.
     */
    ESP_LOGI(TAG, "--- 4: silence gap (sniffer must see advertising STOP) ---");
    vTaskDelay(pdMS_TO_TICKS(2000));
    quiet_check("before the ring");

    slot = ((rd(O_EVTPROG) & 0x0fu) + 8u) & 0x0fu;
    ESP_LOGI(TAG, "--- 5: ONE ring, cloned entry, vendor's ~0.9 ms lead ---");
    arm(slot, cap[0], 3u, true, true, 0x0a);

    /* --- 6: does the event EVER end? ---
     *
     * Run 3 watched for 110 ms and concluded the event never ends. That is a
     * claim about seconds measured over milliseconds. Watch properly: sample
     * every ~1 ms for five seconds and print only what changes, with the time
     * it changed at. */
    ESP_LOGI(TAG, "--- 6: watching 5 s for the event to end ---");
    {
        uint32_t p_d8 = rd(O_2D8), p_cc = rd(O_2CC), p_ld = rd(O_EVTLOAD);
        uint32_t p_nx = rd(O_EVTNEXT), p_rw = rd(O_INTRAW), p_pg = rd(O_EVTPROG);
        int64_t  t0 = esp_timer_get_time();
        unsigned changes = 0;

        while (esp_timer_get_time() - t0 < 5000000 && changes < 60) {
            uint32_t d8 = rd(O_2D8), cc = rd(O_2CC), ld = rd(O_EVTLOAD);
            uint32_t nx = rd(O_EVTNEXT), rw = rd(O_INTRAW), pg = rd(O_EVTPROG);
            if (d8 != p_d8 || cc != p_cc || ld != p_ld ||
                nx != p_nx || rw != p_rw || pg != p_pg) {
                printf("  %7lld us  2d8=%08lx 2cc=%08lx 104=%08lx 0ec=%08lx "
                       "raw=%08lx 100=%08lx\n",
                       (long long)(esp_timer_get_time() - t0),
                       (unsigned long)d8, (unsigned long)cc, (unsigned long)ld,
                       (unsigned long)nx, (unsigned long)rw, (unsigned long)pg);
                p_d8 = d8; p_cc = cc; p_ld = ld; p_nx = nx; p_rw = rw; p_pg = pg;
                changes++;
            }
        }
        ESP_LOGI(TAG, "  %u changes in 5 s; +0x2d8 bit 15 is %s",
                 changes, (rd(O_2D8) & BUSY15) ? "STILL SET -- the event never ended"
                                               : "clear -- the event ENDED");
    }

    ESP_LOGI(TAG, "=== done; sniffer trace decides whether anything went on air ===");
}
