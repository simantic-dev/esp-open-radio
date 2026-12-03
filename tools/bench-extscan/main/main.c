/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* S3 extended scanner for esp-open-radio (M10): scans on 1M primary, prints every LE Extended Advertising Report it gets.
 * A report line: "XR addr=.. type=%04x len=%d prim=%d sec=%d sid=%d data=<hex>". "XR-SUMMARY" every 5 s counts reports per source address. */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *T = "xscan";
static int n_ext, n_legacy, n_open;

static int gap_ev(struct ble_gap_event *e, void *arg)
{
    if (e->type == BLE_GAP_EVENT_EXT_DISC) {
        const struct ble_gap_ext_disc_desc *d = &e->ext_disc;
        const uint8_t *a = d->addr.val;
        int legacy = !!(d->props & BLE_HCI_ADV_LEGACY_MASK);
        legacy ? n_legacy++ : n_ext++;
        bool open = a[5] == 0x14 && a[4] == 0x63 && a[3] == 0x93;   /* the C3 under test: 14:63:93:..; filter the room's other devices out of the log */
        if (open) n_open++;
        if (open || d->rssi > -65) {   /* also any device on the bench (strong signal), whatever its address */
            printf("XR addr=%02x:%02x:%02x:%02x:%02x:%02x type=%d props=%04x legacy=%d len=%d prim=%d sec=%d sid=%d rssi=%d data=", a[5], a[4], a[3], a[2], a[1], a[0], d->addr.type, d->props, legacy, d->length_data, d->prim_phy, d->sec_phy, d->sid, d->rssi);
            for (int i = 0; i < d->length_data; i++) { printf("%02x", d->data[i]); }
            printf("\n");
        }
    }
    return 0;
}

static void scan(void)
{
    struct ble_gap_ext_disc_params p = { .passive = 1, .itvl = 0x30, .window = 0x30 };
    int rc = ble_gap_ext_disc(BLE_OWN_ADDR_PUBLIC, 0, 0, 0, 0, 0, &p, NULL, gap_ev, NULL);
    ESP_LOGI(T, "ext_disc rc=%d", rc);
}

static void synced(void)
{
    ble_hs_util_ensure_addr(0);
    scan();
}

static void host_task(void *p) { nimble_port_run(); nimble_port_freertos_deinit(); }

static void stats(void *p)
{
    for (;;) { vTaskDelay(pdMS_TO_TICKS(5000)); ESP_LOGI(T, "XR-SUMMARY ext=%d legacy=%d from-C3=%d", n_ext, n_legacy, n_open); }
}

void app_main(void)
{
    nvs_flash_init();
    nimble_port_init();
    ble_hs_cfg.sync_cb = synced;
    xTaskCreate(stats, "stats", 3072, NULL, 3, NULL);
    nimble_port_freertos_init(host_task);
}
