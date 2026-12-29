/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* ESP32-C6 Wi-Fi MAC: receive ring and transmit slot 0, by the register facts in docs/measured-behaviour.md E264 (issue #68).
 * Still closed: the PHY. ESP-IDF's public RF-test calls put it in receive on a channel; the MAC writes below are ours. */
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_private/esp_modem_clock.h"
#include "soc/periph_defs.h"
#include "esp_phy_init.h"
#include "esp_phy_cert_test.h"
#include "esp_rom_sys.h"
#include "radio.h"

#define MAC(o) (*(volatile uint32_t *)(0x600a4000u + (o)))
#define RX_BASE 0x084
#define RX_CTRL 0x080
#define TX_LIST 0xd6c            /* slot 0: low 20 bits of the descriptor address; bits 31 and 30 send */
#define TX_LEN 0x1488
#define INT_RAW 0xc44
#define INT_CLEAR 0xc4c
#define TX_DONE (1u << 7)

#define RX_EMPTY 0x80000400u     /* shortcut: 1024-byte buffers, the only size tried; a longer frame is dropped */
#ifdef OPENWIFI_SIM              /* sim 0.11.11 differs from the board in two places; the board is right, and the default */
#define RX_HEAD 92
#define SENT() (!(MAC(TX_LIST) & 1u << 30))
#else
#define RX_HEAD 104              /* bytes the MAC stores before the frame */
#define SENT() (MAC(INT_RAW) & TX_DONE)
#endif
#define RX_LEN (RX_HEAD - 8)     /* 12 bits: the frame's length with FCS */
#define RX_N 16

struct desc { volatile uint32_t word0; const void *buf; struct desc *next; };
static struct desc rxd[RX_N], txd;
static uint32_t rxb[RX_N][256], txb[2 + 256];
static int rx_at;
uint32_t radio_rx_count, radio_rx_dropped, radio_tx_count, radio_tx_failed;

static void receive_task(void *ch) { esp_phy_test_start_stop(3); esp_phy_wifi_rx((intptr_t)ch, 0); vTaskDelete(NULL); }

void radio_on(int channel)
{
    modem_clock_module_enable(PERIPH_WIFI_MODULE);
    esp_wifi_power_domain_on(); esp_phy_rftest_config(1); esp_phy_rftest_init();
    xTaskCreate(receive_task, "phy", 20480, (void *)(intptr_t)channel, 0, NULL);     /* the call spins and does not return */
    vTaskDelay(pdMS_TO_TICKS(500));
    for (int i = 0; i < RX_N; i++) rxd[i] = (struct desc){ RX_EMPTY, rxb[i], &rxd[(i + 1) % RX_N] };
    MAC(RX_BASE) = (uint32_t)rxd; MAC(RX_CTRL) = 0x80000001;
}

size_t radio_rx(uint8_t *f, size_t max)
{
    for (int tried = 0; tried < RX_N; tried++) {
        struct desc *d = &rxd[rx_at]; uint32_t w = d->word0;
        if (w == RX_EMPTY) return 0;
        const uint8_t *b = (const uint8_t *)d->buf;
        size_t stored = w >> 14 & 0x3fff, len = (b[RX_LEN] | b[RX_LEN + 1] << 8) & 0xfff;
        int ok = len > 4 && len - 4 <= max && stored <= sizeof rxb[0] && RX_HEAD + len - 4 <= stored;
        if (ok) memcpy(f, b + RX_HEAD, len - 4);
        d->word0 = RX_EMPTY; rx_at = (rx_at + 1) % RX_N;
        if (ok) { radio_rx_count++; return len - 4; }
        radio_rx_dropped++;
    }
    return 0;
}

int radio_tx(const uint8_t *f, size_t len)
{
    if (len + 8 > sizeof txb) return -1;
    size_t air = len + 4;                                                            /* the MAC adds the FCS */
    txb[0] = air; txb[1] = 0; memcpy(txb + 2, f, len);
    txd = (struct desc){ 0xc0000000u | (8 + air) << 14 | 0x58, txb, NULL };
    MAC(INT_CLEAR) = TX_DONE;
    MAC(TX_LIST) = (uint32_t)&txd & 0xfffff; MAC(TX_LEN) = air;
    MAC(TX_LIST) |= 0xc0000000u;
    for (int us = 0; us < 20000; us += 10) {
        if (SENT()) { radio_tx_count++; return 0; }
        esp_rom_delay_us(10);
    }
    radio_tx_failed++; return -1;
}
