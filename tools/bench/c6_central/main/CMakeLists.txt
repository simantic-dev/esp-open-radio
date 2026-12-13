idf_component_register(SRCS "main.c" INCLUDE_DIRS ".")
# ble_hs_conn_find / struct ble_hs_conn: the host keeps the remote LE feature bits there and has no public getter
target_include_directories(${COMPONENT_LIB} PRIVATE
    "$ENV{IDF_PATH}/components/bt/host/nimble/nimble/nimble/host/src")
