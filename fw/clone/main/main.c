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

static const char *TAG = "clone";

#define CORE       0x60031000u
#define O_CNTL     0x000u
#define O_INTCNTL  0x00Cu
#define O_INTRAW   0x014u
#define O_INTACK   0x018u
#define O_BASETIME 0x01Cu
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

    print_entry("replaying", e);
    ESP_LOGI(TAG, "    slot %u, start half-slot %" PRIu32 " (now %" PRIu32 ", lead %" PRIu32 ")"
                  "  status0=%02x  doorbell=%s",
             slot, start, now_halfslot(), lead_hs, status0, go ? "slot|bit31" : "bare slot");

    uint32_t saved = rd(O_INTCNTL);
    if (masked) {
        wr(O_INTACK, 0xffffffffu);   /* never restore INTCNTL with 0x0100 latched */
        wr(O_INTCNTL, 0);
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
    wr(O_INTCNTL, rd(O_INTCNTL) & ~INT_B11);
    wr(O_EVTPROG, go ? (slot | 0x80000000u) : slot);

    /* watch for any reaction for ~40 ms; the lead is longer than that */
    uint32_t seen_ld = ld_0, seen_nx = nx_0, seen_rw = rw_0, seen_cc = cc_0;
    for (unsigned s = 0; s < 200000u; s++) {
        uint32_t v;
        if ((v = rd(O_EVTLOAD)) != seen_ld) { seen_ld = v; }
        if ((v = rd(O_EVTNEXT)) != seen_nx) { seen_nx = v; }
        if ((v = rd(O_INTRAW))  != seen_rw) { seen_rw = v; }
        if ((v = rd(O_2CC))     != seen_cc) { seen_cc = v; }
    }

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
    hci_send("LE Set Adv Enable ON",  CMD_ADV_ON, sizeof CMD_ADV_ON);
    ESP_LOGI(TAG, "    advertising as \"CLONE1\"");
    vTaskDelay(pdMS_TO_TICKS(1000));

    ESP_LOGI(TAG, "--- 2 (E0): capture entries the hardware ACCEPTS ---");
    capture();

    ESP_LOGI(TAG, "--- 3: stop advertising -- quiet machine, no competing writer ---");
    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
    vTaskDelay(pdMS_TO_TICKS(500));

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
    /* Every arm starts from a machine restored to the same state, so the arms
     * are actually comparable. Lead 160 half-slots is 50 ms; lead 3 is ~0.9 ms,
     * which is the shape the vendor itself uses on every event. */
    static const struct { const char *what; bool go; uint8_t st; uint32_t lead; }
    ARMS[] = {
        { "bare slot, no bit 31 (negative control)", false, 0x0a, 160u },
        { "doorbell + CLONED status 0x0a",           true,  0x0a, 160u },
        { "doorbell + hijack's status 0x1a",         true,  0x1a, 160u },
        { "doorbell + cloned status, vendor's lead", true,  0x0a,   3u },
    };

    for (unsigned i = 0; i < sizeof ARMS / sizeof ARMS[0]; i++) {
        ESP_LOGI(TAG, "--- arm %u: %s ---", i, ARMS[i].what);
        reset_machine();
        if (!quiet_check("restored")) { ESP_LOGE(TAG, "  not restored; arm is void"); }
        slot = ((rd(O_EVTPROG) & 0x0fu) + 8u) & 0x0fu;
        arm(slot, cap[0], ARMS[i].lead, true, ARMS[i].go, ARMS[i].st);
    }

    ESP_LOGI(TAG, "--- final: winning shape with interrupts LIVE ---");
    ESP_LOGW(TAG, "    if the FSM refuses, the vendor's rwble.c assert prints "
                  "FSMERR and the BB DIAG dump, and halts. That dump is the point.");
    reset_machine();
    quiet_check("restored");
    slot = ((rd(O_EVTPROG) & 0x0fu) + 8u) & 0x0fu;
    arm(slot, cap[0], 3u, false, true, 0x0a);

    ESP_LOGI(TAG, "=== survived the live arm without an assert ===");
}
