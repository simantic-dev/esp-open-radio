/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E69: the receiver for the M1 gate. A second board (any ESP32 with BLE; here
 * an ESP32-S3) runs the VENDOR controller as a passive scanner over raw VHCI
 * and prints every LE Advertising Report whose AdvA is the open controller's
 * address (experiments/e57 arm 15 replays the vendor's own address of the C3 under test,
 * payload "E65RUN"). INSTRUMENT: links the vendor controller
 * on purpose; nothing here is reused in components/blecore. */
#include <stdio.h>
#define _GNU_SOURCE
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_bt.h"
#ifndef E69_FOREVER
#define E69_FOREVER 0   /* build with EXTRA_CFLAGS=-DE69_FOREVER=1 for the E70 on-air oracle: scan until reset */
#endif

/* Address filter. Default: match the Espressif prefix 14:63:93 (the C3 under test). To pin one device build with
 * EXTRA_CFLAGS='-DOPENBLE_ADDR=0xAA,0xBB,0xCC,0xDD,0xEE,0xFF' (bytes in the printed order, aa:bb:cc:dd:ee:ff). */
#ifdef OPENBLE_ADDR
static const uint8_t TARGET_BE[6] = { OPENBLE_ADDR };
#define ADDR_MATCH(a) (a[5] == TARGET_BE[0] && a[4] == TARGET_BE[1] && a[3] == TARGET_BE[2] && a[2] == TARGET_BE[3] && a[1] == TARGET_BE[4] && a[0] == TARGET_BE[5])
#else
#define ADDR_MATCH(a) (a[5] == 0x14 && a[4] == 0x63 && a[3] == 0x93)
#endif
static volatile uint32_t n_target, n_other, n_events;

static void hci_notify(void) {}
static int hci_rx(uint8_t *d, uint16_t n)
{
    n_events++;
    if (n < 3 || d[0] != 0x04 || d[1] != 0x3e || n < 5 || d[3] != 0x02) { return 0; }   /* HCI event, LE meta, Advertising Report */
    unsigned num = d[4]; const uint8_t *p = d + 5; const uint8_t *end = d + n;
    for (unsigned i = 0; i < num && p + 9 <= end; i++) {
        unsigned evt = p[0], atype = p[1]; const uint8_t *a = p + 2; unsigned len = p[8]; const uint8_t *data = p + 9;
        if (data + len + 1 > end) { break; }
        int rssi = (int8_t)data[len];
        if (ADDR_MATCH(a) || (len >= 11 && (memmem(data, len, "E65RUN", 6) || memmem(data, len, "OPENBLE", 7)))) {
            n_target++;
            printf("  E69 REPORT #%lu: type %u addr_type %u %02x:%02x:%02x:%02x:%02x:%02x rssi %d len %u data:", (unsigned long)n_target, evt, atype, a[5], a[4], a[3], a[2], a[1], a[0], rssi, len);
            for (unsigned k = 0; k < len; k++) { printf(" %02x", data[k]); }
            printf("  |");
            for (unsigned k = 0; k < len; k++) { putchar((data[k] >= 32 && data[k] < 127) ? data[k] : '.'); }
            printf("|\n");
        } else { n_other++; }
        p = data + len + 1;
    }
    return 0;
}
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };
static void hci_send(const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) { vTaskDelay(pdMS_TO_TICKS(10)); if (s > 100) { return; } }
    esp_vhci_host_send_packet((uint8_t *)c, n);
    vTaskDelay(pdMS_TO_TICKS(100));
}
static const uint8_t CMD_RESET[]     = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_SCAN_PARM[] = { 0x01, 0x0b, 0x20, 0x07, 0x00, 0x10, 0x00, 0x10, 0x00, 0x00, 0x00 };   /* passive, interval = window = 10 ms, public, no filter */
static const uint8_t CMD_SCAN_ON[]   = { 0x01, 0x0c, 0x20, 0x02, 0x01, 0x00 };                                /* enable, duplicates reported */

void app_main(void)
{
    printf("=== E69: passive scanner on the vendor controller (INSTRUMENT), looking for the open controller ===\n");
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { printf("  init failed\n"); return; }
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { printf("  enable failed\n"); return; }
    esp_vhci_host_register_callback(&vhci_cb);
    hci_send(CMD_RESET, sizeof CMD_RESET);
    hci_send(CMD_SCAN_PARM, sizeof CMD_SCAN_PARM);
    hci_send(CMD_SCAN_ON, sizeof CMD_SCAN_ON);
    printf("  E69 SCANNING\n");
    for (int s = 1; s <= 20 || E69_FOREVER; s++) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        printf("  E69 t=%ds: target %lu  other %lu  hci events %lu\n", s, (unsigned long)n_target, (unsigned long)n_other, (unsigned long)n_events);
    }
    printf("=== E69 RESULT: %lu reports from the target, %lu from others ===\n", (unsigned long)n_target, (unsigned long)n_other);
}
