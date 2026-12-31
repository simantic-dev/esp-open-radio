/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* A minimal 802.11 access point for an open or WPA2-PSK network: beacons, joining, and data between the stations and the host. From IEEE
 * 802.11-2020. No hardware and no ESP-IDF in here, so tests/host runs it. Not here: stations that sleep, forwarding between stations. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "wpa.h"                /* STA_MTU, STA_FRAME_MAX */

#define AP_BEACON_US (100 * 1024)
#define AP_STA_MAX 4
#define AP_IDLE_US (300 * 1000000ull)   /* a station silent for this long loses its place when another one needs it */

struct ap_sta {
    uint8_t mac[6]; bool used, joined;
    uint16_t last_seq[17];              /* one per traffic identifier, 16 without */
    uint64_t heard_us, next_us;
    int step, tries;                    /* 4-way handshake: 1 waits for message 2, 2 for message 4, 0 done */
    struct wpa wpa;
};
struct ap {
    uint8_t mac[6], ssid[32], ssid_len, channel;
    uint16_t seq;
    bool secure; struct wpa group;      /* shortcut: one group key until restart; change it when a station leaves, once strangers share the network */
    struct ap_sta sta[AP_STA_MAX];      /* association identifier = index + 1 */
};

void ap_tx(const uint8_t *frame, size_t len);    /* provided by the user: put one frame, without FCS, on air */

/* Returns false on invalid credentials, leaving state unchanged. */
bool ap_init(struct ap *a, const uint8_t mac[6], const char *ssid, const char *password, uint8_t channel);   /* password NULL: an open network */
void ap_tick(struct ap *a, uint64_t now_us);     /* call every few ms: repeats unanswered handshake messages */
bool ap_ready(const struct ap *a, int i);        /* station i can exchange data */
void ap_beacon(struct ap *a, uint64_t now_us);   /* call every AP_BEACON_US; now_us is the network's clock */
/* One received frame without FCS. Returns the length of the Ethernet frame written to eth (at least STA_FRAME_MAX bytes), or 0. */
size_t ap_rx(struct ap *a, const uint8_t *f, size_t len, uint64_t now_us, uint8_t *eth);
int ap_send_eth(struct ap *a, const uint8_t *eth, size_t len);   /* 0 when sent, -1 when the station is not joined or the length is out of range */
