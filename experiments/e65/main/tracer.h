/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct { uint32_t cyc, addr, val, pc, ins; } trace_rec_t;
/* Non-halting store trace via RISC-V trigger 0: every store into
 * [base, base+size) (size a power of two) traps, is decoded and logged,
 * then performed and skipped. Machine mode, works inside ISRs. */
void trace_install(void);                    /* private vector table */
void trace_arm(uint32_t base, uint32_t size);
void trace_arm_n(int n, uint32_t base, uint32_t size);
void trace_arm_rw(int n, uint32_t base, uint32_t size);
void trace_arm_range(int n, uint32_t lo, uint32_t hi);   /* E68: exact [lo,hi) on triggers n,n+1 (chained >= / <), stores only */   /* E68: stores and loads (loads logged with the value read; decode by opcode) */
void trace_disarm(void);
uint32_t trace_count(void);
uint32_t trace_dropped(void);
uint32_t trace_unlogged(void);                /* E68: DRAM stores performed but not logged (outside trace_dram_lo..hi) */
extern volatile uint32_t trace_dram_lo, trace_dram_hi;
const trace_rec_t *trace_ring(void);
uint32_t trace_cap(void);
extern volatile uint32_t trace_mode_after;   /* set by the self-test: 1 if the trap lands after the store */
extern volatile uint32_t trace_last_mtval, trace_last_mepc, trace_other_cause;
