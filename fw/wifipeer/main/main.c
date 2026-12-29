/* Test equipment, not controller code: a stock ESP-IDF Wi-Fi board that sends a known frame every 100 ms and prints every frame
 * it hears from the address under test.  Channel: first byte typed on the console ('1'..'9', 'a'..'d' = 10..13); default 6.
 * 'A': become the open access point "openradio" on channel 6, with DHCP (192.168.4.1), until reset; joins and leaves are printed.
 * 'W': the same with WPA2-PSK, password "openradio1".
 * 'U' and 12 hex digits: 20 null-data frames to that address, 20 ms apart -> "U addr sent N acked M". The radio repeats a frame that
 *      gets no acknowledgement and reports it failed at the end, so M counts frames that were acknowledged. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"

static const uint8_t DUT[6] = {0xaa, 0xbb, 0xcc, 0x00, 0x00, 0x01};   /* the address the board under test sends from */
static volatile uint32_t heard, ndone, nack;
static const uint8_t PEER[6] = {2, 'o', 'r', 'p', 'e', 'e'};

static void rx(void *buf, wifi_promiscuous_pkt_type_t type)
{
    const wifi_promiscuous_pkt_t *p = buf;
    if (p->rx_ctrl.sig_len < 16 || memcmp(p->payload + 10, DUT, 6)) return;
    heard++;
    printf("H %u %d", (unsigned)p->rx_ctrl.sig_len, p->rx_ctrl.rssi);
    for (unsigned i = 0; i < p->rx_ctrl.sig_len && i < 64; i++) printf(" %02x", p->payload[i]);
    printf("\n");
}

/* picolibc (ESP-IDF v6) keeps the end-of-file flag of an empty console read, and every later read then fails */
static int key(void) { int c = getchar(); clearerr(stdin); return c; }

static void sent(const esp_80211_tx_info_t *i) { ndone++; nack += i->tx_status == WIFI_SEND_SUCCESS; }

static void unicast(void)
{
    uint8_t f[24] = {0x48, 0}, *a = f + 4; char h[3] = {0};
    for (int i = 0; i < 12; i++) {
        int c; while ((c = key()) == EOF) vTaskDelay(1);
        h[i & 1] = c; if (i & 1) a[i / 2] = strtoul(h, NULL, 16);
    }
    memcpy(f + 10, PEER, 6); memcpy(f + 16, PEER, 6);
    ndone = nack = 0; int ok = 0;
    esp_wifi_register_80211_tx_cb(sent);
    for (int i = 0; i < 20; i++) { ok += esp_wifi_80211_tx(WIFI_IF_STA, f, sizeof f, true) == ESP_OK; vTaskDelay(pdMS_TO_TICKS(20)); }
    vTaskDelay(pdMS_TO_TICKS(300)); esp_wifi_register_80211_tx_cb(NULL);
    printf("U %02x%02x%02x%02x%02x%02x queued %d done %u acked %u\n", a[0], a[1], a[2], a[3], a[4], a[5], ok, (unsigned)ndone, (unsigned)nack);
}

static void event(void *x, esp_event_base_t b, int32_t id, void *d)
{
    if (b == IP_EVENT) printf("E lease given\n");
    else if (id == WIFI_EVENT_AP_STACONNECTED) printf("E station joined, aid %d\n", ((wifi_event_ap_staconnected_t *)d)->aid);
    else if (id == WIFI_EVENT_AP_STADISCONNECTED) printf("E station left, reason %d\n", ((wifi_event_ap_stadisconnected_t *)d)->reason);
}

static void access_point(int wpa2)
{
    esp_netif_create_default_wifi_ap(); esp_wifi_stop(); esp_wifi_set_promiscuous(false); esp_wifi_set_mode(WIFI_MODE_AP);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event, NULL); esp_event_handler_register(IP_EVENT, IP_EVENT_ASSIGNED_IP_TO_CLIENT, event, NULL);
    wifi_config_t c = { .ap = { .ssid = "openradio", .channel = 6, .max_connection = 2, .authmode = WIFI_AUTH_OPEN } };
    if (wpa2) { strcpy((char *)c.ap.password, "openradio1"); c.ap.authmode = WIFI_AUTH_WPA2_PSK; }
    esp_err_t e = esp_wifi_set_config(WIFI_IF_AP, &c); if (!e) e = esp_wifi_start();
    printf("AP openradio channel 6 %s %d\n", wpa2 ? "WPA2" : "open", e);
    for (;;) vTaskDelay(1000);
}

void app_main(void)
{
    nvs_flash_init(); esp_netif_init(); esp_event_loop_create_default();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg); esp_wifi_set_storage(WIFI_STORAGE_RAM); esp_wifi_set_mode(WIFI_MODE_STA); esp_wifi_start();
    esp_wifi_set_promiscuous_rx_cb(rx); esp_wifi_set_promiscuous(true); esp_wifi_set_channel(6, WIFI_SECOND_CHAN_NONE);
    /* probe request, broadcast, from 02:6f:72:70:65:65; SSID "openradio-peer"; vendor element: counter then 00 01 02 .. 3b */
    static uint8_t f[24 + 16 + 2 + 3 + 4 + 60] = {0x40, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 2, 'o', 'r', 'p', 'e', 'e', 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0,
        0, 14, 'o', 'p', 'e', 'n', 'r', 'a', 'd', 'i', 'o', '-', 'p', 'e', 'e', 'r', 221, 67, 0x02, 0x6f, 0x72};
    for (int i = 0; i < 60; i++) f[49 + i] = i;
    printf("PEER ready %u bytes\n", (unsigned)sizeof f);
    for (uint32_t n = 0;; n++) {
        int c = key();
        if (c > '0' && c <= '9') esp_wifi_set_channel(c - '0', WIFI_SECOND_CHAN_NONE);
        else if (c >= 'a' && c <= 'd') esp_wifi_set_channel(c - 'a' + 10, WIFI_SECOND_CHAN_NONE);
        else if (c == 'A' || c == 'W') access_point(c == 'W');
        else if (c == 'U') unicast();
        memcpy(f + 45, &n, 4);
        esp_err_t e = esp_wifi_80211_tx(WIFI_IF_STA, f, sizeof f, false);
        if (n % 10 == 0) printf("S %u %u %d\n", (unsigned)n, (unsigned)heard, e);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
