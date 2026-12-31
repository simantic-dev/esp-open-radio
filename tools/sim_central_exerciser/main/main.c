// SPDX-License-Identifier: MIT
// Copyright 2026 The esp-open-radio contributors
// A NimBLE central that exercises one peripheral. One task runs the steps in order; every step prints "EX: <step> rc=<code>".
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#ifdef OPENBLE
#include "esp_mac.h"
#include "blecore_nimble.h"
#endif

#define DONE BIT0
#define LOST BIT1
#define STEP_MS 10000
#define NO_ANSWER (-1)
#define MAX_SVC 16
#define MAX_CHR 48
#define LONG_LEN 300

void ble_store_config_init(void);

static EventGroupHandle_t s_ev;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static int s_status, s_seen, s_rx_ntf, s_rx_ind;
static uint8_t s_own_type;
static ble_addr_t s_peer;
static struct ble_gatt_svc s_svc[MAX_SVC];
static struct { struct ble_gatt_chr c; uint16_t end, cccd; } s_chr[MAX_CHR];
static int s_nsvc, s_nchr;

static void done(int status) { s_status = status; xEventGroupSetBits(s_ev, DONE); }

/* The result of a started procedure: its start code, its completion status, the disconnect, or no answer. */
static int wait_done(int rc)
{
    if (rc) { return rc; }
    EventBits_t b = xEventGroupWaitBits(s_ev, DONE | LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(STEP_MS));
    if (b & DONE) { return s_status; }
    return (b & LOST) ? BLE_HS_ENOTCONN : NO_ANSWER;
}
#define STEP(call) (xEventGroupClearBits(s_ev, DONE), wait_done(call))

/* Which address the link reports (over the air, identity) and whether a bond is stored for it. */
static void print_peer(void)
{
    struct ble_gap_conn_desc d;
    struct ble_store_value_sec sec;
    struct ble_store_key_sec key = { 0 };
    if (ble_gap_conn_find(s_conn, &d)) { return; }
    key.peer_addr = d.peer_id_addr;
    const uint8_t *o = d.peer_ota_addr.val, *i = d.peer_id_addr.val;
    printf("EX: link peer_ota=%u/..:%02x:%02x:%02x peer_id=%u/..:%02x:%02x:%02x stored_bond=%d\n",
           d.peer_ota_addr.type, o[2], o[1], o[0], d.peer_id_addr.type, i[2], i[1], i[0], !ble_store_read_peer_sec(&key, &sec));
}

static int gap_event(struct ble_gap_event *e, void *arg)
{
    struct ble_gap_conn_desc d;
    switch (e->type) {
    case BLE_GAP_EVENT_DISC:
        if (!ble_addr_cmp(&e->disc.addr, &s_peer)) { s_seen++; }
        break;
    case BLE_GAP_EVENT_CONNECT:
        if (!e->connect.status) { s_conn = e->connect.conn_handle; }
        done(e->connect.status);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        printf("EX: event disconnect reason=%d\n", e->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        xEventGroupSetBits(s_ev, LOST);
        break;
    case BLE_GAP_EVENT_CONN_UPDATE:
        ble_gap_conn_find(e->conn_update.conn_handle, &d);
        printf("EX: event conn_update status=%d itvl=%u latency=%u timeout=%u\n", e->conn_update.status,
               d.conn_itvl, d.conn_latency, d.supervision_timeout);
        done(e->conn_update.status);
        break;
    case BLE_GAP_EVENT_CONN_UPDATE_REQ:
    case BLE_GAP_EVENT_L2CAP_UPDATE_REQ:
        printf("EX: event peer_update_req itvl=%u..%u latency=%u timeout=%u (accepted)\n",
               e->conn_update_req.peer_params->itvl_min, e->conn_update_req.peer_params->itvl_max,
               e->conn_update_req.peer_params->latency, e->conn_update_req.peer_params->supervision_timeout);
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        ble_gap_conn_find(e->enc_change.conn_handle, &d);
        printf("EX: event enc_change status=%d encrypted=%d bonded=%d\n", e->enc_change.status,
               d.sec_state.encrypted, d.sec_state.bonded);
        done(e->enc_change.status);
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        puts("EX: event repeat_pairing (bond deleted, retry)");
        ble_gap_conn_find(e->repeat_pairing.conn_handle, &d);
        ble_store_util_delete_peer(&d.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    case BLE_GAP_EVENT_MTU:
        printf("EX: event mtu=%u\n", e->mtu.value);
        break;
    case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
        printf("EX: event phy status=%d tx=%u rx=%u\n", e->phy_updated.status, e->phy_updated.tx_phy, e->phy_updated.rx_phy);
        done(e->phy_updated.status);
        break;
#ifdef BLE_GAP_EVENT_DATA_LEN_CHG
    case BLE_GAP_EVENT_DATA_LEN_CHG:
        printf("EX: event data_len tx=%u rx=%u\n", e->data_len_chg.max_tx_octets, e->data_len_chg.max_rx_octets);
        break;
#endif
    case BLE_GAP_EVENT_NOTIFY_RX:
        if (!(s_rx_ntf + s_rx_ind)) {
            printf("EX: event first_rx handle=%u len=%u indication=%d\n", e->notify_rx.attr_handle,
                   OS_MBUF_PKTLEN(e->notify_rx.om), e->notify_rx.indication);
        }
        if (e->notify_rx.indication) { s_rx_ind++; } else { s_rx_ntf++; }
        break;
    }
    return 0;
}

static int on_mtu(uint16_t c, const struct ble_gatt_error *err, uint16_t mtu, void *arg) { done(err->status); return 0; }

/* Discovery callbacks: one call per item, then BLE_HS_EDONE. */
static void disc_end(int status) { done(status == BLE_HS_EDONE ? 0 : status); }

static int on_svc(uint16_t c, const struct ble_gatt_error *err, const struct ble_gatt_svc *svc, void *arg)
{
    if (err->status) { disc_end(err->status); return 0; }
    if (s_nsvc < MAX_SVC) { s_svc[s_nsvc++] = *svc; } else { puts("EX: service table full"); }
    return 0;
}

static int on_chr(uint16_t c, const struct ble_gatt_error *err, const struct ble_gatt_chr *chr, void *arg)
{
    if (err->status) { disc_end(err->status); return 0; }
    if (s_nchr < MAX_CHR) {
        s_chr[s_nchr].c = *chr;
        s_chr[s_nchr].end = ((struct ble_gatt_svc *)arg)->end_handle;
        s_chr[s_nchr++].cccd = 0;
    } else { puts("EX: characteristic table full"); }
    return 0;
}

static int on_dsc(uint16_t c, const struct ble_gatt_error *err, uint16_t val, const struct ble_gatt_dsc *dsc, void *arg)
{
    int i = (intptr_t)arg;
    if (err->status) { disc_end(err->status); return 0; }
    if (ble_uuid_u16(&dsc->uuid.u) == 0x2902) { s_chr[i].cccd = dsc->handle; }
    return 0;
}

static int s_read_len;
static int on_read(uint16_t c, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    if (!err->status && attr) { s_read_len = OS_MBUF_PKTLEN(attr->om); }
    done(err->status);
    return 0;
}

static int on_read_long(uint16_t c, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    if (!err->status && attr) { s_read_len += OS_MBUF_PKTLEN(attr->om); return 0; }
    disc_end(err->status);
    return 0;
}

static int on_write(uint16_t c, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    done(err->status);
    return 0;
}

static void discover(void)
{
    s_nsvc = s_nchr = 0;
    int rc = STEP(ble_gattc_disc_all_svcs(s_conn, on_svc, NULL));
    printf("EX: discover_services rc=%d n=%d\n", rc, s_nsvc);
    for (int s = 0; s < s_nsvc; s++) {
        rc = STEP(ble_gattc_disc_all_chrs(s_conn, s_svc[s].start_handle, s_svc[s].end_handle, on_chr, &s_svc[s]));
        char u[BLE_UUID_STR_LEN];
        printf("EX: discover_chrs svc=%s handles=%u..%u rc=%d\n", ble_uuid_to_str(&s_svc[s].uuid.u, u),
               s_svc[s].start_handle, s_svc[s].end_handle, rc);
    }
    for (int i = 0; i < s_nchr; i++) {
        uint16_t val = s_chr[i].c.val_handle;
        uint16_t end = (i + 1 < s_nchr && s_chr[i + 1].end == s_chr[i].end) ? s_chr[i + 1].c.def_handle - 1 : s_chr[i].end;
        rc = 0;
        if (end > val) { rc = STEP(ble_gattc_disc_all_dscs(s_conn, val, end, on_dsc, (void *)(intptr_t)i)); }
        char u[BLE_UUID_STR_LEN];
        printf("EX: chr uuid=%s handle=%u props=0x%02x cccd=%u disc_dscs rc=%d\n", ble_uuid_to_str(&s_chr[i].c.uuid.u, u),
               val, s_chr[i].c.properties, s_chr[i].cccd, rc);
    }
}

static void reads(const char *phase)
{
    for (int i = 0; i < s_nchr; i++) {
        if (!(s_chr[i].c.properties & BLE_GATT_CHR_PROP_READ)) { continue; }
        uint16_t h = s_chr[i].c.val_handle;
        s_read_len = 0;
        int rc = STEP(ble_gattc_read(s_conn, h, on_read, NULL));
        printf("EX: %s read handle=%u rc=%d len=%d\n", phase, h, rc, s_read_len);
        s_read_len = 0;
        rc = STEP(ble_gattc_read_long(s_conn, h, 0, on_read_long, NULL));
        printf("EX: %s read_long handle=%u rc=%d len=%d\n", phase, h, rc, s_read_len);
    }
}

static void writes(const char *phase)
{
    static uint8_t buf[LONG_LEN];
    for (int i = 0; i < LONG_LEN; i++) { buf[i] = i; }
    for (int i = 0; i < s_nchr; i++) {
        uint16_t h = s_chr[i].c.val_handle;
        uint8_t p = s_chr[i].c.properties;
        if (p & BLE_GATT_CHR_PROP_WRITE) {
            int rc = STEP(ble_gattc_write_flat(s_conn, h, buf, 4, on_write, NULL));
            printf("EX: %s write_rsp handle=%u len=4 rc=%d\n", phase, h, rc);
            rc = STEP(ble_gattc_write_long(s_conn, h, 0, ble_hs_mbuf_from_flat(buf, LONG_LEN), on_write, NULL));
            printf("EX: %s write_long handle=%u len=%d rc=%d\n", phase, h, LONG_LEN, rc);
        }
        if (p & BLE_GATT_CHR_PROP_WRITE_NO_RSP) {
            int bad = 0, rc = 0;
            for (int n = 0; n < 8; n++) {   /* a short burst, as a serial-port app sends */
                rc = s_conn == BLE_HS_CONN_HANDLE_NONE ? BLE_HS_ENOTCONN : ble_gattc_write_no_rsp_flat(s_conn, h, buf, 20);
                bad += rc != 0;
            }
            printf("EX: %s write_no_rsp handle=%u len=20 count=8 failed=%d rc=%d\n", phase, h, bad, rc);
        }
    }
}

static void subscribe(const char *phase)
{
    s_rx_ntf = s_rx_ind = 0;
    int subs = 0;
    for (int i = 0; i < s_nchr; i++) {
        uint8_t p = s_chr[i].c.properties & (BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE);
        if (!p) { continue; }
        if (!s_chr[i].cccd) { printf("EX: %s subscribe handle=%u no CCCD\n", phase, s_chr[i].c.val_handle); continue; }
        uint8_t v[2] = { (p & BLE_GATT_CHR_PROP_NOTIFY ? 1 : 0) | (p & BLE_GATT_CHR_PROP_INDICATE ? 2 : 0), 0 };
        int rc = STEP(ble_gattc_write_flat(s_conn, s_chr[i].cccd, v, 2, on_write, NULL));
        printf("EX: %s subscribe handle=%u value=%u rc=%d\n", phase, s_chr[i].c.val_handle, v[0], rc);
        subs++;
    }
    if (subs) {
        xEventGroupWaitBits(s_ev, LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(CONFIG_EX_NOTIFY_MS));
        printf("EX: %s received notifications=%d indications=%d in %d ms rc=%d\n", phase, s_rx_ntf, s_rx_ind,
               CONFIG_EX_NOTIFY_MS, s_conn == BLE_HS_CONN_HANDLE_NONE ? BLE_HS_ENOTCONN : 0);
    } else { printf("EX: %s subscribe none (nothing notifies or indicates)\n", phase); }
}

static void link_updates(void)
{
    struct ble_gap_upd_params u = { .itvl_min = 12, .itvl_max = 12, .latency = 0, .supervision_timeout = 400 };
    printf("EX: conn_update itvl=12 rc=%d\n", STEP(ble_gap_update_params(s_conn, &u)));
    printf("EX: data_len 251/2120 rc=%d\n", ble_gap_set_data_len(s_conn, 251, 2120));
    vTaskDelay(pdMS_TO_TICKS(500));
    printf("EX: phy 2M rc=%d\n", STEP(ble_gap_set_prefered_le_phy(s_conn, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK, 0)));
    u = (struct ble_gap_upd_params){ .itvl_min = 40, .itvl_max = 40, .latency = 4, .supervision_timeout = 500 };
    printf("EX: conn_update itvl=40 latency=4 rc=%d\n", STEP(ble_gap_update_params(s_conn, &u)));
}

/* The label of a phase says what the link really is, not what the step asked for. */
static const char *phase_name(void)
{
    struct ble_gap_conn_desc d;
    return !ble_gap_conn_find(s_conn, &d) && d.sec_state.encrypted ? "enc" : "plain";
}

#ifndef OPENBLE_PROTECTED_READ
#define OPENBLE_PROTECTED_READ 0
#endif

/* Use the same peer for the protected build and its public control. Keep the value off the console. */
static int on_hello(uint16_t c, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    static const char expected[] = "hello from the open controller";
    char value[sizeof expected - 1];
    int len = attr && attr->om ? OS_MBUF_PKTLEN(attr->om) : 0;
    int match = len == sizeof value && !os_mbuf_copydata(attr->om, 0, len, value)
                && !memcmp(value, expected, sizeof value);
    struct ble_gap_conn_desc d;
    const char *phase = ble_gap_conn_find(c, &d) ? "unknown" : (d.sec_state.encrypted ? "enc" : "plain");
    printf("EX: hello %s rc=%d len=%d match=%d\n", phase, err->status, len, match);
    done(err->status);
    return 0;
}

static void check_hello(void)
{
    static const ble_uuid128_t uuid = BLE_UUID128_INIT(0x02,0,0,0,0,0,0,0,0,0x65,0x6c,0x62,0x6e,0x65,0x70,0x6f);
    if (STEP(ble_gattc_exchange_mtu(s_conn, on_mtu, NULL))) { return; }
    discover();
    for (int i = 0; i < s_nchr; i++) {
        if (ble_uuid_cmp(&s_chr[i].c.uuid.u, &uuid.u)) { continue; }
        uint16_t h = s_chr[i].c.val_handle;
        STEP(ble_gattc_read(s_conn, h, on_hello, NULL));
        int rc = STEP(ble_gap_security_initiate(s_conn));
        printf("EX: secure rc=%d\n", rc);
        if (!rc) {
            STEP(ble_gattc_read(s_conn, h, on_hello, NULL));
            vTaskDelay(pdMS_TO_TICKS(1000));  /* let key distribution finish before disconnect */
        }
        return;
    }
    puts("EX: missing hello characteristic");
}

static void exercise_services(bool bonded)
{
    if (bonded) { printf("EX: encrypt_bonded rc=%d\n", STEP(ble_gap_security_initiate(s_conn))); }
    printf("EX: mtu rc=%d mtu=%u\n", STEP(ble_gattc_exchange_mtu(s_conn, on_mtu, NULL)), ble_att_mtu(s_conn));
    discover();
    const char *phase = phase_name();
    reads(phase);
    writes(phase);
    subscribe(phase);
    link_updates();
    if (!bonded) {
        printf("EX: pair rc=%d\n", STEP(ble_gap_security_initiate(s_conn)));
        phase = phase_name();
        reads(phase);
        writes(phase);
        subscribe(phase);
    }
}

static void one_cycle(int cycle)
{
    xEventGroupClearBits(s_ev, LOST);
    int rc = STEP(ble_gap_connect(s_own_type, &s_peer, STEP_MS - 1000, NULL, gap_event, NULL));
    printf("EX: cycle=%d connect rc=%d\n", cycle, rc);
    if (rc) { ble_gap_conn_cancel(); return; }
    print_peer();
    if (OPENBLE_PROTECTED_READ) { check_hello(); }
    else { exercise_services(cycle > 1); }
    /* the link must still answer at the end of the cycle */
    uint8_t alive = s_conn != BLE_HS_CONN_HANDLE_NONE;
    printf("EX: cycle=%d alive_at_end=%u\n", cycle, alive);
    if (alive) {
        rc = ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
        if (!rc && !(xEventGroupWaitBits(s_ev, LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(STEP_MS)) & LOST)) { rc = NO_ANSWER; }
        printf("EX: cycle=%d disconnect rc=%d\n", cycle, rc);
    }
}

static void exercise(void *arg)
{
    while (!ble_hs_synced()) { vTaskDelay(pdMS_TO_TICKS(10)); }
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_type);
    struct ble_gap_disc_params scan = { .passive = 0 };
    int rc = ble_gap_disc(s_own_type, 1500, &scan, gap_event, NULL);
    vTaskDelay(pdMS_TO_TICKS(1700));
    printf("EX: scan rc=%d peer_reports=%d\n", rc, s_seen);
    for (int c = 1; c <= CONFIG_EX_CYCLES; c++) {
        one_cycle(c);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    puts("EX: done");
    vTaskDelete(NULL);
}

static void on_reset(int reason) { printf("EX: host reset reason=%d\n", reason); }
static void host_task(void *arg) { nimble_port_run(); nimble_port_freertos_deinit(); }

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
#ifdef OPENBLE
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_BT);
    ESP_ERROR_CHECK(blecore_nimble_init(mac));
#endif
    ESP_ERROR_CHECK(nimble_port_init());
    unsigned a[6];
    if (sscanf(CONFIG_EX_PEER_ADDR, "%x:%x:%x:%x:%x:%x", &a[5], &a[4], &a[3], &a[2], &a[1], &a[0]) != 6) {
        puts("EX: bad CONFIG_EX_PEER_ADDR");
        return;
    }
    s_peer.type = BLE_ADDR_PUBLIC;
    for (int i = 0; i < 6; i++) { s_peer.val[i] = a[i]; }
    s_ev = xEventGroupCreate();
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    xTaskCreate(exercise, "exercise", 4096, NULL, 4, NULL);
}
