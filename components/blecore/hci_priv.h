/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
/* Private seam between hci.c (HCI command parsing / event packing, no hardware)
 * and ctrl.c (the task that owns the radio). tests/host stubs the ctrl_* side. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define HCI_ACL_MAX 251u         /* LE_Read_Buffer_Size data length: the controller's TX buffer, 1 buffer; sent in pieces if the link allows fewer octets */
#define HCI_ACL_BUFS 8u          /* LE_Read_Buffer_Size buffer count: host buffers the controller holds (E114); the TX ring is smaller (TXQ_N) */
#define HCI_HANDLE  0x0001u      /* the one connection */

typedef struct {
    uint8_t  addr[6];            /* public address, as printed (big-endian) */
    uint8_t  adv_data[31], adv_len;
    uint8_t  sr_data[31], sr_len;   /* scan response data */
    uint8_t  adv_type, adv_filter;  /* LE Set Advertising Parameters: 0 ADV_IND, 1 ADV_DIRECT_IND high duty, 2 ADV_SCAN_IND, 3 ADV_NONCONN_IND, 4 ADV_DIRECT_IND low duty; filter policy (bit 1: connect only from the accept list) */
    uint32_t adv_interval_hs;
    bool     ext_adv;          /* advertising was started with the extended commands: report LE Advertising Set Terminated on a connection */
    uint32_t scan_window_us, scan_interval_hs;
    uint8_t  scan_policy, scan_dup, scan_active;   /* filter policy (bit 0: accept list), duplicate filtering on */
    uint8_t  own_type, peer_type, peer_addr[6];   /* LE Set Advertising Parameters: 0 public, 1 random, 2/3 RPA falling back to public/random; the peer (HCI order) picks the resolving-list entry */
    uint8_t  rnd_addr[6]; bool rnd_set;           /* LE Set Random Address, printed order */
    uint16_t sug_octets, sug_time;      /* LE Write Suggested Default Data Length (27 / 328 until written) */
} hci_cfg_t;
extern hci_cfg_t g_hci;

/* ctrl side. Return an HCI status (0 = success). */
void    ctrl_reset(void);
uint8_t ctrl_adv_enable(bool on);
uint8_t ctrl_scan_enable(bool on);
/* LE Create Connection to a public `peer` (HCI byte order): interval (1.25 ms), latency, supervision timeout (10 ms). Cancel: 0 or 0x0c (none pending). */
uint8_t ctrl_create_conn(const uint8_t peer[6], uint8_t peer_type, uint16_t interval, uint16_t latency, uint16_t timeout);
uint8_t ctrl_create_cancel(void);
uint8_t ctrl_disconnect(uint16_t handle, uint8_t reason);
uint8_t ctrl_acl_tx(uint8_t llid, const uint8_t *data, uint8_t len);
bool    ctrl_conn_up(uint16_t handle);
/* LE Set Data Length: ask the peer for `octets` both ways (LL_LENGTH_REQ). 0x02 no such connection. */
uint8_t ctrl_set_data_len(uint16_t handle, uint16_t octets);
/* LE Set PHY / LE Read PHY. Masks are LL bits (1 = 1M, 2 = 2M, 4 = Coded). 0x02 no such connection. */
/* LE Connection Update (peripheral: LL_CONNECTION_PARAM_REQ to the central). 0x02 no connection, 0x1a the central lacks the procedure. */
uint8_t ctrl_conn_update(uint16_t handle, uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to);
/* The host's answer to LE Remote Connection Parameter Request: v = min, max, latency, timeout to accept, or NULL and a reason to refuse. */
uint8_t ctrl_cpr_reply(uint16_t handle, const uint16_t *v, uint8_t reason);
uint8_t ctrl_set_phy(uint16_t handle, uint8_t tx, uint8_t rx);
uint8_t ctrl_read_phy(uint16_t handle, uint8_t *tx, uint8_t *rx);
uint8_t ctrl_read_chan_map(uint16_t handle, uint8_t map[5]);
/* 0x02 no such connection. Else 0, and *ready says whether ver/comp/sub (the peer's LL_VERSION_IND) are
 * known now; if not, ctrl asks the peer and calls hci_ev_remote_version when it answers. */
uint8_t ctrl_read_remote_version(uint16_t handle, bool *ready, uint8_t *ver, uint16_t *comp, uint16_t *sub);

/* 0x02 no such connection. Else 0; *ready says whether feat (the peer's LL feature set) is known now, if not ctrl asks
 * the peer and calls hci_ev_remote_features when it answers. */
uint8_t ctrl_read_remote_features(uint16_t handle, bool *ready, uint8_t feat[8]);
/* The host's answer to LE Long Term Key Request: ltk (16 bytes, LSO first) or NULL for the negative reply. */
uint8_t ctrl_ltk_reply(uint16_t handle, const uint8_t *ltk);
uint8_t ctrl_start_enc(uint16_t handle, const uint8_t rand[8], uint16_t ediv, const uint8_t ltk[16]);

/* privacy: the address to advertise from at time `now_s` (printed order, *random = TxAdd), and the resolution of a CONNECT_IND's InitA
 * (over-the-air order, `random` = its TxAdd). hci_ev_conn_complete then reports the identity and both RPAs. 0 ok, else an HCI error. */
uint8_t hci_adv_own_addr(uint32_t now_s, uint8_t out[6], bool *random);
void    hci_conn_resolve(const uint8_t inita_le[6], bool random);
bool    hci_peer_rpa_of(const uint8_t rpa_le[6], uint8_t id_type, const uint8_t id_le[6]);   /* is this private address the device with that identity? */
bool    hci_peer_has_irk(uint8_t id_type, const uint8_t id_le[6]);   /* address resolution is on and we hold this device's key */
uint32_t hci_rpa_expires(void);   /* second at which the own RPA changes, 0xffffffff if none in use */

/* crypto side (crypto.c; tests/host stubs them) */
void hci_random(uint8_t *out, size_t n);                                         /* C3 hardware RNG */
void hci_aes128_ecb(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]); /* AES-128, bytes as given */

/* AES-CCM with a 4-byte MIC and a one-octet AAD (BLE data channel PDUs). enc: mic is written; dec: mic is checked, false if wrong. */
bool hci_ccm_crypt(bool enc, const uint8_t key[16], const uint8_t nonce[13], uint8_t aad, const uint8_t *in, size_t n, uint8_t *out, uint8_t *mic);

/* event side (hci.c), called from the ctrl task */
void hci_ev_conn_complete(const uint8_t peer[6], uint8_t peer_addr_type, uint16_t interval, uint16_t latency, uint16_t timeout, uint8_t sca, bool central);
void hci_ev_disconn_complete(uint8_t reason);
void hci_ev_adv_timeout(void);   /* LE Connection Complete, status 0x3c: high duty cycle directed advertising ended without a connection */
bool hci_fal_has(uint8_t type, const uint8_t addr_le[6]);   /* is the device (over-the-air byte order, type 0 public / 1 random) on the filter accept list */
void hci_ev_adv_report(uint8_t evtype, uint8_t addr_type, const uint8_t addr_printed[6], const uint8_t *data, uint8_t len, int8_t rssi);
void hci_ev_data_len_change(uint16_t tx_octets, uint16_t tx_time, uint16_t rx_octets, uint16_t rx_time);
void hci_ev_phy_update(uint8_t status, uint8_t tx, uint8_t rx);   /* LL PHY bits in, HCI values out */
void hci_ev_conn_update(uint8_t status, uint16_t interval, uint16_t latency, uint16_t timeout);
/* LE Remote Connection Parameter Request to the host; false if the event is masked out (the controller then answers itself). */
bool hci_ev_cpr_request(uint16_t imin, uint16_t imax, uint16_t lat, uint16_t to);
void hci_ev_remote_features(uint8_t status, const uint8_t f[8]);
void hci_ev_ltk_request(const uint8_t rand[8], uint16_t ediv);
void hci_ev_encryption(uint8_t status, bool on);
void hci_ev_key_refresh(uint8_t status);
void hci_ev_nocp(uint16_t n);   /* Number of Completed Packets: n credits */
void hci_ev_remote_version(uint8_t ver, uint16_t comp, uint16_t sub);
void hci_ev_acl_rx(uint8_t llid, const uint8_t *data, uint8_t len);
