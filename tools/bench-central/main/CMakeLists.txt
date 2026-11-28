# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
set(srcs "main.c")

idf_component_register(SRCS "${srcs}"
                       INCLUDE_DIRS ".")
