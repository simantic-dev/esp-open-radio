/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* A minimal 802.11 station for an open or WPA2-PSK network: frame building, parsing and the join state machine. From IEEE 802.11-2020
 * (clause numbers in sta.c). No hardware and no ESP-IDF in here, so tests/host runs it. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "wpa.h"

#define STA_MTU 576             /* what the interface sends; the receive buffers of radio.c hold 920-byte frames */
#define STA_FRAME_MAX 1024

enum sta_state { STA_SCAN, STA_AUTH, STA_ASSOC, STA_KEYS, STA_UP };
struct sta {
    uint8_t mac[6], bssid[6], ssid[32], ssid_len;
    enum sta_state state;
    uint16_t aid, seq, last_rx_seq, status;      /* status: the last non-zero status or reason code from the access point */
    uint32_t next_ms;
    int tries;
    bool secure;                                 /* WPA2-PSK wanted; wpa holds the keys */
    struct wpa wpa;
};

void sta_tx(const uint8_t *frame, size_t len);   /* provided by the user: put one frame, without FCS, on air */

void sta_init(struct sta *s, const uint8_t mac[6], const char *ssid, const char *password);   /* password NULL: an open network */
void sta_tick(struct sta *s, uint32_t now_ms);   /* call every few ms: sends and repeats the request of the current state */
/* One received frame without FCS. Returns the length of the Ethernet frame written to eth (at least STA_FRAME_MAX bytes), or 0. */
size_t sta_rx(struct sta *s, const uint8_t *f, size_t len, uint8_t *eth);
int sta_send_eth(struct sta *s, const uint8_t *eth, size_t len);   /* 0 when sent, -1 when not joined or the length is out of range */
