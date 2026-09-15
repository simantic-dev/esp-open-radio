idf_component_register(SRCS "main.c" "tracer.c" INCLUDE_DIRS "."
                       REQUIRES bt esp_timer esp_hw_support riscv)
