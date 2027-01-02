# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(c5listen)
