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
/* E83: execution gate. Breakpoint trigger 1 on entry_pc opens it, trigger 2 on the
 * return address captured at entry closes it. While open, triggers 4/5 cover
 * [win_base, +2*win_half) (store-only, or loads too if win_rw) and every logged
 * access carries ra. Nothing is logged while the gate is closed. */
void trace_gate_arm(uint32_t entry_pc, uint32_t win_base, uint32_t win_half, int win_rw);
extern uint32_t trace_gate_win2_base, trace_gate_win2_size;   /* E84: a third window (trigger 6), armed with the gate; 0 = none */
extern volatile uint32_t trace_gate_active, trace_gate_enters, trace_gate_exits;
const uint32_t *trace_ring_ra(void);
uint32_t trace_count(void);
uint32_t trace_dropped(void);
uint32_t trace_unlogged(void);                /* E68: DRAM stores performed but not logged (outside trace_dram_lo..hi) */
extern volatile uint32_t trace_dram_lo, trace_dram_hi;
const trace_rec_t *trace_ring(void);
uint32_t trace_cap(void);
extern volatile uint32_t trace_mode_after;   /* set by the self-test: 1 if the trap lands after the store */
extern volatile uint32_t trace_last_mtval, trace_last_mepc, trace_other_cause;
