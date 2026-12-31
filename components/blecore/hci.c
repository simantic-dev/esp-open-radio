/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* HCI command parsing and event packing over blecore. See blecore_hci.h.
 * Pure logic: no register access here, so tests/host builds it with gcc.
 * Only commands whose behaviour exists in blecore are accepted. */
#include <string.h>
#include "blecore_hci.h"
#include "hci_priv.h"
#include "blecore_llq.h"
#include "blecore_priv.h"

hci_cfg_t g_hci = { .adv_interval_hs = 320, .scan_window_us = 10000, .scan_interval_hs = 32, .sug_octets = 27, .sug_time = 328 };   /* 100 ms; 10 ms back to back */
static uint64_t s_evmask = 0x00001fffffffffffull, s_lemask = 0x1f;   /* spec defaults */
static blecore_hci_sink_t s_sink;
static priv_rl_t s_rl = { .timeout_s = 900 };
static struct { bool valid; uint8_t rpa[6]; uint32_t expires; int entry; } s_own;   /* our current RPA (printed order) and the list entry whose local IRK made it */
static struct { bool resolved; uint8_t type, id_le[6], peer_rpa_le[6]; } s_peer;    /* the connection's peer when its InitA resolved */

/* Filter accept list (shared by the scan filter policy) and the scan report filter: duplicates seen since scanning was enabled. */
#define FAL_N 8u
#define DUP_N 64u
static struct { uint8_t type, addr[6]; } s_fal[FAL_N]; static unsigned s_fal_n;     /* addr in HCI order */
static struct { uint8_t type, evtype, addr[6]; } s_dup[DUP_N]; static unsigned s_dup_n, s_dup_w;
static bool s_scan_ext;   /* scanning was enabled with the extended command: reports are LE Extended Advertising Reports */

#define LE_META_BIT (1ull << 61)
#define COMP_ID 0x02e5u   /* same company ID and version the LL answers with (conn.c) */

void blecore_hci_set_sink(const blecore_hci_sink_t *sink) { s_sink = *sink; }

/* LL PHY bit (1 = 1M, 2 = 2M, 4 = Coded) to the HCI value (1, 2, 3) */
static uint8_t hci_phy(uint8_t ll) { return ll == 4u ? 3u : ll; }

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static void emit(const uint8_t *e, size_t n) { if (s_sink.evt) { s_sink.evt(e, n); } }

/* Events that must follow the Command Status of the command that caused them (the transport delivers the
 * reply after blecore_hci_command returns, then calls blecore_hci_flush). */
static uint8_t s_defer[34]; static size_t s_defer_n;
static void defer(const uint8_t *e, size_t n) { memcpy(s_defer, e, n); s_defer_n = n; }
void blecore_hci_flush(void) { size_t n = s_defer_n; s_defer_n = 0; if (n) { emit(s_defer, n); } }

static size_t cmd_complete(uint8_t *evt, uint16_t op, const uint8_t *ret, size_t n)
{
    evt[0] = 0x04; evt[1] = 0x0e; evt[2] = (uint8_t)(3 + n); evt[3] = 1; put16(evt + 4, op);
    memcpy(evt + 6, ret, n); return 6 + n;
}
static size_t cc_status(uint8_t *evt, uint16_t op, uint8_t st) { return cmd_complete(evt, op, &st, 1); }
static size_t cmd_status(uint8_t *evt, uint16_t op, uint8_t st)
{
    evt[0] = 0x04; evt[1] = 0x0f; evt[2] = 4; evt[3] = st; evt[4] = 1; put16(evt + 5, op); return 7;
}

/* Octet/bit of Read_Local_Supported_Commands (Core spec Vol 4 Part E 6.27) for every command handled below. */
static const struct { uint8_t octet, bit; } SUPPORTED[] = {
    {0,5}, /* Disconnect */ {5,6}, /* Set_Event_Mask */ {5,7}, /* Reset */ {14,3}, /* Read_Local_Version */
    {14,4}, /* Read_Local_Supported_Commands */ {14,5}, /* Read_Local_Supported_Features */ {15,1}, /* Read_BD_ADDR */
    {22,2}, /* Set_Event_Mask_Page_2 */ {25,0}, /* LE_Set_Event_Mask */ {25,1}, /* LE_Read_Buffer_Size */
    {25,2}, /* LE_Read_Local_Supported_Features */ {25,5}, /* LE_Set_Advertising_Parameters */ {25,7}, /* LE_Set_Advertising_Data */
    {26,0}, /* LE_Set_Scan_Response_Data */ {26,1}, /* LE_Set_Advertise_Enable */ {26,2}, /* LE_Set_Scan_Parameters */
    {26,3}, /* LE_Set_Scan_Enable */ {26,4}, /* LE_Create_Connection */ {26,5}, /* LE_Create_Connection_Cancel */
    {2,7},  /* Read_Remote_Version_Information */ {27,4}, /* LE_Read_Channel_Map */ {27,5}, /* LE_Read_Remote_Features */ {27,6}, /* LE_Encrypt */ {27,7}, /* LE_Rand */
    {28,0}, /* LE_Enable_Encryption */ {28,1}, /* LE_Long_Term_Key_Request_Reply */ {28,2}, /* LE_Long_Term_Key_Request_Negative_Reply */
    {27,2}, /* LE_Connection_Update */
    {36,0}, /* LE_Set_Advertising_Set_Random_Address */ {36,1}, /* LE_Set_Extended_Advertising_Parameters (legacy PDUs only) */ {36,2}, /* LE_Set_Extended_Advertising_Data */
    {36,3}, /* LE_Set_Extended_Scan_Response_Data (length 0 only) */ {36,4}, /* LE_Set_Extended_Advertising_Enable */ {36,5}, /* LE_Read_Maximum_Advertising_Data_Length */
    {36,6}, /* LE_Read_Number_of_Supported_Advertising_Sets */ {36,7}, /* LE_Remove_Advertising_Set */ {37,0}, /* LE_Clear_Advertising_Sets */
    {26,6}, /* LE_Read_Filter_Accept_List_Size */ {26,7}, /* LE_Clear_Filter_Accept_List */ {27,0}, /* LE_Add_Device_To_Filter_Accept_List */ {27,1}, /* LE_Remove_Device_From_Filter_Accept_List */
    {37,4}, /* LE_Set_Extended_Scan_Parameters (1M, passive) */ {37,5}, /* LE_Set_Extended_Scan_Enable */
    {35,4}, /* LE_Read_PHY */ {35,5}, /* LE_Set_Default_PHY */ {35,6}, /* LE_Set_PHY */
    {25,4}, /* LE_Set_Random_Address */
    {33,4}, /* LE_Remote_Connection_Parameter_Request_Reply */ {33,5}, /* ..._Negative_Reply */ {33,6}, /* LE_Set_Data_Length */ {33,7}, /* LE_Read_Suggested_Default_Data_Length */
    {34,0}, /* LE_Write_Suggested_Default_Data_Length */
    {34,3}, /* LE_Add_Device_To_Resolving_List */ {34,4}, /* LE_Remove_Device_From_Resolving_List */ {34,5}, /* LE_Clear_Resolving_List */ {34,6}, /* LE_Read_Resolving_List_Size */
    {34,7}, /* LE_Read_Peer_Resolvable_Address */ {35,0}, /* LE_Read_Local_Resolvable_Address */ {35,1}, /* LE_Set_Address_Resolution_Enable */ {35,2}, /* LE_Set_Resolvable_Private_Address_Timeout */
    {35,3}, /* LE_Read_Maximum_Data_Length */
    /* Not claimed although a host may expect them: LE_Read_Local_P-256_Public_Key (34,1) and LE_Generate_DHKey (34,2) -- stock NimBLE pairs with Secure Connections in the host, without them (E131) */
};

static bool le_event_enabled(uint8_t subevent)
{
    return (s_evmask & LE_META_BIT) && (s_lemask & (1ull << (subevent - 1)));
}

static size_t handle(const uint8_t *cmd, uint8_t *evt);

size_t blecore_hci_command(const uint8_t *cmd, size_t len, uint8_t *evt, size_t evt_max)
{
    if (len < 4 || cmd[0] != 0x01 || len < 4u + cmd[3]) { return 0; }
    uint8_t tmp[80]; size_t m = handle(cmd, tmp);   /* longest reply: Read_Local_Supported_Commands, 70 bytes */
    if (m > evt_max) { return 0; }
    memcpy(evt, tmp, m); return m;
}

static size_t handle(const uint8_t *cmd, uint8_t *evt)
{
    uint16_t op = (uint16_t)(cmd[1] | (cmd[2] << 8)); const uint8_t *p = cmd + 4; size_t n = cmd[3];
    switch (op) {
    case 0x0406: {                                  /* Disconnect */
        if (n != 3) { return cmd_status(evt, op, 0x12); }
        uint8_t r = p[2];
        if (r != 0x05 && r != 0x13 && r != 0x14 && r != 0x15 && r != 0x1a && r != 0x29 && r != 0x3b) { return cmd_status(evt, op, 0x12); }
        return cmd_status(evt, op, ctrl_disconnect((uint16_t)((p[0] | p[1] << 8) & 0x0fff), r));
    }
    case 0x041d: {                                  /* Read Remote Version Information */
        if (n != 2) { return cmd_status(evt, op, 0x12); }
        uint16_t h = (uint16_t)((p[0] | p[1] << 8) & 0x0fff); bool ready; uint8_t ver; uint16_t comp, sub;
        uint8_t st = ctrl_read_remote_version(h, &ready, &ver, &comp, &sub);
        if (st == 0 && ready && (s_evmask & (1ull << 11))) {
            uint8_t e[11] = { 0x04, 0x0c, 8, 0 }; put16(e + 4, h); e[6] = ver; put16(e + 7, comp); put16(e + 9, sub); defer(e, 11);
        }
        return cmd_status(evt, op, st);
    }
    case 0x0c01:                                    /* Set Event Mask */
        if (n != 8) { return cc_status(evt, op, 0x12); }
        s_evmask = 0; for (int i = 7; i >= 0; i--) { s_evmask = s_evmask << 8 | p[i]; }
        return cc_status(evt, op, 0);
    case 0x0c03:                                    /* Reset */
        ctrl_reset(); s_defer_n = 0;
        s_evmask = 0x00001fffffffffffull; s_lemask = 0x1f;
        g_hci.adv_len = g_hci.sr_len = 0; g_hci.adv_type = g_hci.adv_filter = 0; g_hci.ext_adv = false; g_hci.adv_interval_hs = 320; g_hci.scan_window_us = 10000; g_hci.scan_interval_hs = 32; g_hci.scan_policy = g_hci.scan_dup = g_hci.scan_active = 0; s_fal_n = s_dup_n = 0; s_scan_ext = false; g_hci.sug_octets = 27; g_hci.sug_time = 328;
        return cc_status(evt, op, 0);
    case 0x0c63:                                    /* Set Event Mask Page 2: no page-2 event exists here */
        return cc_status(evt, op, n == 8 ? 0 : 0x12);
    case 0x1001: {                                  /* Read Local Version: 5.0, as LL_VERSION_IND */
        uint8_t r[9] = { 0, 0x09, 0, 0, 0x09 }; put16(r + 5, COMP_ID); put16(r + 7, 0x0016);
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x1002: {                                  /* Read Local Supported Commands */
        uint8_t r[65] = { 0 };
        for (size_t i = 0; i < sizeof SUPPORTED / sizeof SUPPORTED[0]; i++) { r[1 + SUPPORTED[i].octet] |= (uint8_t)(1u << SUPPORTED[i].bit); }
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x1003: {                                  /* Read Local Supported Features: LE supported, BR/EDR not */
        uint8_t r[9] = { 0 }; r[5] = 0x60; return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x1009: {                                  /* Read BD_ADDR */
        uint8_t r[7] = { 0 }; for (int i = 0; i < 6; i++) { r[1 + i] = g_hci.addr[5 - i]; }
        return cmd_complete(evt, op, r, 7);
    }
    case 0x2001:                                    /* LE Set Event Mask */
        if (n != 8) { return cc_status(evt, op, 0x12); }
        s_lemask = 0; for (int i = 7; i >= 0; i--) { s_lemask = s_lemask << 8 | p[i]; }
        return cc_status(evt, op, 0);
    case 0x2017: {                                  /* LE Encrypt: the host sends key and data least-significant byte first (NimBLE swaps), AES wants them MSB first */
        if (n != 32) { return cc_status(evt, op, 0x12); }
        uint8_t key[16], pt[16], ct[16], r[17] = { 0 };
        for (int i = 0; i < 16; i++) { key[i] = p[15 - i]; pt[i] = p[31 - i]; }
        hci_aes128_ecb(key, pt, ct);
        for (int i = 0; i < 16; i++) { r[1 + i] = ct[15 - i]; }
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2018: {                                  /* LE Rand */
        uint8_t r[9] = { 0 }; hci_random(r + 1, 8); return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2030: {                                  /* LE Read PHY */
        if (n != 2) { return cc_status(evt, op, 0x12); }
        uint16_t h = (uint16_t)((p[0] | p[1] << 8) & 0x0fff); uint8_t tx = 1, rx = 1;
        uint8_t r[6] = { ctrl_read_phy(h, &tx, &rx) }; put16(r + 1, h); r[3] = hci_phy(tx); r[4] = hci_phy(rx);
        return cmd_complete(evt, op, r, 5);
    }
    case 0x2031: {                                  /* LE Set Default PHY: 1M only, so a mask that allows 1M (or no preference) is fine */
        if (n != 3 || p[0] > 3 || ((p[0] & 1) == 0 && (p[1] == 0 || p[1] > 7)) || ((p[0] & 2) == 0 && (p[2] == 0 || p[2] > 7))) { return cc_status(evt, op, 0x12); }
        return cc_status(evt, op, (((p[0] & 1) == 0 && !(p[1] & 1)) || ((p[0] & 2) == 0 && !(p[2] & 1))) ? 0x11 : 0);
    }
    case 0x2032: {                                  /* LE Set PHY: LL_PHY_REQ for the PHYs we run among those asked; the central answers with LL_PHY_UPDATE_IND and the event follows at its instant */
        if (n != 7 || p[2] > 3 || ((p[2] & 1) == 0 && (p[3] == 0 || p[3] > 7)) || ((p[2] & 2) == 0 && (p[4] == 0 || p[4] > 7))) { return cmd_status(evt, op, 0x12); }
        uint16_t h = (uint16_t)((p[0] | p[1] << 8) & 0x0fff);
        if (!ctrl_conn_up(h)) { return cmd_status(evt, op, 0x02); }
        uint8_t tx = (p[2] & 1) ? BLECORE_PHY_MASK : (uint8_t)(p[3] & BLECORE_PHY_MASK), rx = (p[2] & 2) ? BLECORE_PHY_MASK : (uint8_t)(p[4] & BLECORE_PHY_MASK);
        if (!tx || !rx) { return cmd_status(evt, op, 0x11); }
        return cmd_status(evt, op, ctrl_set_phy(h, tx, rx));
    }
    case 0x2007: {                                  /* LE Read Advertising Channel TX Power. PLACEHOLDER: 0 dBm is a valid answer, not a measurement; the real level is set by Espressif's libphy and has not been measured here */
        uint8_t r[2] = { 0, 0 }; return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2002: {                                  /* LE Read Buffer Size: HCI_ACL_BUFS buffers of HCI_ACL_MAX (ctrl.c fragments to the link's effective length) */
        uint8_t r[4] = { 0 }; put16(r + 1, HCI_ACL_MAX); r[3] = HCI_ACL_BUFS; return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2003: {                                  /* LE Read Local Supported Features: the same set LL_FEATURE_RSP carries */
        uint8_t r[9] = { 0, BLECORE_LL_FEATURES }; return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2015: {                                  /* LE Read Channel Map */
        if (n != 2) { return cc_status(evt, op, 0x12); }
        uint16_t h = (uint16_t)((p[0] | p[1] << 8) & 0x0fff);
        uint8_t r[8] = { 0 }; r[0] = ctrl_read_chan_map(h, r + 3); put16(r + 1, h);
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2016: {                                  /* LE Read Remote Features */
        if (n != 2) { return cmd_status(evt, op, 0x12); }
        bool ready; uint8_t f[8];
        uint8_t st = ctrl_read_remote_features((uint16_t)((p[0] | p[1] << 8) & 0x0fff), &ready, f);
        if (st == 0 && ready && le_event_enabled(0x04)) {
            uint8_t e[15] = { 0x04, 0x3e, 12, 0x04, 0 }; put16(e + 5, (uint16_t)((p[0] | p[1] << 8) & 0x0fff)); memcpy(e + 7, f, 8); defer(e, 15);
        }
        return cmd_status(evt, op, st);
    }
    case 0x201a: case 0x201b: {                     /* LE Long Term Key Request (Negative) Reply */
        if (n != (op == 0x201a ? 18u : 2u)) { return cc_status(evt, op, 0x12); }
        uint16_t h = (uint16_t)((p[0] | p[1] << 8) & 0x0fff);
        uint8_t r[3] = { ctrl_ltk_reply(h, op == 0x201a ? p + 2 : NULL) }; put16(r + 1, h);
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2029:                                    /* LE Clear Resolving List */
        memset(s_rl.e, 0, sizeof s_rl.e); s_own.valid = false; return cc_status(evt, op, 0);
    case 0x202a: {                                  /* LE Read Resolving List Size */
        uint8_t r[2] = { 0, PRIV_RL_N }; return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2027:                                    /* LE Add Device To Resolving List: type, identity address, peer IRK, local IRK (HCI byte order) */
        if (n != 39 || p[0] > 1) { return cc_status(evt, op, 0x12); }
        s_own.valid = false;
        return cc_status(evt, op, priv_rl_add(&s_rl, p[0], p + 1, p + 7, p + 23));
    case 0x2028: {                                  /* LE Remove Device From Resolving List */
        if (n != 7 || p[0] > 1) { return cc_status(evt, op, 0x12); }
        int i = priv_rl_find(&s_rl, p[0], p + 1);
        if (i < 0) { return cc_status(evt, op, 0x02); }
        s_rl.e[i].used = false; s_own.valid = false; return cc_status(evt, op, 0);
    }
    case 0x202b: case 0x202c: {                     /* LE Read Peer / Local Resolvable Address: the RPA last seen / used with that identity, zeros if none */
        if (n != 7 || p[0] > 1) { return cc_status(evt, op, 0x12); }
        int i = priv_rl_find(&s_rl, p[0], p + 1); uint8_t r[7] = { 0 };
        if (i < 0) { r[0] = 0x02; return cmd_complete(evt, op, r, 1); }
        const uint8_t *a = op == 0x202b ? s_rl.e[i].peer_rpa : s_rl.e[i].local_rpa;
        for (int j = 0; j < 6; j++) { r[1 + j] = a[5 - j]; }   /* HCI carries it least significant octet first */
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x202d:                                    /* LE Set Address Resolution Enable */
        if (n != 1 || p[0] > 1) { return cc_status(evt, op, 0x12); }
        s_rl.enabled = p[0]; s_own.valid = false; return cc_status(evt, op, 0);
    case 0x202e:                                    /* LE Set Resolvable Private Address Timeout: 1 s .. 11.5 h */
        if (n != 2 || (p[0] | p[1] << 8) < 1 || (p[0] | p[1] << 8) > 0xa1b8) { return cc_status(evt, op, 0x12); }
        s_rl.timeout_s = (uint16_t)(p[0] | p[1] << 8); return cc_status(evt, op, 0);
    case 0x204e: {                                  /* LE Set Privacy Mode: kept per entry (the peripheral accepts any resolved peer either way) */
        if (n != 8 || p[0] > 1 || p[7] > 1) { return cc_status(evt, op, 0x12); }
        int i = priv_rl_find(&s_rl, p[0], p + 1);
        if (i < 0) { return cc_status(evt, op, 0x02); }
        s_rl.e[i].mode = p[7]; return cc_status(evt, op, 0);
    }
    case 0x2005:                                    /* LE Set Random Address (printed order is the reverse of HCI) */
        if (n != 6) { return cc_status(evt, op, 0x12); }
        for (int j = 0; j < 6; j++) { g_hci.rnd_addr[j] = p[5 - j]; }
        g_hci.rnd_set = true; return cc_status(evt, op, 0);
    case 0x2022: {                                  /* LE Set Data Length: LL_LENGTH_REQ with the requested octets (the time is derived from them on 1M) */
        if (n != 6 || (p[2] | p[3] << 8) < 27 || (p[2] | p[3] << 8) > 251 || (p[4] | p[5] << 8) < 328 || (p[4] | p[5] << 8) > 17040) { return cc_status(evt, op, 0x12); }
        uint16_t h = (uint16_t)((p[0] | p[1] << 8) & 0x0fff);
        uint8_t r[3] = { ctrl_set_data_len(h, (uint16_t)(p[2] | p[3] << 8)) }; put16(r + 1, h);
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2023: {                                  /* LE Read Suggested Default Data Length */
        uint8_t r[5] = { 0 }; put16(r + 1, g_hci.sug_octets); put16(r + 3, g_hci.sug_time); return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2024:                                    /* LE Write Suggested Default Data Length: used to open every connection with an LL_LENGTH_REQ */
        if (n != 4 || (p[0] | p[1] << 8) < 27 || (p[0] | p[1] << 8) > 251 || (p[2] | p[3] << 8) < 328 || (p[2] | p[3] << 8) > 17040) { return cc_status(evt, op, 0x12); }
        g_hci.sug_octets = (uint16_t)(p[0] | p[1] << 8); g_hci.sug_time = (uint16_t)(p[2] | p[3] << 8);
        return cc_status(evt, op, 0);
    case 0x202f: {                                  /* LE Read Maximum Data Length: 251 octets, 2120 us (1M) both ways */
        uint8_t r[9] = { 0 }; put16(r + 1, 251); put16(r + 3, 2120); put16(r + 5, 251); put16(r + 7, 2120); return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2006: {                                  /* LE Set Advertising Parameters */
        if (n != 15) { return cc_status(evt, op, 0x12); }
        uint32_t min_slots = (uint32_t)(p[0] | (p[1] << 8));   /* 0.625 ms units = 2 half-slots */
        if (p[4] != 1 && (min_slots < 0x20 || min_slots > 0x4000)) { return cc_status(evt, op, 0x12); }   /* high duty directed ignores the interval */
        /* three channels; filter policy 0 (none) or 2 (connect requests from the accept list). Scan requests are answered by the core
         * before software sees them, so a scan filter (1, 3) cannot be enforced. */
        if (p[4] > 4 || p[5] > 3 || p[13] != 0x07 || (p[14] != 0x00 && p[14] != 0x02)) { return cc_status(evt, op, 0x11); }
        if (p[4] == 1 || p[4] == 4) { if (p[6] > 1) { return cc_status(evt, op, 0x11); } }   /* directed: the target is a public or random device address */
        g_hci.adv_type = p[4]; g_hci.adv_filter = p[14];
        g_hci.own_type = p[5]; g_hci.peer_type = p[6]; memcpy(g_hci.peer_addr, p + 7, 6);
        s_own.valid = false;
        g_hci.adv_interval_hs = p[4] == 1 ? 10u : min_slots * 2u;   /* high duty directed: the spec's 3.75 ms (6) is more than the event loop keeps up with (E131) */
        return cc_status(evt, op, 0);
    }
    /* Extended advertising commands, for hosts built with it (NimBLE BLE_EXT_ADV): one set (handle 0) that sends a legacy ADV_IND, nothing else.
     * No AUX_ADV_IND (E118-E119: the core would not send one on a data channel). Everything the legacy commands above refuse is refused here too. */
    case 0x2035:                                    /* LE Set Advertising Set Random Address: the one set uses the same address as LE Set Random Address */
        if (n != 7 || p[0] != 0) { return cc_status(evt, op, p[0] ? 0x42 : 0x12); }
        for (int j = 0; j < 6; j++) { g_hci.rnd_addr[j] = p[6 - j]; }
        g_hci.rnd_set = true; return cc_status(evt, op, 0);
    case 0x2036: {                                  /* LE Set Extended Advertising Parameters */
        if (n != 25) { return cc_status(evt, op, 0x12); }
        if (p[0] != 0) { return cc_status(evt, op, 0x42); }              /* Unknown Advertising Identifier: one set */
        uint32_t min_slots = (uint32_t)(p[3] | p[4] << 8 | p[5] << 16);
        if (min_slots < 0x20 || min_slots > 0xffffffu) { return cc_status(evt, op, 0x12); }
        if ((p[1] | p[2] << 8) != 0x0013 || p[9] != 0x07 || p[10] > 3 || p[18] != 0x00 || p[20] != 0x01) { return cc_status(evt, op, 0x11); }   /* ADV_IND = connectable + scannable + legacy; 3 channels; no filter; 1M */
        g_hci.own_type = p[10]; g_hci.peer_type = p[11]; memcpy(g_hci.peer_addr, p + 12, 6);
        s_own.valid = false;
        g_hci.adv_interval_hs = (min_slots > 0x4000 ? 0x4000 : min_slots) * 2u;
        uint8_t r[2] = { 0, 0 }; return cmd_complete(evt, op, r, sizeof r);   /* selected TX power: 0 dBm */
    }
    case 0x2037:                                    /* LE Set Extended Advertising Data: whole data in one command, legacy length */
        if (n < 4 || n != 4u + p[3]) { return cc_status(evt, op, 0x12); }
        if (p[0] != 0) { return cc_status(evt, op, 0x42); }
        if (p[1] != 0x03 || p[3] > 31) { return cc_status(evt, op, p[3] > 31 ? 0x12 : 0x11); }
        g_hci.adv_len = p[3]; memcpy(g_hci.adv_data, p + 4, p[3]);
        return cc_status(evt, op, 0);
    case 0x2038:                                    /* LE Set Extended Scan Response Data: blecore has no SCAN_RSP payload */
        if (n < 4 || n != 4u + p[3]) { return cc_status(evt, op, 0x12); }
        if (p[0] != 0) { return cc_status(evt, op, 0x42); }
        return cc_status(evt, op, p[3] ? 0x11 : 0);
    case 0x2039: {                                  /* LE Set Extended Advertising Enable */
        if (n < 2 || p[0] > 1 || n != 2u + 4u * p[1]) { return cc_status(evt, op, 0x12); }
        if (p[1] == 0) { g_hci.ext_adv = true; return cc_status(evt, op, p[0] ? 0x12 : ctrl_adv_enable(false)); }   /* enable with no set is invalid; disable with none disables all */
        if (p[1] != 1 || p[2] != 0) { return cc_status(evt, op, p[1] != 1 ? 0x12 : 0x42); }
        if (p[3] || p[4] || p[5]) { return cc_status(evt, op, 0x11); }       /* no duration, no event limit */
        if (p[0] && (g_hci.own_type == 1 || (g_hci.own_type == 3 && !s_rl.enabled)) && !g_hci.rnd_set) { return cc_status(evt, op, 0x0d); }
        g_hci.ext_adv = true;
        return cc_status(evt, op, ctrl_adv_enable(p[0]));
    }
    case 0x203a: { uint8_t r[3] = { 0 }; put16(r + 1, 31); return cmd_complete(evt, op, r, sizeof r); }   /* LE Read Maximum Advertising Data Length */
    case 0x203b: { uint8_t r[2] = { 0, 1 }; return cmd_complete(evt, op, r, sizeof r); }                   /* LE Read Number of Supported Advertising Sets */
    case 0x203c:                                    /* LE Remove Advertising Set */
        if (n != 1) { return cc_status(evt, op, 0x12); }
        return cc_status(evt, op, p[0] ? 0x42 : 0);
    case 0x203d:                                    /* LE Clear Advertising Sets */
        return cc_status(evt, op, n ? 0x12 : 0);
    case 0x2008:                                    /* LE Set Advertising Data */
        if (n != 32 || p[0] > 31) { return cc_status(evt, op, 0x12); }
        g_hci.adv_len = p[0]; memcpy(g_hci.adv_data, p + 1, p[0]);
        return cc_status(evt, op, 0);
    case 0x2009:                                    /* LE Set Scan Response Data */
        if (n != 32 || p[0] > 31) { return cc_status(evt, op, 0x12); }
        g_hci.sr_len = p[0]; memcpy(g_hci.sr_data, p + 1, p[0]);
        return cc_status(evt, op, 0);
    case 0x200a:                                    /* LE Set Advertising Enable */
        if (n != 1 || p[0] > 1) { return cc_status(evt, op, 0x12); }
        if (p[0] && (g_hci.own_type == 1 || (g_hci.own_type == 3 && !s_rl.enabled)) && !g_hci.rnd_set) { return cc_status(evt, op, 0x0d); }   /* a random own address that was never set */
        g_hci.ext_adv = false;
        return cc_status(evt, op, ctrl_adv_enable(p[0]));
    case 0x200b: {                                  /* LE Set Scan Parameters */
        if (n != 7) { return cc_status(evt, op, 0x12); }
        uint16_t iv = (uint16_t)(p[1] | p[2] << 8), win = (uint16_t)(p[3] | p[4] << 8);
        if (p[0] > 1 || iv < 4 || iv > 0x4000 || win < 4 || win > iv || p[5] > 3 || p[6] > 3) { return cc_status(evt, op, 0x12); }
        if (p[5] != 0) { return cc_status(evt, op, 0x11); }   /* public own address only */
        g_hci.scan_active = p[0]; g_hci.scan_interval_hs = iv * 2u; g_hci.scan_window_us = win * 625u; g_hci.scan_policy = p[6];
        return cc_status(evt, op, 0);
    }
    case 0x2041: {                                  /* LE Set Extended Scan Parameters: 1M only, passive */
        if (n != 8) { return cc_status(evt, op, 0x12); }                   /* own type, policy, PHY mask, then one (type, interval, window) for 1M */
        if (p[0] > 1 || p[1] > 3 || p[2] == 0 || (p[2] & ~0x05u)) { return cc_status(evt, op, 0x12); }
        if (p[0] != 0 || p[2] != 1) { return cc_status(evt, op, 0x11); }   /* public own address, 1M only */
        if (p[3] > 1) { return cc_status(evt, op, 0x12); }
        g_hci.scan_active = p[3];
        uint16_t iv = (uint16_t)(p[4] | p[5] << 8), win = (uint16_t)(p[6] | p[7] << 8);
        if (iv < 4 || win < 4 || win > iv) { return cc_status(evt, op, 0x12); }
        g_hci.scan_interval_hs = iv * 2u; g_hci.scan_window_us = win * 625u; g_hci.scan_policy = p[1];
        return cc_status(evt, op, 0);
    }
    case 0x200c: case 0x2042: {                     /* LE Set Scan Enable / Extended Scan Enable (duration and period: scan until disabled) */
        bool ext = op == 0x2042;
        if (n != (ext ? 6u : 2u) || p[0] > 1 || p[1] > (ext ? 2u : 1u)) { return cc_status(evt, op, 0x12); }
        if (ext && (p[2] | p[3] | p[4] | p[5])) { return cc_status(evt, op, 0x11); }
        s_scan_ext = ext;
        g_hci.scan_dup = p[1];   /* every enable restarts the filter; mode 2 (reset each period) is the same as 1 while scanning runs until disabled */
        s_dup_n = s_dup_w = 0;
        return cc_status(evt, op, ctrl_scan_enable(p[0]));
    }
    case 0x200f: { uint8_t r[2] = { 0, FAL_N }; return cmd_complete(evt, op, r, sizeof r); }   /* LE Read Filter Accept List Size */
    case 0x2010:                                    /* LE Clear Filter Accept List */
        if (n != 0) { return cc_status(evt, op, 0x12); }
        s_fal_n = 0; return cc_status(evt, op, 0);
    case 0x2011: case 0x2012: {                     /* LE Add / Remove Device To Filter Accept List: type (0 public, 1 random, 0xff anonymous), address in HCI order */
        if (n != 7 || p[0] > 1) { return cc_status(evt, op, p[0] == 0xff && n == 7 ? 0 : 0x12); }
        unsigned i = 0; while (i < s_fal_n && (s_fal[i].type != p[0] || memcmp(s_fal[i].addr, p + 1, 6))) { i++; }
        if (op == 0x2011) {
            if (i == s_fal_n) { if (s_fal_n == FAL_N) { return cc_status(evt, op, 0x07); } s_fal[s_fal_n].type = p[0]; memcpy(s_fal[s_fal_n].addr, p + 1, 6); s_fal_n++; }
        } else if (i < s_fal_n) { s_fal[i] = s_fal[--s_fal_n]; }
        return cc_status(evt, op, 0);
    }
    /* blecore cannot do these: say so rather than pretend */
    case 0x2013: {                                  /* LE Connection Update: as peripheral, ask the central with LL_CONNECTION_PARAM_REQ; the answer is LE Connection Update Complete */
        if (n != 14) { return cmd_status(evt, op, 0x12); }
        uint16_t v[4]; for (int i = 0; i < 4; i++) { v[i] = (uint16_t)(p[2 + 2 * i] | p[3 + 2 * i] << 8); }
        if (!ll_cpr_valid(v[0], v[1], v[2], v[3])) { return cmd_status(evt, op, 0x12); }
        return cmd_status(evt, op, ctrl_conn_update((uint16_t)((p[0] | p[1] << 8) & 0x0fff), v[0], v[1], v[2], v[3]));
    }
    case 0x2020: {                                  /* LE Remote Connection Parameter Request Reply */
        if (n != 14) { return cc_status(evt, op, 0x12); }
        uint16_t v[4]; for (int i = 0; i < 4; i++) { v[i] = (uint16_t)(p[2 + 2 * i] | p[3 + 2 * i] << 8); }
        uint8_t r[3] = { ll_cpr_valid(v[0], v[1], v[2], v[3]) ? ctrl_cpr_reply((uint16_t)((p[0] | p[1] << 8) & 0x0fff), v, 0) : 0x12 }; put16(r + 1, (uint16_t)(p[0] | p[1] << 8));
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x2021: {                                  /* LE Remote Connection Parameter Request Negative Reply */
        if (n != 3 || p[2] == 0) { return cc_status(evt, op, 0x12); }
        uint8_t r[3] = { ctrl_cpr_reply((uint16_t)((p[0] | p[1] << 8) & 0x0fff), NULL, p[2]) }; put16(r + 1, (uint16_t)(p[0] | p[1] << 8));
        return cmd_complete(evt, op, r, sizeof r);
    }
    case 0x200d: {                                  /* LE Create Connection: public or random peer, public own address, no accept list; Command Status, LE Connection Complete when the link is up */
        if (n != 25u) { return cmd_status(evt, op, 0x12); }
        if (p[4] != 0 || p[5] > 1u || p[12] != 0) { return cmd_status(evt, op, 0x11); }
        uint16_t itv = (uint16_t)(p[0] | p[1] << 8), win = (uint16_t)(p[2] | p[3] << 8);    /* LE_Scan_Interval, LE_Scan_Window */
        if (win < 0x0004u || itv > 0x4000u || win > itv) { return cmd_status(evt, op, 0x12); }
        uint16_t v[4]; for (int i = 0; i < 4; i++) { v[i] = (uint16_t)(p[13 + 2 * i] | p[14 + 2 * i] << 8); }
        if (!ll_cpr_valid(v[0], v[1], v[2], v[3])) { return cmd_status(evt, op, 0x12); }
        return cmd_status(evt, op, ctrl_create_conn(p + 6, p[5], v[0], v[2], v[3]));
    }
    case 0x2019:                                    /* LE Enable Encryption (central): Command Status, then Encryption Change */
        if (n != 28u) { return cmd_status(evt, op, 0x12); }
        return cmd_status(evt, op, ctrl_start_enc((uint16_t)((p[0] | p[1] << 8) & 0x0fff), p + 2, (uint16_t)(p[10] | p[11] << 8), p + 12));
    case 0x200e: {                                  /* LE Create Connection Cancel: Command Complete, then LE (Enhanced) Connection Complete, Unknown Connection Identifier */
        uint8_t st = ctrl_create_cancel();
        if (!st) { bool enh = le_event_enabled(0x0a); uint8_t e[34] = { 0x04, 0x3e, enh ? 31 : 19, enh ? 0x0a : 0x01, 0x02 }; defer(e, enh ? 34u : 22u); }
        return cc_status(evt, op, st);
    }
    default:
        return cmd_status(evt, op, 0x01);           /* Unknown HCI Command */
    }
}

uint8_t blecore_hci_acl(const uint8_t *pkt, size_t len)
{
    if (len < 5 || pkt[0] != 0x02) { return 0x12; }
    uint16_t hf = (uint16_t)(pkt[1] | pkt[2] << 8), dl = (uint16_t)(pkt[3] | pkt[4] << 8);
    if ((hf & 0x0fff) != HCI_HANDLE) { return 0x02; }
    if (dl != len - 5 || dl > HCI_ACL_MAX) { return 0x12; }
    uint8_t pb = (hf >> 12) & 3;
    if (pb == 3) { return 0x12; }
    return ctrl_acl_tx(pb == 1 ? 1 : 2, pkt + 5, (uint8_t)dl);
}

/* Privacy: which address we advertise from. Own type 2/3 use the local IRK of the list entry for the peer in the advertising parameters, else
 * (shortcut: NimBLE passes no peer for undirected advertising) of the first entry that has one; with no such entry, or resolution off, the
 * public (2) / random (3) address. The RPA is regenerated when the timeout runs out. */
uint8_t hci_adv_own_addr(uint32_t now_s, uint8_t out[6], bool *random)
{
    uint8_t t = g_hci.own_type;
    *random = t == 1u || t == 3u; memcpy(out, *random ? g_hci.rnd_addr : g_hci.addr, 6);
    if (t < 2u || !s_rl.enabled) { return 0; }
    int i = priv_rl_find(&s_rl, g_hci.peer_type & 1u, g_hci.peer_addr);
    if (i < 0 || !priv_irk_set(s_rl.e[i].local_irk)) {
        for (i = 0; i < (int)PRIV_RL_N && !(s_rl.e[i].used && priv_irk_set(s_rl.e[i].local_irk)); i++) { }
        if (i == (int)PRIV_RL_N) { return 0; }
    }
    if (!s_own.valid || s_own.entry != i || now_s >= s_own.expires) {
        priv_rpa_generate(s_rl.e[i].local_irk, s_own.rpa); memcpy(s_rl.e[i].local_rpa, s_own.rpa, 6);
        s_own.valid = true; s_own.entry = i; s_own.expires = now_s + s_rl.timeout_s;
    }
    memcpy(out, s_own.rpa, 6); *random = true; return 0;
}

uint32_t hci_rpa_expires(void) { return s_own.valid ? s_own.expires : 0xffffffffu; }

void hci_conn_resolve(const uint8_t inita_le[6], bool random)
{
    s_peer.resolved = false;
    int i = random ? priv_rl_resolve(&s_rl, inita_le) : -1;
    if (i < 0) { return; }
    s_peer.resolved = true; s_peer.type = (uint8_t)(2u + s_rl.e[i].type); memcpy(s_peer.id_le, s_rl.e[i].id_le, 6); memcpy(s_peer.peer_rpa_le, inita_le, 6);
}

bool hci_peer_rpa_of(const uint8_t rpa_le[6], uint8_t id_type, const uint8_t id_le[6])
{
    hci_conn_resolve(rpa_le, true);
    return s_peer.resolved && s_peer.type == 2u + id_type && !memcmp(s_peer.id_le, id_le, 6);
}

bool hci_peer_has_irk(uint8_t id_type, const uint8_t id_le[6])
{
    int i = priv_rl_find(&s_rl, id_type, id_le);
    return s_rl.enabled && i >= 0 && priv_irk_set(s_rl.e[i].peer_irk);
}

static void conn_complete_ev(const uint8_t peer[6], uint8_t peer_addr_type, uint16_t interval, uint16_t latency, uint16_t timeout, uint8_t sca, bool central)
{
    if (le_event_enabled(0x0a)) {   /* LE Enhanced Connection Complete: carries the resolved identity and both RPAs */
        uint8_t e[34] = { 0x04, 0x3e, 31, 0x0a, 0 };
        put16(e + 5, HCI_HANDLE); e[7] = central ? 0 : 1; e[8] = s_peer.resolved ? s_peer.type : peer_addr_type; memcpy(e + 9, s_peer.resolved ? s_peer.id_le : peer, 6);
        if (s_own.valid && s_rl.enabled) { for (int j = 0; j < 6; j++) { e[15 + j] = s_own.rpa[5 - j]; } }   /* Local RPA: ours, if we advertised with one */
        if (s_peer.resolved) { memcpy(e + 21, s_peer.peer_rpa_le, 6); }
        put16(e + 27, interval); put16(e + 29, latency); put16(e + 31, timeout); e[33] = sca;
        emit(e, 34); return;
    }
    if (!le_event_enabled(0x01)) { return; }
    uint8_t e[24] = { 0x04, 0x3e, 19, 0x01, 0 };
    put16(e + 5, HCI_HANDLE); e[7] = central ? 0 : 1 /* peripheral */; e[8] = s_peer.resolved ? 1 : peer_addr_type; memcpy(e + 9, s_peer.resolved ? s_peer.peer_rpa_le : peer, 6);   /* no enhanced event: report the RPA itself */
    put16(e + 15, interval); put16(e + 17, latency); put16(e + 19, timeout); e[21] = sca;
    emit(e, 22);
}

bool hci_fal_has(uint8_t type, const uint8_t addr_le[6])
{
    for (unsigned i = 0; i < s_fal_n; i++) {
        if (s_fal[i].type != type) { continue; }
        unsigned k = 0; while (k < 6 && s_fal[i].addr[k] == addr_le[k]) { k++; }
        if (k == 6) { return true; }
    }
    return false;
}

void hci_ev_adv_timeout(void)
{
    if (!le_event_enabled(0x01)) { return; }
    uint8_t e[22] = { 0x04, 0x3e, 19, 0x01, 0x3c };   /* LE Connection Complete, Advertising Timeout, the rest zero */
    emit(e, 22);
}

void hci_ev_conn_complete(const uint8_t peer[6], uint8_t peer_addr_type, uint16_t interval, uint16_t latency, uint16_t timeout, uint8_t sca, bool central)
{
    if (central) { hci_conn_resolve(peer, peer_addr_type == 1u); }
    conn_complete_ev(peer, peer_addr_type, interval, latency, timeout, sca, central);
    if (!central && g_hci.ext_adv && le_event_enabled(0x12)) {   /* the host started an extended advertising set: it learns the set ended in a connection from LE Advertising Set Terminated */
        uint8_t e[9] = { 0x04, 0x3e, 6, 0x12, 0, 0 /* set 0 */ }; put16(e + 6, HCI_HANDLE); e[8] = 0;
        emit(e, 9);
    }
}

bool hci_ev_cpr_request(uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to)
{
    if (!le_event_enabled(0x06)) { return false; }
    uint8_t e[14] = { 0x04, 0x3e, 11, 0x06 };
    put16(e + 4, HCI_HANDLE); put16(e + 6, imin); put16(e + 8, imax); put16(e + 10, lat); put16(e + 12, to);
    emit(e, 14); return true;
}

void hci_ev_conn_update(uint8_t status, uint16_t interval, uint16_t latency, uint16_t timeout)
{
    if (!le_event_enabled(0x03)) { return; }
    uint8_t e[13] = { 0x04, 0x3e, 10, 0x03, status };
    put16(e + 5, HCI_HANDLE); put16(e + 7, interval); put16(e + 9, latency); put16(e + 11, timeout);
    emit(e, 13);
}

void hci_ev_data_len_change(uint16_t tx_octets, uint16_t tx_time, uint16_t rx_octets, uint16_t rx_time)
{
    if (!le_event_enabled(0x07)) { return; }
    uint8_t e[14] = { 0x04, 0x3e, 11, 0x07 };
    put16(e + 4, HCI_HANDLE); put16(e + 6, tx_octets); put16(e + 8, tx_time); put16(e + 10, rx_octets); put16(e + 12, rx_time);
    emit(e, 14);
}

void hci_ev_phy_update(uint8_t status, uint8_t tx, uint8_t rx)
{
    if (!le_event_enabled(0x0c)) { return; }
    uint8_t e[10] = { 0x04, 0x3e, 6, 0x0c, status }; put16(e + 5, HCI_HANDLE); e[7] = hci_phy(tx); e[8] = hci_phy(rx);
    emit(e, 9);
}

void hci_ev_remote_features(uint8_t status, const uint8_t f[8])
{
    if (!le_event_enabled(0x04)) { return; }
    uint8_t e[15] = { 0x04, 0x3e, 12, 0x04 }; e[4] = status; put16(e + 5, HCI_HANDLE); memcpy(e + 7, f, 8); emit(e, 15);
}

void hci_ev_ltk_request(const uint8_t rand[8], uint16_t ediv)
{
    if (!le_event_enabled(0x05)) { return; }
    uint8_t e[16] = { 0x04, 0x3e, 13, 0x05 }; put16(e + 4, HCI_HANDLE); memcpy(e + 6, rand, 8); put16(e + 14, ediv); emit(e, 16);
}

void hci_ev_encryption(uint8_t status, bool on)
{
    if (!(s_evmask & (1ull << 7))) { return; }
    uint8_t e[7] = { 0x04, 0x08, 4, status }; put16(e + 4, HCI_HANDLE); e[6] = on; emit(e, 7);
}

void hci_ev_key_refresh(uint8_t status)
{
    if (!(s_evmask & (1ull << 47))) { return; }
    uint8_t e[6] = { 0x04, 0x30, 3, status }; put16(e + 4, HCI_HANDLE); emit(e, 6);
}

void hci_ev_disconn_complete(uint8_t reason)
{
    if (!(s_evmask & (1ull << 4))) { return; }
    uint8_t e[7] = { 0x04, 0x05, 4, 0 }; put16(e + 4, HCI_HANDLE); e[6] = reason; emit(e, 7);
}

void hci_ev_adv_report(uint8_t evtype, uint8_t addr_type, const uint8_t addr_printed[6], const uint8_t *data, uint8_t len, int8_t rssi)
{
    if (len > 31) { return; }
    uint8_t a[6]; for (int i = 0; i < 6; i++) { a[i] = addr_printed[5 - i]; }   /* HCI order */
    if (g_hci.scan_policy & 1u) {   /* filter accept list: the advertiser (identity) must be on it */
        unsigned i = 0; while (i < s_fal_n && (s_fal[i].type != addr_type || memcmp(s_fal[i].addr, a, 6))) { i++; }
        if (i == s_fal_n) { return; }
    }
    if (g_hci.scan_dup) {           /* duplicate filter: one report per (address, type, PDU type) */
        unsigned i = 0; while (i < s_dup_n && (s_dup[i].type != addr_type || s_dup[i].evtype != evtype || memcmp(s_dup[i].addr, a, 6))) { i++; }
        if (i < s_dup_n) { return; }
        unsigned w = s_dup_n < DUP_N ? s_dup_n++ : s_dup_w++ % DUP_N;       /* full: overwrite oldest first */
        s_dup[w].type = addr_type; s_dup[w].evtype = evtype; memcpy(s_dup[w].addr, a, 6);
    }
    static uint8_t last_a[6], last_ev = 0xff;   /* the advertising PDU a SCAN_RSP answers: the one just before it from the same address */
    if (evtype == 0 || evtype == 2) { memcpy(last_a, a, 6); last_ev = evtype; }
    if (s_scan_ext) {   /* LE Extended Advertising Report with the legacy bit: ADV_IND 0x13, DIRECT 0x15, SCAN_IND 0x12, NONCONN 0x10 */
        if (!le_event_enabled(0x0d)) { return; }
        static const uint8_t EX[4] = { 0x13, 0x15, 0x12, 0x10 };
        uint8_t e[3 + 26 + 31] = { 0x04, 0x3e, (uint8_t)(26 + len), 0x0d, 1, evtype == 4 ? (uint8_t)(last_ev == 0 && !memcmp(last_a, a, 6) ? 0x1b : 0x1a) : EX[evtype & 3], 0, addr_type };   /* SCAN_RSP: legacy | scan response | scannable (| connectable if it answered an ADV_IND) */
        memcpy(e + 8, a, 6); e[14] = 1; e[15] = 0; e[16] = 0xff; e[17] = 127; e[18] = (uint8_t)rssi;   /* primary PHY 1M, no secondary, SID n/a, TX power n/a */
        e[28] = len; memcpy(e + 29, data, len); emit(e, 29u + len);   /* periodic interval (2), direct address type and address (7) stay zero */
        return;
    }
    if (!le_event_enabled(0x02)) { return; }
    uint8_t e[3 + 12 + 31] = { 0x04, 0x3e, (uint8_t)(12 + len), 0x02, 1, evtype, addr_type };
    memcpy(e + 7, a, 6);
    e[13] = len; memcpy(e + 14, data, len); e[14 + len] = (uint8_t)rssi;
    emit(e, 15u + len);
}

void hci_ev_remote_version(uint8_t ver, uint16_t comp, uint16_t sub)
{
    if (!(s_evmask & (1ull << 11))) { return; }
    uint8_t e[11] = { 0x04, 0x0c, 8, 0 }; put16(e + 4, HCI_HANDLE); e[6] = ver; put16(e + 7, comp); put16(e + 9, sub); emit(e, 11);
}

void hci_ev_nocp(uint16_t n)
{
    uint8_t e[9] = { 0x04, 0x13, 5, 1 }; put16(e + 4, HCI_HANDLE); put16(e + 6, n); emit(e, 8);   /* never masked: it is the host's only credit */
}

void hci_ev_acl_rx(uint8_t llid, const uint8_t *data, uint8_t len)
{
    if (!s_sink.acl) { return; }
    uint8_t p[5 + HCI_ACL_MAX]; if (len > HCI_ACL_MAX) { return; }
    p[0] = 0x02; put16(p + 1, (uint16_t)(HCI_HANDLE | (llid == 2 ? 2u : 1u) << 12)); put16(p + 3, len);
    memcpy(p + 5, data, len); s_sink.acl(p, 5u + len);
}
