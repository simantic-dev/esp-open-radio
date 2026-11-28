# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "."
                       REQUIRES blecore esp_common esp_phy esp_timer nvs_flash)

# The simulator has no analog radio model, so the PHY stage is bench-only.
# tools/sim_regress.sh sets this; a normal build keeps L5.
if(DEFINED ENV{OPENBLE_SKIP_PHY})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE OPENBLE_SKIP_PHY=1)
endif()
