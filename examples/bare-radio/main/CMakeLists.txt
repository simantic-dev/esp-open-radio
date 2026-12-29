# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" REQUIRES esp_phy esp_hw_support nvs_flash)
