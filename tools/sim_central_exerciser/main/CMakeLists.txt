# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
set(req bt nvs_flash)
if(DEFINED ENV{OPENBLE})
    list(APPEND req blecore_nimble)
endif()
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." PRIV_REQUIRES ${req})
