/* Scripted NimBLE central for the ESP32-C6 (ESP-IDF 5.4.4): runs one conformance sequence against the DUT at PEER_ADDR and
 * prints one machine-readable line per step:  "@@ <step> <ok|fail|info> key=value ..."  (parsed by tools/silicon_conformance.py).
 * Phase 1 ends with "@@ ready_for_reset"; the host then resets this board mid-link (central goes silent, CON-17) and phase 2
 * (flag in NVS) scans for the DUT again, reconnects and finishes. */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_hs_hci.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "store/config/ble_store_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ble_hs_priv.h"
#include "esp_bt.h"

#define SAY(step, st, ...) do { printf("@@ %s %s ", step, st); printf(__VA_ARGS__); printf("\n"); } while (0)
#define MS(x) pdMS_TO_TICKS(x)
#ifndef BENCH_MODE
#define BENCH_MODE 0    /* 0 = the scripted conformance sequence; 1 = connect stress (#153); 2 = traffic (#154); 3 = probes (CSA#1, PHY, interval, encryption);
                           4 = short links at low TX power; 6 = notification flood, terminate, reconnect at once (E238) */
#endif
#ifndef BENCH_ITVL
#define BENCH_ITVL 24   /* 30 ms, 1.25 ms units */
#endif
#ifndef BENCH_TXP
#define BENCH_TXP -1    /* >= 0: esp_power_level_t for the central's own TX power (more loss at the DUT) */
#endif
#ifndef BENCH_SECS
#define BENCH_SECS 300
#endif
#ifndef BENCH_CONNSECS
#define BENCH_CONNSECS 60   /* traffic mode: seconds per link; with BENCH_TXP=99 each link uses the next TX power of txp_sweep[] */
#endif
#ifndef BENCH_NOCSA1
#define BENCH_NOCSA1 0   /* probe mode: 1 = skip the five CSA#1 links (a DUT that is silent on them is then probed on CSA#2 links only) */
#endif
static int cur_itvl = BENCH_ITVL, cur_sup = 400;
#define ITVL cur_itvl
#define SUP_TO 400      /* 4 s supervision timeout: keeps the CON-17 wait short */

extern void ble_store_config_init(void);
/* Espressif vendor HCI command "set channel selection algorithm" (needs CONFIG_BT_NIMBLE_VS_SUPPORT): 0 = CSA#1, 1 = CSA#2 */
extern int ble_gap_set_chan_select(uint8_t select);
static ble_addr_t peer;
static uint8_t own_type;
static volatile uint16_t conn = BLE_HS_CONN_HANDLE_NONE;
static volatile int connect_status = -1, disc_reason = -1, upd_status = -1, enc_status = -1, mtu_val = 0, dl_flag = 0, read_ok, read_bad, read_done;
static volatile int dl_tx, dl_txt, dl_rx, dl_rxt, scan_done;
static volatile int adv_n; static volatile int64_t adv_t[600]; static volatile int adv_rssi, adv_type, adv_len;
static volatile bool found;
static char name[40];
static volatile int vh, notif_n, rd_len; static uint8_t rd_buf[260];
static const ble_uuid128_t BENCH_CHR = BLE_UUID128_INIT(0x03,0,0,0,0,0,0,0,0,0x65,0x6c,0x62,0x6e,0x65,0x70,0x6f);   /* the DUT's read/write/notify test characteristic */
static int phase2;

static int gap_cb(struct ble_gap_event *ev, void *arg);

static bool wait_for(volatile int *f, int want_not, int ms)   /* true once *f != want_not */
{
    for (int t = 0; t < ms; t += 20) { if (*f != want_not) return true; vTaskDelay(MS(20)); }
    return *f != want_not;
}

static int gap_cb(struct ble_gap_event *ev, void *arg)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_DISC:
        if (!memcmp(ev->disc.addr.val, peer.val, 6)) {
            if (adv_n < 600) adv_t[adv_n] = esp_timer_get_time();
            adv_n++; adv_rssi = ev->disc.rssi; adv_type = ev->disc.event_type; adv_len = ev->disc.length_data; found = true;
        }
        break;
    case BLE_GAP_EVENT_DISC_COMPLETE: scan_done = 1; break;
    case BLE_GAP_EVENT_CONNECT:
        connect_status = ev->connect.status;
        if (ev->connect.status == 0) conn = ev->connect.conn_handle;
        break;
    case BLE_GAP_EVENT_DISCONNECT: conn = BLE_HS_CONN_HANDLE_NONE; disc_reason = ev->disconnect.reason; break;
    case BLE_GAP_EVENT_CONN_UPDATE: upd_status = ev->conn_update.status; break;
    case BLE_GAP_EVENT_ENC_CHANGE: enc_status = ev->enc_change.status; break;
    case BLE_GAP_EVENT_NOTIFY_RX: notif_n++; break;
    case BLE_GAP_EVENT_MTU: mtu_val = ev->mtu.value; break;
    case BLE_GAP_EVENT_DATA_LEN_CHG:
        dl_tx = ev->data_len_chg.max_tx_octets; dl_txt = ev->data_len_chg.max_tx_time;
        dl_rx = ev->data_len_chg.max_rx_octets; dl_rxt = ev->data_len_chg.max_rx_time; dl_flag = 1; break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc d; ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d); ble_store_util_delete_peer(&d.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY; }
    default: break;
    }
    return 0;
}

static void scan_start(int ms, bool passive)
{
    struct ble_gap_disc_params p = { .itvl = 0xA0, .window = 0xA0, .passive = passive, .filter_duplicates = 0 };
    adv_n = 0; found = false; scan_done = 0;
    int rc = ble_gap_disc(own_type, ms, &p, gap_cb, NULL);
    if (rc) SAY("scan", "fail", "rc=%d", rc);
}

static int do_connect(int timeout_ms)
{
    struct ble_gap_conn_params cp = { .scan_itvl = 0x10, .scan_window = 0x10, .itvl_min = ITVL, .itvl_max = ITVL, .latency = 0, .supervision_timeout = cur_sup };
    connect_status = -1; disc_reason = -1;
    int rc = ble_gap_connect(own_type, &peer, timeout_ms, &cp, gap_cb, NULL);
    if (rc) return -1000 - rc;
    if (!wait_for(&connect_status, -1, timeout_ms + 2000)) { ble_gap_conn_cancel(); return -2000; }
    return connect_status;
}

static void conn_info(const char *step)
{
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d)) { SAY(step, "info", "no_conn=1"); return; }
    SAY(step, "info", "itvl=%d latency=%d sup_to=%d enc=%d", d.conn_itvl, d.conn_latency, d.supervision_timeout, d.sec_state.encrypted);
}

/* hold the link for s seconds; false if it dropped (reports reason) */
static bool hold(const char *step, int s)
{
    for (int i = 0; i < s * 10 && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(MS(100));
    bool ok = conn != BLE_HS_CONN_HANDLE_NONE;
    if (ok) SAY(step, "ok", "held_s=%d", s); else SAY(step, "fail", "link_lost reason=0x%x held_lt_s=%d", disc_reason, s);
    return ok;
}

static int read_cb(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    if (e->status == 0 && a) {
        uint16_t n = 0; ble_hs_mbuf_to_flat(a->om, name, sizeof name - 1, &n); name[n] = 0; read_ok++;
    } else if (e->status != BLE_HS_EDONE) read_bad++;
    if (e->status != 0) read_done = 1;
    return 0;
}

static int chr_cb(uint16_t c, const struct ble_gatt_error *e, const struct ble_gatt_chr *chr, void *arg)
{
    static char list[400];
    if (e->status == 0 && chr) {
        char u[BLE_UUID_STR_LEN]; int l = strlen(list);
        snprintf(list + l, sizeof list - l, "%s:0x%02x;", ble_uuid_to_str(&chr->uuid.u, u), chr->properties);
    } else { SAY("gatt_chrs", "info", "list=%s", list[0] ? list : "none"); read_done = 1; }
    return 0;
}

static int bench_chr_cb(uint16_t c, const struct ble_gatt_error *e, const struct ble_gatt_chr *chr, void *arg)
{
    if (e->status == 0 && chr) vh = chr->val_handle; else read_done = 1;
    return 0;
}
static int rd_cb(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    uint16_t n = 0; if (e->status == 0 && a) ble_hs_mbuf_to_flat(a->om, rd_buf, sizeof rd_buf, &n); rd_len = e->status ? -1 : n; return 0;
}

static volatile int rd_done, write_done;
static int rd2_cb(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    uint16_t n = 0; if (e->status == 0 && a) { ble_hs_mbuf_to_flat(a->om, rd_buf, sizeof rd_buf, &n); rd_len = n; }
    rd_done = 1;   /* ble_gattc_read calls back once */
    return 0;
}
static int wr_cb(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg) { write_done = 1; return 0; }

static void gatt_write_notify(void)
{
    vh = 0; read_done = 0;
    int rc = ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &BENCH_CHR.u, bench_chr_cb, NULL);
    if (rc || !wait_for(&read_done, 0, 5000) || !vh) { SAY("gatt_write", "fail", "no_bench_chr rc=%d", rc); return; }
    uint8_t w[200]; int sizes[2] = { 20, 200 };
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < sizes[k]; i++) w[i] = (uint8_t)(i * 7 + sizes[k]);
        rd_len = 0; rc = ble_gattc_write_flat(conn, vh, w, sizes[k], NULL, NULL);
        vTaskDelay(MS(1500));
        int rc2 = ble_gattc_read(conn, vh, rd_cb, NULL);
        for (int i = 0; i < 50 && !rd_len; i++) vTaskDelay(MS(100));
        bool m = rd_len == sizes[k] && !memcmp(rd_buf, w, sizes[k]);
        SAY("gatt_write", m ? "ok" : "fail", "octets=%d write_rc=%d read_rc=%d back=%d", sizes[k], rc, rc2, rd_len);
    }
    uint8_t cccd[2] = { 1, 0 }; rc = ble_gattc_write_flat(conn, vh + 1, cccd, 2, NULL, NULL); vTaskDelay(MS(500));
    uint8_t cmd[5] = { 'N', 10, 0, 20, 0 }; notif_n = 0;
    int rc2 = ble_gattc_write_flat(conn, vh, cmd, 5, NULL, NULL);
    for (int i = 0; i < 50 && notif_n < 10; i++) vTaskDelay(MS(100));
    SAY("gatt_notify", notif_n == 10 ? "ok" : "fail", "received=%d of 10 cccd_rc=%d cmd_rc=%d", notif_n, rc, rc2);
}

static void connected_flow(void)
{
    uint8_t ver = 0; uint16_t comp = 0, sub = 0;
    struct ble_hs_conn *hc; uint32_t feat = 0;
    ble_gap_read_rem_ver_info(conn, &ver, &comp, &sub);
    ble_hs_lock(); hc = ble_hs_conn_find(conn); if (hc) feat = hc->supported_feat; ble_hs_unlock();
    SAY("version", "ok", "ver=%d comp=0x%04x sub=0x%04x", ver, comp, sub);
    SAY("features", "ok", "octets0_3=%02x:%02x:%02x:%02x", (unsigned)(feat & 0xff), (unsigned)((feat >> 8) & 0xff), (unsigned)((feat >> 16) & 0xff), (unsigned)(feat >> 24));
    conn_info("conn_params");

    mtu_val = 0; int rc = ble_gattc_exchange_mtu(conn, NULL, NULL);
    if (rc || !wait_for(&mtu_val, 0, 3000)) SAY("mtu", "fail", "rc=%d", rc); else SAY("mtu", "ok", "mtu=%d", mtu_val);

    /* GATT: discover characteristics, then 20 reads of the GAP device name (0x2A00) */
    read_done = 0; rc = ble_gattc_disc_all_chrs(conn, 1, 0xffff, chr_cb, NULL);
    if (rc || !wait_for(&read_done, 0, 5000)) SAY("gatt_chrs", "fail", "rc=%d", rc);
    read_ok = read_bad = 0; ble_uuid16_t u = BLE_UUID16_INIT(0x2A00);
    for (int i = 0; i < 20 && conn != BLE_HS_CONN_HANDLE_NONE; i++) {
        read_done = 0; rc = ble_gattc_read_by_uuid(conn, 1, 0xffff, &u.u, read_cb, NULL);
        if (rc) { read_bad++; continue; }
        wait_for(&read_done, 0, 2000);
    }
    SAY("gatt_read", read_ok == 20 ? "ok" : "fail", "ok=%d bad=%d name=%s", read_ok, read_bad, name);

    gatt_write_notify();

    /* hold 8 s; the DUT must not advertise while connected (ADV-5): passive scan for it meanwhile */
    scan_start(0, true); vTaskDelay(MS(300)); adv_n = 0;
    bool alive = hold("hold", 8);
    int during = adv_n; ble_gap_disc_cancel();
    SAY("adv_while_connected", "info", "n=%d scanning=1", during);
    if (!alive) return;

    dl_flag = 0; rc = ble_gap_set_data_len(conn, 251, 2120);
    if (rc || !wait_for(&dl_flag, 0, 3000)) SAY("data_len", "fail", "rc=%d no_event=1", rc);
    else SAY("data_len", "ok", "tx=%d/%dus rx=%d/%dus", dl_tx, dl_txt, dl_rx, dl_rxt);

    upd_status = -1;
    struct ble_gap_upd_params up = { .itvl_min = 40, .itvl_max = 40, .latency = 0, .supervision_timeout = SUP_TO };
    rc = ble_gap_update_params(conn, &up);
    if (rc || !wait_for(&upd_status, -1, 5000)) SAY("conn_update", "fail", "rc=%d status=%d", rc, upd_status);
    else { struct ble_gap_conn_desc d; ble_gap_conn_find(conn, &d); SAY("conn_update", upd_status ? "fail" : "ok", "status=%d itvl=%d", upd_status, d.conn_itvl); }
    if (!hold("conn_update_hold", 4)) return;

    uint8_t map[5] = { 0xff, 0x01, 0, 0, 0 };   /* data channels 0-8 only */
    rc = ble_hs_hci_set_chan_class(map);
    SAY("chan_map", rc ? "fail" : "info", "rc=%d map=ch0-8", rc);
    if (!hold("chan_map_hold", 8)) return;

    enc_status = -1; rc = ble_gap_security_initiate(conn);
    if (rc || !wait_for(&enc_status, -1, 15000)) { SAY("enc", "fail", "rc=%d enc_status=%d", rc, enc_status); }
    else { struct ble_gap_conn_desc d; ble_gap_conn_find(conn, &d); SAY("enc", enc_status ? "fail" : "ok", "status=%d encrypted=%d authenticated=%d key_size=%d", enc_status, d.sec_state.encrypted, d.sec_state.authenticated, d.sec_state.key_size); }
    if (enc_status == 0 && !hold("enc_hold", 8)) return;

    int64_t t0 = esp_timer_get_time(); disc_reason = -1;
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    if (!wait_for(&disc_reason, -1, 3000)) SAY("terminate", "fail", "no_disconnect_event=1");
    else SAY("terminate", "ok", "reason=0x%x", disc_reason);

    /* reconnect after our terminate (CON-8): the DUT must advertise again */
    scan_start(15000, true); wait_for((volatile int *)&found, 0, 15000); ble_gap_disc_cancel(); vTaskDelay(MS(100));
    int cs = found ? do_connect(5000) : -3000;
    SAY("reconnect", cs == 0 ? "ok" : "fail", "status=%d ms_since_terminate=%d", cs, (int)((esp_timer_get_time() - t0) / 1000));
    if (cs != 0) return;
    if (!hold("reconnect_hold", 3)) return;

    nvs_handle_t h; nvs_open("c", NVS_READWRITE, &h); nvs_set_u8(h, "ph2", 1); nvs_commit(h); nvs_close(h);
    SAY("ready_for_reset", "info", "conn=%d", conn);
    vTaskDelay(portMAX_DELAY);
}

static void phase2_flow(void)
{
    SAY("boot", "info", "post_reset=1");
    int64_t t0 = esp_timer_get_time();
    scan_start(40000, true); wait_for((volatile int *)&found, 0, 40000); ble_gap_disc_cancel(); vTaskDelay(MS(100));
    SAY("readvertise_seen", found ? "ok" : "fail", "ms_after_boot=%d", (int)((esp_timer_get_time() - t0) / 1000));
    if (!found) return;
    int cs = do_connect(5000);
    SAY("reconnect_after_silence", cs == 0 ? "ok" : "fail", "status=%d", cs);
    if (cs == 0) hold("reconnect_after_silence_hold", 3);
    if (conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    vTaskDelay(MS(500));
    SAY("done", "info", "phase=2");
}


#if BENCH_MODE
static void say_conn(const char *step, int n, int cs, int64_t t0)
{
    SAY(step, cs == 0 ? "ok" : "fail", "n=%d itvl=%d status=%d ms=%d", n, cur_itvl, cs, (int)((esp_timer_get_time() - t0) / 1000));
}
#endif

#if BENCH_MODE == 1
/* #153: connect, hold, terminate, over and over, at several intervals; the sniffer records channel / WinOffset / answer of each link.
 * A link the DUT never answers drops at the 3 s supervision timeout (reason 0x208); one it answers is still up after 5 s. */
static void stress_flow(void)
{
    static const int itvls[] = { 6, 12, 24, 40, 80, 160, 400 };
    cur_sup = 300;
    nvs_handle_t h; uint32_t n = 0; nvs_open("c", NVS_READWRITE, &h); nvs_get_u32(h, "sn", &n);   /* attempt counter survives the restart after a failed attempt */
    for (;; n++) {
        nvs_set_u32(h, "sn", n + 1); nvs_commit(h);
        cur_itvl = itvls[n % 7];
        int64_t t0 = esp_timer_get_time();
        int cs = do_connect(4000);
        say_conn("stress_connect", n, cs, t0);
        if (cs != 0) { SAY("stress_restart", "info", "n=%d", (int)n); vTaskDelay(MS(200)); esp_restart(); }   /* a failed attempt leaves the host busy (rc 14 on the next connect): start clean */
        bool alive = hold("stress_hold", 5);
        if (alive) { ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM); wait_for(&disc_reason, -1, 2000); }
        else SAY("stress_dropped", "info", "n=%d itvl=%d reason=0x%x", (int)n, cur_itvl, disc_reason);
        vTaskDelay(MS(1500));
    }
}
#elif BENCH_MODE == 2
/* #154: one long link with request/response and notification traffic; BENCH_TXP lowers our TX power so frames get lost */
static void traffic_flow(void)
{
    cur_sup = 600;
    static const int txp_sweep[] = { 8, 6, 4, 3, 2 };   /* esp_power_level_t: 8 = 0 dBm, 6 = -6, 4 = -12, 3 = -15, 2 = -18 */
    int64_t t_end = esp_timer_get_time() + (int64_t)BENCH_SECS * 1000000;
    for (int n = 0; esp_timer_get_time() < t_end; n++) {
        int lv = BENCH_TXP == 99 ? txp_sweep[n % 5] : BENCH_TXP;
        if (lv >= 0) { esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, (esp_power_level_t)lv); esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, (esp_power_level_t)lv); esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_SCAN, (esp_power_level_t)lv); }
        SAY("traffic_txp", "info", "n=%d level=%d", n, lv);
        int64_t t0 = esp_timer_get_time(); int64_t t_link = t0 + (int64_t)BENCH_CONNSECS * 1000000;
        int cs = do_connect(5000);
        say_conn("traffic_connect", n, cs, t0);
        if (cs) { vTaskDelay(MS(1000)); continue; }
        vTaskDelay(MS(500));
        mtu_val = 0; ble_gattc_exchange_mtu(conn, NULL, NULL); wait_for(&mtu_val, 0, 3000);
        vh = 0; read_done = 0;
        int rc = ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &BENCH_CHR.u, bench_chr_cb, NULL);
        bool by_name = rc || !wait_for(&read_done, 0, 5000) || !vh;   /* a stock DUT has no bench characteristic: request/response on the GAP device name instead */
        if (by_name) SAY("traffic", "info", "no_bench_chr: reading the GAP device name");
        else {
            uint8_t w[20]; for (int i = 0; i < 20; i++) w[i] = i;
            ble_gattc_write_flat(conn, vh, w, 20, NULL, NULL); vTaskDelay(MS(500));
            uint8_t cccd[2] = { 1, 0 }; ble_gattc_write_flat(conn, vh + 1, cccd, 2, NULL, NULL); vTaskDelay(MS(300));
        }
        int reads = 0, bad = 0;
        while (conn != BLE_HS_CONN_HANDLE_NONE && esp_timer_get_time() < t_end && esp_timer_get_time() < t_link) {
            if (by_name) {
                ble_uuid16_t gn = BLE_UUID16_INIT(0x2A00); int before = read_ok; read_done = 0;
                if (ble_gattc_read_by_uuid(conn, 1, 0xffff, &gn.u, read_cb, NULL)) { bad++; vTaskDelay(MS(50)); continue; }
                for (int i = 0; i < 400 && !read_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(MS(5));
                if (read_ok > before) reads++; else bad++;
                vTaskDelay(MS(5)); continue;
            }
            if (reads % 50 == 49) {   /* ask for 20 notifications of 20 octets; one GATT procedure at a time, NimBLE does not queue them */
                uint8_t cmd[5] = { 'N', 20, 0, 20, 0 }; write_done = 0;
                if (!ble_gattc_write_flat(conn, vh, cmd, 5, wr_cb, NULL)) for (int i = 0; i < 200 && !write_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(MS(5));
            }
            rd_len = 0; rd_done = 0;
            if (ble_gattc_read(conn, vh, rd2_cb, NULL)) { bad++; vTaskDelay(MS(50)); continue; }
            for (int i = 0; i < 400 && !rd_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(MS(5));
            if (rd_len > 0) reads++; else bad++;
            vTaskDelay(MS(5));
            if (reads % 500 == 0 && reads) SAY("traffic_stat", "info", "n=%d reads=%d bad=%d notif=%d", n, reads, bad, notif_n);
        }
        SAY("traffic", conn != BLE_HS_CONN_HANDLE_NONE ? "ok" : "fail", "n=%d reads=%d bad=%d notif=%d reason=0x%x", n, reads, bad, notif_n, disc_reason);
        if (conn != BLE_HS_CONN_HANDLE_NONE) { ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM); wait_for(&disc_reason, -1, 2000); }
    }
    SAY("done", "info", "mode=traffic");
}
#elif BENCH_MODE == 4
/* short links at low TX power, every fifth attempt at full power; ends when the DUT cannot be reached at full power three times in a row */
static void txp(int lv)
{
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, (esp_power_level_t)lv); esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, (esp_power_level_t)lv); esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_SCAN, (esp_power_level_t)lv);
}
static void weak_flow(void)
{
    static const int lvl[] = { 4, 3, 2, 3 };
    cur_itvl = 12; cur_sup = 100; int miss = 0;
    for (int k = 0; miss < 3; k++) {
        bool full = k % 5 == 4 || miss; int lv = full ? 8 : lvl[k % 5];
        txp(lv);
        int cs = do_connect(full ? 4000 : 1200);
        SAY(full ? "check" : "weak", cs == 0 ? "ok" : "fail", "k=%d level=%d status=%d", k, lv, cs);
        if (cs == 0) { vTaskDelay(MS(250)); if (conn != BLE_HS_CONN_HANDLE_NONE) { ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM); wait_for(&disc_reason, -1, 1500); } }
        if (full) miss = cs == 0 ? 0 : miss + 1;
        vTaskDelay(MS(150));
    }
    SAY("done", "info", "mode=weak: DUT not reachable in 3 tries at full power");
}
#elif BENCH_MODE == 6
/* many notification requests, terminate while they run, reconnect at once */
static void flood_flow(void)
{
    cur_itvl = 12; int miss = 0;
    for (int k = 0; miss < 4 && k < 60; k++) {
        int64_t t0 = esp_timer_get_time(); int cs = do_connect(4000); miss = cs ? miss + 1 : 0;
        SAY("flood_connect", cs == 0 ? "ok" : "fail", "k=%d status=%d ms=%d", k, cs, (int)((esp_timer_get_time() - t0) / 1000));
        if (cs) continue;
        vh = 0; read_done = 0; ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &BENCH_CHR.u, bench_chr_cb, NULL); wait_for(&read_done, 0, 3000);
        if (!vh) { SAY("flood", "fail", "k=%d no_chr reason=0x%x", k, disc_reason); if (conn != BLE_HS_CONN_HANDLE_NONE) { ble_gap_terminate(conn, 0x13); wait_for(&disc_reason, -1, 3000); } continue; }
        uint8_t cccd[2] = { 1, 0 }; write_done = 0; ble_gattc_write_flat(conn, vh + 1, cccd, 2, wr_cb, NULL); wait_for(&write_done, 0, 1000);
        uint8_t cmd[5] = { 'N', 200, 0, 20, 0 }; int w = 0;
        for (int i = 0; i < 4 + k % 12; i++) { write_done = 0; if (!ble_gattc_write_flat(conn, vh, cmd, 5, wr_cb, NULL)) { w += wait_for(&write_done, 0, 1000); } }
        vTaskDelay(MS(100 + 37 * (k % 7)));
        int nn = notif_n; ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM); bool d = wait_for(&disc_reason, -1, 4000);
        SAY("flood", "info", "k=%d writes=%d notif=%d ended=%d reason=0x%x", k, w, nn, d, disc_reason);
    }
    SAY("done", "info", "mode=flood miss=%d", miss);
}
#elif BENCH_MODE == 3
/* rows the scripted sequence cannot reach: CSA#1 (CON-18), other intervals and PHY procedure (CON-10/12/15), encrypted traffic (ENC) */
static void probe_flow(void)
{
    cur_sup = 400;
    /* A: five CSA#1 links (ChSel = 0 in the CONNECT_IND), 8 s each */
    int rc = ble_gap_set_chan_select(0); SAY("csa1_set", rc ? "fail" : "ok", "rc=%d", rc);
    for (int k = 0; k < (BENCH_NOCSA1 ? 0 : 5); k++) {
        int cs = do_connect(5000); SAY("csa1_connect", cs == 0 ? "ok" : "fail", "n=%d status=%d itvl=%d", k, cs, cur_itvl);
        if (cs == 0) { hold("csa1_hold", 8); if (conn != BLE_HS_CONN_HANDLE_NONE) { ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM); wait_for(&disc_reason, -1, 2000); } }
        else { vTaskDelay(MS(2000)); }
        vTaskDelay(MS(1500));
    }
    rc = ble_gap_set_chan_select(1); SAY("csa2_set", rc ? "fail" : "ok", "rc=%d", rc);
    vTaskDelay(MS(2000));
    /* B: link at 7.5 ms, interval changes, PHY request, unknown/odd procedures */
    cur_itvl = 6; int cs = do_connect(5000); SAY("b_connect", cs == 0 ? "ok" : "fail", "status=%d itvl=%d", cs, cur_itvl);
    if (cs == 0) {
        hold("b_hold", 4);
        rc = ble_gap_set_prefered_le_phy(conn, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK, 0); SAY("b_phy_req", "info", "rc=%d", rc);
        hold("b_phy_hold", 5);
        uint8_t map[5] = { 0xff, 0xff, 0xff, 0xff, 0x1f };
        rc = ble_hs_hci_set_chan_class(map); SAY("b_chanmap_all", "info", "rc=%d", rc);
        hold("b_chanmap_hold", 5);
        enc_status = -1; rc = ble_gap_security_initiate(conn);
        wait_for(&enc_status, -1, 15000); SAY("b_enc", enc_status == 0 ? "ok" : "fail", "rc=%d status=%d", rc, enc_status);
        if (enc_status == 0) {   /* encrypted traffic: reads for 20 s */
            vh = 0; read_done = 0; ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &BENCH_CHR.u, bench_chr_cb, NULL); wait_for(&read_done, 0, 5000);
            if (vh) { ble_gattc_write_flat(conn, vh, "probe", 5, NULL, NULL); vTaskDelay(MS(500)); }   /* an empty value would count as a failed read */
            int ok = 0, bad = 0;
            for (int64_t e = esp_timer_get_time() + 20000000; esp_timer_get_time() < e && conn != BLE_HS_CONN_HANDLE_NONE;) {
                rd_len = 0; rd_done = 0;
                if (vh && !ble_gattc_read(conn, vh, rd2_cb, NULL)) for (int i = 0; i < 400 && !rd_done && conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(MS(5));
                if (rd_len > 0) ok++; else bad++;
                vTaskDelay(MS(20));
            }
            SAY("b_enc_traffic", bad ? "fail" : "ok", "reads=%d bad=%d conn=%d reason=0x%x", ok, bad, conn != BLE_HS_CONN_HANDLE_NONE, disc_reason);
        }
        /* interval changes last: on our controller the link dies at the instant of 400 -> 8 (E242) */
        static const int upd[] = { 400, 8, 160 };
        for (int i = 0; i < 3 && conn != BLE_HS_CONN_HANDLE_NONE; i++) {
            upd_status = -1; struct ble_gap_upd_params up = { .itvl_min = upd[i], .itvl_max = upd[i], .latency = 0, .supervision_timeout = 600 };
            rc = ble_gap_update_params(conn, &up);
            wait_for(&upd_status, -1, 6000);
            SAY("b_update", upd_status == 0 ? "ok" : "fail", "rc=%d status=%d want=%d", rc, upd_status, upd[i]);
            hold("b_update_hold", 4);
        }
        if (conn != BLE_HS_CONN_HANDLE_NONE) { ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM); wait_for(&disc_reason, -1, 2000); }
    }
    SAY("done", "info", "mode=probe");
}
#endif

static void test_task(void *p)
{
    vTaskDelay(MS(500));
    ble_store_clear();
#if BENCH_TXP >= 0 && BENCH_TXP != 99
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, (esp_power_level_t)BENCH_TXP);
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, (esp_power_level_t)BENCH_TXP);
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_SCAN, (esp_power_level_t)BENCH_TXP);
#endif
#if BENCH_MODE == 1
    SAY("boot", "info", "mode=stress peer=%s", PEER_ADDR); stress_flow();
#elif BENCH_MODE == 2
    SAY("boot", "info", "mode=traffic itvl=%d txp=%d secs=%d peer=%s", BENCH_ITVL, BENCH_TXP, BENCH_SECS, PEER_ADDR); traffic_flow(); vTaskDelay(portMAX_DELAY);
#elif BENCH_MODE == 4
    SAY("boot", "info", "mode=weak"); weak_flow(); vTaskDelay(portMAX_DELAY);
#elif BENCH_MODE == 6
    SAY("boot", "info", "mode=flood"); flood_flow(); vTaskDelay(portMAX_DELAY);
#elif BENCH_MODE == 3
    SAY("boot", "info", "mode=probe peer=%s", PEER_ADDR); probe_flow(); vTaskDelay(portMAX_DELAY);
#endif
    if (phase2) { phase2_flow(); vTaskDelay(portMAX_DELAY); }
    SAY("boot", "info", "peer=%s", PEER_ADDR);

    /* ADV-1/2/4: passive scan, every report timestamped on the host (esp_timer); gaps are host-timestamp based */
    scan_start(8000, true); wait_for(&scan_done, 0, 10000);
    SAY("scan", found ? "ok" : "fail", "reports=%d adv_type=%d adv_data_len=%d rssi=%d", adv_n, adv_type, adv_len, adv_rssi);
    char *g = malloc(5000); int l = 0; g[0] = 0;
    for (int i = 1; i < adv_n && i < 600 && l < 4900; i++) l += snprintf(g + l, 5000 - l, "%d,", (int)(adv_t[i] - adv_t[i - 1]));
    SAY("adv_gaps_us", "info", "%s", g); free(g);
    if (!found) { SAY("abort", "fail", "dut_not_seen=1"); vTaskDelay(portMAX_DELAY); }

    int64_t t0 = esp_timer_get_time();
    int cs = do_connect(8000);
    SAY("connect", cs == 0 ? "ok" : "fail", "status=%d handle=%d ms=%d", cs, conn, (int)((esp_timer_get_time() - t0) / 1000));
    if (cs == 0) connected_flow();
    SAY("abort", "info", "sequence_ended_early=1");
    vTaskDelay(portMAX_DELAY);
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0); ble_hs_id_infer_auto(0, &own_type);
    xTaskCreate(test_task, "test", 6144, NULL, 5, NULL);
}

void app_main(void)
{
    nvs_flash_init();
    nvs_handle_t h; uint8_t v = 0; nvs_open("c", NVS_READWRITE, &h);
    nvs_get_u8(h, "ph2", &v); phase2 = v; if (v) { nvs_set_u8(h, "ph2", 0); nvs_commit(h); } nvs_close(h);
    unsigned a[6]; sscanf(PEER_ADDR, "%x:%x:%x:%x:%x:%x", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]);
    peer.type = BLE_ADDR_PUBLIC; for (int i = 0; i < 6; i++) peer.val[5 - i] = a[i];
    nimble_port_init();
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT; ble_hs_cfg.sm_bonding = 0; ble_hs_cfg.sm_mitm = 0; ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();
    nimble_port_freertos_init((void (*)(void *))nimble_port_run);
}
