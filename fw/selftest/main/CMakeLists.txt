idf_component_register(SRCS "main.c" INCLUDE_DIRS "."
                       REQUIRES blecore esp_common esp_phy esp_timer nvs_flash)
