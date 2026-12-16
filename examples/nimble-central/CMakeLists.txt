# SPDX-License-Identifier: MIT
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
# OPENBLE_EXTADV=1: the host is built with BLE_EXT_ADV (sdkconfig.extadv) and the example advertises through the extended HCI commands
if(DEFINED ENV{OPENBLE_EXTADV})
    idf_build_set_property(COMPILE_OPTIONS "-DOPENBLE_EXTADV=1" APPEND)
endif()
# OPENBLE_CONNECT=1: connect to "S3-PERIPH", read its characteristic, disconnect (alternately from each side), repeat
if(DEFINED ENV{OPENBLE_CONNECT})
    idf_build_set_property(COMPILE_OPTIONS "-DOPENBLE_CONNECT=1" APPEND)
endif()
project(nimble-central)
