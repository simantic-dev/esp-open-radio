/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* Demo central with a display, for a Heltec WiFi LoRa 32 V3 / WiFi Kit 32 V3 (ESP32-S3, SSD1306 128x64 OLED).
 *
 * This board runs Espressif's own NimBLE host and controller. It looks for a board running the open controller
 * (examples/nimble-peripheral, advertising as OPENBLE-NIMBLE), connects, pairs, and reads its characteristic twice
 * a second. The OLED shows the link live: state, the peer ("open BLE controller"), its address, encryption, RSSI,
 * read counts and the value read.
 * When the link ends it scans and connects again. */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_ssd1306.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "font5x7.h"

/* Heltec V3 OLED wiring. Vext (low = on) powers the display on some board revisions. */
#define PIN_SDA 17
#define PIN_SCL 18
#define PIN_RST 21
#define PIN_VEXT 36
#define W 128
#define H 64

static const char *T = "demo";
static const char NAME[] = "OPENBLE-NIMBLE";
static const ble_uuid128_t CHR = BLE_UUID128_INIT(0x02,0,0,0,0,0,0,0,0,0x65,0x6c,0x62,0x6e,0x65,0x70,0x6f);
static const struct ble_gap_conn_params CP = { .scan_itvl = 0x10, .scan_window = 0x10, .itvl_min = 24, .itvl_max = 24,
                                               .latency = 0, .supervision_timeout = 400, .min_ce_len = 0, .max_ce_len = 0 };

static enum { SCANNING, CONNECTING, CONNECTED } state;
static uint16_t conn = BLE_HS_CONN_HANDLE_NONE, vh;
static ble_addr_t peer;
static volatile int rssi, links, reads_ok, reads_bad;
static volatile bool enc;
static volatile int64_t lost_at;
static char value[40];

static uint8_t fb[W * H / 8];
static esp_lcd_panel_handle_t panel;

static void text(int x, int y, const char *s, int scale, bool invert)
{
    for (; *s; s++, x += 6 * scale) {
        if (*s < 0x20 || *s > 0x7e) { continue; }
        for (int cx = 0; cx < 5; cx++) {
            for (int r = 0; r < 7; r++) {
                if (!(FONT5X7[*s - 0x20][cx] >> r & 1)) { continue; }
                for (int dx = 0; dx < scale; dx++) {
                    for (int dy = 0; dy < scale; dy++) {
                        int px = x + cx * scale + dx, py = y + r * scale + dy;
                        if (px < 0 || px >= W || py < 0 || py >= H) { continue; }
                        if (invert) { fb[py / 8 * W + px] &= ~(1 << py % 8); } else { fb[py / 8 * W + px] |= 1 << py % 8; }
                    }
                }
            }
        }
    }
}

static void display_task(void *p)
{
    char l[32];
    for (int frame = 0;; frame++) {
        memset(fb, 0, sizeof fb);
        memset(fb, 0xff, W);   /* title bar: the top 8 rows lit, text cut out of it */
        text(4, 0, "esp-open-radio  demo", 1, true);
        bool lost = lost_at && esp_timer_get_time() - lost_at < 1500000;
        if (state == CONNECTED) {
            text(10, 10, "CONNECTED", 2, false);
            text(7, 27, "open BLE controller", 1, false);
            snprintf(l, sizeof l, "%02x:%02x:%02x:%02x:%02x:%02x%s", peer.val[5], peer.val[4], peer.val[3], peer.val[2], peer.val[1], peer.val[0], enc ? " ENC" : "");
            text(0, 37, l, 1, false);
            snprintf(l, sizeof l, "%ddBm ok %d bad %d", rssi, reads_ok, reads_bad);
            text(0, 46, l, 1, false);
            int n = strlen(value);   /* the value read, scrolling when it is wider than the screen */
            if (n <= 21) { text(0, 56, value, 1, false); }
            else { int o = frame / 2 % (n + 4); for (int i = 0; i < 21; i++) { int k = (o + i) % (n + 4); l[i] = k < n ? value[k] : ' '; } l[21] = 0; text(0, 56, l, 1, false); }
        } else {
            text(lost ? 10 : 16, 11, lost ? "LINK LOST" : state == CONNECTING ? "CONNECT." : "SCANNING", 2, false);
            text(0, 30, "looking for the", 1, false);
            text(0, 39, "open BLE controller", 1, false);
            snprintf(l, sizeof l, "name %s", NAME); text(0, 48, l, 1, false);
            snprintf(l, sizeof l, "links so far: %d", links); text(0, 57, l, 1, false);
        }
        esp_lcd_panel_draw_bitmap(panel, 0, 0, W, H, fb);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

static void display_init(void)
{
    gpio_config_t v = { .pin_bit_mask = 1ULL << PIN_VEXT, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&v); gpio_set_level(PIN_VEXT, 0); vTaskDelay(pdMS_TO_TICKS(50));
    i2c_master_bus_config_t bc = { .clk_source = I2C_CLK_SRC_DEFAULT, .i2c_port = 0, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL,
                                   .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true };
    i2c_master_bus_handle_t bus; ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));
    esp_lcd_panel_io_i2c_config_t ic = { .dev_addr = 0x3c, .scl_speed_hz = 400000, .control_phase_bytes = 1, .dc_bit_offset = 6,
                                         .lcd_cmd_bits = 8, .lcd_param_bits = 8 };
    esp_lcd_panel_io_handle_t io; ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(bus, &ic, &io));
    esp_lcd_panel_ssd1306_config_t sc = { .height = H };
    esp_lcd_panel_dev_config_t pc = { .bits_per_pixel = 1, .reset_gpio_num = PIN_RST, .vendor_config = &sc };
    ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(io, &pc, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_LOGI(T, "display at 0x3c: %s", i2c_master_probe(bus, 0x3c, 100) == ESP_OK ? "answers" : "NO ANSWER (check the wiring constants)");
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
}

static int gap_ev(struct ble_gap_event *ev, void *arg);

static void scan(void)
{
    struct ble_gap_disc_params p = { .passive = 1, .filter_duplicates = 0 };
    state = SCANNING;
    ble_gap_disc(BLE_OWN_ADDR_PUBLIC, BLE_HS_FOREVER, &p, gap_ev, NULL);
}

static int on_read(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    if (e->status == 0 && a) {
        char b[sizeof value] = {0}; ble_hs_mbuf_to_flat(a->om, b, sizeof b - 1, NULL);
        memcpy(value, b, sizeof value); reads_ok++;
    } else { reads_bad++; }
    return 0;
}

static int on_chr(uint16_t c, const struct ble_gatt_error *e, const struct ble_gatt_chr *chr, void *arg)
{
    if (e->status == 0 && chr) { vh = chr->val_handle; ESP_LOGI(T, "characteristic value handle %u", vh); }
    else if (e->status == BLE_HS_EDONE && vh) { ESP_LOGI(T, "pairing: rc=%d", ble_gap_security_initiate(c)); }
    return 0;
}

static void read_task(void *p)
{
    for (int n = 0;; n++) {
        vTaskDelay(pdMS_TO_TICKS(500));
        if (conn == BLE_HS_CONN_HANDLE_NONE || !vh) { continue; }
        ble_gattc_read(conn, vh, on_read, NULL);
        int8_t r; if (ble_gap_conn_rssi(conn, &r) == 0) { rssi = r; }
        if (n % 10 == 0) { ESP_LOGI(T, "link %d: reads ok=%d bad=%d rssi=%d enc=%d value='%s'", links, reads_ok, reads_bad, rssi, enc, value); }
    }
}

static int gap_ev(struct ble_gap_event *ev, void *arg)
{
    struct ble_hs_adv_fields f;
    switch (ev->type) {
    case BLE_GAP_EVENT_DISC:
        if (ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data) == 0 &&
            f.name_len == sizeof NAME - 1 && memcmp(f.name, NAME, sizeof NAME - 1) == 0) {
            ble_gap_disc_cancel();
            peer = ev->disc.addr; rssi = ev->disc.rssi; state = CONNECTING;
            ESP_LOGI(T, "found %s, rssi %d, connecting", NAME, ev->disc.rssi);
            if (ble_gap_connect(BLE_OWN_ADDR_PUBLIC, &ev->disc.addr, 5000, &CP, gap_ev, NULL)) { scan(); }
        }
        return 0;
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status) { ESP_LOGW(T, "connect failed %d", ev->connect.status); scan(); return 0; }
        conn = ev->connect.conn_handle; vh = 0; enc = false; value[0] = 0; links++; lost_at = 0; state = CONNECTED;
        ESP_LOGI(T, "CONNECTED, link %d", links);
        ble_gattc_exchange_mtu(conn, NULL, NULL);   /* the 30-octet value needs more than the default MTU */
        ble_gattc_disc_chrs_by_uuid(conn, 1, 0xffff, &CHR.u, on_chr, NULL);
        return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
        enc = ev->enc_change.status == 0;
        ESP_LOGI(T, "encryption %s (status %d)", enc ? "on" : "failed", ev->enc_change.status);
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGW(T, "DISCONNECT reason=0x%x after ok=%d bad=%d", ev->disconnect.reason, reads_ok, reads_bad);
        conn = BLE_HS_CONN_HANDLE_NONE; vh = 0; enc = false; lost_at = esp_timer_get_time();
        scan();
        return 0;
    }
    return 0;
}

static void synced(void) { ESP_LOGI(T, "host synced, scanning for %s", NAME); scan(); }
static void host_task(void *p) { nimble_port_run(); nimble_port_freertos_deinit(); }

void app_main(void)
{
    nvs_flash_init();
    display_init();
    xTaskCreate(display_task, "disp", 4096, NULL, 3, NULL);
    nimble_port_init();
    ble_hs_cfg.sync_cb = synced;
    /* no bonding: the peripheral example keeps no keys across a reset, so pair afresh on every link */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT; ble_hs_cfg.sm_bonding = 0; ble_hs_cfg.sm_mitm = 0; ble_hs_cfg.sm_sc = 1;
    nimble_port_freertos_init(host_task);
    xTaskCreate(read_task, "read", 4096, NULL, 4, NULL);
}
