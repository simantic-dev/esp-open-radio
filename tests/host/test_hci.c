/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Host-side self-test of hci.c (command parsing, event packing). The radio side
 * (ctrl_*) is stubbed. Run: tests/host/run.sh */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../components/blecore/hci_priv.h"
#include "../../components/blecore/include/blecore_hci.h"
#include "../../components/blecore/include/blecore_llq.h"

static int calls, last_on; static uint8_t last_reason, last_llid, last_len;
void ctrl_reset(void) { calls++; }
uint8_t ctrl_adv_enable(bool on) { last_on = on; return 0; }
uint8_t ctrl_scan_enable(bool on) { last_on = on; return 0x0c; }
uint8_t ctrl_create_conn(const uint8_t peer[6], uint8_t peer_type, uint16_t interval, uint16_t latency, uint16_t timeout) { (void)peer; (void)peer_type; (void)interval; (void)latency; (void)timeout; return 0; }
uint8_t ctrl_create_cancel(void) { return 0x0c; }
uint8_t ctrl_disconnect(uint16_t h, uint8_t r) { last_reason = r; return h == 1 ? 0 : 0x02; }
uint8_t ctrl_acl_tx(uint8_t llid, const uint8_t *d, uint8_t len) { (void)d; last_llid = llid; last_len = len; return 0; }

static uint8_t phy_tx, phy_rx;
static bool conn_up = true, rv_ready; static uint8_t aes_key0, aes_in0;
bool ctrl_conn_up(uint16_t h) { return conn_up && h == 1; }
uint8_t ctrl_read_remote_version(uint16_t h, bool *ready, uint8_t *v, uint16_t *c, uint16_t *sub)
{ if (!ctrl_conn_up(h)) { return 0x02; } *ready = rv_ready; *v = 9; *c = 0x59; *sub = 0x1234; return 0; }
static bool rf_ready; static uint16_t ltk_h; static int ltk_neg; static uint8_t ltk0;
uint8_t ctrl_read_remote_features(uint16_t h, bool *ready, uint8_t f[8])
{ if (!ctrl_conn_up(h)) { return 0x02; } *ready = rf_ready; memset(f, 0xa5, 8); return 0; }
static uint16_t se_ediv; static uint8_t se_ltk0;
uint8_t ctrl_start_enc(uint16_t h, const uint8_t rand[8], uint16_t ediv, const uint8_t ltk[16]) { (void)rand; se_ediv = ediv; se_ltk0 = ltk[0]; return h == 1 ? 0 : 0x02; }
uint8_t ctrl_ltk_reply(uint16_t h, const uint8_t *ltk) { ltk_h = h; ltk_neg = !ltk; if (ltk) { ltk0 = ltk[0]; } return h == 1 ? 0 : 0x02; }
static int cu_calls, cpr_calls; static const uint16_t *cpr_v; static uint8_t cpr_reason;
uint8_t ctrl_conn_update(uint16_t h, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to) { cu_calls++; return h == 1 && imin == 12 && imax == 24 && lat == 0 && to == 200 ? 0 : 0x1a; }
uint8_t ctrl_cpr_reply(uint16_t h, const uint16_t *v, uint8_t reason) { cpr_calls++; cpr_v = v; cpr_reason = reason; return h == 1 ? 0 : 0x02; }
uint8_t ctrl_set_phy(uint16_t h, uint8_t tx, uint8_t rx) { phy_tx = tx; phy_rx = rx; return ctrl_conn_up(h) ? 0 : 0x02; }
uint8_t ctrl_read_phy(uint16_t h, uint8_t *tx, uint8_t *rx) { *tx = 1; *rx = 1; return ctrl_conn_up(h) ? 0 : 0x02; }
uint8_t ctrl_read_chan_map(uint16_t h, uint8_t map[5]) { if (!ctrl_conn_up(h)) { return 0x02; } for (int i = 0; i < 5; i++) { map[i] = (uint8_t)(0x11 * (i + 1)); } return 0; }
uint8_t ctrl_set_data_len(uint16_t h, uint16_t o) { (void)o; return ctrl_conn_up(h) ? 0 : 0x02; }
void hci_random(uint8_t *out, size_t n) { for (size_t i = 0; i < n; i++) { out[i] = (uint8_t)(0xa0 + i); } }
void hci_aes128_ecb(const uint8_t k[16], const uint8_t in[16], uint8_t out[16]) { aes_key0 = k[0]; aes_in0 = in[0]; for (int i = 0; i < 16; i++) { out[i] = k[i] ^ in[i]; } }

static uint8_t ev[16][80]; static size_t evn[16]; static int nev, nacl; static uint8_t acl[80]; static size_t acln;
static void on_evt(const uint8_t *p, size_t n) { memcpy(ev[nev], p, n); evn[nev++] = n; }
static void on_acl(const uint8_t *p, size_t n) { memcpy(acl, p, n); acln = n; nacl++; }

static size_t cmd(uint16_t op, const uint8_t *p, size_t n, uint8_t *out)
{
    uint8_t c[300] = { 1, (uint8_t)op, (uint8_t)(op >> 8), (uint8_t)n }; memcpy(c + 4, p, n);
    return blecore_hci_command(c, 4 + n, out, 80);
}
/* Command Complete for `op` with the given status */
static void expect_cc(uint16_t op, const uint8_t *p, size_t n, uint8_t status)
{
    uint8_t o[80]; size_t m = cmd(op, p, n, o);
    assert(m >= 7 && o[0] == 4 && o[1] == 0x0e && o[2] == m - 3 && o[3] == 1 && o[4] == (op & 0xff) && o[5] == op >> 8 && o[6] == status);
}
static void expect_cs(uint16_t op, const uint8_t *p, size_t n, uint8_t status)
{
    uint8_t o[80]; size_t m = cmd(op, p, n, o);
    assert(m == 7 && o[1] == 0x0f && o[2] == 4 && o[3] == status && o[5] == (op & 0xff) && o[6] == op >> 8);
}

int main(void)
{
    uint8_t o[80], z[40] = { 0 };
    blecore_hci_sink_t s = { on_evt, on_acl }; blecore_hci_set_sink(&s);
    memcpy(g_hci.addr, (uint8_t[]){ 0x10, 0x20, 0x30, 0x40, 0x50, 0x60 }, 6);

    expect_cc(0x0c03, 0, 0, 0); assert(calls == 1);
    size_t m = cmd(0x1009, 0, 0, o); assert(m == 13 && o[7] == 0x60 && o[12] == 0x10);          /* BD_ADDR little-endian */
    m = cmd(0x1001, 0, 0, o); assert(m == 15 && o[7] == 9 && o[10] == 9 && o[11] == 0xe5 && o[12] == 0x02);
    m = cmd(0x1002, 0, 0, o); assert(m == 71 && (o[7 + 5] & 0xc0) == 0xc0 && (o[7 + 2] & 0x80) && (o[7 + 27] & 0xc0) == 0xc0 && (o[7 + 35] & 0x70) == 0x70  && (o[7 + 27] & 0x04));   /* Reset+SetEventMask, Read_Remote_Version, Encrypt+Rand, PHY x3, Connection_Update yes */
    { const uint8_t *sc = o + 7;   /* every command the controller answers is claimed, and the ones it does not have (P-256, DHKey, central, test) are not */
      assert((sc[25] & 0x10) && (sc[34] & 0xf9) == 0xf9 && (sc[35] & 0x0f) == 0x0f && (sc[33] & 0xf0) == 0xf0);   /* Set_Random_Address; resolving list, RPAs, privacy timeout; data length; remote connection parameter reply */
      assert(!(sc[34] & 0x06) && (sc[26] & 0x30) == 0x30 && (sc[28] & 0xf1) == 0x01); }   /* no P-256 key / DHKey; Create_Connection (+Cancel); Enable_Encryption, no test commands */
    m = cmd(0x1003, 0, 0, o); assert(m == 15 && o[7 + 4] == 0x60);
    m = cmd(0x2002, 0, 0, o); assert(m == 10 && o[7] == HCI_ACL_MAX && o[8] == 0 && o[9] == HCI_ACL_BUFS);
    m = cmd(0x2003, 0, 0, o); { const uint8_t f[8] = { BLECORE_LL_FEATURES }; assert(m == 15 && !memcmp(o + 7, f, 8) && (o[7] & 0x01) && (o[7] & 0x02)); }   /* encryption yes, connection parameters request yes */

    /* adv */
    uint8_t ap[15] = { 0xa0, 0, 0xa0, 0, 0, 0, 0, 0,0,0,0,0,0, 7, 0 };
    expect_cc(0x2006, ap, 15, 0); assert(g_hci.adv_interval_hs == 0x140);
    for (uint8_t t = 1; t <= 4; t++) { ap[4] = t; expect_cc(0x2006, ap, 15, 0); assert(g_hci.adv_type == t); }   /* scannable, non-connectable, directed high and low duty */
    ap[4] = 1; ap[0] = 0x10; expect_cc(0x2006, ap, 15, 0); assert(g_hci.adv_interval_hs == 10); ap[0] = 0xa0;   /* high duty directed ignores the interval */
    ap[4] = 5; expect_cc(0x2006, ap, 15, 0x11); ap[4] = 0; ap[6] = 2; ap[4] = 1; expect_cc(0x2006, ap, 15, 0x11); ap[6] = 0; ap[4] = 0;
    ap[14] = 2; expect_cc(0x2006, ap, 15, 0); assert(g_hci.adv_filter == 2); ap[14] = 1; expect_cc(0x2006, ap, 15, 0x11); ap[14] = 3; expect_cc(0x2006, ap, 15, 0x11); ap[14] = 0;   /* scan filter: the core answers first */
    { uint8_t f[7] = { 1, 1, 2, 3, 4, 5, 6 }, a[6] = { 1, 2, 3, 4, 5, 6 }, b[6] = { 1, 2, 3, 4, 5, 7 };
      expect_cc(0x2011, f, 7, 0); assert(hci_fal_has(1, a) && !hci_fal_has(0, a) && !hci_fal_has(1, b)); expect_cc(0x2010, f, 0, 0); assert(!hci_fal_has(1, a)); }
    ap[0] = 0x10; expect_cc(0x2006, ap, 15, 0x12);                               /* below 20 ms */
    /* extended advertising commands, legacy ADV_IND only */
    { uint8_t xp[25] = { 0, 0x13, 0, 0xa0, 0, 0, 0xa0, 0, 0, 0x07, 0, 0, 0,0,0,0,0,0, 0, 0x7f, 1, 0, 1, 3, 0 };
      expect_cc(0x2036, xp, 25, 0); assert(g_hci.adv_interval_hs == 0x140);
      xp[1] = 0x00; expect_cc(0x2036, xp, 25, 0x11); xp[1] = 0x13;                    /* not legacy: unsupported */
      xp[0] = 1; expect_cc(0x2036, xp, 25, 0x42); xp[0] = 0;                          /* one set only */
      uint8_t xd[4 + 3] = { 0, 3, 1, 3, 2, 1, 6 }; expect_cc(0x2037, xd, 7, 0); assert(g_hci.adv_len == 3 && g_hci.adv_data[2] == 6);
      xd[1] = 1; expect_cc(0x2037, xd, 7, 0x11); xd[1] = 3;                           /* fragments: unsupported */
      uint8_t xl[4 + 32] = { 0, 3, 1, 32 }; expect_cc(0x2037, xl, 36, 0x12);          /* legacy data is 31 octets at most */
      uint8_t xe[6] = { 1, 1, 0, 0, 0, 0 }; last_on = false; expect_cc(0x2039, xe, 6, 0); assert(last_on);
      xe[0] = 0; expect_cc(0x2039, xe, 6, 0); assert(!last_on);
      xe[0] = 1; xe[4] = 5; expect_cc(0x2039, xe, 6, 0x11); xe[4] = 0;                /* a duration: unsupported */
      uint8_t o[80]; size_t m = cmd(0x203a, NULL, 0, o); assert(m == 9 && o[7] == 31 && o[8] == 0);
      m = cmd(0x203b, NULL, 0, o); assert(m == 8 && o[7] == 1); }
    uint8_t ad[32] = { 3, 2, 1, 6 }; expect_cc(0x2008, ad, 32, 0); assert(g_hci.adv_len == 3 && g_hci.adv_data[2] == 6);
    expect_cc(0x2008, ad, 5, 0x12);
    expect_cc(0x2009, z, 32, 0); z[0] = 3; z[1] = 9; expect_cc(0x2009, z, 32, 0); assert(g_hci.sr_len == 3 && g_hci.sr_data[0] == 9); z[0] = 0;
    uint8_t one = 1; expect_cc(0x200a, &one, 1, 0); assert(last_on == 1);
    /* scan */
    uint8_t sp[7] = { 0, 0x10, 0, 0x10, 0, 0, 0 }; expect_cc(0x200b, sp, 7, 0); assert(g_hci.scan_window_us == 10000 && g_hci.scan_interval_hs == 32);
    sp[0] = 1; expect_cc(0x200b, sp, 7, 0); assert(g_hci.scan_active); sp[0] = 0; expect_cc(0x200b, sp, 7, 0); sp[5] = 1; expect_cc(0x200b, sp, 7, 0x11); sp[5] = 0;   /* active is accepted; a random own address is not */
    uint8_t se[2] = { 1, 0 }; expect_cc(0x200c, se, 2, 0x0c);                    /* ctrl said disallowed */
    /* unsupported vs unknown */
    { uint8_t e[28] = { 1, 0 }; e[10] = 0x34; e[11] = 0x12; e[12] = 0x77; expect_cs(0x2019, e, 28, 0); assert(se_ediv == 0x1234 && se_ltk0 == 0x77); expect_cs(0x2019, e, 27, 0x12); }
    expect_cs(0x200d, z, 25, 0x00); expect_cs(0x200d, z, 24, 0x12);   /* Create_Connection: public peer, public own address, no accept list  */
    { uint8_t r[25] = { 0 }; r[5] = 1; expect_cs(0x200d, r, 25, 0x00); r[5] = 2; expect_cs(0x200d, r, 25, 0x11); }   /* random peer address: accepted; resolving-list identity: not */
    expect_cs(0x2025, z, 0, 0x01);
    /* disconnect */
    uint8_t d[3] = { 1, 0, 0x13 }; expect_cs(0x0406, d, 3, 0); assert(last_reason == 0x13);
    d[0] = 2; expect_cs(0x0406, d, 3, 0x02); d[0] = 1; d[2] = 0x01; expect_cs(0x0406, d, 3, 0x12);
    /* LE_Rand, LE_Encrypt (key and data arrive LSB first, AES gets them MSB first, the result goes back LSB first) */
    m = cmd(0x2018, 0, 0, o); assert(m == 15 && o[6] == 0 && o[7] == 0xa0 && o[14] == 0xa7);
    uint8_t en[32]; for (int i = 0; i < 32; i++) { en[i] = (uint8_t)i; }
    m = cmd(0x2017, en, 32, o); assert(m == 23 && o[6] == 0 && aes_key0 == 15 && aes_in0 == 31 && o[7] == (uint8_t)(0 ^ 16) && o[22] == (uint8_t)(15 ^ 31));
    expect_cc(0x2017, en, 31, 0x12);
    /* PHYs: 1M only */
    uint8_t ph[3] = { 0, 1, 1 }; expect_cc(0x2031, ph, 3, 0); ph[1] = 2; expect_cc(0x2031, ph, 3, 0x11); ph[1] = 3; expect_cc(0x2031, ph, 3, 0);
    ph[0] = 3; ph[1] = ph[2] = 0; expect_cc(0x2031, ph, 3, 0); ph[0] = 4; expect_cc(0x2031, ph, 3, 0x12); ph[0] = 0; ph[1] = 0; expect_cc(0x2031, ph, 3, 0x12);
    uint8_t rp[2] = { 1, 0 }; m = cmd(0x2030, rp, 2, o); assert(m == 11 && o[6] == 0 && o[7] == 1 && o[9] == 1 && o[10] == 1);
    rp[0] = 5; m = cmd(0x2030, rp, 2, o); assert(o[6] == 0x02);
    /* LE Read Channel Map: Command Complete with status, handle and the link's 5-octet map; 0x02 for a handle that is not a link */
    rp[0] = 1; m = cmd(0x2015, rp, 2, o); assert(m == 14 && o[1] == 0x0e && o[6] == 0 && o[7] == 1 && o[8] == 0 && o[9] == 0x11 && o[13] == 0x55);
    rp[0] = 5; m = cmd(0x2015, rp, 2, o); assert(o[1] == 0x0e && o[6] == 0x02);
    expect_cc(0x2015, rp, 1, 0x12);
    uint8_t mk[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x3f }, lm[8] = { 0xff, 0xff };
    expect_cc(0x0c01, mk, 8, 0); expect_cc(0x2001, lm, 8, 0);
    int nev0 = nev;
    uint8_t sph[7] = { 1, 0, 0, 1, 1, 0, 0 };
    expect_cs(0x2032, sph, 7, 0); assert(nev == nev0 && phy_tx == 1 && phy_rx == 1);   /* LL_PHY_REQ goes out; the event comes at the instant */
    hci_ev_phy_update(0, 1, 1); assert(nev == nev0 + 1 && ev[nev0][3] == 0x0c && ev[nev0][5] == 1 && ev[nev0][7] == 1 && ev[nev0][8] == 1 && evn[nev0] == 9);
    hci_ev_phy_update(0, 4, 2); assert(ev[nev0 + 1][7] == 3 && ev[nev0 + 1][8] == 2); nev = nev0 + 1;   /* Coded is HCI 3 */
    sph[3] = 2; expect_cs(0x2032, sph, 7, 0x11); sph[3] = 1; sph[0] = 9; expect_cs(0x2032, sph, 7, 0x02); sph[0] = 1;
    /* Read_Remote_Version: known -> status then event; not yet -> status only, ctrl sends the event later */
    uint8_t hd[2] = { 1, 0 }; nev0 = nev;
    rv_ready = true; expect_cs(0x041d, hd, 2, 0); blecore_hci_flush();
    assert(nev == nev0 + 1 && ev[nev0][1] == 0x0c && ev[nev0][2] == 8 && ev[nev0][3] == 0 && ev[nev0][6] == 9 && ev[nev0][7] == 0x59 && ev[nev0][9] == 0x34);
    rv_ready = false; expect_cs(0x041d, hd, 2, 0); blecore_hci_flush(); assert(nev == nev0 + 1);
    hd[0] = 2; expect_cs(0x041d, hd, 2, 0x02);
    expect_cc(0x0c03, 0, 0, 0); nev = 0;                                           /* back to default masks for the event tests below */
    /* short reply buffer is refused, not truncated */
    uint8_t c[4] = { 1, 0x02, 0x10, 0 }; assert(blecore_hci_command(c, 4, o, 20) == 0);

    /* events honour the masks: default has no LE meta */
    uint8_t peer[6] = { 1, 2, 3, 4, 5, 6 };
    hci_ev_conn_complete(peer, 1, 24, 0, 72, 5, false); assert(nev == 0);
    uint8_t mask[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x3f }; expect_cc(0x0c01, mask, 8, 0);
    uint8_t lemask[8] = { 0x1f }; expect_cc(0x2001, lemask, 8, 0);
    hci_ev_conn_complete(peer, 1, 24, 0, 72, 5, false);
    assert(nev == 1 && evn[0] == 22 && ev[0][1] == 0x3e && ev[0][2] == 19 && ev[0][3] == 1 && ev[0][4] == 0 && ev[0][5] == 1 && ev[0][7] == 1 &&
           ev[0][8] == 1 && ev[0][9] == 1 && ev[0][14] == 6 && ev[0][15] == 24 && ev[0][19] == 72 && ev[0][21] == 5);
    hci_ev_disconn_complete(0x13); assert(evn[1] == 7 && ev[1][1] == 5 && ev[1][3] == 0 && ev[1][6] == 0x13);
    hci_ev_nocp(1); assert(evn[2] == 8 && ev[2][1] == 0x13 && ev[2][2] == 5 && ev[2][3] == 1 && ev[2][6] == 1);
    uint8_t addr[6] = { 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff }, data[3] = { 2, 1, 6 };
    hci_ev_adv_report(0, 1, addr, data, 3, -60);
    assert(evn[3] == 18 && ev[3][2] == 15 && ev[3][3] == 2 && ev[3][4] == 1 && ev[3][6] == 1 && ev[3][7] == 0xff && ev[3][12] == 0xaa && ev[3][13] == 3 && ev[3][16] == 6 && ev[3][17] == (uint8_t)-60);
    {   /* duplicate filter, filter accept list, extended report */
        uint8_t on[2] = { 1, 1 }; expect_cc(0x200c, on, 2, 0x0c); hci_ev_adv_report(0, 1, addr, data, 3, -60); assert(nev == 5);   /* first one passes */
        hci_ev_adv_report(0, 1, addr, data, 3, -61); assert(nev == 5);                                                        /* repeat dropped */
        hci_ev_adv_report(2, 1, addr, data, 3, -61); assert(nev == 6);                                                        /* other PDU type passes */
        on[1] = 0; expect_cc(0x200c, on, 2, 0x0c); hci_ev_adv_report(0, 1, addr, data, 3, -60); assert(nev == 7);              /* filter off, and cleared */
        uint8_t sp2[7] = { 0, 0x10, 0, 0x10, 0, 0, 1 }; expect_cc(0x200b, sp2, 7, 0);                                         /* policy 1: accept list */
        hci_ev_adv_report(0, 1, addr, data, 3, -60); assert(nev == 7);
        uint8_t fa[7] = { 1, 0xff, 0xee, 0xdd, 0xcc, 0xbb, 0xaa }; expect_cc(0x2011, fa, 7, 0);                                /* HCI order = reverse of printed */
        hci_ev_adv_report(0, 1, addr, data, 3, -60); assert(nev == 8);
        expect_cc(0x2012, fa, 7, 0); hci_ev_adv_report(0, 1, addr, data, 3, -60); assert(nev == 8);
        sp2[6] = 0; expect_cc(0x200b, sp2, 7, 0);
        uint8_t xp[8] = { 0, 0, 1, 0, 0x10, 0, 0x10, 0 }; expect_cc(0x2041, xp, 8, 0); xp[3] = 1; expect_cc(0x2041, xp, 8, 0); assert(g_hci.scan_active); xp[3] = 2; expect_cc(0x2041, xp, 8, 0x12);
        uint8_t xe[6] = { 1, 0, 0, 0, 0, 0 }; expect_cc(0x2042, xe, 6, 0x0c);
        lemask[0] = 0x00; lemask[1] = 0x10; expect_cc(0x2001, lemask, 8, 0);                                                    /* subevent 13 only */
        hci_ev_adv_report(0, 1, addr, data, 3, -60); assert(nev == 9 && ev[8][3] == 0x0d && ev[8][5] == 0x13 && ev[8][7] == 1 && ev[8][8] == 0xff && ev[8][18] == (uint8_t)-60 && ev[8][28] == 3 && evn[8] == 32 && ev[8][29] == 2);
        expect_cc(0x2042, (uint8_t[6]){ 0 }, 6, 0x0c); lemask[1] = 0;
    }
    lemask[0] = 1; expect_cc(0x2001, lemask, 8, 0); hci_ev_adv_report(0, 0, addr, data, 3, 0); assert(nev == 9);   /* subevent masked */

    /* ACL both ways */
    hci_ev_acl_rx(2, data, 3); assert(nacl == 1 && acln == 8 && acl[0] == 2 && acl[1] == 1 && acl[2] == 0x20 && acl[3] == 3);
    hci_ev_acl_rx(1, data, 3); assert(acl[2] == 0x10);
    uint8_t tx[] = { 2, 1, 0x00, 4, 0, 1, 2, 3, 4 }; assert(blecore_hci_acl(tx, 9) == 0 && last_llid == 2 && last_len == 4);
    tx[2] = 0x10; assert(blecore_hci_acl(tx, 9) == 0 && last_llid == 1);
    tx[2] = 0x30; assert(blecore_hci_acl(tx, 9) == 0x12); tx[2] = 0; tx[1] = 7; assert(blecore_hci_acl(tx, 9) == 0x02);
    tx[1] = 1; tx[3] = 28; assert(blecore_hci_acl(tx, 9) == 0x12);
    /* LL control queue: FIFO, bounded, independent of the ACL buffer */
    blecore_llq_t q; memset(&q, 0, sizeof q); uint8_t id, buf[LLQ_MAX], len;
    for (uint8_t i = 0; i < LLQ_DEPTH; i++) { assert(llq_push(&q, 3, &i, 1)); }
    assert(!llq_push(&q, 3, &one, 1) && q.dropped == 1);                              /* full: newest dropped, queued ones intact */
    for (uint8_t i = 0; i < LLQ_DEPTH; i++) { assert(llq_pop(&q, &id, buf, &len) && len == 1 && buf[0] == i && id == 3); }
    assert(!llq_pop(&q, &id, buf, &len));
    for (uint8_t i = 0; i < 3 * LLQ_DEPTH; i++) { assert(llq_push(&q, 2, &i, 1) && llq_pop(&q, &id, buf, &len) && buf[0] == i && id == 2); }   /* wraps */
    assert(!llq_push(&q, 3, buf, LLQ_MAX + 1));
    /* supervision limit: 2 s at 30 ms = 66 events; 100 ms at 7.5 ms = 13; no timeout -> the 40 fallback */
    assert(!ll_aa_valid(0x8e89bed6u) && !ll_aa_valid(0x8e89bed7u) && !ll_aa_valid(0x55555555u) && !ll_aa_valid(0x2bc0c580u) && ll_aa_valid(0x2bc0c5c9u));   /* advertising AA, one bit off, equal octets, seven zeros; einit's AA is valid */
    assert(ll_supervision_events(200, 24) == 66 && ll_supervision_events(10, 6) == 13 && ll_supervision_events(0, 24) == 40 && ll_supervision_events(1, 3200) == 1);
    /* LE Connection Update (peripheral) and the remote-request replies */
    { uint8_t u[14] = { 1, 0, 12, 0, 24, 0, 0, 0, 200, 0, 0, 0, 0, 0 }; expect_cs(0x2013, u, 14, 0); assert(cu_calls == 1);
      u[4] = 8; expect_cs(0x2013, u, 14, 0x12); assert(cu_calls == 1);   /* max below min: refused before the controller */
      u[4] = 24; u[0] = 9; expect_cs(0x2013, u, 14, 0x1a); u[0] = 1;
      expect_cc(0x2020, u, 14, 0); assert(cpr_calls == 1 && cpr_v && cpr_v[1] == 24 && cpr_v[3] == 200);
      uint8_t ng[3] = { 1, 0, 0x0d }; expect_cc(0x2021, ng, 3, 0); assert(cpr_calls == 2 && !cpr_v && cpr_reason == 0x0d);
      const uint8_t mk2[8] = { 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff }; nev = 0; expect_cc(0x2001, mk2, 8, 0); expect_cc(0x0c01, mk2, 8, 0);
      assert(hci_ev_cpr_request(12, 24, 0, 200) && ev[0][3] == 6 && ev[0][4] == 1 && ev[0][6] == 12 && ev[0][8] == 24 && ev[0][12] == 200 && evn[0] == 14); nev = 0;
      const uint8_t off[8] = { 0 }; expect_cc(0x2001, off, 8, 0); assert(!hci_ev_cpr_request(12, 24, 0, 200)); expect_cc(0x2001, mk2, 8, 0); nev = 0; }
    /* M7 commands: remote features (Command Status first, then the event once known), LTK reply, resolution off, data length */
    { const uint8_t mk[8] = { 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff }; expect_cc(0x2001, mk, 8, 0); expect_cc(0x0c01, mk, 8, 0); }
    { uint8_t h[2] = { 1, 0 }; nev = 0; rf_ready = true; blecore_hci_flush();
      m = cmd(0x2016, h, 2, o); assert(m == 7 && o[1] == 0x0f && o[3] == 0); blecore_hci_flush();
      assert(nev == 1 && ev[0][3] == 0x04 && ev[0][4] == 0 && ev[0][5] == 1 && ev[0][7] == 0xa5 && evn[0] == 15);
      rf_ready = false; nev = 0; m = cmd(0x2016, h, 2, o); blecore_hci_flush(); assert(m == 7 && nev == 0);
      uint8_t bad[2] = { 7, 0 }; expect_cs(0x2016, bad, 2, 0x02); }
    { uint8_t r[18] = { 1, 0, 0x11 }; expect_cc(0x201a, r, 18, 0); assert(ltk_h == 1 && !ltk_neg && ltk0 == 0x11);
      uint8_t neg[2] = { 1, 0 }; expect_cc(0x201b, neg, 2, 0); assert(ltk_neg); expect_cc(0x201a, r, 17, 0x12); }
    m = cmd(0x202a, 0, 0, o); assert(m == 8 && o[6] == 0 && o[7] == 8);
    /* privacy: resolving list, address resolution, RPA timeout, own RPA, random address */
    { uint8_t ad[39] = { 0, 1, 2, 3, 4, 5, 6 }, rm[7] = { 0, 1, 2, 3, 4, 5, 6 }; for (int i = 7; i < 23; i++) { ad[i] = (uint8_t)i; } for (int i = 23; i < 39; i++) { ad[i] = (uint8_t)(0x40 + i); }
      expect_cc(0x2029, z, 0, 0); expect_cc(0x2027, ad, 39, 0); expect_cc(0x2027, ad, 39, 0x12); ad[0] = 2; expect_cc(0x2027, ad, 39, 0x12); ad[0] = 0;
      expect_cc(0x2028, rm, 7, 0); expect_cc(0x2028, rm, 7, 0x02); ad[1] = 1; expect_cc(0x2027, ad, 39, 0);
      m = cmd(0x202b, rm, 7, o); assert(m == 13 && o[6] == 0 && o[7] == 0);                       /* in the list, no RPA seen yet */
      rm[1] = 9; m = cmd(0x202b, rm, 7, o); assert(m == 7 && o[6] == 0x02); rm[1] = 1;           /* not in the list */
      uint8_t to[2] = { 0, 0 }; expect_cc(0x202e, to, 2, 0x12); to[0] = 0xb9; to[1] = 0xa1; expect_cc(0x202e, to, 2, 0x12); to[0] = 0xb8; expect_cc(0x202e, to, 2, 0); to[0] = 0x10; to[1] = 0; expect_cc(0x202e, to, 2, 0);
      uint8_t ra[6] = { 0xc1, 2, 3, 4, 5, 0xc6 }; uint8_t out[6]; bool rnd;
      uint8_t ap2[15] = { 0x40, 0, 0x40, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 7, 0 };                  /* ADV_IND, own address type 2 (RPA, public fallback) */
      uint8_t on = 1; expect_cc(0x202d, &on, 1, 0);
      expect_cc(0x2006, ap2, 15, 0); assert(hci_adv_own_addr(100, out, &rnd) == 0 && rnd && (out[0] & 0xc0) == 0x40);
      uint8_t first[6]; memcpy(first, out, 6); hci_adv_own_addr(105, out, &rnd); assert(!memcmp(first, out, 6));   /* unchanged until the timeout (16 s) */
      assert(hci_rpa_expires() == 116); hci_adv_own_addr(116, out, &rnd); assert(hci_rpa_expires() == 132); assert(rnd && (out[0] & 0xc0) == 0x40);
      ap2[5] = 1; expect_cc(0x2006, ap2, 15, 0); expect_cc(0x200a, &on, 1, 0x0d);               /* random own address never set */
      expect_cc(0x2005, ra, 6, 0); expect_cc(0x200a, &on, 1, 0); { uint8_t off = 0; expect_cc(0x200a, &off, 1, 0); }
      hci_adv_own_addr(0, out, &rnd); assert(rnd && out[0] == 0xc6 && out[5] == 0xc1);          /* HCI carries it LSO first */
      ap2[5] = 0; expect_cc(0x2006, ap2, 15, 0); hci_adv_own_addr(0, out, &rnd); assert(!rnd);
      /* a CONNECT_IND whose InitA resolves against the list (fake AES: hash = IRK[2..0] ^ prand): Enhanced Connection Complete, identity type 2, both RPAs */
      uint8_t ota[6] = { 0x93, 0x89, 0x79, 0x94, 0x81, 0x70 }, peer[6] = { 1, 2, 3, 4, 5, 6 };
      { const uint8_t mk3[8] = { 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff }; nev = 0; expect_cc(0x2001, mk3, 8, 0); expect_cc(0x0c01, mk3, 8, 0); }
      hci_conn_resolve(ota, true); hci_ev_conn_complete(ota, 1, 24, 0, 400, 0, false);
      assert(nev == 1 && ev[0][3] == 0x0a && evn[0] == 34 && ev[0][8] == 2 && !memcmp(ev[0] + 9, peer, 6) && !memcmp(ev[0] + 21, ota, 6) && ev[0][27] == 24);
      /* as central: the host asked for the identity, the peer advertises from its RPA */
      assert(hci_peer_has_irk(0, peer) && !hci_peer_has_irk(1, peer));
      assert(hci_peer_rpa_of(ota, 0, peer) && !hci_peer_rpa_of(ota, 1, peer)); peer[0] ^= 1; assert(!hci_peer_rpa_of(ota, 0, peer)); peer[0] ^= 1;
      nev = 0; hci_ev_conn_complete(ota, 1, 24, 0, 400, 0, true);
      assert(ev[0][3] == 0x0a && ev[0][7] == 0 && ev[0][8] == 2 && !memcmp(ev[0] + 9, peer, 6) && !memcmp(ev[0] + 21, ota, 6));
      nev = 0; ota[0] ^= 1; assert(!hci_peer_rpa_of(ota, 0, peer)); hci_conn_resolve(ota, true); hci_ev_conn_complete(ota, 1, 24, 0, 400, 0, false);   /* not in the list: reported as it came */
      assert(ev[0][8] == 1 && !memcmp(ev[0] + 9, ota, 6) && !memcmp(ev[0] + 21, "\0\0\0\0\0\0", 6));
      nev = 0; { uint8_t off = 0; expect_cc(0x202d, &off, 1, 0); } assert(!hci_peer_has_irk(0, peer)); hci_conn_resolve(ota, true); }
    { uint8_t on = 1, off = 0; expect_cc(0x202d, &off, 1, 0); expect_cc(0x202d, &on, 1, 0); expect_cc(0x202d, z, 2, 0x12); }
    { uint8_t d[6] = { 1, 0, 251, 0, 0x48, 0x08 }; expect_cc(0x2022, d, 6, 0); d[2] = 10; expect_cc(0x2022, d, 6, 0x12);
      m = cmd(0x2023, 0, 0, o); assert(m == 11 && o[7] == 27 && o[9] == 0x48 && o[10] == 0x01); m = cmd(0x202f, 0, 0, o); assert(m == 15 && o[7] == 251 && o[11] == 251 && o[9] == 0x48 && o[10] == 0x08);
      uint8_t w[4] = { 100, 0, 0xa0, 0x03 }; expect_cc(0x2024, w, 4, 0); m = cmd(0x2023, 0, 0, o); assert(m == 11 && o[7] == 100 && g_hci.sug_octets == 100); }
    { uint8_t k[2] = { 1, 0 }; (void)k; nev = 0; { const uint8_t mk[8] = { 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff }; expect_cc(0x0c01, mk, 8, 0); }
      hci_ev_encryption(0, true); assert(nev == 1 && ev[0][1] == 0x08 && ev[0][3] == 0 && ev[0][6] == 1);
      nev = 0; uint8_t rnd[8] = { 1,2,3,4,5,6,7,8 }; hci_ev_ltk_request(rnd, 0x1234); assert(nev == 1 && ev[0][3] == 5 && ev[0][6] == 1 && ev[0][13] == 8 && ev[0][14] == 0x34 && evn[0] == 16); }
    /* CCM nonce: counter little-endian in 5 octets, direction in bit 7 of the fifth, then IVm || IVs */
    { uint8_t n[13], iv[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }; ll_ccm_nonce(n, 0x0102030405ull, true, iv);
      assert(n[0] == 5 && n[1] == 4 && n[2] == 3 && n[3] == 2 && n[4] == 0x81 && n[5] == 1 && n[12] == 8);
      ll_ccm_nonce(n, 0x7f00000001ull, false, iv); assert(n[4] == 0x7f && n[0] == 1); }
    assert(ll_proc_timeout_events(24) == 1333 && ll_proc_timeout_events(6) == 5333 && ll_proc_timeout_events(0) == 1);   /* 40 s / 30 ms; / 7.5 ms */
    /* instants: next event or later is ahead, the current/past is not, the 16-bit wrap works both ways */
    assert(ll_instant_ahead(10, 11) && ll_instant_ahead(10, 100) && !ll_instant_ahead(10, 10) && !ll_instant_ahead(10, 5));
    assert(ll_instant_ahead(65530, 3) && !ll_instant_ahead(3, 65530) && ll_instant_ahead(0, 1) && !ll_instant_ahead(0, 0));
    nev = 0; { const uint8_t m[8] = { 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff }; expect_cc(0x2001, m, 8, 0); expect_cc(0x0c01, m, 8, 0); }
    hci_ev_conn_update(0, 24, 0, 400);   /* LE Connection Update Complete, if enabled (default LE mask 0x1f has it) */
    assert(nev == 1 && ev[0][3] == 0x03 && ev[0][4] == 0 && ev[0][7] == 24 && ev[0][11] == 0x90 && ev[0][12] == 0x01);
    /* Reset: everything the host set is gone (Vol 4 Part E 7.3.2), so a host that starts over can add its bonded devices again */
    { const uint8_t on = 1, pub[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60 }; uint8_t out[6]; bool rnd;
      uint8_t dev[39] = { 0, 1, 2, 3, 4, 5, 6 }, id[6] = { 1, 2, 3, 4, 5, 6 }, rpa[6] = { 0x93, 0x89, 0x79, 0x94, 0x81, 0x70 }; for (int i = 7; i < 39; i++) { dev[i] = (uint8_t)(i < 23 ? i : 0x40 + i); }
      uint8_t ap3[15] = { 0x40, 0, 0x40, 0, 0, 3, 0, 1, 2, 3, 4, 5, 6, 7, 2 }, ra[6] = { 1, 2, 3, 4, 5, 0xc6 }, to[2] = { 16, 0 }, all[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
      expect_cc(0x0c03, 0, 0, 0); hci_cfg_t clean = g_hci;
      expect_cc(0x2005, ra, 6, 0); expect_cc(0x2006, ap3, 15, 0); expect_cc(0x2027, dev, 39, 0); expect_cc(0x202e, to, 2, 0); expect_cc(0x202d, &on, 1, 0);
      hci_adv_own_addr(100, out, &rnd); assert(hci_rpa_expires() == 116 && hci_peer_has_irk(0, id)); hci_conn_resolve(rpa, true);
      expect_cc(0x0c03, 0, 0, 0);
      assert(!memcmp(g_hci.addr, pub, 6) && g_hci.own_type == clean.own_type && g_hci.peer_type == clean.peer_type && !memcmp(g_hci.peer_addr, clean.peer_addr, 6) && !g_hci.rnd_set && g_hci.adv_filter == 0);
      assert(hci_rpa_expires() == 0xffffffffu); hci_adv_own_addr(101, out, &rnd); assert(!rnd && !memcmp(out, pub, 6));   /* the public address again, not the cached RPA */
      nev = 0; expect_cc(0x0c01, all, 8, 0); expect_cc(0x2001, all, 8, 0); hci_ev_conn_complete(rpa, 1, 24, 0, 400, 0, false);
      assert(ev[0][3] == 0x0a && ev[0][8] == 1 && !memcmp(ev[0] + 9, rpa, 6)); nev = 0;                                    /* the last peer's identity is forgotten */
      ap3[5] = 1; expect_cc(0x2006, ap3, 15, 0); expect_cc(0x200a, &on, 1, 0x0d);                                          /* random own address: to be set again */
      expect_cc(0x2027, dev, 39, 0); assert(!hci_peer_has_irk(0, id));                                                     /* same device accepted; resolution is off until enabled */
      ap3[5] = 2; expect_cc(0x2006, ap3, 15, 0); expect_cc(0x202d, &on, 1, 0); hci_adv_own_addr(100, out, &rnd); assert(rnd && hci_rpa_expires() == 1000);   /* timeout back to 900 s */
      expect_cc(0x0c03, 0, 0, 0); }
    puts("hci host tests passed"); return 0;
}
