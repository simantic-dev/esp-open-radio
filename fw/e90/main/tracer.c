/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E65 store tracer. See tracer.h. */
#include "tracer.h"
#include <string.h>
#include "esp_attr.h"
#include "riscv/csr.h"
#include "riscv/rv_utils.h"
#include "esp_rom_sys.h"
#include "rom/ets_sys.h"

#define CAP 6144u   /* E68: 8192 moved the heap so that a task stack sat inside the EM trigger window (every context switch trapped; the run never ended) */
static DRAM_ATTR trace_rec_t ring[CAP];
static DRAM_ATTR volatile uint32_t n_rec, n_drop;
volatile uint32_t trace_mode_after, trace_last_mtval, trace_last_mepc, trace_other_cause;
volatile uint32_t trace_dram_lo, trace_dram_hi;   /* E68: DRAM accesses outside [lo,hi) are performed but not logged (0,0 = log all) */
static DRAM_ATTR volatile uint32_t n_unlogged;
static DRAM_ATTR uint32_t ring_ra[CAP];
static DRAM_ATTR uint32_t gate_entry, gate_ret, gate_win_base, gate_win_half; static DRAM_ATTR int gate_win_rw;
DRAM_ATTR volatile uint32_t trace_gate_active, trace_gate_enters, trace_gate_exits;
DRAM_ATTR uint32_t trace_gate_win2_base, trace_gate_win2_size;
static DRAM_ATTR uint32_t orig_base;             /* IDF's _vector_table */
static IRAM_ATTR __attribute__((aligned(256))) uint32_t my_table[32];
/* E67: interrupt entries 1..31 go through a stub that re-enables triggers
 * (tcontrol.MTE) before IDF's handler. The C3 clears MTE on every trap entry
 * and restores it on mret, so without this no store made inside an ISR is
 * ever seen -- E65's trace stopped at Adv Enable for exactly that reason. */
static IRAM_ATTR __attribute__((aligned(4))) uint32_t my_stubs[31 * 2];
#define CSRSI_TCONTROL_MTE 0x7a546073u   /* csrrsi x0, tcontrol(0x7a5), 8 */

/* register file image saved by the entry stub: x1..x31 at frame[1..31], frame[0] = mepc */
struct frame { uint32_t x[32]; };

static inline uint32_t jal_x0(uint32_t from, uint32_t to)
{
    int32_t off = (int32_t)(to - from);
    uint32_t imm20 = (off >> 20) & 1, imm10_1 = (off >> 1) & 0x3ff, imm11 = (off >> 11) & 1, imm19_12 = (off >> 12) & 0xff;
    return (imm20 << 31) | (imm10_1 << 21) | (imm11 << 20) | (imm19_12 << 12) | 0x6f;
}

/* E68: decode a load at pc; returns length or 0. *rd, *addr, *width, *sext set. */
static IRAM_ATTR uint32_t decode_load(const struct frame *f, uint32_t pc, uint32_t *rd, uint32_t *addr, uint32_t *width, uint32_t *sext)
{
    uint16_t lo = *(const uint16_t *)pc;
    if ((lo & 3u) == 3u) {                                   /* 32-bit: opcode 0x03 */
        uint32_t ins = lo | ((uint32_t)*(const uint16_t *)(pc + 2) << 16);
        if ((ins & 0x7fu) != 0x03u) { return 0; }
        uint32_t f3 = (ins >> 12) & 7u, rs1 = (ins >> 15) & 31u;
        int32_t imm = (int32_t)ins >> 20;
        if ((f3 & 3u) == 3u || f3 > 5u) { return 0; }
        *rd = (ins >> 7) & 31u; *addr = (rs1 ? f->x[rs1] : 0u) + (uint32_t)imm; *width = 1u << (f3 & 3u); *sext = (f3 < 4u); return 4u;
    }
    if ((lo & 3u) == 0u && ((lo >> 13) & 7u) == 2u) {        /* c.lw */
        uint32_t rs1 = ((lo >> 7) & 7u) + 8u;
        uint32_t uimm = (((lo >> 10) & 7u) << 3) | (((lo >> 6) & 1u) << 2) | (((lo >> 5) & 1u) << 6);
        *rd = ((lo >> 2) & 7u) + 8u; *addr = f->x[rs1] + uimm; *width = 4u; *sext = 0; return 2u;
    }
    if ((lo & 3u) == 2u && ((lo >> 13) & 7u) == 2u) {        /* c.lwsp */
        uint32_t uimm = (((lo >> 4) & 7u) << 2) | (((lo >> 12) & 1u) << 5) | (((lo >> 2) & 3u) << 6);
        *rd = (lo >> 7) & 31u; *addr = f->x[2] + uimm; *width = 4u; *sext = 0; return 2u;
    }
    return 0;
}

/* Decode the store at pc using the saved registers; returns length (2/4) or 0. */
static IRAM_ATTR uint32_t decode_store(const struct frame *f, uint32_t pc, uint32_t *addr, uint32_t *val, uint32_t *width)
{
    uint16_t lo = *(const uint16_t *)pc;
    if ((lo & 3u) == 3u) {                                   /* 32-bit */
        uint32_t ins = lo | ((uint32_t)*(const uint16_t *)(pc + 2) << 16);
        if ((ins & 0x7fu) != 0x23u) { return 0; }
        uint32_t f3 = (ins >> 12) & 7u, rs1 = (ins >> 15) & 31u, rs2 = (ins >> 20) & 31u;
        int32_t imm = (int32_t)(((ins >> 25) << 5) | ((ins >> 7) & 0x1fu)); if (imm & 0x800) { imm -= 0x1000; }
        if (f3 > 2u) { return 0; }
        *addr = (rs1 ? f->x[rs1] : 0u) + (uint32_t)imm; *val = rs2 ? f->x[rs2] : 0u; *width = 1u << f3; return 4u;   /* x0 reads as 0; frame[0] holds mepc */
    }
    if ((lo & 3u) == 0u && ((lo >> 13) & 7u) == 6u) {        /* c.sw */
        uint32_t rs1 = ((lo >> 7) & 7u) + 8u, rs2 = ((lo >> 2) & 7u) + 8u;
        uint32_t uimm = (((lo >> 10) & 7u) << 3) | (((lo >> 6) & 1u) << 2) | (((lo >> 5) & 1u) << 6);
        *addr = f->x[rs1] + uimm; *val = f->x[rs2]; *width = 4u; return 2u;
    }
    if ((lo & 3u) == 2u && ((lo >> 13) & 7u) == 6u) {        /* c.swsp */
        uint32_t rs2 = (lo >> 2) & 31u;
        uint32_t uimm = (((lo >> 9) & 15u) << 2) | (((lo >> 7) & 3u) << 6);
        *addr = f->x[2] + uimm; *val = rs2 ? f->x[rs2] : 0u; *width = 4u; return 2u;
    }
    return 0;
}

/* Called from the entry stub with the frame; returns the new mepc. */
static DRAM_ATTR volatile uint32_t n_trap;
IRAM_ATTR uint32_t trace_trap(struct frame *f)
{
    uint32_t pc = f->x[0];
    if (gate_entry) {                                         /* E83: the gate */
        if (pc == gate_entry && !trace_gate_active) {
            trace_gate_active = 1u; trace_gate_enters++; gate_ret = f->x[1];
            rv_utils_clear_breakpoint(1); rv_utils_set_breakpoint(2, gate_ret);
            if (gate_win_rw) { rv_utils_set_watchpoint(4, gate_win_base, gate_win_half, true, true); rv_utils_set_watchpoint(5, gate_win_base + gate_win_half, gate_win_half, true, true); }
            else { rv_utils_set_watchpoint(4, gate_win_base, gate_win_half, false, true); rv_utils_set_watchpoint(5, gate_win_base + gate_win_half, gate_win_half, false, true); }
            if (trace_gate_win2_size) { rv_utils_set_watchpoint(6, trace_gate_win2_base, trace_gate_win2_size, gate_win_rw != 0, true); }
            return pc;
        }
        if (pc == gate_ret && trace_gate_active) {
            trace_gate_active = 0u; trace_gate_exits++;
            rv_utils_clear_watchpoint(4); rv_utils_clear_watchpoint(5); rv_utils_clear_watchpoint(6);
            rv_utils_clear_breakpoint(2); rv_utils_set_breakpoint(1, gate_entry);
            return pc;
        }
    }
    if ((++n_trap & 16383u) == 0u) { ets_printf("  TRACE traps=%u logged=%u dropped=%u unlogged=%u at pc %08x mtval %08x\n", (unsigned)n_trap, (unsigned)n_rec, (unsigned)n_drop, (unsigned)n_unlogged, (unsigned)pc, (unsigned)RV_READ_CSR(mtval)); }   /* E68 diagnostic: a storm shows here even when the ring is full */
    uint32_t addr = 0, val = 0, w = 0;
    trace_last_mtval = RV_READ_CSR(mtval); trace_last_mepc = pc;
    uint32_t len = decode_store(f, pc, &addr, &val, &w);
    if (!len) {                                               /* E68: a load? perform it into the frame, log the value read */
        uint32_t rd, sext;
        len = decode_load(f, pc, &rd, &addr, &w, &sext);
        if (!len) {                                           /* neither: say so once (ROM printf, works in a trap), skip 4 and hope */
            if (trace_other_cause++ == 0u) { ets_printf("  TRACE other-cause: pc %08x ins %08x mtval %08x\n", (unsigned)pc, (unsigned)(*(const uint16_t *)pc | ((uint32_t)*(const uint16_t *)(pc + 2) << 16)), (unsigned)RV_READ_CSR(mtval)); }
            return pc + 4u;
        }
        if (w == 4u) { val = *(volatile uint32_t *)addr; }
        else if (w == 2u) { uint32_t t = *(volatile uint16_t *)addr; val = sext ? (uint32_t)(int32_t)(int16_t)t : t; }
        else { uint32_t t = *(volatile uint8_t *)addr; val = sext ? (uint32_t)(int32_t)(int8_t)t : t; }
        if (rd) { f->x[rd] = val; }
        uint32_t i = (gate_entry && !trace_gate_active) ? CAP : n_rec;   /* E83: closed gate logs nothing (counted as dropped) */
        if ((i & 4095u) == 0u) { ets_printf("  TRACE heartbeat n=%u load pc %08x addr %08x val %08x\n", (unsigned)i, (unsigned)pc, (unsigned)addr, (unsigned)val); }   /* E68 diagnostic */
        if (i < CAP) { ring[i].cyc = RV_READ_CSR(CSR_PCCR_MACHINE); ring[i].addr = addr; ring[i].val = val; ring[i].pc = pc; ring[i].ins = *(const uint16_t *)pc | ((uint32_t)*(const uint16_t *)(pc + 2) << 16); ring_ra[i] = f->x[1]; n_rec = i + 1u; }
        else { n_drop++; }
        return pc + len;
    }
    if (trace_dram_hi && addr >= 0x3fc80000u && addr < 0x3fd00000u && (addr < trace_dram_lo || addr >= trace_dram_hi)) {   /* E68: a heap neighbour of the EM window */
        n_unlogged++;
        if (!trace_mode_after) { if (w == 4u) { *(volatile uint32_t *)addr = val; } else if (w == 2u) { *(volatile uint16_t *)addr = (uint16_t)val; } else { *(volatile uint8_t *)addr = (uint8_t)val; } }
        return pc + len;
    }
    uint32_t i = (gate_entry && !trace_gate_active) ? CAP : n_rec;   /* E83: closed gate logs nothing (counted as dropped) */
    if ((i & 4095u) == 0u) { ets_printf("  TRACE heartbeat n=%u store pc %08x addr %08x val %08x\n", (unsigned)i, (unsigned)pc, (unsigned)addr, (unsigned)val); }   /* E68 diagnostic */
    if (i < CAP) { ring[i].cyc = RV_READ_CSR(CSR_PCCR_MACHINE); ring[i].addr = addr; ring[i].val = val; ring[i].pc = pc; ring[i].ins = *(const uint16_t *)pc | ((uint32_t)*(const uint16_t *)(pc + 2) << 16); ring_ra[i] = f->x[1]; n_rec = i + 1u; }
    else { n_drop++; }
    if (!trace_mode_after) {                                  /* the store has not happened yet: do it */
        if (w == 4u) { *(volatile uint32_t *)addr = val; }
        else if (w == 2u) { *(volatile uint16_t *)addr = (uint16_t)val; }
        else { *(volatile uint8_t *)addr = (uint8_t)val; }
    }
    return pc + len;
}

/* Entry stub: save x1..x31 and mepc into a 128-byte frame, call trace_trap,
 * write back mepc, restore, mret. Non-breakpoint causes go to IDF's entry 0. */
__attribute__((naked, section(".iram1"))) static void trace_entry(void)
{
    __asm__ volatile (
        "addi sp, sp, -128\n"
        "sw t0, 20(sp)\n"          /* x5 */
        "csrr t0, mcause\n"
        "addi t0, t0, -3\n"
        "bnez t0, 1f\n"
        "sw x1, 4(sp)\n  sw x3, 12(sp)\n sw x4, 16(sp)\n sw x6, 24(sp)\n sw x7, 28(sp)\n"
        "sw x8, 32(sp)\n sw x9, 36(sp)\n sw x10, 40(sp)\n sw x11, 44(sp)\n sw x12, 48(sp)\n sw x13, 52(sp)\n"
        "sw x14, 56(sp)\n sw x15, 60(sp)\n sw x16, 64(sp)\n sw x17, 68(sp)\n sw x18, 72(sp)\n sw x19, 76(sp)\n"
        "sw x20, 80(sp)\n sw x21, 84(sp)\n sw x22, 88(sp)\n sw x23, 92(sp)\n sw x24, 96(sp)\n sw x25, 100(sp)\n"
        "sw x26, 104(sp)\n sw x27, 108(sp)\n sw x28, 112(sp)\n sw x29, 116(sp)\n sw x30, 120(sp)\n sw x31, 124(sp)\n"
        "addi t0, sp, 128\n sw t0, 8(sp)\n"       /* x2 = sp before the trap */
        "csrr t0, mepc\n sw t0, 0(sp)\n"
        "mv a0, sp\n"
        "call trace_trap\n"
        "csrw mepc, a0\n"
        "lw x1, 4(sp)\n  lw x3, 12(sp)\n lw x4, 16(sp)\n lw x5, 20(sp)\n lw x6, 24(sp)\n lw x7, 28(sp)\n"
        "lw x8, 32(sp)\n lw x9, 36(sp)\n lw x10, 40(sp)\n lw x11, 44(sp)\n lw x12, 48(sp)\n lw x13, 52(sp)\n"
        "lw x14, 56(sp)\n lw x15, 60(sp)\n lw x16, 64(sp)\n lw x17, 68(sp)\n lw x18, 72(sp)\n lw x19, 76(sp)\n"
        "lw x20, 80(sp)\n lw x21, 84(sp)\n lw x22, 88(sp)\n lw x23, 92(sp)\n lw x24, 96(sp)\n lw x25, 100(sp)\n"
        "lw x26, 104(sp)\n lw x27, 108(sp)\n lw x28, 112(sp)\n lw x29, 116(sp)\n lw x30, 120(sp)\n lw x31, 124(sp)\n"
        "addi sp, sp, 128\n"
        "mret\n"
        "1:\n"
        "lw t0, 20(sp)\n addi sp, sp, 128\n"
        "la t0, orig_base\n lw t0, 0(t0)\n jr t0\n"      /* IDF's exception entry (t0 clobbered: only its panic dump sees it) */
    );
}

void trace_install(void)
{
    orig_base = RV_READ_CSR(mtvec) & ~0xffu;
    my_table[0] = jal_x0((uint32_t)&my_table[0], (uint32_t)&trace_entry);
    for (unsigned i = 1; i < 32u; i++) {
        uint32_t *st = &my_stubs[(i - 1u) * 2u];
        st[0] = CSRSI_TCONTROL_MTE;
        st[1] = jal_x0((uint32_t)&st[1], orig_base + 4u * i);
        my_table[i] = jal_x0((uint32_t)&my_table[i], (uint32_t)st);
    }
    __asm__ volatile ("fence.i");
    RV_WRITE_CSR(mtvec, (uint32_t)my_table | 1u);
}

void trace_arm(uint32_t base, uint32_t size)
{
    n_rec = 0; n_drop = 0;
    rv_utils_set_watchpoint(0, base, size, false, true);
}
void trace_arm_n(int n, uint32_t base, uint32_t size) { rv_utils_set_watchpoint(n, base, size, false, true); }
void trace_arm_rw(int n, uint32_t base, uint32_t size) { rv_utils_set_watchpoint(n, base, size, true, true); }   /* E68: loads too */
/* E68: an exact [lo, hi) range on triggers n and n+1 (mcontrol match >= / <, chained),
 * stores only. MEASURED (self-test): the ESP32-C3 does not chain -- each trigger
 * fires on its own, so this is unusable there; kept for the record. */
void trace_arm_range(int n, uint32_t lo, uint32_t hi)
{
    RV_WRITE_CSR(tselect, n);
    RV_WRITE_CSR(tcontrol, TCONTROL_MPTE | TCONTROL_MTE);
    RV_WRITE_CSR(tdata2, lo);
    RV_WRITE_CSR(tdata1, TDATA1_USER | TDATA1_MACHINE | (2u << 7) | (1u << 11) | TDATA1_STORE);
    RV_WRITE_CSR(tselect, n + 1);
    RV_WRITE_CSR(tcontrol, TCONTROL_MPTE | TCONTROL_MTE);
    RV_WRITE_CSR(tdata2, hi);
    RV_WRITE_CSR(tdata1, TDATA1_USER | TDATA1_MACHINE | (3u << 7) | TDATA1_STORE);
}
void trace_disarm(void) { for (int i = 0; i < 8; i++) { rv_utils_clear_watchpoint(i); } }
uint32_t trace_count(void) { return n_rec; }
uint32_t trace_dropped(void) { return n_drop; }
uint32_t trace_unlogged(void) { return n_unlogged; }
const trace_rec_t *trace_ring(void) { return ring; }
uint32_t trace_cap(void) { return CAP; }

const uint32_t *trace_ring_ra(void) { return ring_ra; }
void trace_gate_arm(uint32_t entry_pc, uint32_t win_base, uint32_t win_half, int win_rw)
{
    gate_entry = entry_pc; gate_win_base = win_base; gate_win_half = win_half; gate_win_rw = win_rw;
    trace_gate_active = 0u; rv_utils_set_breakpoint(1, entry_pc);
}
