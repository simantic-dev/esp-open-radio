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
void trace_arm_rw(int n, uint32_t base, uint32_t size);   /* E68: stores and loads (loads logged with the value read; decode by opcode) */
void trace_disarm(void);
/* E78: accesses to these addresses are still performed but not logged (0 = unused slot) */
extern uint32_t trace_excl[2];
extern volatile uint32_t trace_n_excl;
/* E79: table mode -- per-address counts, first/last value and PC; the ring keeps only the first 4 accesses of each address */
typedef struct { uint32_t addr, n, loads, stores, changes, v_first, v_last, pc_first, pc_last; } trace_tab_t;
extern uint32_t trace_table_mode;
const trace_tab_t *trace_table(void);
uint32_t trace_table_count(void);
uint32_t trace_table_overflow(void);
/* E80: execution gate -- log only while the CPU is inside the function at trace_gate_entry
 * (breakpoint trigger 1 at its entry, trigger 2 at the return address captured on entry).
 * ring_ra[i] holds x1 (ra) at each logged access. */
extern uint32_t trace_gate_entry;
extern volatile uint32_t trace_gate_active, trace_gate_enters, trace_gate_exits;
const uint32_t *trace_ring_ra(void);
void trace_gate_arm(uint32_t entry_pc);
uint32_t trace_count(void);
uint32_t trace_dropped(void);
const trace_rec_t *trace_ring(void);
uint32_t trace_cap(void);
extern volatile uint32_t trace_mode_after;   /* set by the self-test: 1 if the trap lands after the store */
extern volatile uint32_t trace_last_mtval, trace_last_mepc, trace_other_cause;
