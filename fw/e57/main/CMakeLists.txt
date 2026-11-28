# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" "tracer.c" INCLUDE_DIRS "."
                       REQUIRES riscv spi_flash blecore esp_common esp_phy esp_timer nvs_flash)
