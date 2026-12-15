# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
set(srcs "main.c")

idf_component_register(SRCS "${srcs}"
                       INCLUDE_DIRS ".")
