# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
cmake_minimum_required(VERSION 3.16)
# OPENBLE=1 in the environment: the same app on our controller (blecore_nimble) instead of Espressif's
if(DEFINED ENV{OPENBLE})
    set(EXTRA_COMPONENT_DIRS "../../components")
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.openble")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
if(DEFINED ENV{OPENBLE})
    idf_build_set_property(COMPILE_OPTIONS "-DOPENBLE=1" APPEND)
endif()
project(sim_central_exerciser)
