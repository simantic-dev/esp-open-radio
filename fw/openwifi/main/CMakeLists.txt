# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" "radio.c" "sta.c" "wpa.c" INCLUDE_DIRS "." REQUIRES esp_phy nvs_flash esp_hw_support esp_timer lwip wpa_supplicant)
foreach(v OPENWIFI_SSID OPENWIFI_PASSWORD OPENWIFI_CHANNEL OPENWIFI_SIM)   # idf.py -DOPENWIFI_CHANNEL=1 '-DOPENWIFI_SSID="name"'; -DOPENWIFI_SIM=1 for the simulator only
    if(NOT "${${v}}" STREQUAL "")   # -DNAME= takes a setting back
        target_compile_definitions(${COMPONENT_LIB} PRIVATE ${v}=${${v}})
    endif()
endforeach()
