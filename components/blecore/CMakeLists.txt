idf_component_register(
    SRCS "bringup.c" "timebase.c" "em.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    REQUIRES
    PRIV_REQUIRES esp_hw_support soc esp_common heap
)
