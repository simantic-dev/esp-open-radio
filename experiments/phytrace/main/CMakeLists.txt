# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
if(DEFINED ENV{PHYTRACE_SILICON})   # the trigger tracer of experiments/e57, shared, not copied
    set(tracer "../../e57/main/tracer.c")
    set(tracer_inc "../../e57/main")
endif()
idf_component_register(SRCS "main.c" ${tracer} INCLUDE_DIRS "." ${tracer_inc}
                       REQUIRES blecore esp_phy esp_timer esp_hw_support soc riscv esp_system)
if(DEFINED ENV{PHYTRACE_SILICON})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PHYTRACE_SILICON)
endif()
