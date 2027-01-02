# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.16)
if(IDF_TARGET STREQUAL "esp32s3")
    set(EXTRA_COMPONENT_DIRS "../../components")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(c6air)
