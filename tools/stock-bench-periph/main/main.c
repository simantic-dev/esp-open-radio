/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* CONTROL ARM for E134 (a source for the comparison only, never linked into the open controller; same precedent as tools/stock-extadv).
 * examples/nimble-peripheral/main/main.c with the open controller taken out: the same GATT service, bench characteristic and advertising stages
 * on Espressif's NimBLE host over Espressif's own controller (sdkconfig.defaults). Black-box use: tools/bench-central drives it and we
 * read what the S3 reports. Regenerate by deleting the blecore lines of the example if the example changes. */
/* M6: a stock NimBLE GATT server on the open controller. One service, one
 * readable characteristic. The host is Espressif's packaged NimBLE, unmodified;
 * the controller under it is components/blecore via components/blecore_nimble. */
#include <stdio.h>
#include <string.h>
#include "esp_mac.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* service 6f70656e-626c-6500-0000-000000000001, characteristic ...0002 */
static const ble_uuid128_t SVC_UUID = BLE_UUID128_INIT(0x01, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);
static const ble_uuid128_t CHR3_UUID = BLE_UUID128_INIT(0x03, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);   /* ...0003: bench characteristic */
static const ble_uuid128_t CHR_UUID = BLE_UUID128_INIT(0x02, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x65, 0x6c, 0x62, 0x6e, 0x65, 0x70, 0x6f);

static int chr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    static const char VALUE[] = "hello from the open controller";
    return os_mbuf_append(ctxt->om, VALUE, sizeof VALUE - 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

/* Bench characteristic ...0003 (bench-central drives it): a write of up to 244 octets is kept and read back (long write/read over
 * Data Length Extension); a 5-octet write 'N' count(u16) size(u16) starts that many notifications of `size` octets (throughput). */
static uint16_t s_val3, s_conn = BLE_HS_CONN_HANDLE_NONE;
/* Advertising stages (bench-central, tools/bench-central): a 2-octet write 'A' n makes the next advertising round after the link ends
 * use mode n for up to STAGE_MS, then the default again. 1 ADV_SCAN_IND + scan response, 2 ADV_NONCONN_IND, 3 ADV_DIRECT_IND high duty and
 * 4 low duty aimed at the central, 5 low duty aimed at someone else, 6 ADV_IND with connect filter policy and an accept list without the
 * central, 7 the same with the central on it, 8 ADV_IND + scan response. */
#define STAGE_MS 14000
static volatile uint8_t s_stage; static int64_t s_stage_until; static ble_addr_t s_central;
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
    if (n == 2 && s_store[0] == 'A') { s_stage = s_store[1]; return 0; }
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

static uint8_t s_own_type, s_priv_type;   /* public address; RPA once a peer is bonded (the controller resolving list then has its IRK) */
/* bench: name the events that matter for M7 (not adv reports or credits) */
static void evt_log(const uint8_t *p, size_t n)
{
    if (p[1] == 0x3e && (p[3] == 0x04 || p[3] == 0x05 || p[3] == 0x03 || p[3] == 0x07 || p[3] == 0x0c || p[3] == 0x0a || p[3] == 0x06)) {
        printf("hci ev le-%02x len %u:", p[3], (unsigned)n); for (size_t i = 4; i < n && i < 20; i++) { printf(" %02x", p[i]); } printf("\n");
    } else if (p[1] == 0x08 || p[1] == 0x30 || p[1] == 0x0c) {
        printf("hci ev %02x:", p[1]); for (size_t i = 3; i < n && i < 12; i++) { printf(" %02x", p[i]); } printf("\n");
    }
}
static void advertise(void);

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        printf("gap: connect status %d handle %d\n", ev->connect.status, ev->connect.conn_handle);
        if (ev->connect.status == 0) {
            struct ble_gap_conn_desc d; s_conn = ev->connect.conn_handle; s_stage_until = 0;
            if (ble_gap_conn_find(s_conn, &d) == 0) { s_central = d.peer_id_addr; }
        }
        if (ev->connect.status != 0) { advertise(); }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        printf("gap: disconnect reason 0x%x\n", ev->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        advertise();
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        printf("gap: enc change status %d\n", ev->enc_change.status);
        break;
    case BLE_GAP_EVENT_MTU:
        printf("gap: att mtu %u\n", ev->mtu.value);
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;
    }
    return 0;
}

#ifdef OPENBLE_EXTADV   /* OPENBLE_EXTADV=1 at build time: NimBLE with BLE_EXT_ADV, so the host uses the extended advertising HCI commands (legacy ADV_IND on the air, M10) */
static void advertise(void)
{
    const char *name = ble_svc_gap_device_name();
    uint8_t d[31]; unsigned n = 0, nl = strlen(name);
    d[n++] = 2; d[n++] = 1; d[n++] = 6; d[n++] = (uint8_t)(1 + nl); d[n++] = 9; memcpy(d + n, name, nl); n += nl;
    int bonds = 0; ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &bonds);
    struct ble_gap_ext_adv_params p = { .connectable = 1, .scannable = 1, .legacy_pdu = 1, .own_addr_type = bonds ? s_priv_type : s_own_type,
        .primary_phy = BLE_HCI_LE_PHY_1M, .secondary_phy = BLE_HCI_LE_PHY_1M, .sid = 0, .itvl_min = 160, .itvl_max = 160, .channel_map = 0 };
    int rc = ble_gap_ext_adv_configure(0, &p, NULL, gap_event, NULL);
    struct os_mbuf *om = os_msys_get_pkthdr(n, 0); if (om) { os_mbuf_append(om, d, n); }
    rc |= om ? ble_gap_ext_adv_set_data(0, om) : BLE_HS_ENOMEM;
    rc |= ble_gap_ext_adv_start(0, 0, 0);
    printf("ext adv rc=%d\n", rc);
}
#else
static void advertise(void)
{
    struct ble_hs_adv_fields f = { 0 };
    const char *name = ble_svc_gap_device_name();
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.name = (const uint8_t *)name; f.name_len = strlen(name); f.name_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&f);
    if (rc) { printf("adv_set_fields %d\n", rc); return; }
    struct ble_gap_adv_params p = { .conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN };
    int bonds = 0; ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &bonds);
    uint8_t stage = s_stage; s_stage = 0;
    ble_addr_t target = s_central, other = s_central; other.val[5] ^= 0x55; other.val[0] ^= 0xaa;
    ble_addr_t *direct = NULL;
    struct ble_hs_adv_fields rsp = { 0 };
    static const char SR[] = "SCANRSP-OK"; rsp.name = (const uint8_t *)SR; rsp.name_len = sizeof SR - 1; rsp.name_is_complete = 1;
    ble_gap_wl_set(NULL, 0);
    if (stage == 1 || stage == 8) { rc = ble_gap_adv_rsp_set_fields(&rsp); if (rc) { printf("adv_rsp_set_fields %d\n", rc); } }
    if (stage == 1) { p.conn_mode = BLE_GAP_CONN_MODE_NON; }
    if (stage == 2) { p.conn_mode = BLE_GAP_CONN_MODE_NON; p.disc_mode = BLE_GAP_DISC_MODE_NON; }
    if (stage == 3 || stage == 4 || stage == 5) { p.conn_mode = BLE_GAP_CONN_MODE_DIR; p.high_duty_cycle = stage == 3; p.itvl_min = p.itvl_max = 160; direct = stage == 5 ? &other : &target; }
    if (stage == 6 || stage == 7) { ble_addr_t wl = stage == 6 ? other : target; ble_gap_wl_set(&wl, 1); p.filter_policy = BLE_HCI_ADV_FILT_CONN; }
    if (stage) { s_stage_until = (int64_t)xTaskGetTickCount() * portTICK_PERIOD_MS + STAGE_MS; }
    printf("advertise: stage %u\n", stage);
    rc = ble_gap_adv_start(bonds ? s_priv_type : s_own_type, direct, stage == 3 ? 1280 : BLE_HS_FOREVER, &p, gap_event, NULL);
    printf("adv_start %d\n", rc);
}
#endif


#ifdef VENDOR_OBS
/* Black-box observer (E156): plain loads of Exchange Memory that Espressif's controller built, resolved through the mapping table it programmed. No stores, no registers written. */
#include <inttypes.h>
#include "esp_cpu.h"
#define CB 0x60031000u
static inline uint32_t rr(uint32_t o) { return *(volatile uint32_t *)(CB + o); }
static unsigned s_ne; static struct { uint32_t em, ram; } s_ent[56];
static void ent_load(void)
{
    s_ne = 0;
    for (unsigned i = 0; i < 56; i++) { uint32_t o = i < 48 ? 0x204 + i * 4 : 0x2e0 + (i - 48) * 4, v = rr(o);
        if (v) { s_ent[s_ne].em = (v >> 18) << 2; s_ent[s_ne].ram = ((v & 0x3ffff) << 2) | 0x3fc00000u; s_ne++; } }
}
static const volatile uint8_t *emp(uint32_t off)
{
    int b = -1; for (unsigned i = 0; i < s_ne; i++) { if (s_ent[i].em <= off && (b < 0 || s_ent[i].em > s_ent[b].em)) { b = i; } }
    return b < 0 ? NULL : (const volatile uint8_t *)(uintptr_t)(s_ent[b].ram + (off - s_ent[b].em));
}
static void dump(uint32_t a, uint32_t n)
{
    const volatile uint8_t *p = emp(a); if (!p) { printf("OBD %04x unmapped\n", (unsigned)a); return; }
    for (uint32_t o = 0; o < n; o += 16) { printf("OBD %04x:", (unsigned)(a + o)); for (unsigned k = 0; k < 16 && o + k < n; k++) { printf(" %02x", p[o + k]); } printf("\n"); }
}
static void obs_task(void *arg)
{
    while (s_conn == BLE_HS_CONN_HANDLE_NONE) { vTaskDelay(100); }
    vTaskDelay(8000);
    ent_load();
    printf("OBD map %u entries:", s_ne); for (unsigned i = 0; i < s_ne; i++) { printf(" %04x>%08x", (unsigned)s_ent[i].em, (unsigned)s_ent[i].ram); } printf("\n");
    printf("OBD valid %08x %08x cur %08x\n", (unsigned)rr(0x2c4), (unsigned)rr(0x2c8), (unsigned)rr(0x2c));
    dump(0x000, 0x100); dump(0x400, 0x200); dump(0x1000, 0xd0); dump(0x3c00, 0x40); dump(0x1400, 0x40);
    /* sampler: ~1 kHz plain loads, a record is kept when any word changed (E156) */
    typedef struct { uint32_t t, r2cc, r02c, r010; uint16_t cs00, cs18, cs1c, st[10], hd[10], pt[10], tx[4]; } rec_t;
    enum { NR = 1100 };
    rec_t *ring = malloc(sizeof(rec_t) * NR); if (!ring) { vTaskDelete(NULL); }
    unsigned n = 0, hits = 0, samples = 0, armed_hist[11] = {0}; static uint16_t stvals[48]; static unsigned stcnt[48]; unsigned nst = 0;
    rec_t last = {0}; uint32_t t0 = esp_cpu_get_cycle_count();
    printf("OBS start\n");
    while (samples < 20000) {
        rec_t c; c.t = esp_cpu_get_cycle_count() - t0;
        c.r2cc = rr(0x2cc); c.r02c = rr(0x2c); c.r010 = rr(0x10);
        const volatile uint8_t *cs = emp(0x45a), *rx = emp(0x1000);
        const volatile uint16_t *w = (const volatile uint16_t *)(uintptr_t)cs;
        c.cs00 = w[0]; c.cs18 = w[0x18 / 2]; c.cs1c = w[0x1c / 2];
        const volatile uint16_t *tx = emp(c.cs1c * 1u) ? (const volatile uint16_t *)(uintptr_t)emp(c.cs1c) : NULL;
        for (unsigned k = 0; k < 4; k++) { c.tx[k] = tx ? tx[k] : 0; }
        unsigned armed = 0;
        for (unsigned k = 0; k < 10; k++) { const volatile uint16_t *d = (const volatile uint16_t *)(uintptr_t)(rx + k * 0x14);
            c.st[k] = d[1]; c.hd[k] = d[2]; c.pt[k] = d[9]; armed += (d[1] & 0x8000u) && d[9]; }
        samples++; armed_hist[armed]++; if (samples % 4000 == 0) { printf("OBS prog %u n=%u\n", samples, n); }
        c.t = c.t;
        if (memcmp(&c.cs00, &last.cs00, sizeof(rec_t) - 16) || c.r2cc != last.r2cc || c.r02c != last.r02c) {
            for (unsigned k = 0; k < 10; k++) { uint16_t v = c.st[k]; unsigned q; for (q = 0; q < nst && stvals[q] != v; q++) { }
                if (q == nst && nst < 48) { stvals[nst++] = v; stcnt[q] = 0; } if (q < nst) { stcnt[q]++; }
                if (v != last.st[k] && (v & 8u) && !(v & 0x8000u)) { hits++; } }
            ring[n++ % NR] = c;
            last = c;
        }
        vTaskDelay(1);
    }
    printf("OBS samples %u records %u bit3-hits %u armed-hist(0..10):", samples, n, hits); for (unsigned k = 0; k < 11; k++) { printf(" %u", armed_hist[k]); } printf("\n");
    printf("OBS status values (value:count over changed-record slots):"); for (unsigned q = 0; q < nst; q++) { printf(" %04x:%u", stvals[q], stcnt[q]); } printf("\n");
    for (unsigned i = n > 300 ? n - 300 : 0; i < n; i++) { rec_t *c = &ring[i % NR];
        printf("OBR %u t=%u cs00=%04x cs18=%04x cs1c=%04x 2cc=%08x 02c=%08x 010=%08x tx=%04x,%04x,%04x,%04x st=", i, (unsigned)c->t, c->cs00, c->cs18, c->cs1c, (unsigned)c->r2cc, (unsigned)c->r02c, (unsigned)c->r010, c->tx[0], c->tx[1], c->tx[2], c->tx[3]);
        for (unsigned k = 0; k < 10; k++) { printf("%04x ", c->st[k]); } printf("hd="); for (unsigned k = 0; k < 10; k++) { printf("%04x ", c->hd[k]); } printf("pt="); for (unsigned k = 0; k < 10; k++) { printf("%04x ", c->pt[k]); } printf("\n"); }
    free(ring);
    vTaskDelete(NULL);
}
#endif

static void on_sync(void)
{
    int rc = ble_hs_id_infer_auto(0, &s_own_type);
    ble_hs_id_infer_auto(1, &s_priv_type);   /* privacy: with a bond the controller advertises from an RPA made with our IRK, else from the public address */
    printf("nimble synced (infer_auto %d, own addr type %d)\n", rc, s_own_type);
    advertise();
}

static void host_task(void *arg) { nimble_port_run(); nimble_port_freertos_deinit(); }

void app_main(void)
{
    nvs_flash_init();
    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    printf("=== open-ble nimble-peripheral: %02x:%02x:%02x:%02x:%02x:%02x ===\n", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    if (nimble_port_init() != ESP_OK) { printf("nimble_port_init failed\n"); return; }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT; ble_hs_cfg.sm_bonding = 1; ble_hs_cfg.sm_mitm = 0; ble_hs_cfg.sm_sc = 1;   /* Just Works */
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID; ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;   /* identity keys too: the bond lets each side resolve the other's RPA */
    ble_svc_gap_init(); ble_svc_gatt_init();
    ble_svc_gap_device_name_set("OPENBLE-NIMBLE");
    printf("gatts count_cfg %d add_svcs %d\n", ble_gatts_count_cfg(SVCS), ble_gatts_add_svcs(SVCS));
    nimble_port_freertos_init(host_task);
#ifdef VENDOR_OBS
    xTaskCreate(obs_task, "obs", 8192, NULL, 1, NULL);
#endif
    for (unsigned last = 0;; vTaskDelay(pdMS_TO_TICKS(500))) {   /* bench: report lost HCI traffic */
        if (s_stage_until && (int64_t)xTaskGetTickCount() * portTICK_PERIOD_MS > s_stage_until) { s_stage_until = 0; ble_gap_adv_stop(); advertise(); }   /* the stage ran out without a connection: back to the default */
    }
}
