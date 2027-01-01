# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES esp_phy nvs_flash esp_hw_support ieee802154)
if(POKE_C6_CAPTURE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE POKE_C6_CAPTURE=1)
endif()
if(POKE_C6_NO_PHY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE POKE_C6_NO_PHY=1)
endif()
if(POKE_AUTO)   # idf.py -DPOKE_AUTO=1 or 2: a run at boot with no console input (see main.c)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE POKE_AUTO=${POKE_AUTO})
endif()
