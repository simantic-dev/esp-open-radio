/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* ESP32-C6: our own Wi-Fi MAC joins an open or WPA2 network, gets an address by DHCP (lwIP) and pings the gateway.
 * Console, one command per line: j SSID [PASSWORD] (join; the channel is fixed at build time) | r ADDR N (read words, hex) | w ADDR VALUE (hex).  A status line every second. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "lwip/tcpip.h"
#include "lwip/etharp.h"
#include "lwip/dhcp.h"
#include "netif/ethernet.h"
#include "ping/ping_sock.h"
#include "radio.h"
#include "sta.h"

#ifndef OPENWIFI_SSID
#define OPENWIFI_SSID "openradio"
#endif
#ifndef OPENWIFI_CHANNEL
#define OPENWIFI_CHANNEL 6
#endif
#ifndef OPENWIFI_PASSWORD
#define OPENWIFI_PASSWORD NULL
#endif
static struct sta sta;
static struct netif nif;
static SemaphoreHandle_t lock;      /* sta and the transmit slot: the MAC loop and the lwIP thread both send */
static volatile uint32_t pings_ok, pings_lost;
static bool pinging;

void wpa_random(uint8_t *p, size_t n) { esp_fill_random(p, n); }
void sta_tx(const uint8_t *f, size_t n) { radio_tx(f, n); }

static err_t link_output(struct netif *n, struct pbuf *p)
{
    static uint8_t eth[14 + STA_MTU];
    if (p->tot_len > sizeof eth) return ERR_BUF;
    xSemaphoreTake(lock, portMAX_DELAY);
    pbuf_copy_partial(p, eth, p->tot_len, 0);
    int e = sta_send_eth(&sta, eth, p->tot_len);
    xSemaphoreGive(lock);
    return e ? ERR_CONN : ERR_OK;
}

static err_t nif_init(struct netif *n)
{
    n->name[0] = 'o'; n->name[1] = 'w'; n->mtu = STA_MTU; n->hwaddr_len = 6; memcpy(n->hwaddr, sta.mac, 6);
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    n->output = etharp_output; n->linkoutput = link_output;
    return ERR_OK;
}

static void add_netif(void *arg) { netif_add(&nif, NULL, NULL, NULL, NULL, nif_init, tcpip_input); netif_set_default(&nif); netif_set_up(&nif); }
static void link_up(void *arg) { netif_set_link_up(&nif); dhcp_start(&nif); }
static void link_down(void *arg) { dhcp_stop(&nif); netif_set_link_down(&nif); }

static void ping_ok(esp_ping_handle_t h, void *a) { pings_ok++; }
static void ping_lost(esp_ping_handle_t h, void *a) { pings_lost++; }
static void ping_end(esp_ping_handle_t h, void *a) { printf("PING %s ok %" PRIu32 " lost %" PRIu32 "\n", ip4addr_ntoa(netif_ip4_gw(&nif)), pings_ok, pings_lost); esp_ping_delete_session(h); }

static void ping_gateway(void)
{
    esp_ping_config_t c = ESP_PING_DEFAULT_CONFIG(); esp_ping_handle_t h;
    c.count = 20; c.interval_ms = 200; ip_addr_copy_from_ip4(c.target_addr, *netif_ip4_gw(&nif));
    esp_ping_callbacks_t cb = { .on_ping_success = ping_ok, .on_ping_timeout = ping_lost, .on_ping_end = ping_end };
    if (esp_ping_new_session(&c, &cb, &h) == ESP_OK) esp_ping_start(h);
}

static void command(char *l)
{
    char *end; uint32_t a = strtoul(l + 1, &end, 16), b = strtoul(end, NULL, 16);
    if (*l == 'r') { printf("R %08" PRIx32, a); for (uint32_t i = 0; i < b; i++) printf(" %08" PRIx32, *(volatile uint32_t *)(a + 4 * i)); printf("\n"); }
    else if (*l == 'w') { *(volatile uint32_t *)a = b; printf("W %08" PRIx32 " %08" PRIx32 "\n", a, *(volatile uint32_t *)a); }
    else if (*l == 'j') { uint8_t m[6]; memcpy(m, sta.mac, 6); char *name = strtok(l + 1, " "), *pw = strtok(NULL, " "); if (!name) return; xSemaphoreTake(lock, portMAX_DELAY); sta_init(&sta, m, name, pw); xSemaphoreGive(lock); printf("J %s\n", name); }
}

void app_main(void)
{
    static const char *const NAME[] = { "scan", "auth", "assoc", "keys", "up" };
    static uint8_t frame[STA_FRAME_MAX], eth[STA_FRAME_MAX];
    static char line[64]; size_t ln = 0; uint8_t mac[6]; uint32_t said = 0; enum sta_state was = STA_SCAN;
    nvs_flash_init(); esp_read_mac(mac, ESP_MAC_WIFI_STA);
    lock = xSemaphoreCreateMutex(); sta_init(&sta, mac, OPENWIFI_SSID, OPENWIFI_PASSWORD);
    printf("OPENWIFI ready " MACSTR "\n", MAC2STR(mac)); fflush(stdout);
    radio_on(OPENWIFI_CHANNEL); printf("radio on, channel %d\n", OPENWIFI_CHANNEL);
    tcpip_init(NULL, NULL); tcpip_callback(add_netif, NULL);
    for (;;) {
        uint32_t now = esp_timer_get_time() / 1000; size_t n;
        while ((n = radio_rx(frame, sizeof frame))) {
            xSemaphoreTake(lock, portMAX_DELAY); size_t e = sta_rx(&sta, frame, n, eth); xSemaphoreGive(lock);
            if (!e) continue;
            struct pbuf *p = pbuf_alloc(PBUF_RAW, e, PBUF_RAM);
            if (p) { pbuf_take(p, eth, e); if (nif.input(p, &nif) != ERR_OK) pbuf_free(p); }
        }
        xSemaphoreTake(lock, portMAX_DELAY); sta_tick(&sta, now); enum sta_state st = sta.state; xSemaphoreGive(lock);
        if (st != was) {
            printf("STATE %s -> %s, status %u\n", NAME[was], NAME[st], sta.status);
            if (st == STA_UP) tcpip_callback(link_up, NULL);
            else if (was == STA_UP) { tcpip_callback(link_down, NULL); pinging = false; }
            was = st;
        }
        if (st == STA_UP && !pinging && !ip4_addr_isany_val(*netif_ip4_addr(&nif))) {
            pinging = true; printf("IP %s\n", ip4addr_ntoa(netif_ip4_addr(&nif))); ping_gateway();
        }
        if (now - said >= 1000) {
            said = now;
            printf("S %s rx %" PRIu32 " dropped %" PRIu32 " tx %" PRIu32 " failed %" PRIu32 "\n", NAME[st], radio_rx_count, radio_rx_dropped, radio_tx_count, radio_tx_failed);
        }
        for (int c; (c = fgetc(stdin)) != EOF;) {
            if (c == '\n' || c == '\r') { line[ln] = 0; if (ln) command(line); ln = 0; } else if (ln < sizeof line - 1) line[ln++] = c;
        }
        vTaskDelay(1);
    }
}
