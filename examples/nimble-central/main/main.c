/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* M11: a stock NimBLE host on the open controller, scanning. Prints every advertising report (address, type, RSSI, data)
 * and a per-source summary every 5 s. Build flags, printed at boot: SCAN_ACTIVE (0 passive, default), SCAN_DUP (filter duplicates),
 * SCAN_FAL (policy 1: only the address given by SCAN_FAL_ADDR, LSB first, public), OPENBLE_EXTADV (host uses the extended scan commands).
 * OPENBLE_CONNECT: connect to "S3-PERIPH" (tools/bench-s3-periph), read characteristic ...0002, hold the link, end it (even runs: we do,
 * odd runs: the S3 does, asked by writing 'D' to ...0003), scan again. Prints connected, read ok, encrypted
 * (ble_gap_security_initiate after the first read), read ok (encrypted), disconnected reason=. */
#include <stdio.h>
#include <string.h>
#include "esp_mac.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "host/ble_store.h"
#include "blecore_nimble.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef SCAN_ACTIVE
#define SCAN_ACTIVE 0
#endif
#ifndef SCAN_DUP
#define SCAN_DUP 0
#endif
#ifndef OPENBLE_CONNECT
#define OPENBLE_CONNECT 0
#endif
#ifndef SCAN_FAL
#define SCAN_FAL 0
#endif
#ifdef OPENBLE_EXTADV
#define EXT 1
#else
#define EXT 0
#endif
static unsigned s_all, s_s3, s_rsp, s_mfg_ok;   /* reports, reports from "S3-PERIPH", scan responses, those carrying 11 22 33 44 */
static uint8_t s_own; static int gap_event(struct ble_gap_event *ev, void *arg); static void scan(void);
#if OPENBLE_CONNECT
static const ble_uuid128_t CHR_UUID = BLE_UUID128_INIT(0x02, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);
static const ble_uuid128_t CHR3_UUID = BLE_UUID128_INIT(0x03, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);
static volatile uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE, s_chr, s_chr3; static volatile int64_t s_end_at; static unsigned s_runs; static bool s_enc;
static int on_read(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    static char v[64]; static uint16_t vn;
    if (e->status == 0 && a) { uint16_t n = OS_MBUF_PKTLEN(a->om); if (vn + n > 63) { n = (uint16_t)(63 - vn); } os_mbuf_copydata(a->om, 0, n, v + vn); vn += n; return 0; }
    if (e->status != BLE_HS_EDONE) { printf("read failed status %d\n", e->status); vn = 0; return 0; }
    v[vn] = 0; vn = 0; printf("read ok%s \"%s\"\n", s_enc ? " (encrypted)" : "", v);
    if (!s_enc) { printf("security initiate rc=%d\n", ble_gap_security_initiate(c)); return 0; }   /* then read again over the encrypted link */
    s_end_at = esp_timer_get_time() + (s_runs == 6 ? 65000000 : 5000000);   /* run 6 holds the link 65 s (supervision check), the others 5 s */
    return 0;
}
static int on_chr(uint16_t c, const struct ble_gatt_error *e, const struct ble_gatt_chr *chr, void *arg)
{
    if (e->status == 0 && chr) {
        if (!ble_uuid_cmp(&chr->uuid.u, &CHR_UUID.u)) { s_chr = chr->val_handle; }
        if (!ble_uuid_cmp(&chr->uuid.u, &CHR3_UUID.u)) { s_chr3 = chr->val_handle; }
        return 0;
    }
    if (!s_chr) { printf("characteristic not found (status %d)\n", e->status); return 0; }
    ble_gattc_read_long(c, s_chr, 0, on_read, NULL);
    return 0;
}
#endif

/* bench: show command completions the host cares about (scan setup) */
static void evt_log(const uint8_t *p, size_t n)
{
    if (p[1] == 0x0e && n >= 7 && (p[4] == 0x41 || p[4] == 0x42 || p[4] == 0x0b || p[4] == 0x0c) && p[5] == 0x20) { printf("hci cc op 20%02x status %02x\n", p[4], p[6]); }
}

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    const uint8_t *a, *d; uint8_t len, type; int8_t rssi; int8_t at;
#if OPENBLE_CONNECT
    if (ev->type == BLE_GAP_EVENT_CONNECT) {
        printf("connect status %d\n", ev->connect.status);
        if (ev->connect.status) { scan(); return 0; }
        s_conn = ev->connect.conn_handle; s_chr = s_chr3 = 0; s_enc = false; s_runs++; printf("connected (run %u)\n", s_runs);
        ble_gattc_disc_all_chrs(s_conn, 1, 0xffff, on_chr, NULL);
        return 0;
    }
    if (ev->type == BLE_GAP_EVENT_ENC_CHANGE) {
        if (ev->enc_change.status) { printf("enc change status %d\n", ev->enc_change.status); return 0; }
        printf("encrypted\n"); s_enc = true; ble_gattc_read_long(s_conn, s_chr, 0, on_read, NULL); return 0;
    }
    if (ev->type == BLE_GAP_EVENT_DISCONNECT) { printf("disconnected reason=0x%x\n", ev->disconnect.reason); s_conn = BLE_HS_CONN_HANDLE_NONE; s_end_at = 0; scan(); return 0; }
#endif
    if (ev->type == BLE_GAP_EVENT_DISC) { a = ev->disc.addr.val; at = ev->disc.addr.type; d = ev->disc.data; len = ev->disc.length_data; type = ev->disc.event_type; rssi = ev->disc.rssi; }
#if EXT
    else if (ev->type == BLE_GAP_EVENT_EXT_DISC) { a = ev->ext_disc.addr.val; at = ev->ext_disc.addr.type; d = ev->ext_disc.data; len = ev->ext_disc.length_data; type = (uint8_t)ev->ext_disc.props; rssi = ev->ext_disc.rssi; }
#endif
    else { return 0; }
    s_all++;
    struct ble_hs_adv_fields f; bool named = ble_hs_adv_parse_fields(&f, d, len) == 0 && f.name && ((f.name_len == 9 && !memcmp(f.name, "S3-PERIPH", 9)) || (f.name_len == 14 && !memcmp(f.name, "OPENBLE-NIMBLE", 14)));   /* the stock bench peripheral, or our own examples/nimble-peripheral */
    bool mfg = len >= 6 && !memcmp(d, (const uint8_t[]){ 5, 0xff, 0x11, 0x22, 0x33, 0x44 }, 6);
    if (named) { s_s3++; }
#if OPENBLE_CONNECT
    if (named && s_conn == BLE_HS_CONN_HANDLE_NONE && ble_gap_disc_active()) {
        ble_addr_t peer = { .type = at }; memcpy(peer.val, a, 6);
        ble_gap_disc_cancel();
        printf("connect rc=%d\n", ble_gap_connect(s_own, &peer, 10000, NULL, gap_event, NULL));
        return 0;
    }
#endif
    if (mfg) { s_mfg_ok++; }
    if (named || mfg) {
        printf("RPT %02x:%02x:%02x:%02x:%02x:%02x at%d type%02x rssi %d len %u%s%s data=", a[5], a[4], a[3], a[2], a[1], a[0], at, type, rssi, len, named ? " S3-PERIPH" : "", mfg ? " SCAN_RSP" : "");
        for (unsigned i = 0; i < len; i++) { printf("%02x", d[i]); }
        printf("\n");
    }
    return 0;
}

static void on_sync(void)
{
    ble_hs_id_infer_auto(0, &s_own);
#if SCAN_FAL
    static const uint8_t FAL[6] = { SCAN_FAL_ADDR };
    ble_addr_t fa = { .type = 0 }; memcpy(fa.val, FAL, 6);
    printf("fal add rc=%d\n", ble_gap_wl_set(&fa, 1));
#endif
    struct ble_gap_disc_params p = { .itvl = 0x30, .window = 0x30, .filter_policy = SCAN_FAL ? BLE_HCI_SCAN_FILT_USE_WL : BLE_HCI_SCAN_FILT_NO_WL,
                                     .limited = 0, .passive = !SCAN_ACTIVE, .filter_duplicates = SCAN_DUP };
    int rc = ble_gap_disc(s_own, BLE_HS_FOREVER, &p, gap_event, NULL);
    printf("disc rc=%d\n", rc);
}
#if OPENBLE_CONNECT
static void scan(void) { on_sync(); }
#endif
static void host_task(void *arg) { nimble_port_run(); nimble_port_freertos_deinit(); }

void app_main(void)
{
    nvs_flash_init();
    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    printf("=== open-ble nimble-central scan: %02x:%02x:%02x:%02x:%02x:%02x active=%d dup=%d fal=%d ext=%d ===\n", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5], SCAN_ACTIVE, SCAN_DUP, SCAN_FAL, EXT);
    blecore_nimble_evt_log = evt_log;
    if (blecore_nimble_init(addr) != ESP_OK) { printf("controller init failed\n"); return; }
    if (nimble_port_init() != ESP_OK) { printf("nimble_port_init failed\n"); return; }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;   /* a full bond table (3) drops its oldest entry; without it the 4th pairing is refused with BLE_HS_ENOTSUP */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT; ble_hs_cfg.sm_sc = 1;   /* Just Works, LE Secure Connections, as tools/bench-s3-periph; no bonding */
    nimble_port_freertos_init(host_task);
#if OPENBLE_CONNECT
    for (;; vTaskDelay(pdMS_TO_TICKS(100))) {
        if (s_end_at && esp_timer_get_time() > s_end_at) {
            s_end_at = 0;
            if (s_runs & 1u) { static const uint8_t D = 'D'; printf("ask peripheral to end: rc=%d\n", ble_gattc_write_flat(s_conn, s_chr3, &D, 1, NULL, NULL)); }
            else { printf("terminate rc=%d\n", ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM)); }
        }
    }
#endif
    for (;; vTaskDelay(pdMS_TO_TICKS(5000))) { printf("SUMMARY all=%u s3=%u rsp=%u drops evt=%u\n", s_all, s_s3, s_mfg_ok, blecore_nimble_evt_drop); }
}
