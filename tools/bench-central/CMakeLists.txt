# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# BENCH_PHYPROBE=1 in the environment builds the connect / request 2M PHY / drop loop of E111 instead of the staged run
if(DEFINED ENV{BENCH_PHYPROBE})
    idf_build_set_property(COMPILE_OPTIONS "-DBENCH_PHYPROBE=1" APPEND)
endif()
# BENCH_ITVL (1.25 ms units), BENCH_ENC=0 and BENCH_ADV=0 in the environment build the soak variants (main.c)
foreach(v BENCH_ITVL BENCH_ENC BENCH_ADV)
    if(DEFINED ENV{${v}})
        idf_build_set_property(COMPILE_OPTIONS "-D${v}=$ENV{${v}}" APPEND)
    endif()
endforeach()
project(s3cent)
