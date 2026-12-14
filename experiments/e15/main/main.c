/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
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
 * experiments/e13/experiments/e50). Nothing here may be reused in components/blecore.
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

/* ---- VHCI, the same recipe as experiments/e13 / experiments/e50 ---- */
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

/* Per-metric stats for this length: n, mean, min, max (us). */
struct stat { unsigned n; double sum, min, max; };

static void stat_add(struct stat *s, double v)
{
    if (s->n == 0) { s->min = s->max = v; }
    s->n++; s->sum += v;
    if (v < s->min) { s->min = v; }
    if (v > s->max) { s->max = v; }
}

/* DIAGNOSTIC FINDING (this run, len=8 vs len=16): the literal state numbers
 * of a channel block are NOT fixed 0x0900/0x0901/0x0902 -- at len=8 the block
 * is two sub-states (0900, 0901); at len=16 it is FOUR (0b00, 0b01, 0b02,
 * 0b03). The high BYTE of the state number is not a fixed channel-block
 * marker, it shifts with payload length. Matching literal values from
 * E13/E14 (measured at one specific payload) therefore misses almost every
 * block at other lengths.
 *
 * What is stable across both traces: every sub-state of a channel block has
 * (state >> 8) >= 0x09, while idle/setup/teardown states (0x00xx, 0x01xx,
 * 0x05xx and the inter-channel gap markers 0x0043/0x0049/0x010x) do not. So
 * a block is identified STRUCTURALLY -- a maximal run of consecutive states
 * with high byte >= 0x09 -- and split into:
 *   ENTRY = duration of the first sub-state of the run
 *   EXIT  = duration of the last sub-state of the run
 *   MID   = everything between entry and exit (0 for a 2-state block)
 *   TOTAL = entry + mid + exit (the whole channel-active span)
 * ENTRY and EXIT looked payload-independent in the diagnostic trace (~89 us
 * and ~77 us at both lengths); MID was 0 at len=8 and ~64 us at len=16. This
 * sweep tests that structurally, across all five lengths, rather than
 * assuming it from two points. */
#define BLOCK(s) (((s) >> 8) >= 0x09u)

enum { M_ENTRY = 0, M_MID, M_EXIT, M_TOTAL, N_METRIC };
static const char *METRIC_NAME[N_METRIC] = { "entry", "mid", "exit", "total" };

static void analyze(struct stat out[N_METRIC])
{
    memset(out, 0, sizeof(struct stat) * N_METRIC);
    unsigned i = 0;
    while (i < nrows) {
        if (!BLOCK(rows[i].state)) { i++; continue; }
        unsigned start = i;
        while (i < nrows && BLOCK(rows[i].state)) { i++; }
        unsigned end = i;   /* [start, end) is one block run; need end < nrows to close it */
        if (end >= nrows) { break; }   /* run not closed within the capture window */

        double entry = (rows[start + 1].idx - rows[start].idx) * period_us;
        double exit  = (rows[end].idx - rows[end - 1].idx) * period_us;
        double total = (rows[end].idx - rows[start].idx) * period_us;
        double mid   = total - entry - exit;   /* 0 when the block is only 2 sub-states */
        if (end - start < 2) { continue; }     /* degenerate single-sample "block": skip */

        stat_add(&out[M_ENTRY], entry);
        stat_add(&out[M_EXIT],  exit);
        stat_add(&out[M_MID],   mid);
        stat_add(&out[M_TOTAL], total);
    }
}

/* ---- the sweep ---- */
static const uint8_t LENGTHS[] = { 0, 8, 16, 24, 31 };
#define NLEN (sizeof(LENGTHS) / sizeof(LENGTHS[0]))

static struct stat sweep[NLEN][N_METRIC];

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

        for (unsigned w = 0; w < N_METRIC; w++) {
            struct stat *s = &sweep[li][w];
            if (s->n == 0) {
                ESP_LOGW(TAG, "  len=%2u %-5s: NOT SEEN", target, METRIC_NAME[w]);
            } else {
                ESP_LOGI(TAG, "  len=%2u %-5s: n=%u mean=%.2f us min=%.2f max=%.2f",
                         target, METRIC_NAME[w], s->n, s->sum / s->n, s->min, s->max);
            }
        }
    }

    hci_send("LE Set Adv Enable OFF", CMD_ADV_OFF, sizeof CMD_ADV_OFF);

    printf("\n  === SUMMARY: length -> duration (us) of entry/mid/exit/total ===\n");
    printf("  %6s  %18s  %18s  %18s  %18s\n", "len_B", "entry mean(n)", "mid mean(n)", "exit mean(n)", "total mean(n)");
    for (unsigned li = 0; li < NLEN; li++) {
        char c[N_METRIC][32];
        for (unsigned w = 0; w < N_METRIC; w++) {
            struct stat *s = &sweep[li][w];
            if (s->n) { snprintf(c[w], 32, "%8.2f(%u)", s->sum / s->n, s->n); }
            else      { snprintf(c[w], 32, "%8s", "none"); }
        }
        printf("  %6u  %18s  %18s  %18s  %18s\n", LENGTHS[li], c[0], c[1], c[2], c[3]);
    }

    printf("\n  === SUMMARY: spread (min..max, us) ===\n");
    for (unsigned li = 0; li < NLEN; li++) {
        printf("  len=%2u  entry [%6.2f..%6.2f]  mid [%6.2f..%6.2f]  exit [%6.2f..%6.2f]  total [%6.2f..%6.2f]\n",
               LENGTHS[li],
               sweep[li][M_ENTRY].n ? sweep[li][M_ENTRY].min : 0.0/0.0, sweep[li][M_ENTRY].n ? sweep[li][M_ENTRY].max : 0.0/0.0,
               sweep[li][M_MID].n   ? sweep[li][M_MID].min   : 0.0/0.0, sweep[li][M_MID].n   ? sweep[li][M_MID].max   : 0.0/0.0,
               sweep[li][M_EXIT].n  ? sweep[li][M_EXIT].min  : 0.0/0.0, sweep[li][M_EXIT].n  ? sweep[li][M_EXIT].max  : 0.0/0.0,
               sweep[li][M_TOTAL].n ? sweep[li][M_TOTAL].min : 0.0/0.0, sweep[li][M_TOTAL].n ? sweep[li][M_TOTAL].max : 0.0/0.0);
    }

    /* A length with no detected block (n==0) is excluded from that metric's
     * fit rather than forcing INCOMPLETE for the whole sweep -- report which
     * lengths the slope is actually over, honestly, rather than either
     * fabricating a point or discarding four good ones for a missing fifth. */
    printf("\n  === LEAST-SQUARES SLOPE (us/byte) ===\n");
    for (unsigned w = 0; w < N_METRIC; w++) {
        double xs[NLEN], ys[NLEN];
        unsigned np = 0;
        for (unsigned li = 0; li < NLEN; li++) {
            if (sweep[li][w].n == 0) { continue; }
            xs[np] = LENGTHS[li]; ys[np] = sweep[li][w].sum / sweep[li][w].n; np++;
        }
        if (np < 2) {
            printf("  %-5s: fewer than 2 lengths with data -- slope not computed\n", METRIC_NAME[w]);
            continue;
        }
        double slope = lsq_slope(xs, ys, np);
        printf("  %-5s: slope = %.3f us/byte over %u/%u lengths%s  (y_min=%.2f, y_max=%.2f)\n",
               METRIC_NAME[w], slope, np, (unsigned)NLEN, (np < NLEN) ? " (one or more lengths had no detected block)" : "",
               ys[0], ys[np - 1]);
    }

    ESP_LOGI(TAG, "=== done ===");
}
