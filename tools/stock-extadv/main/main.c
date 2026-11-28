/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Instrument check for M10: the vendor controller (stock NimBLE) sends a non-connectable extended advertisement with a 100-byte payload,
 * so the S3 extended scanner of tools/bench-extscan can be shown to follow AUX_ADV_IND. Not part of the open controller. */
#include <stdio.h>
#include <string.h>
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"

static int ev(struct ble_gap_event *e, void *a) { return 0; }
static void synced(void)
{
    ble_hs_util_ensure_addr(0);
    struct ble_gap_ext_adv_params p = { .legacy_pdu = 0, .connectable = 0, .scannable = 0, .own_addr_type = BLE_OWN_ADDR_PUBLIC,
        .primary_phy = BLE_HCI_LE_PHY_1M, .secondary_phy = BLE_HCI_LE_PHY_1M, .sid = 3, .itvl_min = 160, .itvl_max = 160, .channel_map = 0 };
    int rc = ble_gap_ext_adv_configure(0, &p, NULL, ev, NULL);
    uint8_t d[100]; d[0] = 99; d[1] = 0xff; for (int i = 2; i < 100; i++) d[i] = (uint8_t)i;
    struct os_mbuf *om = os_msys_get_pkthdr(sizeof d, 0); os_mbuf_append(om, d, sizeof d);
    rc |= ble_gap_ext_adv_set_data(0, om);
    rc |= ble_gap_ext_adv_start(0, 0, 0);
    printf("stock ext adv rc=%d\n", rc);
}
static void host_task(void *p) { nimble_port_run(); nimble_port_freertos_deinit(); }
void app_main(void)
{
    nvs_flash_init(); nimble_port_init(); ble_hs_cfg.sync_cb = synced; nimble_port_freertos_init(host_task);
}
