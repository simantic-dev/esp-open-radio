# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
if(IDF_TARGET MATCHES "^esp32c[56]$")   # second controller generation: another radio layer under the same link layer
    set(srcs "gen2.c" "conn.c" "hci.c" "crypto.c" "ctrl.c")
else()
    set(srcs "bringup.c" "timebase.c" "em.c" "adv.c" "scan.c" "master.c" "conn.c" "core.c" "hci.c" "crypto.c" "ctrl.c")
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    REQUIRES
    PRIV_REQUIRES freertos esp_hw_support soc esp_common heap esp_timer esp_phy mbedtls esp_rom
)
# Defaults that every project using this controller needs, set here so no example can forget them.
# KEEP_PARITY (E143): leave the hardware's rewrite of CS1 +0x18 alone; OPENBLE_KEEP_PARITY=0 restores the old overwrite.
# DROP_BADRX_LEN (E156, E159): drop status-bit-3 receptions with len > 0; OPENBLE_DROP_BADRX_LEN=0 turns it off.
if(NOT "$ENV{OPENBLE_KEEP_PARITY}" STREQUAL "0")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BLECORE_KEEP_PARITY=1)
endif()
if(NOT "$ENV{OPENBLE_DROP_BADRX_LEN}" STREQUAL "0")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BLECORE_DROP_BADRX=1 BLECORE_DROP_BADRX_LEN=1)
endif()
if(IDF_TARGET MATCHES "^esp32c[56]$")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BLECORE_GEN2=1)
endif()
