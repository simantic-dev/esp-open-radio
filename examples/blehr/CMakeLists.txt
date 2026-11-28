# SPDX-License-Identifier: Apache-2.0
# Espressif's blehr example (ESP-IDF v5.4.4, Apache-2.0), built against the open controller in ../../components.
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS "../../components")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(blehr)
