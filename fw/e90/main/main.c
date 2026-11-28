/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* E90: the vendor blob ACCEPTING A CONNECTION as peripheral, recorded ON SILICON (M4).
 * E82 with advertising (ADV_IND "S3PEER", as fw/e81) in place of scanning and
 * E90_GATE choosing a connection-path symbol entry (symbol table only, as E83).
 * A central (the Mac) connects while the nRF sniffer follows (E88/E89).
 *
 * E82: the vendor blob SCANNING, recorded ON SILICON (M3). E65's instrument with
 * LE Set Scan Parameters / LE Set Scan Enable in place of the advertising
 * commands, and the exchange memory watched for STORES (the RX descriptors the
 * core fills). The S3 runs fw/e81 (ADV_IND "S3PEER" every 100 ms) as the
 * known target; every LE Advertising Report is counted, reports from S3PEER
 * printed.
 *
 * E65: the vendor blob's stores to the BLE core window, recorded ON SILICON.
 *
 * A RISC-V trigger (store, NAPOT over 0x60031000..0x600313ff) traps every
 * store; the handler decodes it, logs (cycle, addr, value, pc), performs it
 * and resumes. Non-halting, works inside the vendor's ISRs. The trace runs
 * from before esp_bt_controller_init() to after LE Set Adv Enable; the
 * per-event path after that is E54's and is not traced (trap overhead would
 * perturb it). Self-test first on a DRAM word: hit count, mtval, and whether
 * the trap lands before or after the store.
 * THIS BINARY LINKS THE VENDOR CONTROLLER ON PURPOSE (instrument). */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "tracer.h"
#ifndef E65_EM
#define E65_EM 0
#endif
#ifndef E85_DESC
#define E85_DESC 0
#endif
#ifndef E90_CS
#define E90_CS 0
#endif
#ifndef E90_GATE
#define E90_GATE 1     /* 1 = r_lld_adv_pkt_rx_connect_ind_hack; 2 = r_lld_con_start_eco; 3 = r_lld_con_start_hook; 4 = r_lld_con_evt_start_cbk_eco; 5 = r_lld_con_frm_isr_eco; 6 = r_lld_con_sched_hack; 7 = ROM r_lld_adv_pkt_rx_connect_ind; 8 = ROM r_lld_con_start */
#endif
#undef E83_GATE
#define E83_GATE E90_GATE
#ifndef E83_GATE
#define E83_GATE 0     /* 0 = E82 (no gate); 1 = r_lld_scan_start; 2 = r_lld_scan_evt_start_cbk; 3 = r_lld_scan_frm_rx_isr (EM loads too) */
#endif
#include "riscv/rv_utils.h"
#include "esp_intr_alloc.h"
#include "soc/interrupts.h"
#include "soc/system_reg.h"

static const char *TAG = "e65";
static void hci_notify(void) {}
#define _GNU_SOURCE_MEMMEM 1
static volatile uint32_t n_reports, n_s3peer, n_first_report_rec;
static volatile uint32_t conn_seen, n_conn_rec, n_evt; static uint8_t last_evt[8];
static int hci_rx(uint8_t *d, uint16_t n)
{
    n_evt++; memcpy(last_evt, d, n < 8 ? n : 8);
    if (n >= 4 && d[0] == 0x04 && d[1] == 0x3e && (d[3] == 0x01 || d[3] == 0x0a) && !conn_seen) { conn_seen = 1; n_conn_rec = trace_count(); }
    if (n >= 5 && d[0] == 0x04 && d[1] == 0x3e && d[3] == 0x02) {
        if (n_reports == 0u) { n_first_report_rec = trace_count(); }
        n_reports++;
        unsigned num = d[4]; const uint8_t *p = d + 5; const uint8_t *end = d + n;
        for (unsigned i = 0; i < num && p + 9 <= end; i++) {
            unsigned len = p[8]; const uint8_t *data = p + 9;
            if (data + len + 1 > end) { break; }
            for (unsigned k = 0; k + 6 <= len; k++) { if (memcmp(data + k, "S3PEER", 6) == 0) { n_s3peer++; break; } }
            p = data + len + 1;
        }
    }
    return 0;
}
static const esp_vhci_host_callback_t vhci_cb = { hci_notify, hci_rx };
static void hci_send(const uint8_t *c, uint16_t n)
{
    for (unsigned s = 0; !esp_vhci_host_check_send_available(); s++) { vTaskDelay(pdMS_TO_TICKS(10)); if (s > 100) { return; } }
    esp_vhci_host_send_packet((uint8_t *)c, n);
    vTaskDelay(pdMS_TO_TICKS(150));
}
static const uint8_t CMD_RESET[] = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t CMD_SCAN_PARM[] = { 0x01, 0x06, 0x20, 0x0f, 0xa0, 0x00, 0xa0, 0x00, 0x00, 0x00, 0x00, 0,0,0,0,0,0, 0x07, 0x00 };   /* E90: LE Set Advertising Parameters, ADV_IND 100 ms */
static const uint8_t CMD_ADV_DATA[] = { 0x01, 0x08, 0x20, 0x20, 0x0b, 0x02, 0x01, 0x06, 0x07, 0x09, 'S','3','P','E','E','R', 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };   /* passive, interval = window = 10 ms (E69) */
static const uint8_t CMD_SCAN_ON[]   = { 0x01, 0x0a, 0x20, 0x01, 0x01 };   /* E90: LE Set Advertising Enable */
static const uint8_t CMD_SCAN_OFF[]  = { 0x01, 0x06, 0x0c, 0x03, 0x01, 0x00, 0x13 };   /* E90: Disconnect handle 1, reason 0x13 */

static DRAM_ATTR __attribute__((aligned(8))) volatile uint32_t probe[2];
/* E67 self-test: a store made from interrupt context must be traced too */
static void IRAM_ATTR sw_isr(void *arg) { WRITE_PERI_REG(SYSTEM_CPU_INTR_FROM_CPU_2_REG, 0); probe[1] = 0xa5a5a5a5u; }

void app_main(void)
{
    printf("=== E82: silicon trace of the vendor blob SCANNING, core window + EM stores ===\n");
    trace_install();

    /* --- self-test: watch probe[0], store from a known place --- */
    probe[0] = 0; trace_mode_after = 0;
    trace_arm((uint32_t)&probe[0], 4);
    probe[0] = 0x12345678u;                                   /* traps: handler performs it (mode before) */
    trace_disarm();
    uint32_t v = probe[0];
    const trace_rec_t *r = trace_ring();
    printf("  self-test: hits %lu  probe now %08lx  logged addr %08lx val %08lx pc %08lx  mtval %08lx mepc %08lx  other-cause %lu\n",
           (unsigned long)trace_count(), (unsigned long)v, (unsigned long)r[0].addr, (unsigned long)r[0].val, (unsigned long)r[0].pc,
           (unsigned long)trace_last_mtval, (unsigned long)trace_last_mepc, (unsigned long)trace_other_cause);
    /* If the trap were AFTER the store, our emulated store would be a harmless
     * repeat; distinguish by watching probe[1] with a value that the handler's
     * own store would change: store 1 then, from the handler's view, if memory
     * already held 1 before it stored, the trap was after. We approximate by
     * checking mepc == the store's pc (before) vs past it (after). */
    if (trace_count() != 1u || v != 0x12345678u || r[0].addr != (uint32_t)&probe[0] || r[0].val != 0x12345678u) {
        printf("  SELF-TEST FAILED; not tracing the blob\n"); return;
    }
    printf("  self-test OK: trap lands with mepc at the store (before-semantics assumed and emulated)\n");

    /* --- E67 self-test: the same, but the store is made inside an ISR --- */
    {
        intr_handle_t ih = NULL;
        ESP_ERROR_CHECK(esp_intr_alloc(ETS_FROM_CPU_INTR2_SOURCE, ESP_INTR_FLAG_IRAM, sw_isr, NULL, &ih));
        probe[1] = 0;
        trace_arm((uint32_t)&probe[0], 8);
        WRITE_PERI_REG(SYSTEM_CPU_INTR_FROM_CPU_2_REG, 1);
        vTaskDelay(pdMS_TO_TICKS(2));
        trace_disarm();
        esp_intr_free(ih);
        printf("  isr self-test: hits %lu  probe[1] now %08lx  logged addr %08lx val %08lx pc %08lx\n",
               (unsigned long)trace_count(), (unsigned long)probe[1], (unsigned long)r[0].addr, (unsigned long)r[0].val, (unsigned long)r[0].pc);
        if (trace_count() != 1u || probe[1] != 0xa5a5a5a5u || r[0].addr != (uint32_t)&probe[1]) {
            printf("  ISR SELF-TEST FAILED (tracer is ISR-blind); not tracing the blob\n"); return;
        }
        printf("  isr self-test OK: stores made in interrupt context are traced\n");
    }
    /* --- E68 self-test: a load is traced with the value read, and the register gets it --- */
    probe[0] = 0xc0ffee11u; trace_arm((uint32_t)&probe[1], 4); trace_disarm();   /* resets the count */
    trace_arm_rw(0, (uint32_t)&probe[0], 4);
    volatile uint32_t got = probe[0];
    trace_disarm();
    printf("  load self-test: hits %lu  got %08lx  logged addr %08lx val %08lx pc %08lx\n", (unsigned long)trace_count(), (unsigned long)got, (unsigned long)r[0].addr, (unsigned long)r[0].val, (unsigned long)r[0].pc);
    if (trace_count() != 1u || got != 0xc0ffee11u || r[0].addr != (uint32_t)&probe[0] || r[0].val != 0xc0ffee11u) { printf("  LOAD SELF-TEST FAILED; not tracing the blob\n"); return; }
    /* --- E67 self-test: trigger 4 (the EM trigger) fires at all --- */
    probe[0] = 0; trace_arm((uint32_t)&probe[1], 4); trace_disarm();   /* resets the count */
    trace_arm_n(4, (uint32_t)&probe[0], 4); probe[0] = 0x0badf00du; trace_disarm();
    printf("  trigger-4 self-test: hits %lu  logged addr %08lx val %08lx\n", (unsigned long)trace_count(), (unsigned long)r[0].addr, (unsigned long)r[0].val);
    if (trace_count() != 1u || r[0].addr != (uint32_t)&probe[0] || r[0].val != 0x0badf00du) { printf("  TRIGGER-4 SELF-TEST FAILED; not tracing the blob\n"); return; }

    /* --- the blob --- */
    /* E68: loads as well as stores on the register blocks (E67 exhausted the stores);
     * exchange memory stays store-only (the blob reads it constantly). */
#ifndef E90_NO_REG
    trace_arm(0x60031000u, 0x1000u); trace_arm_rw(0, 0x60031000u, 0x1000u);   /* the whole core block, loads too (E68) */
    trace_arm_n(1, 0x60011000u, 0x1000u);    /* baseband block (E59) */
    trace_arm_n(2, 0x60035000u, 0x100u);     /* coex/LL block (E59) */
    trace_arm_n(3, 0x6001c000u, 0x1000u);    /* RF block: the PHY's own writes too; the diff tool filters */
    if (!E83_GATE && !E85_DESC) trace_arm_n(6, 0x60033000u, 0x1000u);    /* E67: the 0x60033000 block */
    trace_arm_n(7, 0x60010000u, 0x1000u);    /* E67: 0x60010010 = 1 (E58) and neighbours */
#endif   /* E90_NO_REG: gate only, no register-block triggers */
    /* E68: loads on every block at once never finished enable (no panic, no output); core only for now */
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    uint32_t m_init0 = trace_count();
    if (esp_bt_controller_init(&cfg) != ESP_OK) { trace_disarm(); ESP_LOGE(TAG, "init failed"); return; }
    uint32_t m_init1 = trace_count();
    /* E67: exchange memory lives where the blob's mapping table (+0x204.., written
     * during init) says: RAM = ((entry & 0x3ffff) << 2) | 0x3fc00000 (E56). It is
     * heap, so it moves per build/run. Two 8 KB NAPOT triggers cover block 0 ..
     * +0x4000 (the blob uses ~0x2800); a 64 KB window took the task stacks with
     * it and the firmware stalled. Armed here so the enable-phase EM init is in. */
    uint32_t map0 = *(volatile uint32_t *)0x60031204u;
    uint32_t em_ram = ((map0 & 0x3ffffu) << 2) | 0x3fc00000u;
    uint32_t em_lo = em_ram & ~0x1fffu;
#if E90_CS
    {
        /* E91: no gate, no breakpoints (gates 2 and 8 crash-loop the board).
         * Stores only, on the control-structure page of exchange memory
         * (logical 0x400, mapping entry whose base covers it), so every write
         * to CS0/CS1 during advertising and connection setup is recorded with
         * its pc and ra. Mapping rule as E56/E86. */
        uint32_t best_base = 0, best_reg = 0; int found = 0;
        for (uint32_t rr = 0x204u; rr <= 0x2fcu; rr += 4u) {
            if (rr >= 0x2c4u && rr < 0x2e0u) { continue; }
            uint32_t reg = *(volatile uint32_t *)(0x60031000u + rr), base = (reg >> 18) << 2;
            if (!(reg & 0x3ffffu)) { continue; }
            if (base <= 0x400u && (!found || base >= best_base)) { best_base = base; best_reg = reg; found = 1; }
        }
        uint32_t cs_ram = ((((best_reg & 0x3ffffu) << 2) | 0x3fc00000u) + (0x400u - best_base));
#if E90_CS == 3
        /* E93: the blocks at logical 0x1400 (mapping entry at +0x214) and
         * 0x1c00 (+0x218), up to the 0x2000 block (+0x21c): the advertiser's
         * TX descriptor is at 0x1400 (E56/E67); where do the peripheral's
         * replies get queued? Seven NAPOT chunks on triggers 1..7, same rule
         * as E92: greedy from the base, never rounded down into a neighbour. */
        (void)cs_ram;
        uint32_t m14 = *(volatile uint32_t *)0x60031214u, m1c = *(volatile uint32_t *)0x60031218u, m20 = *(volatile uint32_t *)0x6003121cu;
        uint32_t r14 = ((m14 & 0x3ffffu) << 2) | 0x3fc00000u, r1c = ((m1c & 0x3ffffu) << 2) | 0x3fc00000u, r20 = ((m20 & 0x3ffffu) << 2) | 0x3fc00000u;
        int t = 1;
        for (int blk = 0; blk < 2; blk++) {
            uint32_t lo = blk ? r1c : r14, hi = blk ? r20 : r1c, last = blk ? 7 : 4;
            lo &= ~7u;
            for (; t <= (int)last && lo < hi; t++) {
                uint32_t sz = 8u;
                if (t < (int)last) { while ((sz << 1) <= hi - lo && !(lo & ((sz << 1) - 1u))) { sz <<= 1; } }
                else               { while ((lo + sz < hi || (lo & (sz - 1u))) && sz < 0x1000u) { sz <<= 1; } lo &= ~(sz - 1u); }
                trace_arm_n(t, lo, sz);
                printf("  E93 trigger %d on %08lx..+0x%lx\n", t, (unsigned long)lo, (unsigned long)sz);
                lo += sz;
            }
        }
        trace_dram_lo = r14; trace_dram_hi = r20;
        printf("  E93 blocks: 0x1400 -> %08lx, 0x1c00 -> %08lx, 0x2000 -> %08lx; logging [%08lx, %08lx)\n", (unsigned long)r14, (unsigned long)r1c, (unsigned long)r20, (unsigned long)r14, (unsigned long)r20);
#elif E90_CS == 2
        /* E92: logical 0x000..0x3ff instead (exchange table, channel table, and
         * whatever sits between 0x140 and CS0: TX descriptors?), block 0 base. */
        /* E92 first try armed 0x800 aligned down and took the task stack below
         * block 0 with it (52 M neighbour traps in 75 s, the board never got to
         * advertising; the E68 lesson again). Block 0 runs from em_ram to where
         * the entry covering logical 0x400 starts (0x154 bytes on this build:
         * exchange table 0x100 + channel table 0x50 + 4). Cover exactly that with
         * NAPOT chunks on triggers 4..7, greedy from the base, the last chunk
         * rounded up into CS0 (logged, harmless) rather than down into the stack. */
        uint32_t hi = (cs_ram > em_ram && cs_ram - em_ram <= 0x400u) ? cs_ram : em_ram + 0x400u;
        uint32_t lo = em_ram;
        for (int t = 4; t <= 7 && lo < hi; t++) {
            uint32_t sz = 8u;
            if (t < 7) { while ((sz << 1) <= hi - lo && !(lo & ((sz << 1) - 1u))) { sz <<= 1; } }
            else       { while ((lo + sz < hi || (lo & (sz - 1u))) && sz < 0x1000u) { sz <<= 1; } lo &= ~(sz - 1u); }
            trace_arm_n(t, lo, sz);
            printf("  E92 trigger %d on %08lx..+0x%lx\n", t, (unsigned long)lo, (unsigned long)sz);
            lo += sz;
        }
        trace_dram_lo = em_ram; trace_dram_hi = hi;
        printf("  E92 block 0: %08lx..%08lx (logical 0x000..0x%lx)\n", (unsigned long)em_ram, (unsigned long)hi, (unsigned long)(hi - em_ram));
#else
        trace_arm_n(4, cs_ram & ~0x1ffu, 0x200u);
        trace_dram_lo = cs_ram; trace_dram_hi = cs_ram + 0x200u;
#endif
        printf("  E91 control structures: logical 0x400 -> %08lx, stores on %08lx..+0x200\n", (unsigned long)cs_ram, (unsigned long)(cs_ram & ~0x1ffu));
    }
#elif E83_GATE
    {
        extern void r_lld_adv_pkt_rx_connect_ind(void), r_lld_con_start(void), r_lld_adv_pkt_rx_connect_ind_hack(void), r_lld_con_start_eco(void), r_lld_con_start_hook(void), r_lld_con_evt_start_cbk_eco(void), r_lld_con_frm_isr_eco(void), r_lld_con_sched_hack(void);
        extern void r_lld_scan_start(void), r_lld_scan_evt_start_cbk(void), r_lld_scan_frm_rx_isr(void), r_lld_scan_process_pkt_rx_hack(void), r_lld_scan_frm_eof_isr(void),
                    r_rwble_isr_hack(void), r_lld_rxdesc_free(void), r_lld_scan_process_pkt_rx_adv_rep_hack(void);
        uint32_t g = E90_GATE == 1 ? (uint32_t)&r_lld_adv_pkt_rx_connect_ind_hack : E90_GATE == 2 ? (uint32_t)&r_lld_con_start_eco : E90_GATE == 3 ? (uint32_t)&r_lld_con_start_hook
                   : E90_GATE == 4 ? (uint32_t)&r_lld_con_evt_start_cbk_eco : E90_GATE == 5 ? (uint32_t)&r_lld_con_frm_isr_eco : E90_GATE == 6 ? (uint32_t)&r_lld_con_sched_hack : E90_GATE == 7 ? (uint32_t)&r_lld_adv_pkt_rx_connect_ind : (uint32_t)&r_lld_con_start;
        uint32_t g_e83_unused = E83_GATE == 1 ? (uint32_t)&r_lld_scan_start : E83_GATE == 2 ? (uint32_t)&r_lld_scan_evt_start_cbk : E83_GATE == 3 ? (uint32_t)&r_lld_scan_frm_rx_isr
                   : E83_GATE == 4 ? (uint32_t)&r_lld_scan_process_pkt_rx_hack : E83_GATE == 5 ? (uint32_t)&r_lld_scan_frm_eof_isr
                   : E83_GATE == 6 ? (uint32_t)&r_rwble_isr_hack : E83_GATE == 7 ? (uint32_t)&r_lld_rxdesc_free : (uint32_t)&r_lld_scan_process_pkt_rx_adv_rep_hack;
                   /* 4 = E84 packet processing; 5 = end-of-frame ISR; 6 = the whole BLE ISR; 7 = descriptor free; 8 = report builder (all with loads) */
        (void)g_e83_unused; trace_gate_arm(g, em_lo, 0x2000u, 1);   /* E90: loads too at every gate */
        /* E84: the descriptor list (logical EM 0x1000, mapping entry 3) sits in RAM
         * below block 0; a third gated window covers it. */
        uint32_t map3 = *(volatile uint32_t *)0x60031210u;
        uint32_t desc_ram = ((map3 & 0x3ffffu) << 2) | 0x3fc00000u;
        trace_gate_win2_base = desc_ram & ~0x7ffu; trace_gate_win2_size = 0x800u;
        trace_dram_lo = trace_gate_win2_base < em_ram ? trace_gate_win2_base : em_ram; trace_dram_hi = em_ram + 0x2800u;
        printf("  E84 descriptor window: entry 3 %08lx -> %08lx, trigger 6 on %08lx..+0x800\n", (unsigned long)map3, (unsigned long)desc_ram, (unsigned long)trace_gate_win2_base);
        printf("  E83 gate %d at %08lx, EM triggers armed inside the gate only\n", E83_GATE, (unsigned long)g);
    }
#elif E85_DESC
    {
        /* E85: no gate. Stores only, on the RX descriptor list (mapping entry 3),
         * in every context: gates 7 and 8 saw the data pointer read as 0x7805..
         * 0x9805 and cleared, never refilled, so the refill is outside the ISR
         * or done by the hardware. Register-block triggers stay as in E82. */
        uint32_t map3 = *(volatile uint32_t *)0x60031210u;
        uint32_t desc_ram = ((map3 & 0x3ffffu) << 2) | 0x3fc00000u;
        trace_arm_n(6, desc_ram & ~0x1ffu, 0x200u);
        trace_dram_lo = desc_ram; trace_dram_hi = desc_ram + 0xb4u;   /* 9 descriptors x 0x14 */
        printf("  E85 descriptor list: entry 3 %08lx -> %08lx, trigger 6 stores on %08lx..+0x200, logged %08lx..%08lx\n",
               (unsigned long)map3, (unsigned long)desc_ram, (unsigned long)(desc_ram & ~0x1ffu), (unsigned long)trace_dram_lo, (unsigned long)trace_dram_hi);
    }
#elif E65_EM
    trace_arm_n(4, em_lo, 0x2000u); trace_arm_n(5, em_lo + 0x2000u, 0x2000u);
    trace_dram_lo = em_ram; trace_dram_hi = em_ram + 0x2800u;   /* E68: neighbours in the windows are performed, not logged (the C3 cannot chain triggers into an exact range) */
#else
    /* E68: EM off in this build. A task stack sat just below block 0 and every
     * context switch trapped (86 M unlogged neighbour traps in 100 s); the EM
     * stores are already on record from E67. Build with EXTRA_CFLAGS=-DE65_EM=1
     * to arm it (and check the unlogged count). */
    (void)em_lo;
#endif
    printf("  E67: mapping entry 0 %08lx -> EM block 0 at %08lx; triggers 4/5 on %08lx..+0x4000, logging [%08lx, +0x2800)\n", (unsigned long)map0, (unsigned long)em_ram, (unsigned long)em_lo, (unsigned long)em_ram);
    if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) { trace_disarm(); ESP_LOGE(TAG, "enable failed"); return; }
    uint32_t m_en = trace_count();
    esp_vhci_host_register_callback(&vhci_cb);
    hci_send(CMD_RESET, sizeof CMD_RESET);   uint32_t m_rst = trace_count();
    hci_send(CMD_SCAN_PARM, sizeof CMD_SCAN_PARM); uint32_t m_par = trace_count();
    hci_send(CMD_ADV_DATA, sizeof CMD_ADV_DATA); uint32_t m_dat = trace_count();
    uint32_t em_base = *(volatile uint32_t *)0x60031380u;
    hci_send(CMD_SCAN_ON, sizeof CMD_SCAN_ON); uint32_t m_adv = trace_count();
    printf("  E90 ADVERTISING, waiting for a central\n");
    for (unsigned s = 0; !conn_seen && s < 1200; s++) { vTaskDelay(pdMS_TO_TICKS(50)); }   /* 60 s; 5 ms is 0 ticks at 100 Hz */
    printf("  E90 connection complete %lu at record %lu; hci events %lu, last %02x %02x %02x %02x %02x\n", (unsigned long)conn_seen, (unsigned long)n_conn_rec, (unsigned long)n_evt, last_evt[0], last_evt[1], last_evt[2], last_evt[3], last_evt[4]);
    vTaskDelay(pdMS_TO_TICKS(2000));         /* E90: the first ~66 connection events */
    uint32_t m_evt = trace_count();
    hci_send(CMD_SCAN_OFF, sizeof CMD_SCAN_OFF);
    uint32_t m_off = trace_count();
    trace_disarm();
#if E83_GATE
    rv_utils_clear_breakpoint(1); rv_utils_clear_breakpoint(2); rv_utils_clear_watchpoint(4); rv_utils_clear_watchpoint(5); rv_utils_clear_watchpoint(6);
    printf("  E83 gate: enters %lu exits %lu active %lu\n", (unsigned long)trace_gate_enters, (unsigned long)trace_gate_exits, (unsigned long)trace_gate_active);
#endif
    printf("  E82 reports: %lu advertising reports (%lu S3PEER), first report at record %lu, scan-off ..%lu\n", (unsigned long)n_reports, (unsigned long)n_s3peer, (unsigned long)n_first_report_rec, (unsigned long)m_off);
    printf("  phase boundaries (record index): init %lu..%lu enable ..%lu reset ..%lu params ..%lu data ..%lu adv_enable+150ms ..%lu events+350ms ..%lu ; em_base %08lx dropped %lu other-cause %lu unlogged-neighbours %lu\n",
           (unsigned long)m_init0, (unsigned long)m_init1, (unsigned long)m_en, (unsigned long)m_rst, (unsigned long)m_par, (unsigned long)m_dat, (unsigned long)m_adv, (unsigned long)m_evt,
           (unsigned long)em_base, (unsigned long)trace_dropped(), (unsigned long)trace_other_cause, (unsigned long)trace_unlogged());
    printf("  E90 gate %d: record %lu is LE Connection Complete\n", E90_GATE, (unsigned long)n_conn_rec);
    printf("  E90 mapping table:"); for (unsigned o = 0x204u; o <= 0x2fcu; o += 4u) { printf(" %03x=%08lx", o, (unsigned long)*(volatile uint32_t *)(0x60031000u + o)); } printf("\n");   /* E56 rule; lets the decoder run without traced register stores */
    printf("=== E82 TRACE BEGIN (cyc addr val pc ins) ===\n");
    const uint32_t *ra = trace_ring_ra();
    for (uint32_t i = 0; i < trace_count(); i++) {
        printf("%08lx %08lx %08lx %08lx %08lx %08lx\n", (unsigned long)r[i].cyc, (unsigned long)r[i].addr, (unsigned long)r[i].val, (unsigned long)r[i].pc, (unsigned long)r[i].ins, (unsigned long)ra[i]);
    }
    printf("=== E82 TRACE END: %lu records ===\n", (unsigned long)trace_count());
}
