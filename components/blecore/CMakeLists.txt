idf_component_register(
    SRCS "bringup.c" "timebase.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    REQUIRES esp_phy
    PRIV_REQUIRES esp_hw_support soc esp_common
)
