/* An HCI-shaped command interface over the open controller (advertising only).
 *
 * Accepts HCI command packets (with the 0x01 indicator) and returns HCI event
 * packets (0x04). Supported: Reset (0x0c03), LE Set Advertising Parameters
 * (0x2006), LE Set Advertising Data (0x2008), LE Set Advertising Enable
 * (0x200a), Read BD_ADDR (0x1009). Everything else: Command Status, Unknown
 * HCI Command (0x01). No host stack, no vendor code.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

/* Bring the controller to the state HCI Reset leaves it in: core clocked,
 * EM mapped, PHY on, registers configured, not advertising. */
esp_err_t blecore_hci_init(const uint8_t public_addr[6]);

/* Process one command packet; the reply event is written to `evt` (at most
 * `evt_max` bytes). Returns the event length, or 0 if `cmd` was not a command. */
size_t blecore_hci_command(const uint8_t *cmd, size_t len, uint8_t *evt, size_t evt_max);
