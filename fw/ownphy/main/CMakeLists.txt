# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES blecore esp_phy esp_timer esp_hw_support soc esp_system)
if(NOT DEFINED ENV{OWNPHY_ARM})
    message(FATAL_ERROR "set OWNPHY_ARM in the environment (see main.c)")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE OWNPHY_ARM=$ENV{OWNPHY_ARM})
