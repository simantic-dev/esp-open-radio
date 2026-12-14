# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES bt nvs_flash esp_lcd esp_driver_i2c esp_driver_gpio esp_timer)
