idf_component_register(
    SRCS "bringup.c" "timebase.c" "em.c" "adv.c" "scan.c" "conn.c" "core.c" "hci.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    REQUIRES
    PRIV_REQUIRES esp_hw_support soc esp_common heap esp_timer esp_phy
)
