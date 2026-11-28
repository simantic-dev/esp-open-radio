/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* M11: a stock NimBLE host on the open controller, scanning. Prints every advertising report (address, type, RSSI, data)
 * and a per-source summary every 5 s. Build flags, printed at boot: SCAN_ACTIVE (0 passive, default), SCAN_DUP (filter duplicates),
 * SCAN_FAL (policy 1: only the address given by SCAN_FAL_ADDR, LSB first, public), OPENBLE_EXTADV (host uses the extended scan commands). */
#include <stdio.h>
#include <string.h>
#include "esp_mac.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "blecore_nimble.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef SCAN_ACTIVE
#define SCAN_ACTIVE 0
#endif
#ifndef SCAN_DUP
#define SCAN_DUP 0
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

/* bench: show command completions the host cares about (scan setup) */
static void evt_log(const uint8_t *p, size_t n)
{
    if (p[1] == 0x0e && n >= 7 && (p[4] == 0x41 || p[4] == 0x42 || p[4] == 0x0b || p[4] == 0x0c) && p[5] == 0x20) { printf("hci cc op 20%02x status %02x\n", p[4], p[6]); }
}

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    const uint8_t *a, *d; uint8_t len, type; int8_t rssi; int8_t at;
    if (ev->type == BLE_GAP_EVENT_DISC) { a = ev->disc.addr.val; at = ev->disc.addr.type; d = ev->disc.data; len = ev->disc.length_data; type = ev->disc.event_type; rssi = ev->disc.rssi; }
#if EXT
    else if (ev->type == BLE_GAP_EVENT_EXT_DISC) { a = ev->ext_disc.addr.val; at = ev->ext_disc.addr.type; d = ev->ext_disc.data; len = ev->ext_disc.length_data; type = (uint8_t)ev->ext_disc.props; rssi = ev->ext_disc.rssi; }
#endif
    else { return 0; }
    s_all++;
    struct ble_hs_adv_fields f; bool named = ble_hs_adv_parse_fields(&f, d, len) == 0 && f.name && f.name_len == 9 && !memcmp(f.name, "S3-PERIPH", 9);
    bool mfg = len >= 6 && !memcmp(d, (const uint8_t[]){ 5, 0xff, 0x11, 0x22, 0x33, 0x44 }, 6);
    if (named) { s_s3++; }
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
    uint8_t own;
    ble_hs_id_infer_auto(0, &own);
#if SCAN_FAL
    static const uint8_t FAL[6] = { SCAN_FAL_ADDR };
    ble_addr_t fa = { .type = 0 }; memcpy(fa.val, FAL, 6);
    printf("fal add rc=%d\n", ble_gap_wl_set(&fa, 1));
#endif
    struct ble_gap_disc_params p = { .itvl = 0x30, .window = 0x30, .filter_policy = SCAN_FAL ? BLE_HCI_SCAN_FILT_USE_WL : BLE_HCI_SCAN_FILT_NO_WL,
                                     .limited = 0, .passive = !SCAN_ACTIVE, .filter_duplicates = SCAN_DUP };
    int rc = ble_gap_disc(own, BLE_HS_FOREVER, &p, gap_event, NULL);
    printf("disc rc=%d\n", rc);
}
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
    nimble_port_freertos_init(host_task);
    for (;; vTaskDelay(pdMS_TO_TICKS(5000))) { printf("SUMMARY all=%u s3=%u rsp=%u drops evt=%u\n", s_all, s_s3, s_mfg_ok, blecore_nimble_evt_drop); }
}
