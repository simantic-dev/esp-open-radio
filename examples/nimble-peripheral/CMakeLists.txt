# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS "../../components")
# OPENBLE_EXTADV=1 also needs a fresh sdkconfig (delete it when switching)
if(DEFINED ENV{OPENBLE_EXTADV})
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.extadv")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# OPENBLE_TRACE=1 in the environment builds the bench trace (ctrl.c, main.c); the kit images do not have it
if(DEFINED ENV{OPENBLE_TRACE})
    idf_build_set_property(COMPILE_OPTIONS "-DBLECORE_TRACE=1" APPEND)
endif()
# OPENBLE_EVCAP=1: RAM-only per-event capture dumped after each disconnect (E142); off in the kit images
# KEEP_PARITY and DROP_BADRX_LEN defaults live in components/blecore/CMakeLists.txt
if("$ENV{OPENBLE_DROP_BADRX}" STREQUAL "1")   # E145
    idf_build_set_property(COMPILE_OPTIONS "-DBLECORE_DROP_BADRX=1" APPEND)
endif()
if("$ENV{OPENBLE_DATA_FIRST}" STREQUAL "1")   # E157 idea B; default off
    idf_build_set_property(COMPILE_OPTIONS "-DBLECORE_DATA_FIRST=1" APPEND)
endif()
if("$ENV{OPENBLE_RXSTAT8000}" STREQUAL "1")   # E157 idea C; default off
    idf_build_set_property(COMPILE_OPTIONS "-DBLECORE_RXSTAT8000=1" APPEND)
endif()
if(DEFINED ENV{OPENBLE_EVCAP})
    idf_build_set_property(COMPILE_OPTIONS "-DBLECORE_EVCAP=1" APPEND)
endif()
# OPENBLE_GPIO_MARK=1: logic-analyser pins GPIO3/10/4 (pin map in components/blecore/blecore_mark.h); off by default
if("$ENV{OPENBLE_GPIO_MARK}" STREQUAL "1")
    idf_build_set_property(COMPILE_OPTIONS "-DBLECORE_GPIO_MARK=1" APPEND)
endif()
# OPENBLE_EXTADV=1: the host is built with BLE_EXT_ADV (sdkconfig.extadv) and the example advertises through the extended HCI commands
if(DEFINED ENV{OPENBLE_EXTADV})
    idf_build_set_property(COMPILE_OPTIONS "-DOPENBLE_EXTADV=1" APPEND)
endif()
project(nimble-peripheral)
