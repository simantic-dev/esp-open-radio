# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES esp_phy nvs_flash esp_hw_support esp_coex)
