/* E15: which of the three +0x2cc channel-block spans (0x0900 -> 0x0901 ->
 * 0x0902, measured in E13/E14 at ~77/28/67 us) is the PDU actually on air.
 *
 * WHY. `docs/experiment-queue.md`'s E15 says: do not guess. Change the
 * advertising payload length and see which span scales at ~8 us/byte (BLE 1M
 * PHY, 1 bit/us * 8 bits/byte). A span that does not scale is setup or the
 * RX window.
 *
 * METHOD. For each length in {0, 8, 16, 24, 31} bytes of AD data: stop
 * advertising, set LE Set Adv Data to that exact length (a 3-byte flags AD
 * element plus a Complete Local Name AD element padded to hit the target,
 * or nothing at all for length 0), re-enable advertising, let it settle,
 * then poll +0x2cc alone in as tight a loop as the bus allows for long
 * enough to span several advertising events. From the transition trace,
 * bucket every visited state that equals 0x0900 / 0x0901 / 0x0902 and time
 * its duration.
 *
 * CALIBRATION. The sample period is derived from esp_timer_get_time() around
 * THIS SAME capture loop -- start and end straddle the identical loop body
 * that produces the trajectory, divided by the number of iterations that
 * loop actually ran. An earlier instrument (E13 rung B) calibrated a
 * separate, tighter loop and under-estimated absolute time by ~14%; this one
 * cannot make that mistake because there is only one loop.
 *
 * THIS BINARY LINKS THE VENDOR BT CONTROLLER ON PURPOSE (instrument, like
 * fw/e13/fw/e50). Nothing here may be reused in components/blecore.
 */
#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "esp_timer.h"

static const char *TAG = "e15";

#define CORE  0x60031000u
#define O_2CC 0x2CCu

static inline uint32_t rd(uint32_t o){ return *(volatile uint32_t *)(CORE + o); }

/* ---- VHCI, the same recipe as fw/e13 / fw/e50 ---- */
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
static const uint8_t CMD_ADV_ON[]  = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
static const uint8_t CMD_ADV_OFF[] = { 0x01, 0x0a, 0x20, 0x01, 0x00 };

/* Build "LE Set Adv Data" for an exact AD-data length: a 3-byte flags element
 * (len=2, type=0x01, value=0x06) followed by a Complete Local Name element
 * (type 0x09) padded with letters to make up the rest. For target < 5 there
 * is no room for a name element after the flags; target 0 sends no AD
 * elements at all (0 bytes of AD data, the degenerate case in the sweep). */
static uint16_t build_adv_data(uint8_t target, uint8_t *cmd)
{
    uint8_t data[31];
    memset(data, 0, sizeof data);
    uint8_t n = 0;

    if (target == 0) {
        /* nothing: 0 bytes of AD data */
    } else if (target < 5) {
        /* Not used by this sweep's length set, but handled for completeness:
         * as much of the flags element as fits, unpadded. */
        uint8_t flags[3] = { 0x02, 0x01, 0x06 };
        for (uint8_t i = 0; i < target && i < 3; i++) { data[n++] = flags[i]; }
    } else {
        data[n++] = 0x02; data[n++] = 0x01; data[n++] = 0x06;   /* flags AD */
        uint8_t name_len = (uint8_t)(target - 5);                /* target = 5 + name_len */
        data[n++] = (uint8_t)(name_len + 1);                     /* AD length: type + name */
        data[n++] = 0x09;                                        /* Complete Local Name */
        for (uint8_t i = 0; i < name_len; i++) { data[n++] = (uint8_t)('A' + (i % 26)); }
    }

    cmd[0] = 0x01; cmd[1] = 0x08; cmd[2] = 0x20;   /* HCI cmd, opcode LE Set Adv Data */
    cmd[3] = 0x20;                                  /* total param length: fixed 32 */
    cmd[4] = target;                                /* Advertising_Data_Length */
    memcpy(cmd + 5, data, 31);
    return 36;
}

/* ---- +0x2cc-only capture, self-timed by the loop that produces it ---- */
#define ROWCAP     3000u
#define TARGET_US  400000    /* >= 350 ms: at least 3 events at 100 ms interval */
#define CHECK_EVERY 4096u

struct row { uint32_t idx; uint16_t state; };
static struct row rows[ROWCAP];
static unsigned   nrows;
static double     period_us;

static void capture(void)
{
    nrows = 0;
    uint32_t cc0 = rd(O_2CC);
    uint16_t st = (uint16_t)(cc0 & 0xffffu);
    rows[nrows++] = (struct row){ 0, st };

    uint64_t idx = 1;
    int64_t t0 = esp_timer_get_time();
    int64_t t1 = t0;
    for (;;) {
        for (uint32_t k = 0; k < CHECK_EVERY; k++, idx++) {
            uint32_t c = rd(O_2CC);
            uint16_t s = (uint16_t)(c & 0xffffu);
            if (s != st) {
                if (nrows < ROWCAP) { rows[nrows++] = (struct row){ (uint32_t)idx, s }; }
                st = s;
            }
        }
        t1 = esp_timer_get_time();
        if (t1 - t0 >= TARGET_US) { break; }
        if (nrows >= ROWCAP) { break; }
    }
    period_us = (double)(t1 - t0) / (double)idx;
    ESP_LOGI(TAG, "  captured %u rows over %" PRId64 " us, %" PRIu64 " samples "
                  "(period %.4f us/sample)", nrows, t1 - t0, idx, period_us);
    if (nrows >= ROWCAP) { ESP_LOGW(TAG, "  ring FULL -- trace truncated"); }
}

/* Per-state stats for this length: n, mean, min, max (us). */
struct stat { unsigned n; double sum, min, max; };

static void stat_add(struct stat *s, double v)
{
    if (s->n == 0) { s->min = s->max = v; }
    s->n++; s->sum += v;
    if (v < s->min) { s->min = v; }
    if (v > s->max) { s->max = v; }
}

static void analyze(struct stat out[3])
{
    memset(out, 0, sizeof(struct stat) * 3);
    for (unsigned i = 0; i + 1 < nrows; i++) {
        int which = (rows[i].state == 0x0900) ? 0
                  : (rows[i].state == 0x0901) ? 1
                  : (rows[i].state == 0x0902) ? 2 : -1;
        if (which < 0) { continue; }
        double dur = (rows[i + 1].idx - rows[i].idx) * period_us;
        stat_add(&out[which], dur);
    }
}

/* ---- the sweep ---- */
static const uint8_t LENGTHS[] = { 0, 8, 16, 24, 31 };
#define NLEN (sizeof(LENGTHS) / sizeof(LENGTHS[0]))

static struct stat sweep[NLEN][3];   /* [length][0900,0901,0902] */

static double lsq_slope(const double *x, const double *y, unsigned n)
{
    double sx = 0, sy = 0, sxy = 0, sxx = 0;
    for (unsigned i = 0; i < n; i++) { sx += x[i]; sy += y[i]; sxy += x[i] * y[i]; sxx += x[i] * x[i]; }
    double denom = (double)n * sxx - sx * sx;
    if (denom == 0) { return 0.0 / 0.0; }
    return ((double)n * sxy - sx * sy) / denom;
}

void app_main(void)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "=== E15: which +0x2cc channel-block span is the transmission ===");
    ESP_LOGW(TAG, "this binary LINKS THE VENDOR BT CONTROLLER on purpose (instrument)");

    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { ESP_LOGE(TAG, "init failed"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { ESP_LOGE(TAG, "enable failed"); return; }
    if (esp_vhci_host_register_callback(&vhci_cb) != ESP_OK) { ESP_LOGE(TAG, "vhci cb failed"); return; }

    hci_send("HCI Reset",             CMD_RESET,  sizeof CMD_RESET);
    hci_send("LE Set Adv Parameters", CMD_PARAMS, sizeof CMD_PARAMS);

    for (unsigned li = 0; li < NLEN; li++) {
        uint8_t target = LENGTHS[li];
        uint8_t cmd[36];
        uint16_t cmd_len = build_adv_data(target, cmd);

        hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);
        hci_send("LE Set Adv Data",       cmd,         cmd_len);
        ESP_LOGI(TAG, "  configured AD data length = %u bytes (Advertising_Data_Length octet)", target);
        hci_send("LE Set Adv Enable ON",  CMD_ADV_ON,  sizeof CMD_ADV_ON);

        vTaskDelay(pdMS_TO_TICKS(300));   /* settle */

        capture();
        analyze(sweep[li]);

        for (unsigned w = 0; w < 3; w++) {
            uint16_t st = (w == 0) ? 0x0900 : (w == 1) ? 0x0901 : 0x0902;
            struct stat *s = &sweep[li][w];
            if (s->n == 0) {
                ESP_LOGW(TAG, "  len=%2u state 0x%04x: NOT SEEN", target, st);
            } else {
                ESP_LOGI(TAG, "  len=%2u state 0x%04x: n=%u mean=%.2f us min=%.2f max=%.2f",
                         target, st, s->n, s->sum / s->n, s->min, s->max);
            }
        }
    }

    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);

    printf("\n  === SUMMARY: length -> duration (us) of each state ===\n");
    printf("  %6s  %18s  %18s  %18s\n", "len_B", "0x0900 mean(n)", "0x0901 mean(n)", "0x0902 mean(n)");
    for (unsigned li = 0; li < NLEN; li++) {
        char c0[32], c1[32], c2[32];
        for (unsigned w = 0; w < 3; w++) {
            struct stat *s = &sweep[li][w];
            char *dst = (w == 0) ? c0 : (w == 1) ? c1 : c2;
            if (s->n) { snprintf(dst, 32, "%8.2f(%u)", s->sum / s->n, s->n); }
            else      { snprintf(dst, 32, "%8s", "none"); }
        }
        printf("  %6u  %18s  %18s  %18s\n", LENGTHS[li], c0, c1, c2);
    }

    printf("\n  === SUMMARY: spread (min..max, us) ===\n");
    for (unsigned li = 0; li < NLEN; li++) {
        printf("  len=%2u  0x0900 [%6.2f..%6.2f]  0x0901 [%6.2f..%6.2f]  0x0902 [%6.2f..%6.2f]\n",
               LENGTHS[li],
               sweep[li][0].n ? sweep[li][0].min : 0.0/0.0, sweep[li][0].n ? sweep[li][0].max : 0.0/0.0,
               sweep[li][1].n ? sweep[li][1].min : 0.0/0.0, sweep[li][1].n ? sweep[li][1].max : 0.0/0.0,
               sweep[li][2].n ? sweep[li][2].min : 0.0/0.0, sweep[li][2].n ? sweep[li][2].max : 0.0/0.0);
    }

    double x[NLEN];
    for (unsigned li = 0; li < NLEN; li++) { x[li] = LENGTHS[li]; }
    printf("\n  === LEAST-SQUARES SLOPE (us/byte) ===\n");
    for (unsigned w = 0; w < 3; w++) {
        uint16_t st = (w == 0) ? 0x0900 : (w == 1) ? 0x0901 : 0x0902;
        double y[NLEN];
        bool complete = true;
        for (unsigned li = 0; li < NLEN; li++) {
            if (sweep[li][w].n == 0) { complete = false; y[li] = 0; }
            else { y[li] = sweep[li][w].sum / sweep[li][w].n; }
        }
        if (!complete) {
            printf("  state 0x%04x: INCOMPLETE (missing at some length) -- slope not computed\n", st);
            continue;
        }
        double slope = lsq_slope(x, y, NLEN);
        printf("  state 0x%04x: slope = %.3f us/byte  (y at len0=%.2f, len31=%.2f)\n",
               st, slope, y[0], y[NLEN - 1]);
    }

    ESP_LOGI(TAG, "=== done ===");
}
