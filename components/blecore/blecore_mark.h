/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* OPENBLE_GPIO_MARK=1 (env at build): logic-analyser markers on three C3 pins, direct stores to the GPIO set/clear registers,
 * no driver call and no print in the event path. Off by default; the macros then expand to nothing.
 *   GPIO3  -> Saleae CH7  high from blecore_conn_fire entry to blecore_conn_end exit (software event window, includes wait_end)
 *   GPIO10 -> Saleae CH6  high while drain_rx runs (the RX drain) and while the announce loop in blecore_conn_fire runs
 *   GPIO4  -> Saleae CH5  anomaly pulse, 2 stores wide: RX status bit 3 seen; an announced descriptor still unmarked
 *                         from the previous event (q_com != 0 at fire entry); the first queued descriptor not marked
 *                         sent at event end (the hardware sent an empty PDU instead: a proxy for "empty PDU at the old SN").
 *                         A long pulse (about 20 us) on link end (disconnect).
 * The pins are made outputs once per link by MARK_SETUP (run_conn, before the first event). */
#pragma once
#ifdef BLECORE_GPIO_MARK
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "soc/soc.h"
#include "esp_rom_gpio.h"
#define MARK_EV (1u << 3)
#define MARK_RX (1u << 10)
#define MARK_AN (1u << 4)
#define MARK_SETUP() do { static const uint8_t p[3] = { 3, 10, 4 }; for (unsigned i_ = 0; i_ < 3u; i_++) { esp_rom_gpio_pad_select_gpio(p[i_]); esp_rom_gpio_connect_out_signal(p[i_], SIG_GPIO_OUT_IDX, false, false); } \
    REG_WRITE(GPIO_OUT_W1TC_REG, MARK_EV | MARK_RX | MARK_AN); REG_WRITE(GPIO_ENABLE_W1TS_REG, MARK_EV | MARK_RX | MARK_AN); } while (0)
#define MARK_HI(m) REG_WRITE(GPIO_OUT_W1TS_REG, (m))
#define MARK_LO(m) REG_WRITE(GPIO_OUT_W1TC_REG, (m))
#define MARK_PULSE() do { REG_WRITE(GPIO_OUT_W1TS_REG, MARK_AN); REG_WRITE(GPIO_OUT_W1TC_REG, MARK_AN); } while (0)
#define MARK_LONG() do { REG_WRITE(GPIO_OUT_W1TS_REG, MARK_AN); for (volatile unsigned i_ = 0; i_ < 800u; i_++) { } REG_WRITE(GPIO_OUT_W1TC_REG, MARK_AN); } while (0)
#else
#define MARK_SETUP() ((void)0)
#define MARK_HI(m) ((void)0)
#define MARK_LO(m) ((void)0)
#define MARK_PULSE() ((void)0)
#define MARK_LONG() ((void)0)
#define MARK_EV 0
#define MARK_RX 0
#endif
