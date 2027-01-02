# SPDX-License-Identifier: MIT
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES esp_phy esp_hw_support)
if(PHY_CONTROL)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PHY_CONTROL)
endif()
if(REVERSE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE REVERSE)
endif()
