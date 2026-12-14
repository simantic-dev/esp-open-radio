# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "."
                       REQUIRES blecore esp_common esp_phy esp_timer nvs_flash)
