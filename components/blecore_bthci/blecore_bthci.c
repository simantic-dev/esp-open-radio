/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* bt-hci transport -> blecore HCI. Public blecore_hci.h API only. */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/ringbuf.h"
#include "blecore_hci.h"
#include "blecore_bthci.h"

static RingbufHandle_t s_rx;      /* controller -> host packets, whole items */
static SemaphoreHandle_t s_ready; /* given on every queued packet */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
volatile unsigned blecore_bthci_rx_drop;

static void push(const uint8_t *pkt, size_t len)
{
    if (xRingbufferSend(s_rx, pkt, len, 0) != pdTRUE) { blecore_bthci_rx_drop++; }
    xSemaphoreGive(s_ready);
}

static const blecore_hci_sink_t s_sink = { .evt = push, .acl = push };

esp_err_t blecore_bthci_init(const uint8_t public_addr[6])
{
    s_rx = xRingbufferCreate(4096, RINGBUF_TYPE_NOSPLIT);
    s_ready = xSemaphoreCreateBinary();
    if (!s_rx || !s_ready) { return ESP_ERR_NO_MEM; }
    blecore_hci_set_sink(&s_sink);
    return blecore_hci_init(public_addr);
}

int blecore_bthci_read(uint8_t *buf, size_t max)
{
    size_t len;
    uint8_t *item = xRingbufferReceive(s_rx, &len, 0);
    if (!item) { return 0; }
    int r = len <= max ? (int)len : -(int)len;
    if (r > 0) { memcpy(buf, item, len); }
    vRingbufferReturnItem(s_rx, item);
    return r;
}

uint8_t blecore_bthci_write(const uint8_t *pkt, size_t len)
{
    if (len && pkt[0] == 0x02) { return blecore_hci_acl(pkt, len); }
    uint8_t evt[260];
    size_t n = blecore_hci_command(pkt, len, evt, sizeof evt);
    if (n) { push(evt, n); }
    blecore_hci_flush();  /* events that must follow this command's Command Status */
    return 0;
}

void blecore_bthci_wait(uint32_t ticks) { xSemaphoreTake(s_ready, ticks); }
void blecore_bthci_cs_enter(void) { portENTER_CRITICAL_SAFE(&s_mux); }
void blecore_bthci_cs_exit(void) { portEXIT_CRITICAL_SAFE(&s_mux); }
