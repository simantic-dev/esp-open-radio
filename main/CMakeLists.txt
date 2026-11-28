# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(
    SRCS "app_main.c"
    INCLUDE_DIRS "."
    REQUIRES regprobe openble
)
