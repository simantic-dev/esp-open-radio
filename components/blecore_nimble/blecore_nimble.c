/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* NimBLE host transport -> blecore HCI. Public host API only (nimble/transport.h). */
#include <string.h>
#if __has_include("syscfg/syscfg.h")   /* apps without the NimBLE host share the component dirs and get an empty file */
#include "syscfg/syscfg.h"
#include "nimble/transport.h"
#include "os/os_mbuf.h"
#include "blecore_hci.h"
#include "blecore_nimble.h"

void (*blecore_nimble_evt_log)(const uint8_t *pkt, size_t len);
volatile unsigned blecore_nimble_evt_drop, blecore_nimble_acl_rx_drop, blecore_nimble_acl_tx_rej;

static void free_buf(void *b)
{
#if MYNEWT_VAL(MP_RUNTIME_ALLOC)
    ble_transport_free(BLE_HCI_CMD, b);
#else
    ble_transport_free(b);
#endif
}

/* controller -> host: pkt starts with the H4 indicator, which NimBLE's API does not carry */
static void sink_evt(const uint8_t *pkt, size_t len)
{
    if (blecore_nimble_evt_log) { blecore_nimble_evt_log(pkt, len); }
    int discardable = pkt[1] == 0x3e && pkt[3] == 0x02;   /* LE Advertising Report */
    uint8_t *e = ble_transport_alloc_evt(discardable);
    if (!e) { blecore_nimble_evt_drop++; return; }
    memcpy(e, pkt + 1, len - 1);
    ble_transport_to_hs_evt(e);
}

static void sink_acl(const uint8_t *pkt, size_t len)
{
    struct os_mbuf *om = ble_transport_alloc_acl_from_ll();
    if (!om) { blecore_nimble_acl_rx_drop++; return; }
    if (os_mbuf_append(om, pkt + 1, len - 1) != 0) { os_mbuf_free_chain(om); blecore_nimble_acl_rx_drop++; return; }
    ble_transport_to_hs_acl(om);
}

static const blecore_hci_sink_t SINK = { sink_evt, sink_acl };

esp_err_t blecore_nimble_init(const uint8_t public_addr[6])
{
    blecore_hci_set_sink(&SINK);
    return blecore_hci_init(public_addr);
}

void ble_transport_ll_init(void) {}
void ble_transport_ll_deinit(void) {}

/* host -> controller. Called on the host task; the reply is delivered synchronously, which the host's ack semaphore allows. */
int ble_transport_to_ll_cmd_impl(void *buf)
{
    static uint8_t cmd[1 + 3 + 255], evt[80];
    const uint8_t *c = buf;
    cmd[0] = 0x01; memcpy(cmd + 1, c, 3 + (size_t)c[2]);
    free_buf(buf);
    size_t n = blecore_hci_command(cmd, 4 + (size_t)cmd[3], evt, sizeof evt);
    if (n) { sink_evt(evt, n); blecore_hci_flush(); }
    return 0;
}

int ble_transport_to_ll_acl_impl(struct os_mbuf *om)
{
    uint8_t pkt[1 + 4 + 251];
    uint16_t n = OS_MBUF_PKTLEN(om);
    pkt[0] = 0x02;
    if (n <= sizeof pkt - 1 && os_mbuf_copydata(om, 0, n, pkt + 1) == 0) { if (blecore_hci_acl(pkt, 1u + n)) { blecore_nimble_acl_tx_rej++; } }
    os_mbuf_free_chain(om);
    return 0;
}

int ble_transport_to_ll_iso_impl(struct os_mbuf *om) { os_mbuf_free_chain(om); return -1; }
#endif
