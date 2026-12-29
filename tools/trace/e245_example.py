#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E245: the complete example of docs/chips/esp32c6-analog.md, Section 6.6. usage: e245_example.py PORT
ESP32-C6 in download mode, esptool only: bring up the analog bus, power the blocks, read the synthesiser's registers,
run one search and force one code. Nothing is written to flash; a reset undoes all of it."""
import sys, esptool

LPCON, MST, PMU_RF_PWC = 0x600AF000, 0x600AF800, 0x600B0154
SELECT = {0x61: 8, 0x62: 5, 0x63: 4, 0x66: 7, 0x67: 2, 0x69: 9, 0x6A: 6, 0x6B: 3, 0x6D: 10}   # bit of ANA_CONF1 to clear

esp = esptool.get_default_connected_device([sys.argv[1]], port=sys.argv[1], connect_attempts=3, initial_baud=115200, chip="esp32c6")
r, w = esp.read_reg, esp.write_reg

# 6.1 Bus bring-up: clock enable, clock force-on, 160 MHz clock select
w(LPCON + 0x18, r(LPCON + 0x18) | 1 << 2)
w(LPCON + 0x1C, r(LPCON + 0x1C) | 1 << 2)
w(LPCON + 0x10, r(LPCON + 0x10) | 1)

def ana(block, reg, data=None):
    """6.2 One transaction on the second master (I2C1_CTRL). Returns the byte read."""
    w(MST + 0x1C, 0x00FFFFFF & ~(1 << SELECT[block]))
    w(MST + 0x04, block | reg << 8 | (0 if data is None else data << 16 | 1 << 24))
    for _ in range(20):
        v = r(MST + 0x04)
        if not v & 1 << 25: return v >> 16 & 0xFF
    raise TimeoutError("the transaction did not end: reset the master (MODEM_LPCON_RST_CONF bit 2) and try again")

# 6.3 Power: off, then bits 31:27, then bit 26 (the reset of block 0x69, released after its power)
keep = r(PMU_RF_PWC) & 0x03FFFFFF
for v in (0, 0xF8000000, 0xFC000000): w(PMU_RF_PWC, keep | v)

print("0x62:", " ".join(f"{ana(0x62, i):02x}" for i in range(19)))
print("0x63:", " ".join(f"{ana(0x63, i):02x}" for i in range(7)))
print("code in use at rest, 0x62.5:", f"{ana(0x62, 5):02x}")

# 6.4 One search: disable (bit 5 clear), then enable with bits 7:5 = 111 and bits 4:0 = 0
ana(0x62, 0, 0x10); ana(0x62, 0, 0xE0)
print("code after the search:", f"{ana(0x62, 5):02x}", " status 0x62.12:", f"{ana(0x62, 12):02x}")
ana(0x62, 0, 0x70)
print("0x62.0 back at its reset value, code:", f"{ana(0x62, 5):02x}")

# 6.5 A forced code: bit 7 of 0x62.2 with the code in bits 3:0; 0x62.6 shows it
ana(0x62, 2, 0x80 | 0x5)
print("forced 5, 0x62.6:", f"{ana(0x62, 6):02x}")
ana(0x62, 2, 0x18)

w(PMU_RF_PWC, keep | 0x08000000)   # as the reset leaves it
