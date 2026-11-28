/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* S3 test central for esp-open-radio: connect to OPENBLE-NIMBLE, read 20x, request a 30 ms
 * connection update (LL_CONNECTION_UPDATE_IND on air), then hold the link 30 s. */
#include <string.h>
#include "esp_log.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "host/ble_hs_hci.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_random.h"

/* Soak variants, set at build time (CMakeLists): BENCH_ITVL = connection interval in 1.25 ms units (default 24, the 30 ms of the conn-update stage),
 * BENCH_ENC=0 leaves out the encryption, re-encryption and privacy stages, BENCH_ADV=0 the rpa-first and advertising stages. */
#ifndef BENCH_ADV
#define BENCH_ADV 1
#endif
#ifndef BENCH_ITVL
#define BENCH_ITVL 24
#endif
#ifndef BENCH_ENC
#define BENCH_ENC 1
#endif
static const char *T = "cent";
static const ble_uuid128_t CHR __attribute__((unused)) = BLE_UUID128_INIT(0x02,0,0,0,0,0,0,0,0,0x65,0x6c,0x62,0x6e,0x65,0x70,0x6f);
static uint16_t conn = BLE_HS_CONN_HANDLE_NONE;
static int reads_ok, reads_bad;
static volatile bool enc_done;
static const ble_uuid128_t CHR3 __attribute__((unused)) = BLE_UUID128_INIT(0x03,0,0,0,0,0,0,0,0,0x65,0x6c,0x62,0x6e,0x65,0x70,0x6f);   /* bench characteristic: write/read store, 'N' starts notifications */
static uint16_t v3;            /* its value handle */
static volatile int rx_n, rx_bytes; static volatile int64_t rx_t0, rx_t1;   /* notifications received */
static uint16_t rx_idx[160]; static uint32_t rx_us[160];   /* E134: the index the peripheral puts in the first two octets of every notification, in arrival order */
static uint16_t vhandle;   /* value handle of the characteristic, found by discovery */
static void scan(void);
static void adv_stages(void);
extern int ble_hs_hci_cmd_tx(uint16_t opcode, const void *cmd, uint8_t cmd_len, void *rsp, uint8_t rsp_len);   /* not in the public headers */
static volatile int rd3_len; static uint8_t rd3[260];
static int on_read3(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg);
static const struct ble_gap_conn_params CP = { .scan_itvl = 0x10, .scan_window = 0x10, .itvl_min = BENCH_ITVL, .itvl_max = BENCH_ITVL, .latency = 0, .supervision_timeout = 400, .min_ce_len = 0, .max_ce_len = 0 };
static ble_addr_t peer_id;         /* the C3's identity address, from the first connection */
static volatile bool priv_stage;
static volatile bool obs_on, stage_phase;       /* advertising stages: counting reports of obs_addr / connects are signalled, not run as a test */
static ble_addr_t obs_addr, my_addr;
static volatile int obs_n[5], obs_sr_ok, obs_dir_me, obs_dir_other;
static volatile int stage_conn = -1;           /* a connect in a stage: -1 pending, else the status; set again by a disconnect (see dropped_ms) */
static volatile int64_t conn_at, dropped_ms;   /* the reconnect with an RPA of ours, after the staged run */

static int on_read(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    if (e->status == 0 && a) {
        char b[64] = {0}; ble_hs_mbuf_to_flat(a->om, b, sizeof b - 1, NULL);
        if (!strcmp(b, "hello from the open controller")) { reads_ok++; ESP_LOGI(T, "READ %d ok: '%s'", reads_ok, b); }
        else { reads_bad++; ESP_LOGW(T, "READ bad: '%s'", b); }
    } else { reads_bad++; ESP_LOGW(T, "READ fail %d", e->status); }
    return 0;
}

static int on_chr(uint16_t c, const struct ble_gatt_error *e, const struct ble_gatt_chr *chr, void *arg)
{
    if (e->status == 0 && chr) { *(uint16_t *)arg = chr->val_handle; ESP_LOGI(T, "chr value handle %u", chr->val_handle); }
    return 0;
}

static void do_reads(const char *tag, int n)
{
    int ok0 = reads_ok, bad0 = reads_bad;
    for (int i = 0; i < n && conn != BLE_HS_CONN_HANDLE_NONE; i++) {
        int done = reads_ok + reads_bad, rc = ble_gattc_read(conn, vhandle, on_read, NULL);
        if (rc) { reads_bad++; ESP_LOGW(T, "read rc=%d", rc); }
        for (int w = 0; w < 40 && reads_ok + reads_bad == done; w++) vTaskDelay(pdMS_TO_TICKS(50));   /* one at a time: the 2-fragment reply takes a few events */
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    ESP_LOGI(T, "RESULT %s: reads ok=%d bad=%d (of %d)%s", tag, reads_ok - ok0, reads_bad - bad0, n, conn == BLE_HS_CONN_HANDLE_NONE ? " LINK LOST" : "");
}

static void hold(const char *tag, int s)
{
    for (int i = 0; i < s && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(1000));
    ESP_LOGI(T, "RESULT %s: link %s after %d s", tag, conn != BLE_HS_CONN_HANDLE_NONE ? "held" : "LOST", s);
}

static int on_read3(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    if (e->status == 0 && a) { uint16_t n = 0; ble_hs_mbuf_to_flat(a->om, rd3, sizeof rd3, &n); rd3_len = n; } else { rd3_len = -1 - e->status; }
    return 0;
}

/* Write n octets to the bench characteristic and read them back: a long ATT value over the link (needs n + 3 <= ATT MTU). */
static void longwrite(const char *tag, int n)
{
    uint8_t w[244]; for (int i = 0; i < n; i++) w[i] = (uint8_t)(i * 7 + n);
    rd3_len = 0;
    int rc = ble_gattc_write_flat(conn, v3, w, n, NULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));
    int rc2 = ble_gattc_read(conn, v3, on_read3, NULL);
    for (int i = 0; i < 60 && !rd3_len; i++) vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(T, "RESULT %s: write %d octets rc=%d, read rc=%d back %d octets %s", tag, n, rc, rc2, rd3_len, rd3_len == n && !memcmp(rd3, w, n) ? "MATCH" : "MISMATCH");
}

/* Ask the peripheral for `count` notifications of `size` octets and time them. */
static void tput(const char *tag, int count, int size)
{
    uint8_t cmd[5] = { 'N', (uint8_t)count, (uint8_t)(count >> 8), (uint8_t)size, (uint8_t)(size >> 8) };
    rx_n = rx_bytes = 0; rx_t0 = 0;
    int rc = ble_gattc_write_flat(conn, v3, cmd, sizeof cmd, NULL, NULL);
    for (int i = 0; i < 600 && rx_n < count && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    int64_t us = rx_t1 - rx_t0;
    ESP_LOGI(T, "RESULT %s: %d of %d notifications of %d octets (rc=%d), %d bytes in %d ms = %d bit/s", tag, rx_n, count, size, rc, rx_bytes, (int)(us / 1000), us > 0 ? (int)((int64_t)rx_bytes * 8000000 / us) : 0);
    int ooo = 0; for (int i = 0; i < rx_n && i < 160; i++) { if (rx_idx[i] != i) ooo++; }
    if (rx_n != count || ooo) {   /* E134: which indices repeated or are missing */
        char b[1400]; int k = 0; for (int i = 0; i < rx_n && i < 160 && k < 1380; i++) k += snprintf(b + k, sizeof b - k, " %u@%u", rx_idx[i], (unsigned)((rx_us[i] - rx_us[0]) / 100));
        ESP_LOGI(T, "NOTIFY %s idx:%s", tag, b);
    }
}

/* Not read_by_uuid: stock NimBLE's ATT server answers Read By Type with Unlikely Error (0x0e) for any value
 * longer than 19 bytes (ble_att_svr_build_read_type_rsp: uint8_t buf[19]); plain/long reads are fine. */
#ifdef BENCH_PHYPROBE
/* E111: ask for 2M right after connecting, watch whether the link survives the instant, then drop it and reconnect */
static volatile int phy_done = -1;
static void test_task(void *p)
{
    vTaskDelay(pdMS_TO_TICKS(1500));
    phy_done = -1;
    int rc = ble_gap_set_prefered_le_phy(conn, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK, 0);
    for (int i = 0; i < 80 && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(T, "RESULT probe: request rc=%d phy_update_status=%d link %s after 8 s", rc, phy_done, conn != BLE_HS_CONN_HANDLE_NONE ? "ALIVE" : "lost");
    if (conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, 0x13);
    vTaskDelete(NULL);
}
#else
static void test_task(void *p)
{
    ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &CHR.u, on_chr, &vhandle);
    for (int i = 0; i < 30 && !vhandle; i++) vTaskDelay(pdMS_TO_TICKS(100));
    vTaskDelay(pdMS_TO_TICKS(500));   /* the first discovery must finish before the next procedure starts */
    ESP_LOGI(T, "disc chr3 rc=%d", ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &CHR3.u, on_chr, &v3));
    for (int i = 0; i < 30 && !v3; i++) vTaskDelay(pdMS_TO_TICKS(100));
#if BENCH_ADV
    adv_stages();
    if (conn == BLE_HS_CONN_HANDLE_NONE) vTaskDelete(NULL);
#endif
    ESP_LOGI(T, "MTU exchange rc=%d", ble_gattc_exchange_mtu(conn, NULL, NULL));   /* 30-byte value needs ATT MTU >= 32: the C3 must fragment it over LLID 2 + 1 */
    vTaskDelay(pdMS_TO_TICKS(500));
    do_reads("plain", 20);
    if (conn == BLE_HS_CONN_HANDLE_NONE) vTaskDelete(NULL);

    struct ble_gap_upd_params u = { .itvl_min = BENCH_ITVL, .itvl_max = BENCH_ITVL, .latency = 0, .supervision_timeout = 400 };
    ESP_LOGI(T, "REQUEST conn update -> 30 ms, rc=%d", ble_gap_update_params(conn, &u));
    hold("conn-update", 30);
    do_reads("after-update", 3);

    ESP_LOGI(T, "REQUEST data length 251, rc=%d", ble_gap_set_data_len(conn, 251, 2120));
    vTaskDelay(pdMS_TO_TICKS(1500));
    do_reads("after-datalen", 3);
    longwrite("long-write", 240);
    tput("tput-dle", 60, 240);

    ESP_LOGI(T, "REQUEST phy 2M, rc=%d", ble_gap_set_prefered_le_phy(conn, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK, 0));
    vTaskDelay(pdMS_TO_TICKS(1500));
    do_reads("after-phy", 3);

    uint8_t map[5] = { 0xf0, 0xff, 0xff, 0xff, 0x1f };   /* channels 0-3 off */
    ESP_LOGI(T, "REQUEST channel map, rc=%d", ble_hs_hci_set_chan_class(map));
    hold("chan-map", 4);
    do_reads("after-chanmap", 5);

#if BENCH_ENC
    ESP_LOGI(T, "REQUEST security (Just Works), rc=%d", ble_gap_security_initiate(conn));
    for (int i = 0; i < 100 && !enc_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(T, "RESULT encryption: %s", enc_done ? "encrypted" : "NOT encrypted");
    vTaskDelay(pdMS_TO_TICKS(1000));   /* the bond is stored when key distribution ends, after the link is encrypted */
    { struct ble_gap_conn_desc d2; struct ble_store_key_sec k = { 0 }; struct ble_store_value_sec v; int rc = ble_gap_conn_find(conn, &d2);
      if (!rc) { k.peer_addr = d2.peer_id_addr; rc = ble_store_read_peer_sec(&k, &v); }
      ESP_LOGI(T, "RESULT sc-pairing: %s (LE Secure Connections %s, store rc=%d)", rc == 0 && v.sc ? "PASS" : "FAIL", rc == 0 && v.sc ? "used" : "NOT used", rc); }
    do_reads("encrypted", 20);
    longwrite("long-write-enc", 240);
    tput("tput-enc", 60, 240);

    enc_done = false;
    ESP_LOGI(T, "REQUEST re-encrypt (pause + restart), rc=%d", ble_gap_security_initiate(conn));
    for (int i = 0; i < 100 && !enc_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(T, "RESULT re-encryption: %s", enc_done ? "encrypted" : "NOT encrypted");
    do_reads("re-encrypted", 5);
#endif
    hold("final", 45);   // long enough for the S3 to send LL_PING_REQ (authenticated payload timeout 30 s)
    do_reads("final", 3);
#if BENCH_ENC
    priv_stage = true;   /* the bond now holds the C3's IRK and ours (identity key distribution): leave, then come back with an RPA */
    ESP_LOGI(T, "PRIVACY: terminate, rc=%d", ble_gap_terminate(conn, 0x13));
#else
    ble_gap_terminate(conn, 0x13);
#endif
    vTaskDelete(NULL);
}

/* After the reconnect: the C3 should have resolved our RPA against the IRK it stored and found the bond, so encryption starts from the LTK */
static void priv_task(void *p)
{
    vTaskDelay(pdMS_TO_TICKS(500));
    ble_gattc_exchange_mtu(conn, NULL, NULL);   /* a fresh link starts at ATT MTU 23, which cuts the 30-octet value */
    vTaskDelay(pdMS_TO_TICKS(1000));
    struct ble_gap_conn_desc d; ble_gap_conn_find(conn, &d);
    ESP_LOGI(T, "PRIVACY: our ota addr type %d, peer ota addr type %d, peer id type %d", d.our_ota_addr.type, d.peer_ota_addr.type, d.peer_id_addr.type);
    enc_done = false;
    ESP_LOGI(T, "PRIVACY: security initiate rc=%d", ble_gap_security_initiate(conn));
    for (int i = 0; i < 100 && !enc_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    ble_gap_conn_find(conn, &d);
    ESP_LOGI(T, "RESULT privacy: reconnected with our RPA (own type %d), encryption %s, bonded=%d", d.our_ota_addr.type, enc_done ? "restored from the stored key" : "NOT restored", d.sec_state.bonded);
    do_reads("privacy", 5);
    priv_stage = false;
    ble_gap_terminate(conn, 0x13);
    vTaskDelete(NULL);
}
#endif


/* ---- advertising stages (the C3 is told which mode to advertise in by a write to the bench characteristic; see nimble-peripheral) ---- */
static int gap_ev(struct ble_gap_event *ev, void *arg);
static void observe(int ms, bool active)
{
    for (int i = 0; i < 5; i++) obs_n[i] = 0;
    obs_sr_ok = obs_dir_me = obs_dir_other = 0; obs_on = true;
    struct ble_gap_disc_params p = { .passive = !active, .filter_duplicates = 0 };
    ble_gap_disc(BLE_OWN_ADDR_PUBLIC, ms, &p, gap_ev, NULL);
    vTaskDelay(pdMS_TO_TICKS(ms + 300));
    obs_on = false;
}
/* try to connect for up to `ms`; true if a link came up */
static bool try_connect(int ms)
{
    stage_conn = -1; dropped_ms = -1;
    if (ble_gap_connect(BLE_OWN_ADDR_PUBLIC, &obs_addr, ms, &CP, gap_ev, NULL)) { return false; }
    for (int i = 0; i < (ms + 1500) / 50 && stage_conn < 0; i++) vTaskDelay(pdMS_TO_TICKS(50));
    if (stage_conn < 0) { ble_gap_conn_cancel(); }
    return stage_conn == 0;
}
static void drop_link(void)
{
    if (conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, 0x13);
    for (int i = 0; i < 100 && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(50));
}
static bool stage_read(void)   /* one plain read on the live link */
{
    rd3_len = 0; ble_gattc_read(conn, vhandle, on_read3, NULL);   /* any value: the ATT MTU is still 23 on a fresh link */
    for (int i = 0; i < 60 && !rd3_len && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(50));
    return rd3_len > 0;
}
static void adv_stage(const char *tag, uint8_t mode)
{
    uint8_t cmd[2] = { 'A', mode };
    { struct ble_gap_conn_desc d; if (ble_gap_conn_find(conn, &d) == 0) my_addr = d.our_id_addr; }   /* the address the C3 aims directed advertising at */
    int rc = ble_gattc_write_flat(conn, v3, cmd, 2, NULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(500));
    if (mode == 3) { for (int i = 0; i < 5; i++) obs_n[i] = 0; obs_dir_me = obs_dir_other = 0; obs_on = true; struct ble_gap_disc_params p = { .passive = 1 }; ble_gap_disc(BLE_OWN_ADDR_PUBLIC, 3000, &p, gap_ev, NULL); }   /* the high duty window is 1.28 s: scan from before the link ends */
    drop_link();
    bool conn_ok = false, link_ok = false; int64_t held_ms = 0;
    switch (mode) {
    case 1: case 8: observe(3000, true); break;                    /* scannable: active scan gets SCAN_RSP */
    case 2: observe(3000, true); break;                            /* non-scannable: no SCAN_RSP to an active scan */
    case 3: vTaskDelay(pdMS_TO_TICKS(3300)); obs_on = false; break;
    case 4: case 5: observe(2500, false); break;
    default: break;
    }
    if (mode == 1 || mode == 2 || mode == 5 || mode == 6) { conn_ok = try_connect(mode == 6 ? 3000 : 2500); if (conn_ok && mode == 6) { vTaskDelay(pdMS_TO_TICKS(6000)); held_ms = dropped_ms; } }
    if (mode == 4 || mode == 7) { conn_ok = try_connect(8000); link_ok = conn_ok && stage_read(); }
    if (mode == 3) { conn_ok = false; }
    /* verdicts: what the stock controller above us can see of the C3's advertising mode. A directed event aimed at someone else is dropped by the
     * initiator's own controller, so "direct-other" only shows that nothing connectable was on air; the target is shown by direct-low connecting. */
    int ind = obs_n[0], dir = obs_n[1], scan = obs_n[2], nonc = obs_n[3], rsp = obs_n[4]; bool ok = false;
    switch (mode) {
    case 1: ok = scan > 0 && ind == 0 && dir == 0 && rsp > 0 && obs_sr_ok == rsp && !conn_ok; break;
    case 2: ok = nonc > 0 && ind + dir + scan == 0 && rsp == 0 && !conn_ok; break;
    case 3: ok = dir > 0; break;
    case 4: ok = dir > 0 && conn_ok && link_ok; break;
    case 5: ok = dir == 0 && !conn_ok; break;
    case 6: ok = !conn_ok; break;
    case 7: ok = conn_ok && link_ok; break;
    case 8: ok = ind > 0 && rsp > 0 && obs_sr_ok == rsp; break;
    }
    ESP_LOGI(T, "RESULT adv-%s: %s (ind=%d direct=%d scan_ind=%d nonconn=%d scan_rsp=%d rsp_data_ok=%d connect=%s read=%s status=%d)", tag, ok ? "PASS" : "FAIL", ind, dir, scan, nonc, rsp, obs_sr_ok, conn_ok ? "yes" : "no", link_ok ? "ok" : "no", stage_conn);
    (void)rc; (void)held_ms;
    drop_link();
    for (int i = 0; i < 40 && conn == BLE_HS_CONN_HANDLE_NONE; i++) { if (try_connect(2000)) { break; } vTaskDelay(pdMS_TO_TICKS(500)); }   /* the stage times out after 14 s at the C3 */
}

/* First connection with a resolvable private address of ours (no bond, so the C3 cannot resolve it): pair with Secure Connections
 * Just Works, no bonding, and read over the encrypted link. */
static void rpa_first(void)
{
    drop_link();
    /* The S3 controller uses an RPA only for a peer in its resolving list: put the C3 there with a zero peer IRK (it has none) and an IRK of ours */
    uint8_t rl[39] = { 0 }; memcpy(rl + 1, obs_addr.val, 6); for (int i = 0; i < 16; i++) rl[23 + i] = (uint8_t)esp_random();
    int rc = ble_hs_hci_cmd_tx(0x2000 | 0x27, rl, sizeof rl, NULL, 0);
    uint8_t on = 1; rc |= ble_hs_hci_cmd_tx(0x2000 | 0x2d, &on, 1, NULL, 0) << 8;
    uint8_t kd_o = ble_hs_cfg.sm_our_key_dist, kd_t = ble_hs_cfg.sm_their_key_dist, bond = ble_hs_cfg.sm_bonding;
    ble_hs_cfg.sm_bonding = 0; ble_hs_cfg.sm_our_key_dist = 0; ble_hs_cfg.sm_their_key_dist = 0;
    enc_done = false; stage_conn = -1;
    int rc2 = ble_gap_connect(BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT, &obs_addr, 4000, &CP, gap_ev, NULL);
    for (int i = 0; i < 100 && stage_conn < 0; i++) vTaskDelay(pdMS_TO_TICKS(50));
    bool up = stage_conn == 0, enc = false, rd = false; int own_type = -1;
    if (up) {
        struct ble_gap_conn_desc d; ble_gap_conn_find(conn, &d); own_type = d.our_ota_addr.type;
        ble_gap_security_initiate(conn);
        for (int i = 0; i < 100 && !enc_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
        enc = enc_done; rd = stage_read();
    }
    ESP_LOGI(T, "RESULT rpa-first: %s (resolving list rc=0x%x, connect rc=%d, own address type %d, pairing %s, encrypted read %s)", up && enc && rd && own_type == 1 ? "PASS" : "FAIL", rc, rc2, own_type, enc ? "ok" : "FAILED", rd ? "ok" : "FAILED");
    ble_hs_cfg.sm_bonding = bond; ble_hs_cfg.sm_our_key_dist = kd_o; ble_hs_cfg.sm_their_key_dist = kd_t;
    drop_link();
    on = 0; ble_hs_hci_cmd_tx(0x2000 | 0x2d, &on, 1, NULL, 0);   /* leave the controller as the later stages expect it: no list entry, resolution off */
    ble_hs_hci_cmd_tx(0x2000 | 0x28, rl, 7, NULL, 0);
    for (int i = 0; i < 40 && conn == BLE_HS_CONN_HANDLE_NONE; i++) { if (try_connect(2000)) { break; } vTaskDelay(pdMS_TO_TICKS(500)); }
}
static void adv_stages(void)
{
    obs_addr = peer_id; 
    stage_phase = true;
    rpa_first();
    static const char *N[] = { "", "scan-ind", "nonconn", "direct-high", "direct-low", "direct-other", "filter-deny", "filter-allow", "ind-scan-rsp" };
    for (uint8_t m = 1; m <= 8; m++) { if (conn == BLE_HS_CONN_HANDLE_NONE) break; adv_stage(N[m], m); }
    stage_phase = false;
}

static int gap_ev(struct ble_gap_event *ev, void *arg)
{
    struct ble_gap_conn_desc d;
    switch (ev->type) {
    case BLE_GAP_EVENT_DISC: {
        struct ble_hs_adv_fields f;
        if (obs_on) {   /* advertising stages: count what the C3 sends, connect to nothing */
            if (!memcmp(ev->disc.addr.val, obs_addr.val, 6) && ev->disc.event_type < 5) {
                obs_n[ev->disc.event_type]++;
                if (ev->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND) { if (!memcmp(ev->disc.direct_addr.val, my_addr.val, 6)) { obs_dir_me++; } else { obs_dir_other++; } }
                if (ev->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP && ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data) == 0 && f.name_len == 10 && !memcmp(f.name, "SCANRSP-OK", 10)) { obs_sr_ok++; }
            }
            return 0;
        }
        if (ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data) == 0 &&
            f.name_len == 14 && memcmp(f.name, "OPENBLE-NIMBLE", 14) == 0) {
            ble_gap_disc_cancel();
            ESP_LOGI(T, "FOUND rssi %d, connecting", ev->disc.rssi);
            if (!peer_id.val[0] && !peer_id.val[1]) { peer_id = ev->disc.addr; }   /* first sight: public, so this is the identity */
            ble_gap_connect(priv_stage ? BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT : BLE_OWN_ADDR_PUBLIC, priv_stage ? &peer_id : &ev->disc.addr, 5000, &CP, gap_ev, NULL);   /* with an RPA of ours the peer is named by identity: the controllers resolve each other's RPA against the bond */
        }
        return 0; }
    case BLE_GAP_EVENT_CONNECT:
        if (stage_phase) { stage_conn = ev->connect.status; if (!ev->connect.status) { conn = ev->connect.conn_handle; conn_at = esp_timer_get_time(); } return 0; }
        if (ev->connect.status) { ESP_LOGW(T, "connect failed %d", ev->connect.status); scan(); return 0; }
        conn = ev->connect.conn_handle; ble_gap_conn_find(conn, &d);
        ESP_LOGI(T, "CONNECTED itvl=%u lat=%u to=%u", d.conn_itvl, d.conn_latency, d.supervision_timeout);
#ifndef BENCH_PHYPROBE
        if (priv_stage) { xTaskCreate(priv_task, "p", 4096, NULL, 5, NULL); return 0; }
#endif
        xTaskCreate(test_task, "t", 4096, NULL, 5, NULL);
        return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(T, "ENC_CHANGE status=%d", ev->enc_change.status);
        if (ev->enc_change.status == 0) { ble_gap_conn_find(ev->enc_change.conn_handle, &d); ESP_LOGI(T, "encrypted=%d authenticated=%d key_size=%d", d.sec_state.encrypted, d.sec_state.authenticated, d.sec_state.key_size); enc_done = true; }
        return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {   /* the peer lost its key: forget ours and pair again */
        ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d); ble_store_util_delete_peer(&d.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY; }
    case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
        ESP_LOGI(T, "PHY_UPDATE status=%d tx=%d rx=%d", ev->phy_updated.status, ev->phy_updated.tx_phy, ev->phy_updated.rx_phy);
#ifdef BENCH_PHYPROBE
        phy_done = ev->phy_updated.status;
#endif
        return 0;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        int64_t t = esp_timer_get_time(); if (!rx_t0) rx_t0 = t; rx_t1 = t;
        { uint8_t ix[2] = { 0xff, 0xff }; os_mbuf_copydata(ev->notify_rx.om, 0, 2, ix); if (rx_n < 160) { rx_idx[rx_n] = (uint16_t)(ix[0] | ix[1] << 8); rx_us[rx_n] = (uint32_t)t; } }
        rx_n++; rx_bytes += OS_MBUF_PKTLEN(ev->notify_rx.om);
        return 0; }
    case BLE_GAP_EVENT_DATA_LEN_CHG:
        ESP_LOGI(T, "DATA_LEN_CHG");
        return 0;
    case BLE_GAP_EVENT_CONN_UPDATE:
        ble_gap_conn_find(ev->conn_update.conn_handle, &d);
        ESP_LOGI(T, "CONN_UPDATE status=%d itvl=%u to=%u", ev->conn_update.status, d.conn_itvl, d.supervision_timeout);
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGW(T, "DISCONNECT reason=0x%x", ev->disconnect.reason); conn = BLE_HS_CONN_HANDLE_NONE;
        if (stage_phase) { dropped_ms = (esp_timer_get_time() - conn_at) / 1000; return 0; }
        if (priv_stage) { vTaskDelay(pdMS_TO_TICKS(300)); scan(); }
#ifdef BENCH_PHYPROBE
        vTaskDelay(pdMS_TO_TICKS(300)); scan();
#endif
        return 0;
    }
    return 0;
}

static void scan(void)
{
    struct ble_gap_disc_params p = { .passive = 1, .filter_duplicates = 0 };
    ble_gap_disc(priv_stage ? BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT : BLE_OWN_ADDR_PUBLIC, BLE_HS_FOREVER, &p, gap_ev, NULL);   /* an RPA of ours also lets our controller resolve the C3's */
}
static void synced(void) { ESP_LOGI(T, "synced, scanning"); scan(); }
static void host_task(void *p) { nimble_port_run(); nimble_port_freertos_deinit(); }

void app_main(void)
{
    nvs_flash_init();
    ESP_LOGI(T, "bench cfg: itvl=%d (x1.25 ms) enc=%d adv=%d", BENCH_ITVL, BENCH_ENC, BENCH_ADV);   /* the compiled variant, for the logs */
    nimble_port_init();
    ble_hs_cfg.sync_cb = synced;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT; ble_hs_cfg.sm_bonding = 1; ble_hs_cfg.sm_mitm = 0; ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID; ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    nimble_port_freertos_init(host_task);
}
