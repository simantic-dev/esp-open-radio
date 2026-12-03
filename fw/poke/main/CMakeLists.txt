# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES esp_phy nvs_flash esp_hw_support)
if(POKE_AUTO)   # idf.py -DPOKE_AUTO=1: survey the Wi-Fi MAC block at boot (see main.c)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE POKE_AUTO=1)
endif()
