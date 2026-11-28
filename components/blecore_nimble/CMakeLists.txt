# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(
    SRCS "blecore_nimble.c"
    INCLUDE_DIRS "include"
    REQUIRES blecore bt
)
