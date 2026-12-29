/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* The radio side of the controller on the second controller generation (ESP32-C6), in place of adv.c, em.c and the event code of
 * conn.c. All times are microseconds of esp_timer: the CPU cycle counter loses time while the C6 idles (E267). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "blecore_adv.h"
#include "blecore_conn.h"

typedef struct { uint8_t hdr, pdu[34]; int64_t end_us; } blecore_g2_connind_t;

esp_err_t blecore_g2_init(void);
void      blecore_g2_adv_program(const blecore_adv_cfg_t *cfg);
/* One advertising event on channels 37, 38 and 39. True if it ended with a CONNECT_IND to us. */
bool      blecore_g2_adv_event(const blecore_adv_cfg_t *cfg, blecore_g2_connind_t *ci);

bool      blecore_g2_conn_start(blecore_conn_t *c, const blecore_g2_connind_t *ci);
int64_t   blecore_g2_conn_open_us(const blecore_conn_t *c);   /* when the receiver opens for the next event */
bool      blecore_g2_conn_event(blecore_conn_t *c);           /* run it: one packet each way; true if the central was heard */
bool      blecore_g2_conn_deliver(blecore_conn_t *c);         /* hand its packet to the link layer; true if the link was terminated */
void      blecore_g2_conn_end(blecore_conn_t *c);             /* schedule the next one */

/* conn.c, for the event code */
void blecore_g2_queue(blecore_conn_t *c, const uint8_t *payload, uint8_t len, uint8_t llid, uint8_t kind);
void blecore_conn_proc_done(blecore_conn_t *c, uint8_t proc);
