/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* S3 test peripheral for esp-open-radio (M11): stock NimBLE controller and host. Advertises "S3-PERIPH" (scan response: manufacturer data
 * 11 22 33 44) and serves the GATT service of examples/nimble-peripheral: ...0002 readable, ...0003 read / write (long write up to 244
 * octets) / notify ('N' count size starts a notification burst).
 * Build variant -DS3P_ADV: 0 ADV_IND (default), 1 ADV_SCAN_IND, 2 ADV_NONCONN_IND, 3 ADV_DIRECT_IND (needs S3P_PEER_*); the firmware prints it. */
#include <stdio.h>
#include <string.h>
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef S3P_ADV
#define S3P_ADV 0
#endif
/* service 6f70656e-626c-6500-0000-000000000001, characteristic ...0002 */
static const ble_uuid128_t SVC_UUID = BLE_UUID128_INIT(0x01, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);
static const ble_uuid128_t CHR3_UUID = BLE_UUID128_INIT(0x03, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);   /* ...0003: bench characteristic */
static const ble_uuid128_t CHR_UUID = BLE_UUID128_INIT(0x02, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);

static int chr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    static const char VALUE[] = "hello from the S3 peripheral";
    return os_mbuf_append(ctxt->om, VALUE, sizeof VALUE - 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

/* Bench characteristic ...0003 (bench-central drives it): a write of up to 244 octets is kept and read back (long write/read over
 * Data Length Extension); a 5-octet write 'N' count(u16) size(u16) starts that many notifications of `size` octets (throughput). */
static uint16_t s_val3, s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint8_t s_store[244]; static uint16_t s_store_len;
static void notify_task(void *arg)
{
    uint32_t a = (uint32_t)(uintptr_t)arg; uint16_t count = (uint16_t)(a & 0xffff), size = (uint16_t)(a >> 16);
    uint8_t buf[244];
    for (uint16_t i = 0; i < count && s_conn != BLE_HS_CONN_HANDLE_NONE;) {
        memset(buf, (uint8_t)i, sizeof buf); buf[0] = (uint8_t)i; buf[1] = (uint8_t)(i >> 8);
        struct os_mbuf *om = ble_hs_mbuf_from_flat(buf, size);
        int rc = om ? ble_gatts_notify_custom(s_conn, s_val3, om) : BLE_HS_ENOMEM;
        if (rc == 0) { i++; } else { vTaskDelay(1); }
    }
    printf("notify task done\n");
    vTaskDelete(NULL);
}
static int chr3_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) { return os_mbuf_append(ctxt->om, s_store, s_store_len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES; }
    uint16_t n = OS_MBUF_PKTLEN(ctxt->om);
    if (n > sizeof s_store) { return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN; }
    if (os_mbuf_copydata(ctxt->om, 0, n, s_store) != 0) { return BLE_ATT_ERR_UNLIKELY; }
    s_store_len = n;
    printf("chr3 write %u octets\n", n);
    if (n == 1 && s_store[0] == 'D') { printf("chr3: terminate rc=%d\n", ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM)); }   /* the central asks us to end the link */
    if (n == 5 && s_store[0] == 'N') {
        uint16_t count = (uint16_t)(s_store[1] | s_store[2] << 8), size = (uint16_t)(s_store[3] | s_store[4] << 8);
        if (size < 2 || size > sizeof s_store) { return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN; }
        xTaskCreate(notify_task, "notify", 3072, (void *)(uintptr_t)((uint32_t)size << 16 | count), 5, NULL);
    }
    return 0;
}

static const struct ble_gatt_svc_def SVCS[] = {
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &SVC_UUID.u,
      .characteristics = (struct ble_gatt_chr_def[]) {
          { .uuid = &CHR_UUID.u, .access_cb = chr_access, .flags = BLE_GATT_CHR_F_READ },
          { .uuid = &CHR3_UUID.u, .access_cb = chr3_access, .val_handle = &s_val3, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY },
          { 0 } } },
    { 0 }
};

static uint8_t s_own_type;
static void advertise(void);
static int gap_event(struct ble_gap_event *ev, void *arg)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        printf("gap: connect status %d handle %d\n", ev->connect.status, ev->connect.conn_handle);
        if (ev->connect.status == 0) { s_conn = ev->connect.conn_handle; } else { advertise(); }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        printf("gap: disconnect reason 0x%x\n", ev->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE; advertise(); break;
    case BLE_GAP_EVENT_ENC_CHANGE: printf("gap: enc change status %d\n", ev->enc_change.status); break;
    case BLE_GAP_EVENT_MTU: printf("gap: att mtu %u\n", ev->mtu.value); break;
    case BLE_GAP_EVENT_ADV_COMPLETE: advertise(); break;
    }
    return 0;
}
static void advertise(void)
{
    static const uint8_t MFG[] = { 0x11, 0x22, 0x33, 0x44 };
    struct ble_hs_adv_fields f = { 0 }, r = { 0 };
    const char *name = ble_svc_gap_device_name();
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.name = (const uint8_t *)name; f.name_len = strlen(name); f.name_is_complete = 1;
    r.mfg_data = MFG; r.mfg_data_len = sizeof MFG;
    int rc = ble_gap_adv_set_fields(&f); rc |= ble_gap_adv_rsp_set_fields(&r);
    struct ble_gap_adv_params p = { .conn_mode = S3P_ADV == 0 ? BLE_GAP_CONN_MODE_UND : S3P_ADV == 3 ? BLE_GAP_CONN_MODE_DIR : BLE_GAP_CONN_MODE_NON,
                                    .disc_mode = BLE_GAP_DISC_MODE_GEN, .itvl_min = 160, .itvl_max = 160 };
    ble_addr_t peer = { 0 };
#ifdef S3P_PEER
    static const uint8_t PEER[6] = { S3P_PEER };   /* LSB first */
    memcpy(peer.val, PEER, 6);
#endif
    rc |= ble_gap_adv_start(s_own_type, S3P_ADV == 3 ? &peer : NULL, BLE_HS_FOREVER, &p, gap_event, NULL);
    printf("adv_start rc=%d variant S3P_ADV=%d\n", rc, S3P_ADV);
}
static void on_sync(void)
{
    ble_hs_id_infer_auto(0, &s_own_type);
    uint8_t a[6]; ble_hs_id_copy_addr(s_own_type, a, NULL);
    printf("=== s3-periph %02x:%02x:%02x:%02x:%02x:%02x type %d ===\n", a[5], a[4], a[3], a[2], a[1], a[0], s_own_type);
    advertise();
}
static void host_task(void *arg) { nimble_port_run(); nimble_port_freertos_deinit(); }
void app_main(void)
{
    nvs_flash_init();
    nimble_port_init();
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT; ble_hs_cfg.sm_bonding = 1; ble_hs_cfg.sm_mitm = 0; ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID; ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init(); ble_svc_gatt_init();
    ble_svc_gap_device_name_set("S3-PERIPH");
    printf("gatts count_cfg %d add_svcs %d\n", ble_gatts_count_cfg(SVCS), ble_gatts_add_svcs(SVCS));
    nimble_port_freertos_init(host_task);
}
