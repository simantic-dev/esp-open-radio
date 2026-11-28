/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* An HCI interface over the open controller (hci.c parses, ctrl.c drives the radio).
 *
 * Accepts HCI command packets (with the 0x01 indicator) and returns HCI event
 * packets (0x04); asynchronous events and ACL data go to the sink. Supported:
 * Reset, Set_Event_Mask(+Page_2), Read_Local_Version/Supported_Commands/
 * Supported_Features, Read_BD_ADDR, Disconnect, Read_Remote_Version, LE_Rand,
 * LE_Encrypt (AES-128), LE Read_PHY/Set_Default_PHY/Set_PHY (1M only), LE Set_Event_Mask,
 * Read_Buffer_Size, Read_Local_Supported_Features, Set_Advertising_Parameters/
 * Data/Enable (ADV_IND only), Set_Scan_Response_Data (length 0), Set_Scan_
 * Parameters/Enable (passive only), LE Read_Remote_Features, LE Long Term Key
 * Request (Negative) Reply, Set_Data_Length / Read_Maximum_Data_Length /
 * suggested default (27 octets, no change), the resolving-list commands NimBLE
 * issues at start (empty list, size 0). Create_Connection(+Cancel),
 * Connection_Update, Start_Encryption, Set_Random_Address: Unsupported
 * Feature (0x11). Everything else: Unknown HCI
 * Command (0x01). No host stack, no vendor code.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

/* Bring the controller to the state HCI Reset leaves it in: core clocked,
 * EM mapped, PHY on, registers configured, not advertising. */
esp_err_t blecore_hci_init(const uint8_t public_addr[6]);
/* RF-on time of the Bluetooth modem in us (published phy_query_used_time); 0 unless CONFIG_ESP_PHY_RECORD_USED_TIME=y */
uint64_t blecore_phy_rf_on_us(void);

/* Process one command packet; the reply event is written to `evt` (at most
 * `evt_max` bytes). Returns the event length, or 0 if `cmd` was not a command. */
size_t blecore_hci_command(const uint8_t *cmd, size_t len, uint8_t *evt, size_t evt_max);

/* Where asynchronous events (0x04 ...) and received ACL data (0x02 ...) go; both
 * are complete HCI packets with the indicator byte, valid for the call only.
 * Called from the controller task. Set before enabling anything. */
typedef struct {
    void (*evt)(const uint8_t *pkt, size_t len);
    void (*acl)(const uint8_t *pkt, size_t len);
} blecore_hci_sink_t;
void blecore_hci_set_sink(const blecore_hci_sink_t *sink);

/* Host to controller ACL data packet (with the 0x02 indicator). Returns an HCI
 * status; 0x0c (Command Disallowed) if the one TX buffer is still in use. */
uint8_t blecore_hci_acl(const uint8_t *pkt, size_t len);

/* Call right after delivering the reply to the last blecore_hci_command: emits the event(s) that must follow
 * that command's Command Status (LE PHY Update Complete, Read Remote Version Complete). */
void blecore_hci_flush(void);
