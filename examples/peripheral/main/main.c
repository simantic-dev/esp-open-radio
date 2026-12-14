/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* M4: the open controller as a connectable peripheral.
 *
 * Advertises as examples/advertise, driven directly (as examples/scan drives
 * the scanner), walks the RX descriptor ring after every event (E94: INTRAW
 * bit 2 does not rise for advertising RX), and on a CONNECT_IND hands over to
 * blecore_conn (E90-E93, E95). Every descriptor the hardware releases is
 * freed by the E85 rule; the CONNECT_IND and the first connection events are
 * printed whole.
 *
 * PERIPH_EXTRA selects groups of four core registers the vendor holds while
 * advertising and core.c does not set (E94d): group 1 empties the RX ring,
 * groups 2 and 4 each make the hardware answer SCAN_REQ. Default: 2|4|8.
 * PERIPH_NO_CONN: null arm -- the CONNECT_IND is received and printed, nothing
 * is programmed, advertising continues. */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "esp_phy_init.h"
#include "blecore.h"
#include "blecore_adv.h"
#include "blecore_conn.h"
/* core registers by offset, as examples/scan does (blecore_regs.h is the component's own) */
#define CORE(o) (*(volatile uint32_t *)(0x60031000u + (o)))
#define O_INTRAWSTAT 0x014u
#define O_INTACK 0x018u
#define O_EVTNEXT 0x0ecu
#define O_EVTHANDSHAKE 0x2d8u
#define INT_EVTEND 0x020u

#define EM_DESCLIST 0x1000u
#define N_DESC 10u
#ifndef PERIPH_EXTRA
#define PERIPH_EXTRA 14
#endif
#ifndef PERIPH_FINE_PROBE
#define PERIPH_FINE_PROBE -1   /* E101b: -1 off, 0..624 = target fine value; needs CONN_FINE_PROBE too */
#endif

static unsigned s_desc, s_empty = N_DESC - 1u;

/* E98 step 2: read back what the hardware itself writes into the TX
 * descriptors, CS1 and the RX ring. Two snapshots per event, both taken from
 * static arrays and printed only after the connection loop exits (E98c: the
 * 11-line dump itself killed the link when printed at event 12 while the link
 * was still alive): "pre" right after wait_end, before drain_rx frees anything
 * or blecore_conn_end runs finalize_tx -- this is what the hardware left
 * behind; "fire" right after blecore_conn_fire, before START -- this is what
 * we wrote for the event about to run. */
#define SNAP_N 6
#define SNAP_EM_CS1      0x45au   /* BLECORE_EM_CS + 0x5a, E91 */
#define SNAP_EM_TXRING_A 0x147eu
#define SNAP_EM_TXRING_B 0x148cu
#define SNAP_CS1_WORDS   42u      /* +0x00..+0x52 */
typedef struct {
    uint16_t txA[3], txB[3];
    uint16_t cs1[SNAP_CS1_WORDS];
    uint16_t rx[N_DESC][4];   /* +0, +2, +4, +0x12 per descriptor */
    uint32_t intraw;
    uint16_t entry0;
} snap_t;
static snap_t s_snap_pre[SNAP_N], s_snap_fire[SNAP_N];
static unsigned s_npre, s_nfire;

static void take_snap(snap_t *s, unsigned slot)
{
    for (unsigned i = 0; i < 3u; i++) {
        s->txA[i] = blecore_em_r16(SNAP_EM_TXRING_A + 2u * i);
        s->txB[i] = blecore_em_r16(SNAP_EM_TXRING_B + 2u * i);
    }
    for (unsigned i = 0; i < SNAP_CS1_WORDS; i++) { s->cs1[i] = blecore_em_r16(SNAP_EM_CS1 + 2u * i); }
    for (unsigned d = 0; d < N_DESC; d++) {
        uint32_t base = EM_DESCLIST + d * 0x14u;
        s->rx[d][0] = blecore_em_r16(base);
        s->rx[d][1] = blecore_em_r16(base + 2u);
        s->rx[d][2] = blecore_em_r16(base + 4u);
        s->rx[d][3] = blecore_em_r16(base + 0x12u);
    }
    s->intraw = CORE(O_INTRAWSTAT);
    s->entry0 = blecore_em_r16(BLECORE_EM_ET + slot * 16u);
}

static void print_snap(const char *tag, unsigned ev, const snap_t *s)
{
    printf("snap %s ev%u txA %04x %04x %04x txB %04x %04x %04x cs1", tag, ev,
           s->txA[0], s->txA[1], s->txA[2], s->txB[0], s->txB[1], s->txB[2]);
    for (unsigned i = 0; i < SNAP_CS1_WORDS; i++) { printf(" %04x", s->cs1[i]); }
    printf(" rx");
    for (unsigned d = 0; d < N_DESC; d++) { printf(" [%04x %04x %04x %04x]", s->rx[d][0], s->rx[d][1], s->rx[d][2], s->rx[d][3]); }
    printf(" intraw %08lx entry0 %04x\n", (unsigned long)s->intraw, s->entry0);
}

static void dump_snaps(void)
{
    for (unsigned i = 0; i < s_npre; i++) { print_snap("pre", i, &s_snap_pre[i]); }
    for (unsigned i = 0; i < s_nfire; i++) { print_snap("fire", i + 1u, &s_snap_fire[i]); }
}

typedef struct {
    unsigned n;
    uint32_t hs; uint16_t fine;      /* E98b: timestamp of the pass's anchor -- the first descriptor whose
                                       * +2 status shows a real reception (bit0 clear), not the last descriptor */
    bool anchor_valid;               /* E98b: true once hs/fine above came from a real-reception descriptor */
    bool connect_ind; uint8_t pdu[40]; uint8_t hdr_lo, len;   /* last descriptor's data-PDU header/payload (E97) */
} rx_t;

static unsigned s_llop[32], s_attop[32], s_llfirst_n; static uint8_t s_llfirst[8][3];   /* E108 */
/* `conn` is NULL while advertising. E97: blecore_conn_rx is called for EVERY
 * descriptor here, not just the last -- an event can deliver more than one
 * (observed on the bench), and only looking at the last one silently drops
 * an LL control PDU that arrived alongside an empty one. Returns true once
 * LL_TERMINATE_IND has been seen. */
static uint16_t s_stop_own;
static bool drain_rx(rx_t *r, unsigned ev, bool verbose, blecore_conn_t *conn)
{
    const uint8_t *em = blecore_em_ptr(0);
    r->n = 0; r->connect_ind = false; r->anchor_valid = false;
    bool terminated = false;
    for (unsigned scanned = 0; scanned < N_DESC; scanned++) {
        uint32_t d = EM_DESCLIST + s_desc * 0x14u;
        uint16_t own = blecore_em_r16(d + 2u), ptr = blecore_em_r16(d + 0x12u);
        if ((own & 0x8000u) || !ptr) { s_stop_own = own; break; }
        uint16_t hdr = blecore_em_r16(d + 4u);
        /* E98b: +2 status is 0x00c0 for the event's first good packet, 0x0000 for a following good
         * packet in the same event, 0x0001 for a miss (window closed empty) -- bit0 tells real vs. miss.
         * Anchor on the FIRST real-reception descriptor of the pass; later descriptors (e.g. a second
         * packet, or leftover miss markers) must not move it. */
        if (!r->anchor_valid && !(own & 1u)) {
            r->hs = blecore_em_r16(d + 8u) | (uint32_t)blecore_em_r16(d + 0xau) << 16;
            r->fine = blecore_em_r16(d + 0xcu) & 0x3ffu;   /* E96: connection RX carries 0x0800 above the 10-bit count */
            r->anchor_valid = true;
        }
        uint8_t len = (uint8_t)(hdr >> 8); if (len > 40u) { len = 40u; }
        bool ci = (hdr & 0x0fu) == 5u && len == 34u;
        r->hdr_lo = (uint8_t)(hdr & 0xffu); r->len = len; memcpy(r->pdu, em + ptr, len);   /* E97: connection RX */
        if (ci) { r->connect_ind = true; }
        if (verbose) {   /* E103: never for a CONNECT_IND -- the print (9 ms) ate the 1.25 ms a WinOffset-0 central allows */
            printf("RX ev%u desc%u:", ev, s_desc);
            for (unsigned k = 0; k < 0x14u; k += 2u) { printf(" %04x", blecore_em_r16(d + k)); }
            printf(" |");
            for (unsigned i = 0; i < len; i++) { printf("%02x", em[ptr + i]); }
            printf("\n");
        }
        if (conn && len) {
            if (ev < 40u) {
                printf("conn ev %u RX hdr %02x len %u:", ev, r->hdr_lo, len);
                for (unsigned i = 0; i < len; i++) { printf(" %02x", em[ptr + i]); }
                printf("\n");
            }
            unsigned queued_before = conn->llq.n;
            /* E108: what the peer sends over the whole link -- LL control opcodes, ATT opcodes (CID 4), first 3 bytes of each new LL opcode */
            if ((r->hdr_lo & 3u) == 3u) { unsigned op = em[ptr] & 0x1fu; if (s_llop[op]++ == 0u && s_llfirst_n < 8u) { s_llfirst[s_llfirst_n][0] = em[ptr]; s_llfirst[s_llfirst_n][1] = len > 1 ? em[ptr+1] : 0; s_llfirst[s_llfirst_n][2] = len > 2 ? em[ptr+2] : 0; s_llfirst_n++; } }
            else if ((r->hdr_lo & 3u) == 2u && len >= 5u && em[ptr+2] == 4u && em[ptr+3] == 0u) { s_attop[em[ptr+4] & 0x1fu]++; }
            if (blecore_conn_rx(conn, em + ptr, r->hdr_lo, len)) { terminated = true; }
            if (conn->llq.n > queued_before && ev < 40u) {
                printf("conn ev %u queued TX (reply to opcode %02x)\n", ev, em[ptr]);
            }
        }
        /* free (E85): no buffer, next | 0x8000, +2 0x9000; the buffer goes to the previous chain end */
        blecore_em_w16(d + 0x12u, 0);
        blecore_em_w16(d, blecore_em_r16(d) | 0x8000u);
        blecore_em_w16(d + 2u, 0x9000u);
        uint32_t e = EM_DESCLIST + s_empty * 0x14u;
        blecore_em_w16(e + 0x12u, ptr);
        blecore_em_w16(e, blecore_em_r16(e) & 0x7fffu);
        s_empty = s_desc; s_desc = (s_desc + 1u) % N_DESC; r->n++;
    }
    blecore_em_publish();
    return terminated;
}

/* poll INTRAW until the event ends (bit 5) or `us` pass; returns the bits seen */
/* E103 probe: what the last few advertising events looked like at drain time (printed only in the too-late branch) */
static struct { unsigned ev; uint32_t seen; uint32_t wait_us; uint16_t stop_own; unsigned n; uint32_t hs; } s_probe[4]; static unsigned s_probe_i;
/* E103/E104: leaving a connection. The loop decides to exit right after blecore_conn_end() armed the next
 * event's timer; nothing will write an entry for it. If we print first, the fire can happen meanwhile (E104
 * batch b: EVTNEXT 22 half-slots in the past, INTRAW 0x800 pending, at the exit) and the sequencer fetches a
 * stale entry, which leaves EVTEND out of phase with the advertising loop for good. So, before any print: move
 * the fire out of reach; if it has already happened, acknowledge it as the fire handler would and let any
 * event it started run to its end, acknowledging that too. Records what it found for the post-loop print. */
static struct { uint32_t intraw, evtnext, now, seen, waited_us; uint8_t status; } s_exit;
static uint32_t wait_end(uint32_t us);
static void conn_exit_quiesce(uint16_t dur_us, unsigned slot)
{
    blecore_time_t tx; blecore_time_now(&tx);
    s_exit.intraw = CORE(O_INTRAWSTAT); s_exit.evtnext = CORE(O_EVTNEXT); s_exit.now = tx.halfslot; s_exit.seen = 0; s_exit.waited_us = 0;
    s_exit.status = blecore_em_ptr(slot * 16u)[0];
    CORE(O_EVTNEXT) = (tx.halfslot + 0x100000u) & 0x07ffffffu;
    if (s_exit.intraw & 0x800u) { CORE(O_INTACK) = 0x800u; }
    /* E105: an event may still be running here (entry status 0x12 -- seen when a probe made the RX window a
     * half-slot wide and wait_end had timed out); its EVTEND would otherwise arrive during the prints and put
     * the advertising loop one event out of phase (E103 item 2). Wait for it, then acknowledge, as conn_end does. */
    if ((s_exit.intraw & 0x800u) || s_exit.status == 0x12u) {
        int64_t t0 = esp_timer_get_time();
        s_exit.seen = wait_end(dur_us + 20000u);
        if (s_exit.seen & INT_EVTEND) { CORE(O_INTACK) = INT_EVTEND; }
        s_exit.waited_us = (uint32_t)(esp_timer_get_time() - t0);
    }
}

static uint32_t wait_end(uint32_t us)
{
    uint32_t seen = 0; int64_t t0 = esp_timer_get_time();
    for (;;) {
        uint32_t p = CORE(O_INTRAWSTAT); seen |= p;
        if ((p & INT_EVTEND) || esp_timer_get_time() - t0 > us) { s_probe[s_probe_i].wait_us = (uint32_t)(esp_timer_get_time() - t0); s_probe[s_probe_i].seen = seen; return seen; }
    }
}

void app_main(void)
{
    nvs_flash_init();
    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    printf("=== open-ble peripheral: %02x:%02x:%02x:%02x:%02x:%02x extra %d%s ===\n", addr[0], addr[1], addr[2], addr[3], addr[4], addr[5],
           PERIPH_EXTRA,
#ifdef PERIPH_NO_CONN
           " NO_CONN (null arm)");
#else
           "");
#endif
    if (blecore_bringup() != ESP_OK || blecore_em_init() != ESP_OK) { printf("init failed\n"); return; }
    blecore_em_map(true);
    esp_phy_enable(PHY_MODEM_BT);
    blecore_core_init();
    {   /* E94c/E94d: core registers the vendor holds while advertising (E89 snapshot) that core.c leaves different */
        static const uint32_t W[][2] = { {0x024,0x00001050}, {0x078,0x0cc10100}, {0x084,0x00640064}, {0x088,0x00640064}, {0x08c,0x00000064},
                                         {0x090,0x00200408}, {0x094,0x00020407}, {0x098,0x0f020407}, {0x09c,0x0a020008}, {0x0e0,0x0190012c},
                                         {0x134,0x00000c00}, {0x138,0x000c0c00}, {0x13c,0x00000c00}, {0x15c,0x8888888f}, {0x160,0x00000000},
                                         {0x170,0x000a0c60}, {0x174,0x00000c60} };
        for (unsigned i = 0; i < sizeof W / sizeof W[0]; i++) { if (PERIPH_EXTRA & (1u << (i / 4u))) { CORE(W[i][0]) = W[i][1]; } }
    }
#ifdef PERIPH_NAME_SIMANTIC   /* E103: the name the workspace's Zephyr central (the simulator's fixture repository ble-conn) connects to */
    static const uint8_t DATA[] = { 0x02, 0x01, 0x06, 0x09, 0x09, 's','i','m','a','n','t','i','c' };
#else
    static const uint8_t DATA[] = { 0x02, 0x01, 0x06, 0x08, 0x09, 'O','P','E','N','B','L','E' };
#endif
    blecore_adv_cfg_t cfg = { .data = DATA, .len = sizeof DATA, .interval_hs = 320 };
    memcpy(cfg.addr, addr, 6);
    blecore_adv_program(&cfg);
    uint32_t fire = blecore_adv_arm(320);
    unsigned ev = 0, slot = 0; rx_t rx; blecore_conn_t conn;
    for (;;) {
        /* ---- advertising ---- */
        for (;;) {
            if (!blecore_adv_wait_fire(2000000)) { printf("adv timer never fired (ev %u)\n", ev); return; }
            slot = blecore_adv_fire(fire); ev++;
            wait_end(20000);
#ifdef PERIPH_ADV_RXDUMP   /* E99c: print every advertising-RX descriptor (SCAN_REQ payload incl. ScanA) */
            drain_rx(&rx, ev, true, NULL);
#else
            drain_rx(&rx, ev, false, NULL);
#endif
            { blecore_time_t pn; blecore_time_now(&pn); s_probe[s_probe_i].ev = ev; s_probe[s_probe_i].stop_own = s_stop_own; s_probe[s_probe_i].n = rx.n; s_probe[s_probe_i].hs = pn.halfslot; s_probe_i = (s_probe_i + 1u) & 3u; }
#ifndef PERIPH_NO_CONN
            if (rx.connect_ind) {
                CORE(O_EVTHANDSHAKE) = CORE(O_EVTHANDSHAKE) | 1u;    /* the adv event's end, without re-arming advertising */
                CORE(O_INTACK) = INT_EVTEND;
                bool ok = blecore_conn_start(&conn, rx.pdu, rx.hdr_lo, rx.hs, rx.fine, slot);
                if (ok) { break; }          /* E96b: nothing printed before the first event -- one line of UART is 17 ms, more than a short WinOffset */
                blecore_time_t late; blecore_time_now(&late);   /* E103: how late, in half-slots past the fire time T-3 */
                printf("CONNECT_IND at %06lx.%03u WinOffset %u WinSize %u: too late to arm (T %06lx, now %06lx.%03u, %ld hs past T-3)\n",
                       (unsigned long)rx.hs, rx.fine, conn.winoffset, conn.winsize, (unsigned long)conn.T, (unsigned long)late.halfslot, late.fine,
                       (long)((int32_t)((late.halfslot - (conn.T - 3u)) << 4) >> 4));
                for (unsigned k = 0; k < 4u; k++) { const unsigned j = (s_probe_i + k) & 3u;   /* oldest first; the last one is the event that drained the CONNECT_IND */
                    printf("  probe ev%u drained at %06lx: wait_end %lu us seen %08lx stop_own %04x n %u\n", s_probe[j].ev, (unsigned long)s_probe[j].hs, (unsigned long)s_probe[j].wait_us, (unsigned long)s_probe[j].seen, s_probe[j].stop_own, s_probe[j].n); }
                fire = blecore_adv_arm(320);
                continue;
            }
#endif
#ifdef PERIPH_ADV_FINE_SWEEP   /* E104: walk the advertising fine phase so the central's CONNECT_IND lands at every fine */
            blecore_adv_set_fine((uint16_t)((ev * 173u) % 625u));
#endif
            fire = blecore_adv_end(fire, cfg.interval_hs);
            if (ev % 100 == 0) { const unsigned j = (s_probe_i + 3u) & 3u; printf("adv ev %u status %02x wait_end %lu us s_desc %u\n", ev, blecore_adv_last_status(), (unsigned long)s_probe[j].wait_us, s_desc); }
        }
        /* ---- connection ---- */
        conn.fine_probe_target = PERIPH_FINE_PROBE;
#ifdef CONN_RXWIN_PROBE
        conn.shift_probe_halfus = PERIPH_SHIFT_PROBE; conn.rxwin_probe = PERIPH_RXWIN_PROBE;   /* E105 */
#endif
        unsigned cev = 0, got = 0, missed = 0; uint32_t rx0_hs = rx.hs; uint16_t rx0_fine = rx.fine;
        bool chmap_logged = false; unsigned chmap_ev = 0; uint8_t chmap_bytes[5];
#ifdef CONN_FINE_PROBE
        unsigned fine_hist_n = 0; uint16_t fine_hist[5];
#endif
        /* E104: per-event timing of the first events, buffered, printed after the loop: when the timer fire was
         * seen, when EVTPROG had been written (blecore_conn_fire returned), the entry (T, fine, dur) and what the
         * hardware left (status byte, INTRAW, wait_end duration) -- for catching the event-2 never-starts stall. */
        struct { uint32_t fire_hs, prog_hs, T; uint16_t fire_fine, prog_fine, fine, dur; uint8_t status; uint32_t seen, wait_us; } e104[6]; unsigned e104_n = 0;
        for (;;) {
            if (!blecore_adv_wait_fire(2u * 1250u * conn.interval + 20000u)) {
                uint32_t en = CORE(O_EVTNEXT); conn_exit_quiesce(conn.dur_us, conn.slot);
                printf("conn timer never fired: ev %u T %06lx EVTNEXT %08lx\n", cev, (unsigned long)conn.T, (unsigned long)en); break;
            }
            blecore_time_t t_fire; blecore_time_now(&t_fire);
            bool chmap_was_pending = conn.chmap_pending;
            blecore_conn_fire(&conn);
            blecore_time_t t_prog; blecore_time_now(&t_prog); int64_t t_we = esp_timer_get_time();
            if (chmap_was_pending && !conn.chmap_pending && !chmap_logged) {   /* E100: record for post-loop print */
                chmap_logged = true; chmap_ev = cev; memcpy(chmap_bytes, conn.chmap, 5);
            }
            uint32_t T0 = conn.T; uint16_t fine0 = conn.fine, dur0 = conn.dur_us;
#ifdef CONN_FINE_PROBE
            if (fine_hist_n < 5u) { fine_hist[fine_hist_n++] = fine0; }
#endif
            if (cev >= 1u && cev <= 5u && s_nfire < SNAP_N) { take_snap(&s_snap_fire[s_nfire++], conn.slot); }
            uint32_t seen = wait_end(conn.dur_us + 2000u);   /* an event that never runs must not eat the next fire */
            if (cev <= 5u && s_npre < SNAP_N) { take_snap(&s_snap_pre[s_npre++], conn.slot); }
            if (e104_n < 6u) { e104[e104_n].fire_hs = t_fire.halfslot; e104[e104_n].fire_fine = t_fire.fine; e104[e104_n].prog_hs = t_prog.halfslot; e104[e104_n].prog_fine = t_prog.fine;
                e104[e104_n].T = T0; e104[e104_n].fine = fine0; e104[e104_n].dur = dur0; e104[e104_n].status = blecore_em_ptr(conn.slot * 16u)[0]; e104[e104_n].seen = seen;
                e104[e104_n].wait_us = (uint32_t)(esp_timer_get_time() - t_we); e104_n++; }
            bool terminated = drain_rx(&rx, cev, cev < 8u, &conn);
            blecore_conn_end(&conn, rx.anchor_valid, rx.hs, rx.fine);   /* E98b: anchor only on a real reception */
            if (rx.anchor_valid) { got++; missed = 0; } else { missed++; }   /* E100: count real receptions, not the miss descriptor (status 0x0001, E98b) */
            cev++;
            if (terminated) { conn_exit_quiesce(conn.dur_us, conn.slot); printf("terminated reason 0x%02x after %u events (%u with rx)\n", conn.term_reason, cev, got); break; }
            if (cev == 1u) {
                printf("CONNECT_IND at %06lx.%03u: AA %08lx CRC %06lx WinSize %u WinOffset %u Interval %u Timeout %u map %02x%02x%02x%02x%02x hop %u sca %u -> first entry T %06lx fine %u dur %u\n",
                       (unsigned long)rx0_hs, rx0_fine, (unsigned long)conn.aa, (unsigned long)conn.crcinit, conn.winsize, conn.winoffset, conn.interval, conn.timeout,
                       conn.chmap[0], conn.chmap[1], conn.chmap[2], conn.chmap[3], conn.chmap[4], conn.hop, conn.sca, (unsigned long)T0, fine0, dur0);
            }
            if (cev <= 8u || cev % 20u == 0u) {
                printf("conn ev %u rx %u (got %u) intraw %08lx status %02x next T %06lx fine %u dur %u\n", cev, rx.n, got, (unsigned long)seen,
                       blecore_em_ptr(conn.slot * 16u)[0], (unsigned long)conn.T, conn.fine, conn.dur_us);
            }
            if (missed >= 40u) { conn_exit_quiesce(conn.dur_us, conn.slot); printf("connection lost after %u events (%u with rx)\n", cev, got); break; }
        }
        for (unsigned k = 0; k < e104_n; k++) {   /* E104: after the loop */
            printf("e104 ev%u fire %06lx.%03u prog %06lx.%03u T %06lx fine %u dur %u status %02x seen %08lx wait %lu us\n", k,
                   (unsigned long)e104[k].fire_hs, e104[k].fire_fine, (unsigned long)e104[k].prog_hs, e104[k].prog_fine, (unsigned long)e104[k].T, e104[k].fine, e104[k].dur,
                   e104[k].status, (unsigned long)e104[k].seen, (unsigned long)e104[k].wait_us);
        }
        if (chmap_logged) {   /* E100: printed after the loop, not inside it (bench rule) */
            printf("chmap applied at ev %u: %02x%02x%02x%02x%02x\n", chmap_ev,
                   chmap_bytes[0], chmap_bytes[1], chmap_bytes[2], chmap_bytes[3], chmap_bytes[4]);
        }
        printf("conn exit: INTRAW %08lx EVTNEXT %08lx now %06lx%s seen %08lx waited %lu us\n", (unsigned long)s_exit.intraw, (unsigned long)s_exit.evtnext,
               (unsigned long)s_exit.now, (s_exit.intraw & 0x800u) ? " FIRED-BEFORE-EXIT" : (s_exit.status == 0x12u) ? " EVENT-STILL-RUNNING" : "", (unsigned long)s_exit.seen, (unsigned long)s_exit.waited_us);
#ifdef CONN_FINE_PROBE   /* E101: printed after the loop, not inside it (bench rule) */
        printf("fine probe target %d, fine[0..%u]:", (int)conn.fine_probe_target, fine_hist_n);
        for (unsigned i = 0; i < fine_hist_n; i++) { printf(" %u", fine_hist[i]); }
        printf("\n");
#endif
        /* E101b: the no-start-band guard is always on; report how often it fired */
        printf("e108 ll ops:"); for (unsigned k = 0; k < 32u; k++) if (s_llop[k]) printf(" %02x:%u", k, s_llop[k]);
        printf(" | att ops:"); for (unsigned k = 0; k < 32u; k++) if (s_attop[k]) printf(" %02x:%u", k, s_attop[k]);
        printf(" | first:"); for (unsigned k = 0; k < s_llfirst_n; k++) printf(" %02x%02x%02x", s_llfirst[k][0], s_llfirst[k][1], s_llfirst[k][2]); printf("\n");
        memset(s_llop, 0, sizeof s_llop); memset(s_attop, 0, sizeof s_attop); s_llfirst_n = 0;
        printf("fine guard hits %u, nominal fine[0..%u]:", conn.fine_guard_hits,
               conn.fine_guard_hits < 8u ? conn.fine_guard_hits : 8u);
        for (unsigned i = 0; i < conn.fine_guard_hits && i < 8u; i++) { printf(" %u", conn.fine_guard_hist[i]); }
        printf("\n");
        dump_snaps();   /* E98c: only after the link is down -- the 11-line dump killed the connection while alive (E98b) */
        printf("back to advertising (rx ring at %u)\n", s_desc);
        blecore_adv_program(&cfg);
        /* E103: s_desc/s_empty are NOT reset -- the hardware's RX descriptor pointer keeps its place across the
         * CS change (measured: after a connection that left it at descriptor 3, the next CONNECT_INDs landed in
         * descriptors 3, 4, ... while a walk restarted at 0 saw an empty descriptor and never found them). */
        s_npre = 0; s_nfire = 0;
        fire = blecore_adv_arm(320);
    }
}
