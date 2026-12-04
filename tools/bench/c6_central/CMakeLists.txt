cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# PEER_ADDR (aa:bb:cc:dd:ee:ff, the DUT's public BLE address) is set at build time by build.sh
if(NOT DEFINED ENV{PEER_ADDR})
    message(FATAL_ERROR "set PEER_ADDR to the DUT BLE address")
endif()
idf_build_set_property(COMPILE_OPTIONS "-DPEER_ADDR=\"$ENV{PEER_ADDR}\"" APPEND)
project(c6central)
