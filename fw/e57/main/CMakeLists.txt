idf_component_register(SRCS "main.c" "tracer.c" INCLUDE_DIRS "."
                       REQUIRES riscv blecore esp_common esp_phy esp_timer nvs_flash)
