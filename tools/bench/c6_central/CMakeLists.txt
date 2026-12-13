cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# PEER_ADDR (aa:bb:cc:dd:ee:ff, the DUT's public BLE address) is set at build time by build.sh
if(NOT DEFINED ENV{PEER_ADDR})
    message(FATAL_ERROR "set PEER_ADDR to the DUT BLE address")
endif()
idf_build_set_property(COMPILE_OPTIONS "-DPEER_ADDR=\"$ENV{PEER_ADDR}\"" APPEND)
# optional bench modes (see main.c): BENCH_MODE, BENCH_ITVL, BENCH_TXP, BENCH_SECS, BENCH_CONNSECS, BENCH_NOCSA1
foreach(v BENCH_MODE BENCH_ITVL BENCH_TXP BENCH_SECS BENCH_CONNSECS BENCH_NOCSA1)
    if(DEFINED ENV{${v}})
        idf_build_set_property(COMPILE_OPTIONS "-D${v}=$ENV{${v}}" APPEND)
    endif()
endforeach()
project(c6central)
