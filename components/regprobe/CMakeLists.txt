# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(
    SRCS "regprobe.c" "probe_list.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_system
)
