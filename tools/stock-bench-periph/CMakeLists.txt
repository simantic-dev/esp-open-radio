# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(c3stockbench)
# VENDOR_OBS=1: E156 read-only Exchange Memory observer (plain loads); off in the control image
if(DEFINED ENV{VENDOR_OBS})
    idf_build_set_property(COMPILE_OPTIONS "-DVENDOR_OBS=1" APPEND)
endif()
